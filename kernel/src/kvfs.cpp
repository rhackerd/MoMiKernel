// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "kvfs.hpp"
#include "config.hpp"
#include "rootfs.hpp"
#include "vfs.hpp"

MOMI_NAMESPACE_BEGIN

namespace {
Node* g_sys = nullptr;
Node* g_dev = nullptr;
}

constexpr char VERSION_TEXT[] = "NovaOS 0.1\n";

long version_read(Node*, u64 off, void* buf, usize len) {
    constexpr usize size = sizeof(VERSION_TEXT) - 1;
    if (off >= size) return 0;
    usize n = size - off < len ? size - off : len;
    char* d = static_cast<char*>(buf);
    for (usize i = 0; i < n; i++) d[i] = VERSION_TEXT[off + i];
    return static_cast<long>(n);
}

NodeOps g_versionOps = { .read = version_read};

bool KVFS_Init(Node *root) {
    int r = root->ops->create(root, "sys", 3, NodeType::Dir, &g_sys);
    if (r != OK) return false; 
    r = g_sys->ops->create(g_sys, "dev", 3, NodeType::Dir, &g_dev);
    if (r != OK) return false;
    r = FS_AddFile(g_sys, "version", 7, &g_versionOps, nullptr, nullptr);
    if (r != OK) return false;
    return true;
}

void KVFS_Shutdown(Node *root) {

}

Node* get_sys_node() { return g_sys; }
Node* get_dev_node() { return g_dev; }

MOMI_NAMESPACE_END