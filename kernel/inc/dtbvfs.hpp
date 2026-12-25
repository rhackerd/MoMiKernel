// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

// this file is for moving dtb to vfs


struct DtbDevice {
    u64 addr;
    u64 size;
};

int dtb_to_vfs(const void* blob);
bool dtb_find(const char* compatible, DtbDevice* out);
bool dtb_has(const char* name, usize len, const char* compatible);

MOMI_NAMESPACE_END