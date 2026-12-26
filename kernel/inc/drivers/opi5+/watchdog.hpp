// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "mm/table.hpp"

MOMI_NAMESPACE_BEGIN

namespace Driver::OPI5P {
    bool init_watchdog();
    void update_watchdog();

    [[noreturn]] inline void reboot() {
        register u64 x0 asm("x0") = 0x84000009;
        asm volatile("smc #0" : "+r"(x0) :: "x1", "x2", "x3", "memory");
        for (;;) { }
    }
};

MOMI_NAMESPACE_END