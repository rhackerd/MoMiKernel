// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"

MOMI_NAMESPACE_BEGIN

namespace Driver::PL011 {
    constexpr u64 UART0_PA  = 0xFE201000;
    constexpr u64 UART_DR   = 0x00;
    constexpr u64 UART_FR   = 0x18;
    constexpr u32 FR_TXFF   = 1u << 5;
    static u64 g_uart_base  = UART0_PA;

    static inline volatile u32& uart_reg(u64 off) {
        return *reinterpret_cast<volatile u32*>(g_uart_base + off);
    }

    void _putc(char c);
    void _put(const char*);
    void _put_hex(u64 v);
};

MOMI_NAMESPACE_END