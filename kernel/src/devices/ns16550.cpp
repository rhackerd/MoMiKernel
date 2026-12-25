// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "devices/ns16550.hpp"
#include "config.hpp"
#include "dtbvfs.hpp"
#include "klog.hpp"
#include "mm/table.hpp"
MOMI_NAMESPACE_BEGIN

void Driver::NS16550::_putc(char c) {
    while (!(uart_reg(UART_LSR) & LSR_TX)) { }
    uart_reg(UART_DATA) = static_cast<unsigned char>(c);
}

int Driver::NS16550::_getc() {
    if (!(uart_reg(UART_LSR) & LSR_RX)) return -1;
    return static_cast<int>(uart_reg(UART_DATA) & 0xFF);
}


namespace {
    void _ns16550_klog(const char* text, usize len) {
        for (usize i = 0; i < len; i++) {
            Driver::NS16550::_putc(*text);
            text++;
        }
    }
};

bool Driver::NS16550::init_D_high() {
    static constexpr char name[] = "serial@feb50000";
    if (!dtb_has(name, sizeof(name) - 1, "snps,dw-apb-uart")) return false;

    const u64 uart_va = Memory::kvmm.valloc(UART2_PA, Memory::PAGE_SIZE,
                                    {Memory::Mairs::Dev_nGnRE, Memory::Access::KernelRW, Memory::Shareability::None,
                                     true, true, true});
    set_base(uart_va);

    set_kprint_fn(_ns16550_klog);       // like _pl011_klog
    return true;
}

MOMI_NAMESPACE_END