// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "config.hpp"
#include "devices/pl011.hpp"
#include "mmfinder.hpp"
#include "types.hpp"
#include "mm/mem.hpp"
#include "mm/mmu.hpp"

volatile u64 spin_address = 0;

extern "C" void sstart() {
    for (;;) asm volatile("wfi");
}

MoMi_Kernel::Util::fdt_mem_info g_mem_info;

inline void early_putc(char c) {
    #if EARLY_DEBUG_UART
        MoMi_Kernel::Driver::PL011::_putc(c);
    #endif
};

inline void early_put(const char*s) {
    #if EARLY_DEBUG_UART
        MoMi_Kernel::Driver::PL011::_put(s);
    #endif
}

inline void early_hex_put(u64 hex) {
    #if EARLY_DEBUG_UART
        MoMi_Kernel::Driver::PL011::_put_hex(hex);
    #endif
}

extern "C" void kmain(u64 dtb_pa) {

    using namespace MoMi_Kernel::Driver::PL011;

    MoMi_Kernel::Driver::PL011::_put("test\n");

    const void*dtb = reinterpret_cast<const void*>(dtb_pa);
    if (MoMi_Kernel::Util::fdt_scan_memory(dtb, &g_mem_info) != MoMi_Kernel::Util::FDT_OK) {
        MoMi_Kernel::Driver::PL011::_put("Error\n");
    }

    using MoMi_Kernel::Driver::PL011::_put;
    for (u32 i = 0; i < g_mem_info.mem_count; i++) {
        _put("mem ");  _put_hex(g_mem_info.mem[i].base);
        _put(" size "); _put_hex(g_mem_info.mem[i].size); _put("\n");

    }
    for (u32 i = 0; i < g_mem_info.rsv_count; i++) {
        _put("rsv ");  _put_hex(g_mem_info.rsv[i].base);
        _put(" size "); _put_hex(g_mem_info.rsv[i].size); _put("\n");
    }
    _put("total "); _put_hex(g_mem_info.mem_total); _put("\n");


    constexpr u64 mair  = MoMi_Kernel::Memory::Mair::standard().value;
    constexpr u64 tcr   = MoMi_Kernel::Memory::Tcr::standard_4k_39bit(MoMi_Kernel::Memory::PhysSize::Bits40).value;
    MoMi_Kernel::Memory::set_mair(mair);
    MoMi_Kernel::Memory::set_tcr(tcr);

};

extern "C" void kmain_high() {
    
}