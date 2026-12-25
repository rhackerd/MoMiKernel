// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once


#include "config.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN



namespace Memory {

    

    constexpr u64 PAGE_SHIFT = 12;
    constexpr u64 PAGE_SIZE = 1ull << PAGE_SHIFT;
    constexpr u32 MAX_ORDER = 11; // 4KiB ... 4MiB

    constexpr u32 MAX_ZONES = 4;
    constexpr u64 PA_INVALID = ~0ull;


    struct Range { u64 start, end; }; // [start, end) PA

    // allocates a contigious RAM region. Pages starts as RESERVED
    // Metadata comes from the start of the region
    // false if the zone is empty, MAX_ZONES is hit, or the metadata doesn't fit
    bool init_zone(u64 base_pa, u64 size, const Range* rsv, u32 nrsv);

    // Mark [start_pa, end_pa) as usable. Called once per usable range
    // zones are registered, ranges are clamped to zones and skip zone metadata
    // dont release the same range twice
    void release_range(u64 start_pa, u64 end_pa);

    // allocs 2^order contigious pages, returns PA or PA_INVALID
    u64 palloc(u32 order, u64 limit_pa = ~0ull);

    // free a block returned by palloc(). The order is recovered from metadata
    void pfree(u64 pa);

    u64 free_pages();

    // physical range of a zone's metadata, so the VMM can map into TTBR1
    // Before the MMU switches on (only needed if it isn't covered by an existing map)
    bool metadata_extent(u32 zone, u64* pa, u64* size);

};

MOMI_NAMESPACE_END