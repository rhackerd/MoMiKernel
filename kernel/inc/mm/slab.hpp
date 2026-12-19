// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"

MOMI_NAMESPACE_BEGIN

namespace Memory {
    struct SlabHdr;

    struct Cache {
        u32     obj_size;
        u32     per_slab;
        SlabHdr* partial; // Slabs that still have free object
    };

    bool cache_init(Cache& c, u32 obj_size);
    void* cache_alloc(Cache& c);
    void cache_free(void* p);

    bool kmalloc_init();
    void* kmalloc(usize size);
    void kfree(void* p);

};

MOMI_NAMESPACE_END