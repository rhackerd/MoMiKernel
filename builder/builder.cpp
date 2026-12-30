// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include <fstream>
#include <iostream>
#include <vector>
#include <string>
#include <filesystem>
#include <sstream>
#include <cstdlib>
#include <algorithm>

namespace fs = std::filesystem;

#define BUILD_FOLDER    "build/"
#define KERNEL_SRC      "kernel/"
#define LINKER_SCRIPT   "kernel/linker.ld"
#define OUTPUT_ELF      BUILD_FOLDER "kernel.elf"
#define OUTPUT_IMG      BUILD_FOLDER "kernel8.img"
#define FLAGS_STAMP     BUILD_FOLDER ".flags"
#define BUILDER_SRC     "builder/builder.cpp"
#define HOST_CXXFLAGS "-std=c++20 -Wall -Wextra"

#define CXX       "clang++"
#define CXXFLAGS  "-target aarch64-none-elf -std=c++20 -ffreestanding " \
                  "-fno-exceptions -fno-rtti -mgeneral-regs-only " \
                  "-Wall -Wextra -Ikernel/inc -mstrict-align"
#define DEPFLAGS  "-MMD -MP"
#define LD        "ld.lld"
#define LDFLAGS   "-T " LINKER_SCRIPT " -nostdlib"
#define OBJCOPY   "llvm-objcopy"
#define QEMU      "qemu-system-aarch64"
#define QEMUFLAGS "-M raspi4b -serial stdio -smp 4 -m 2G -dtb ./bcm2711-rpi-4-b.dtb"

#define COMPDB_FILE    "compile_commands.json"

// Userspace
#define USER_CFLAGS "-target aarch64-none-elf -std=gnu17 -O2 -ffreestanding " \
                    "-mgeneral-regs-only -mstrict-align -Wall -Wextra"
#define USER_SRC "user/"

enum class Stage {
    Search  = 0,
    Build   = 1,
    Link    = 2,
    Convert = 3,
    Run     = 4,
    Compdb  = 5
};

struct Search {
    std::vector<fs::path> files;
};

struct Build {
    std::vector<fs::path> objects;
};

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\t': out += "\\t";  break;
            case '\r': out += "\\r";  break;
            default:   out += c;      break;
        }
    }
    return out;
}

bool is_excluded(const fs::path& p) {
    static const fs::path excluded = fs::weakly_canonical(BUILDER_SRC);
    return fs::weakly_canonical(p) == excluded;
}

int run_cmd(const std::string& cmd) {
    std::cout << "> " << cmd << '\n';
    return std::system(cmd.c_str());
}

bool is_source_file(const fs::path& p) {
    std::string ext = p.extension().string();
    return ext == ".cpp" || ext == ".S";
}

void write_entry(std::ostringstream& json, bool& first, const std::string& dir,
                 const std::string& cmd, const fs::path& file, const fs::path& output) {
    if (!first) json << ",\n";
    first = false;
    json << "  {\n"
         << "    \"directory\": \"" << json_escape(dir)           << "\",\n"
         << "    \"command\": \""   << json_escape(cmd)           << "\",\n"
         << "    \"file\": \""      << json_escape(file.string()) << "\",\n"
         << "    \"output\": \""    << json_escape(output.string()) << "\"\n"
         << "  }";
}

Search search(bool kernel = true) {
    Search result;
    fs::path src_folder = kernel ? KERNEL_SRC : "root/initrd/src";

    if (!fs::exists(src_folder)) {
        std::cerr << "Directory does not exist: " << src_folder << '\n';
        return result;
    }

    try {
        for (const auto& entry : fs::recursive_directory_iterator(src_folder)) {
            if (!entry.is_regular_file()) continue;

            if (is_source_file(entry.path()) && !is_excluded(entry.path())) {
                std::cout << "Found: " << entry.path().string() << '\n';
                result.files.push_back(entry.path());
            }
        }
    } catch (const fs::filesystem_error& e) {
        std::cerr << "Filesystem error: " << e.what() << '\n';
    }

    return result;
}

