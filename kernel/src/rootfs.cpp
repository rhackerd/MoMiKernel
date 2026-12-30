// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "rootfs.hpp"
#include "config.hpp"
#include "mm/slab_typed.hpp"
#include "spinlock.hpp"
#include "types.hpp"
#include <vfs.hpp>

MOMI_NAMESPACE_BEGIN

namespace {

constexpr usize MAX_ENTRIES = 16384;

struct RootEntry {
    char name[128];
    usize len;
    Node node;
    RootEntry* parent;
    RootEntry* first_child;
    RootEntry* next_child;
    void* data;
};

Memory::ObjectCache<RootEntry> g_entries;
RootEntry   g_root;
usize       g_count = 0;
u32         g_next_ino = 2;
Mount       g_rootMount;
char        g_rootPath[] = "/";
SpinLock g_fs_lock;

inline RootEntry* entry_of(Node*n) { return static_cast<RootEntry*>(n->priv); }

bool name_eq(const char* a, usize alen, const char* b, usize blen) {
    if (alen != blen) return false;
    for (usize i = 0; i < alen; i++) if (a[i] != b[i]) return false;
    return true;
}

RootEntry* child_at(RootEntry* dir, usize index) {
    RootEntry* c = dir->first_child;
    while (c && index--) c = c->next_child;
    return c;
}

RootEntry* find_child(RootEntry* dir, const char* name, usize len) {
    for (RootEntry* c = dir->first_child; c; c = c->next_child) {
        if (name_eq(c->name, c->len, name, len)) return c;
    }
    return nullptr;
};

void link_child(RootEntry* parent, RootEntry* e) {
    if (!parent->first_child) { parent->first_child =e; return; }
    RootEntry* t = parent->first_child;
    while (t->next_child) t = t->next_child;
    t->next_child = e;
}

int dir_lookup(Node* dir, const char* name, usize len, NodeType type, Node** out) {
    LockGuard g(g_fs_lock);
    if (!dir || !out) return E_INVAL;
    RootEntry* c = find_child(entry_of(dir), name, len);
    if (!c) return E_NOENT;
    if (c->node.type != type) return E_NOTDIR;
    c->node.refs++;
    *out = &c->node;
    return OK;
}

int dir_create(Node* dir, const char* name, usize len, NodeType type, Node** out) {
    LockGuard g(g_fs_lock);
    if (!dir) return E_INVAL;
    if (type != NodeType::Dir) return E_INVAL;
    if (len == 0 || len >= sizeof(RootEntry::name)) return E_INVAL;

    RootEntry* parent = entry_of(dir);
    if (find_child(parent, name, len)) return E_EXIST;
    if (g_count >= MAX_ENTRIES) return E_NOSPC;

    RootEntry* e = g_entries.create();
    if (!e) return E_NOSPC;

    for (usize i = 0; i<len; i++) e->name[i] = name[i];
    e->name[len] = 0;
    e->len = len;
    e->parent = parent;
    e->node = Node{NodeType::Dir, g_next_ino++, 1, dir->mount, dir->ops, e};

    if (!parent->first_child) {
        parent->first_child = e;
    } else {
        RootEntry* t = parent->first_child;
        while (t->next_child) t = t->next_child;
        t->next_child = e;
    }
    g_count++;

    if (out) { e->node.refs++; *out = &e->node; }
    return OK;
}

int dir_readdir(Node* dir, u64* cookie, DirEntry* out) {
    LockGuard g(g_fs_lock);
    if (!dir || !cookie || !out) return E_INVAL;
    RootEntry* c = child_at(entry_of(dir), *cookie);
    if (!c) return END_DIR;
    out->ino = c->node.ino;
    out->type = c->node.type;
    out->nameLen = static_cast<u8>(c->len);
    for (usize i = 0; i <= c->len; i++) out->name[i] = c->name[i];
    (*cookie)++;
    return OK;
}

void dir_release(Node*n) {
    LockGuard g(g_fs_lock);
    if (n && n->refs) n->refs--;
}



NodeOps g_rootOps = {
    .lookup = dir_lookup,
    .read = nullptr,
    .write = nullptr,
    .create = dir_create,
    .unlink = nullptr,
    .readdir = dir_readdir,
    .release = dir_release
};

}

void FS_Release(Node*n) {
    LockGuard g(g_fs_lock);
    if (n && n->refs) n->refs--;
}

void* FS_Data(Node* n) { return n ? entry_of(n)->data : nullptr; }

int FS_AddFile(Node* dir, const char* name, usize len, NodeOps* ops, void* data, Node** out) {
    LockGuard g(g_fs_lock);
    if (!dir || !ops || len == 0 || len>= sizeof(RootEntry::name)) return E_INVAL;
    RootEntry* parent = entry_of(dir);
    if (find_child(parent, name, len)) return E_EXIST;
    if (g_count >= MAX_ENTRIES) return E_NOSPC;

    RootEntry* e = g_entries.create();
    if (!e) return E_NOSPC;
    for (usize i = 0; i < len; i++) e->name[i] = name[i];
    e->name[len]    = 0;
    e->len          = len;
    e->parent       = parent;
    e->data         = data;
    e->node         = Node{NodeType::File, g_next_ino++, 1, dir->mount, ops, e};
    link_child(parent, e);
    g_count++;

    if (out) { e->node.refs++; *out = &e->node; }
    return OK;
}

Node* FS_Root() { return &g_root.node; }

bool FS_Init() {
    if (!g_entries.init()) return false;

    g_root.name[0]      = 0;
    g_root.len          = 0;
    g_root.parent       = nullptr;
    g_root.node         = Node{NodeType::Dir, 1, 1, &g_rootMount, &g_rootOps, &g_root};
    g_rootMount         = Mount{&g_root.node, g_rootPath, nullptr, nullptr};
    return true;
};

int FS_Path(Node* n, char* out, usize cap) {
    if (!n || !out || cap < 2) return E_INVAL;
    RootEntry* e = entry_of(n);

    if (!e->parent) { out[0] = '/'; out[1] = 0; return OK; }

    usize total = 0;
    for (RootEntry* p = e; p->parent; p = p->parent) total += p->len + 1;
    if (total + 1 > cap) return E_NOSPC;

    usize pos = total;
    out[pos] = 0;
    for (RootEntry* p = e; p->parent; p = p->parent) {
        pos -= p->len;
        for (usize i = 0; i < p->len; i++) out[pos + i] = p->name[i];
        out[--pos] = '/';
    }
    return OK;
}


Node* FS_Parent(Node* n) {
    RootEntry* p = entry_of(n)->parent;
    return p ? &p->node : n;
}

int FS_Open(const char *path, unsigned long len, Node **out) {
    if (!path || !out || len == 0 || path[0] != '/') return E_INVAL;
    Node* dir = FS_Root();
    usize i = 0;
    for (;;) {
        while (i < len && path[i] == '/') i++;
        const usize start = i;
        while (i < len && path[i] != '/') i++;
        const bool last = i == len;

        Node* next = nullptr;
        const int r = i == start ? E_INVAL : dir->ops->lookup(dir, path + start, i - start, last ? NodeType::File : NodeType::Dir, &next);
        if (dir != FS_Root()) dir->ops->release(dir);
        if (r!= OK) return r;
        if (last) { *out = next; return OK; }
        dir = next;
    }
}

MOMI_NAMESPACE_END