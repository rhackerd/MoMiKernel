// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "config.hpp"
#include "mm/table.hpp"
#include "types.hpp"

using MoMi_Kernel::Memory::KDIRECT_MAP_BASE;

void* phys_to_virt(u64 pa) {
    if (g_mmu_enabled) [[likely]] {
        return reinterpret_cast<void*>(KDIRECT_MAP_BASE + pa);
    }else {
        return reinterpret_cast<void*>(pa);
    }
}

u64 virt_to_phys(const void* va) {
    const u64 v = reinterpret_cast<u64>(va);
    if (g_mmu_enabled) [[likely]] return v - KDIRECT_MAP_BASE;
    return v;
}

MOMI_NAMESPACE_BEGIN
namespace Memory {

    void set_mair(uint64_t mair_val) {
        __asm__ volatile("msr mair_el1, %0" :: "r"(mair_val));
    }

    void set_tcr(uint64_t tcr_val) {
        __asm__ volatile("msr tcr_el1, %0\n\tisb" :: "r" (tcr_val) : "memory");
    }

    void disable_ttbr0() {
        u64 tcr;
        __asm__ volatile("mrs %0, tcr_el1" : "=r"(tcr));
        tcr |= 1ull << 7;                              // EPD0
        __asm__ volatile(
            "msr tcr_el1, %0\n\t"
            "isb\n\t"
            "msr ttbr0_el1, xzr\n\t"
            "isb\n\t"
            "tlbi vmalle1is\n\t"
            "dsb ish\n\t"
            "isb" :: "r"(tcr) : "memory");
    }
};

MOMI_NAMESPACE_END