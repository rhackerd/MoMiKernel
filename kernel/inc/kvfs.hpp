// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "vfs.hpp"
MOMI_NAMESPACE_BEGIN

bool KVFS_Init(Node* root);
void KVFS_Shutdown(Node* root);
void* FS_Data(Node*);
void FS_Release(Node*);
int FS_AddFile(Node* dir, const char* name, usize len, NodeOps* ops, void* data, Node** out);


Node* get_sys_node();
Node* get_dev_node();

MOMI_NAMESPACE_END