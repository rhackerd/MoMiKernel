// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"

constexpr u64 KDIRECT_MAP_BASE = 0xFFFF'FF80'0000'0000ull;
static bool g_mmu_enabled = false;

void* phys_to_virt(u64 pa) {
    if (g_mmu_enabled) [[likely]] {
        return reinterpret_cast<void*>(KDIRECT_MAP_BASE + pa);
    }else {
        return reinterpret_cast<void*>(pa);
    }
}

MOMI_NAMESPACE_BEGIN
namespace Memory {

    void set_mair(uint64_t mair_val) {
        __asm__ volatile("msr mair_el1, %0" :: "r"(mair_val));
    }

    void set_tcr(uint64_t tcr_val) {
        __asm__ volatile("msr tcr_el1, %0\n\tisb" :: "r" (tcr_val) : "memory");
    }
};

MOMI_NAMESPACE_END