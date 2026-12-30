// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "app_info.hpp"
#include "config.hpp"
#include "rootfs.hpp"
#include "scheduler.hpp"
#include "kvfs.hpp"
#include "rootfs.hpp"
#include "vfs.hpp"
MOMI_NAMESPACE_BEGIN

namespace {
    struct Text {
        char  data[256];
        usize size = 0;

        void add(const char* s) {
            while (*s && size < sizeof(data)) data[size++] = *s++;
        }
        void add(u64 v) {
            char tmp[21];
            usize i = sizeof(tmp) - 1;
            tmp[i] = 0;
            do { tmp[--i] = static_cast<char>('0' + v % 10); v /= 10; } while (v);
            add(tmp + i);
        }
    };

    long read_text(const Text& t, u64 off, void* buf, usize len) {
        if (off >= t.size) return 0;
        const usize n = t.size - off < len ? t.size - off : len;
        __builtin_memcpy(buf, t.data + off, n);
        return static_cast<long>(n);
    }

    long id_read(Node*, u64 off, void* buf, usize len) {
        if (!in_app()) return E_NOENT;
        Text t;
        t.add(g_current->id); t.add("\n");
        return read_text(t, off, buf, len);
    }

    long info_read(Node*, u64 off, void* buf, usize len) {
        if (!in_app()) return E_NOENT;
        Text t;
        t.add("name: "); t.add(g_current->name); t.add("\n");
        t.add("id: "); t.add(g_current->id); t.add("\n");
        return read_text(t, off, buf, len);
    }

    NodeOps g_idOps   = { .read = id_read,   .release = FS_Release };
    NodeOps g_infoOps = { .read = info_read, .release = FS_Release };
};

bool in_app() { return g_current && g_current->pvmm; }

bool AppInfoVfsInit() {
    Node* root = FS_Root();
    Node* app  = nullptr;
    if (root->ops->create(root, "app", 3, NodeType::Dir, &app) != OK) return false;
    if (FS_AddFile(app, "id",   2, &g_idOps,   nullptr, nullptr) != OK) return false;
    if (FS_AddFile(app, "info", 4, &g_infoOps, nullptr, nullptr) != OK) return false;
    return true;
}

MOMI_NAMESPACE_END