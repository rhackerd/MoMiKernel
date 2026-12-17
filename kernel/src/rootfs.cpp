// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "rootfs.hpp"
#include "config.hpp"
#include <vfs.hpp>

MOMI_NAMESPACE_BEGIN

constexpr usize MAX_ENTRIES = 32;

struct RootEntry {
    char name[32];
    usize len;
    Node node;
};

RootEntry   g_entries[MAX_ENTRIES];
usize       g_count = 0;
Mount       g_rootMount;
Node        g_rootNode;

bool name_eq(const char* a, usize alen, const char* b, usize blen) {
    if (alen != blen) return false;
    for (usize i = 0; i < alen; i++) if (a[i] != b[i]) return false;
    return true;
}

int empty_lookup (Node*, const char*, usize, Node**)       { return E_NOENT; }
int empty_readdir(Node*, u64*, DirEntry*)                   { return END_DIR; }
void noop_release(Node*) {}

NodeOps g_emptyOps = {
    .lookup = empty_lookup, .read = nullptr, .write = nullptr, .create = nullptr,
    .unlink = nullptr, .readdir = empty_readdir, .release = noop_release,
};

int root_lookup(Node* dir, const char* name, usize len, Node** out) {
    for (usize i = 0; i < g_count; i++) {{
        if (name_eq(g_entries[i].name, g_entries[i].len, name, len)) {
            g_entries[i].node.refs++;
            *out = &g_entries[i].node;
            return OK;
        }
    }}
    return E_NOENT;
}

static int root_create(Node*, const char* name, usize len, NodeType type, Node** out) {
    if (type != NodeType::Dir) return E_INVAL;
    if (len == 0 || len >= sizeof(g_entries[0].name)) return E_INVAL;
    for (usize i = 0; i < g_count; i++) {
        if (name_eq(g_entries[i].name, g_entries[i].len, name, len)) return E_EXIST;
    }
    if (g_count == MAX_ENTRIES) return E_NOSPC;

    RootEntry& e = g_entries[g_count];
    for (usize i = 0; i < len; i++) e.name[i] = name[i];
    e.name[len] = 0;
    e.node = Node{NodeType::Dir, (u32)(g_count + 2), 1, &g_rootMount, &g_emptyOps, nullptr};
    g_count++;

    if (out) { e.node.refs++; *out = &e.node;}
    return OK;
}

static int root_readdir(Node* dir, u64* cookie, DirEntry* out) {
    if (*cookie >= g_count) return END_DIR;
    const RootEntry& e = g_entries[*cookie];
    out->ino = e.node.ino;
    out->type = NodeType::Dir;
    out->nameLen = (u8)e.len;
    for (usize i = 0; i <= e.len; i++) out->name[i] = e.name[i];
    (*cookie)++;
    return OK;
}



static NodeOps g_rootOps = {
    .lookup = root_lookup,
    .read = nullptr,
    .write = nullptr,
    .create = root_create,
    .unlink = nullptr,
    .readdir = root_readdir,
    .release = noop_release
};

void FS_Init() {
    g_rootNode  = Node{NodeType::Dir, 1, 1, &g_rootMount, &g_rootOps, nullptr};
    g_rootMount = Mount{&g_rootNode, "/", nullptr, nullptr};
};

MOMI_NAMESPACE_END