fs::path obj_path_for(const fs::path& src, const fs::path& src_root) {
    fs::path rel = fs::relative(src, src_root);
    fs::path obj = fs::path(BUILD_FOLDER) / rel;
    obj.replace_extension(".o");
    return obj;
}

std::vector<fs::path> read_depfile(const fs::path& dep) {
    std::ifstream in(dep);
    if (!in) return {};

    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    size_t colon = text.find(": ");
    if (colon == std::string::npos) colon = text.find(":\n");
    if (colon == std::string::npos) return {};

    std::vector<fs::path> deps;
    std::string current;

    for (size_t i = colon + 1; i < text.size(); ++i) {
        char c = text[i];

        if (c == '\\' && i + 1 < text.size()) {
            char next = text[i + 1];
            if (next == '\n') { ++i; continue; }
            if (next == ' ')  { current += ' '; ++i; continue; }
        }

        if (c == '\n') break;

        if (c == ' ' || c == '\t') {
            if (!current.empty()) { deps.emplace_back(current); current.clear(); }
            continue;
        }

        current += c;
    }
    if (!current.empty()) deps.emplace_back(current);

    return deps;
}

bool needs_rebuild(const fs::path& src, const fs::path& obj) {
    if (!fs::exists(obj)) return true;

    const auto obj_time = fs::last_write_time(obj);
    if (fs::last_write_time(src) > obj_time) return true;

    fs::path dep = obj;
    dep.replace_extension(".d");
    if (!fs::exists(dep)) return true;

    for (const auto& d : read_depfile(dep)) {
        if (!fs::exists(d)) return true;
        if (fs::last_write_time(d) > obj_time) return true;
    }
    return false;
}

