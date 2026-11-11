// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "devices/pl011.hpp"
#include "types.hpp"
#include "mm/mem.hpp"
#include "mm/mmu.hpp"

volatile u64 spin_address = 0;

extern "C" void sstart() {
    for (;;) asm volatile("wfi");
}

extern "C" void kmain(u64 dtb_pa) {
    constexpr u64 mair  = MoMi_Kernel::Memory::Mair::standard().value;
    constexpr u64 tcr   = MoMi_Kernel::Memory::Tcr::standard_4k_39bit(MoMi_Kernel::Memory::PhysSize::Bits40).value;
    MoMi_Kernel::Memory::set_mair(mair);
    MoMi_Kernel::Memory::set_tcr(tcr);
    MoMi_Kernel::Driver::PL011::_put("Test\n");

};

extern "C" void kmain_high() {

}