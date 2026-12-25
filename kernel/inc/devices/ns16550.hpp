// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

namespace Driver::NS16550 {
    constexpr u64 UART2_PA  = 0xFEB50000;
    constexpr u64 UART_DATA = 0x00;
    constexpr u64 UART_LSR  = 0x14;
    constexpr u64 LSR_RX    = 1u << 0;
    constexpr u64 LSR_TX    = 1u << 5;
    inline u64 g_uart_base  = UART2_PA;

    bool init_D_high();

    static inline volatile u32& uart_reg(u64 off) {
        return *reinterpret_cast<volatile u32*>(g_uart_base + off);
    }

    inline void set_base(u64 base) { g_uart_base = base; }

    void _putc(char c);
    int _getc();
};

MOMI_NAMESPACE_END