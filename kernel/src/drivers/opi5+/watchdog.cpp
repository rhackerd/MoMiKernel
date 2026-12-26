// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "config.hpp"
#include "dtbvfs.hpp"
#include "mm/allocator.hpp"
#include "mm/table.hpp"
#include "drivers/opi5+/watchdog.hpp"

MOMI_NAMESPACE_BEGIN

namespace {
    static u64 wdt_va = 0;
    static volatile u32* wdt_ptr = 0;
}

namespace Driver::OPI5P {
    bool init_watchdog() {
        DtbDevice dev;
        if (!dtb_find("snps,dw-wdt", &dev)) return false;
        wdt_va = Memory::kvmm.valloc(0xFEAF0000, Memory::PAGE_SIZE, {Memory::Mairs::Dev_nGnRE, Memory::Access::KernelRW, Memory::Shareability::None,
                                    true, true, true});
        if (!wdt_va) return false;
        wdt_ptr = reinterpret_cast<volatile u32*>(wdt_va + 0x0C);
        return true;
    }
    void update_watchdog() {
        if (wdt_va) *wdt_ptr = 0x76;
    }
};

MOMI_NAMESPACE_END