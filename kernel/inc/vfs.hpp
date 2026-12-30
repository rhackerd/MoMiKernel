// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "devices/pl011.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN


enum class NodeType : u8 {
    File,
    Dir,
    Device,
    Symlink
};

enum : int {
    OK,
    END_DIR = 1,
    E_NOENT = -2,
    E_INVAL = -22,
    E_NOTDIR = -20,
    E_EXIST = -17,
    E_NOSPC = -28,
    E_NOSYS = -38,
    E_BUSY  = -16,
    E_BADF  = -9,
    E_FAULT = -14,
    E_MFILE = -24,
};

struct NodeOps;
struct Mount;

struct Node {
    NodeType type;
    u32 ino;
    u32 refs;
    Mount* mount;
    NodeOps* ops; // operations
    void* priv;
};

struct DirEntry {
    u32 ino;
    NodeType type;
    u8 nameLen;
    char name[255];
};

inline int  nop_lookup (Node*, const char*, usize, NodeType, Node**) { return E_NOSYS; }
inline long nop_read   (Node*, u64, void*, usize)                    { return E_NOSYS; }
inline long nop_write  (Node*, u64, const void*, usize)             { return E_NOSYS; }
inline int  nop_create (Node*, const char*, usize, NodeType, Node**) { return E_NOSYS; }
inline int  nop_unlink (Node*, const char*, usize)                   { return E_NOSYS; }
inline int  nop_readdir(Node*, u64*, DirEntry*)                      { return E_NOSYS; }
inline void nop_release(Node*)                                       {}

struct NodeOps {
    int     (*lookup)(Node* dir, const char* name, usize len, NodeType type, Node** out)    = nop_lookup;
    long    (*read)  (Node*, u64 off, void* buf, usize len)                                 = nop_read;
    long    (*write) (Node*, u64 off, const void* buf, usize len)                           = nop_write;
    int     (*create)(Node* dir, const char* name, usize len, NodeType, Node** out)         = nop_create;
    int     (*unlink)(Node* dir, const char* name, usize len)                               = nop_unlink;
    int     (*readdir)(Node* dir, u64* cookie, DirEntry* out)                               = nop_readdir;
    void    (*release)(Node*)                                                               = nop_release;
};

struct Mount {
    Node* root;
    char* fspath;
    Mount* parent;
    Node* mousePoint;
};

MOMI_NAMESPACE_END