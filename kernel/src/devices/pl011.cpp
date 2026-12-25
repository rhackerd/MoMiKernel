// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "devices/pl011.hpp"
#include "config.hpp"
#include "dtbvfs.hpp"
#include "klog.hpp"

MOMI_NAMESPACE_BEGIN

namespace Driver::PL011 {
    void _putc(char c) {
        while (uart_reg(UART_FR) & FR_TXFF) { }
        uart_reg(UART_DR) = c;
    };

    void _put(const char* c) {
        while (*c) {
            if (*c == '\n') _putc('\r');
            _putc(*c++);
        }
    }

    void _put_hex(uint64_t v) {
        static constexpr char digits[] = "0123456789abcdef";
        char buf[19] = "0x";
        for (int i = 0; i < 16; i++) buf[2+i] = digits[(v >> (60 - 4 * i)) & 0xF];
        buf[18] = '\0';
        _put(buf);
    }

    namespace {
        void _pl011_klog(const char* text, usize len) {
            for (usize i = 0; i < len;i++) {
                _putc(*text);
                text++;
            }
        };
    };

    bool init_D_high() {
        DtbDevice dev;
        if (dtb_find("arm,pl011", &dev)) {
            set_kprint_fn(_pl011_klog);
            return true;
        }else {
            return false;
        }
    };
};

MOMI_NAMESPACE_END