// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "vfs.hpp"
MOMI_NAMESPACE_BEGIN

Node* FS_Root();
bool FS_Init();
int FS_Path(Node* n, char* out, usize cap);
Node* FS_Parent(Node* n);
int FS_Open(const char* path, usize len, Node** out);

MOMI_NAMESPACE_END