// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"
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