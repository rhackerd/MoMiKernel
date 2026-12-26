// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only


#include "uart_shell.hpp"
#include "drivers/opi5+/watchdog.hpp"
#include "klog.hpp"
#include "kvfs.hpp"
#include "mmfinder.hpp"
#include "rootfs.hpp"
#include "vfs.hpp"
MOMI_NAMESPACE_BEGIN

namespace {
    constexpr u64 MAX_ARGS = 16; 
    static Node* path;
    static char cmdBuf[256];
    char pwd[256];
    usize len = 0;
};

static int split(char* s, char** argv) {
    int argc = 0;
    while (*s) {
        while (*s == ' ') *s++ = '\0';
        if (!*s) break;
        if (argc == MAX_ARGS) break;
        argv[argc++] = s;
        while (*s && *s != ' ') s++;
    }
    return argc;
}

static void tree(Node* dir, u32 depth = 0) {
    u64 cookie = 0;
    DirEntry de;
    while (dir->ops->readdir(dir, &cookie, &de) == OK) {
        for (u32 i = 0; i < depth; i++) kprint("  ");
        kprint(de.name);

        if (de.type != NodeType::Dir) { kprint("\n\r"); continue; }
        kprint("/\n\r");

        Node* child = nullptr;
        if (dir->ops->lookup(dir, de.name, de.nameLen, NodeType::Dir, &child) != OK) continue;
        tree(child, depth + 1);
        child->ops->release(child);
    }
}

static void ls(Node* dir) {
    if (!dir || !dir->ops || !dir->ops->readdir) { kprint("ls: no readdir\n\r"); return; }

    u64 cookie = 0;
    DirEntry de;
    while (dir->ops->readdir(dir, &cookie, &de) == OK) {
        kprint(de.type == NodeType::Dir ? "  d " : "  f ");
        kprint(de.name);
        kprint("\n\r");
    }
}


static Node* resolve(const char* p) {
    Node* cur = (*p == '/') ? FS_Root() : path;
    while (*p) {
        while (*p == '/') p++;
        const char* name = p;
        while (*p && *p != '/') p++;
        usize n = p - name;

        if (n == 0) break;
        if (n == 1 && name[0] == '.') continue;
        if (n == 2 && name[0] == '.' && name[1] == '.') { cur = FS_Parent(cur); continue; }

        Node* next = nullptr;
        if (cur->ops->lookup(cur, name, n, NodeType::Dir, &next) != OK) return nullptr;
        next->ops->release(next);
        cur = next;
    }
    return cur;
}

static void cd(const char* p) {
    Node* n = resolve(p);
    if (!n) { kprint("cd: no such directory\n\r"); return; }
    path = n;
    FS_Path(path, pwd, sizeof(pwd));
}

void cmd() {
    char* argv[MAX_ARGS];
    int argc = split(cmdBuf, argv);
    if (argc == 0) return;
    Node* dir = argc > 1 ? resolve(argv[1]) : path;

    if (Util::str_eq(argv[0], "reboot"))    Driver::OPI5P::reboot();
    else if (Util::str_eq(argv[0], "cd"))   cd(argc > 1 ? argv[1] : "/");
    else if (Util::str_eq(argv[0], "ls"))   ls(dir);
    else if (Util::str_eq(argv[0], "tree")) { if (dir) tree(dir); else kprint("tree: no such directory\n\r"); }
    else { kprint("unknown command: "); kprint(argv[0]); kprint("\n\r"); }
}



void shell_step(char key) {
    if (!path) {
        path = FS_Root();
        FS_Path(path, pwd, sizeof(pwd));
    }
    char s[2] = {key, 0};

    if (key == 0x7F || key == '\b') {
        if (!(len > 0)) return; 
        len--;
        kprint("\b \b");
    }else if (key == '\r' || key == '\n') {
        cmdBuf[len] = '\0';
        kprint("\n\r");
        cmd();
        kprint(pwd);
        kprint(" >");
        len = 0;
    } else if (key >= 32 && key < 127 && len < (int)sizeof(cmdBuf) - 1) {
        cmdBuf[len++] = (char)key;
        char s[2] = { (char)key, '\0' };
        kprint(s);
    }
};

MOMI_NAMESPACE_END