// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "devices/pl011.hpp"
#include "config.hpp"

MOMI_NAMESPACE_BEGIN

namespace Driver::PL011 {
    void _putc(char c) {
        while (uart_reg(UART_FR) & FR_TXFF) { }
        uart_reg(UART_DR) = c;
    };

    void _put(const char* c) {
        while (c) {
            if (*c == '\n') break;
            _putc(*c);
            c++;
        }
    }
};

MOMI_NAMESPACE_END