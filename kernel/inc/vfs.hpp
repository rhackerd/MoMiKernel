// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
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


struct NodeOps {
    int     (*lookup)(Node* dir, const char* name, usize len, Node** out);
    long    (*read)  (Node*, u64 off, void* buf, usize len);
    long    (*write) (Node*, u64 off, const void* buf, usize len);
    int     (*create)(Node* dir, const char* name, usize len, NodeType, Node** out);
    int     (*unlink)(Node* dir, const char* name, usize len);
    int     (*readdir)(Node* dir, u64* cookie, DirEntry* out);
    void    (*release)(Node*);
};

struct Mount {
    Node* root;
    char* fspath;
    Mount* parent;
    Node* mousePoint;
};

MOMI_NAMESPACE_END