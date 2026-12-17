// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

// Manual access for the aarch64 mmu

#pragma once

#include "config.hpp"
#include "types.hpp"

// Set once kmain_high runs from TTBR1. One shared instance across all TUs.
inline bool g_mmu_enabled = false;

void* phys_to_virt(u64 pa);
u64   virt_to_phys(const void* va); // direct-map VAs only

MOMI_NAMESPACE_BEGIN

namespace Memory {

    void set_mair(u64 mair_val);
    void set_tcr(u64 tcr_val);

    // Drop the low identity map: TTBR0 walks disabled (TCR.EPD0) + TLB flush
    void disable_ttbr0();

    struct Address_Space {
        u64 ttbr0_phys;
        u64 ttbr1_phys;
    };
};

MOMI_NAMESPACE_END