bool flags_changed() {
    const std::string current = std::string(CXX) + " " + CXXFLAGS + " " + DEPFLAGS;

    std::ifstream in(FLAGS_STAMP);
    std::string previous((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    if (previous == current) return false;

    std::ofstream out(FLAGS_STAMP, std::ios::trunc);
    out << current;
    return true;
}

Build build(const Search& s, const fs::path& src_root) {
    Build result;
    const bool rebuild_all = flags_changed();
    if (rebuild_all) std::cout << "Compiler flags changed, rebuilding everything\n";

    for (const auto& src : s.files) {
        fs::path obj = obj_path_for(src, src_root);
        fs::create_directories(obj.parent_path());

        if (rebuild_all || needs_rebuild(src, obj)) {
            std::ostringstream cmd;
            cmd << CXX << " " << CXXFLAGS << " " << DEPFLAGS
                << " -c " << src.string()
                << " -o " << obj.string();

            if (run_cmd(cmd.str()) != 0) {
                std::cerr << "Build failed: " << src << '\n';
                std::exit(1);
            }
        } else {
            std::cout << "Up to date: " << obj << '\n';
        }

        result.objects.push_back(obj);
    }

    return result;
}

void build_user() {
    const std::string out = BUILD_FOLDER "user/";
    fs::create_directories(out);

    const std::string cmds[] = {
        "clang " USER_CFLAGS " -c user/crt0.S -o " + out + "crt0.o",
        "clang " USER_CFLAGS " -c user/hello.c -o " + out + "hello.o",
        LD " -T user/user.ld -nostdlib -o " + out + "hello.elf " + out + "crt0.o " + out + "hello.o",
        OBJCOPY " -O binary " + out + "hello.elf " + out + "hello.bin",
    };
    for (const auto& cmd : cmds) {
        if (run_cmd(cmd) != 0) {
            std::cerr << "User program failed\n";
            std::exit(1);
        }
    }

    fs::remove(BUILD_FOLDER "src/test_program.o");
}

fs::path link(const Build& b) {
    fs::path elf = OUTPUT_ELF;

    std::ostringstream cmd;
    cmd << LD << " " << LDFLAGS << " -o " << elf.string();
    for (const auto& obj : b.objects) cmd << " " << obj.string();

    if (run_cmd(cmd.str()) != 0) {
        std::cerr << "Link failed\n";
        std::exit(1);
    }

    return elf;
}

fs::path convert(const fs::path& elf) {
    fs::path img = OUTPUT_IMG;

    std::ostringstream cmd;
    cmd << OBJCOPY << " -O binary " << elf.string() << " " << img.string();

    if (run_cmd(cmd.str()) != 0) {
        std::cerr << "objcopy failed\n";
        std::exit(1);
    }

    return img;
}

void run(const fs::path& img) {
    std::ostringstream cmd;
    cmd << QEMU << " " << QEMUFLAGS << " -kernel " << img.string();
    run_cmd(cmd.str());
}

void generate_compile_commands(const Search& s) {
    const std::string dir = fs::current_path().string();

    std::ostringstream json;
    json << "[\n";
    bool first = true;

    auto add = [&](const std::string& compiler, const fs::path& file) {
        const fs::path obj = fs::path(BUILD_FOLDER) / (file.string() + ".o");
        write_entry(json, first, dir,
                    compiler + " -c " + file.string() + " -o " + obj.string(), file, obj);
    };

    // Every file with one of these extensions, sorted so the output is always the same
    auto files_in = [](const fs::path& folder, const std::vector<std::string>& exts) {
        std::vector<fs::path> out;
        if (!fs::exists(folder)) return out;
        for (const auto& e : fs::recursive_directory_iterator(folder)) {
            if (!e.is_regular_file()) continue;
            for (const auto& ext : exts)
                if (e.path().extension() == ext) out.push_back(e.path());
        }
        std::sort(out.begin(), out.end());
        return out;
    };

    // Kernel. Headers are listed too, otherwise clangd guesses their flags.
    // Assembly is left out, clangd can't read it.
    std::vector<fs::path> sources = s.files;
    std::sort(sources.begin(), sources.end());
    for (const auto& f : sources)
        if (f.extension() == ".cpp") add(CXX " " CXXFLAGS, f);
    for (const auto& f : files_in(KERNEL_SRC, {".hpp"}))
        add(CXX " " CXXFLAGS " -x c++-header", f);

    // User programs
    for (const auto& f : files_in(USER_SRC, {".c"}))
        add("clang " USER_CFLAGS, f);
    for (const auto& f : files_in(USER_SRC, {".h"}))
        add("clang " USER_CFLAGS " -x c-header", f);

    // The builder itself runs on the PC
    if (fs::exists(BUILDER_SRC)) add(CXX " " HOST_CXXFLAGS, BUILDER_SRC);

    json << "\n]\n";
    const std::string content = json.str();

    std::ifstream in(COMPDB_FILE);
    const std::string existing((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (existing == content) {
        std::cout << COMPDB_FILE << " is up to date\n";
        return;
    }

    // Write to a second file and rename it, so clangd never reads a half-written one
    const std::string tmp = COMPDB_FILE ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << content;
        out.close();
        if (!out) {
            std::cerr << "Failed to write " << tmp << '\n';
            return;
        }
    }
    fs::rename(tmp, COMPDB_FILE);
    std::cout << "Wrote " << COMPDB_FILE << '\n';
}

Stage parse_stage(const std::string& arg) {
    if (arg == "search")    return Stage::Search;
    if (arg == "build")     return Stage::Build;
    if (arg == "link")      return Stage::Link;
    if (arg == "convert")   return Stage::Convert;
    if (arg == "run")       return Stage::Run;
    if (arg == "compdb")    return Stage::Compdb;

    std::cerr << "Unknown stage '" << arg << "', defaulting to run\n";
    return Stage::Run;
}



int main(int argc, char** argv) {
    fs::create_directories(BUILD_FOLDER);

    Stage target = argc > 1 ? parse_stage(argv[1]) : Stage::Run;

    Search s = search();
    if (target == Stage::Search) return 0;

    generate_compile_commands(s);
    if (target == Stage::Compdb) return 0;

    build_user();
    Build b = build(s, KERNEL_SRC);
    if (target == Stage::Build) return 0;

    fs::path elf = link(b);
    if (target == Stage::Link) return 0;

    fs::path img = convert(elf);
    if (target == Stage::Convert) return 0;

    run(img);
    return 0;
}