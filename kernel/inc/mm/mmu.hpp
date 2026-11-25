// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

// Manual access for the aarch64 mmu

#include "config.hpp"
#include "types.hpp"

void* phys_to_virt(u64 pa);

MOMI_NAMESPACE_BEGIN

namespace Memory {

    void set_mair(u64 mair_val);

    u64 build_tcr(u8 t0sz, u8 t1sz, u8 inner_cache, u8 outer_cache, u8 shareability);
    u64 build_tcr();
    void set_tcr(u64 tcr_val);

    void set_ttbr0(u64 physical_address);
    void set_tttr1(u64 physical_address);

    struct Address_Space {
        u64 ttbr0_phys;
        u64 ttbr1_phys;
    };
};

MOMI_NAMESPACE_END