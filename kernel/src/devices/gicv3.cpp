// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "devices/gicv3.hpp"
#include "config.hpp"
#include "dtbvfs.hpp"
#include "irq.hpp"
#include "klog.hpp"
#include "mm/table.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

namespace {
    constexpr u64 GICD_PHYS = 0xFE600000;
    constexpr u64 GICR_PHYS = 0xFE680000;
    constexpr u64 GICD_SIZE = 0x10000;
    constexpr u64 GICR_SIZE = 0x100000;

    u64 gicd_va = 0;
    u64 gicr_va = 0;

    volatile u32& gicd(u32 off) { return *reinterpret_cast<volatile u32*>(gicd_va + off); }
    volatile u32& gicr(u32 off) { return *reinterpret_cast<volatile u32*>(gicr_va + off); }

    u64 map(u64 pa, u64 size) {
        return Memory::kvmm.valloc(pa, size,
            {Memory::Mairs::Dev_nGnRE, Memory::Access::KernelRW, Memory::Shareability::None,
             true, true, true});
    }

    void init_dist() {
        gicd(0x0) = 0;
        while (gicd(0x0) & (1u << 31)) {} // wait until applied
        gicd(0x0) = (1 << 4);
        while (gicd(0x0) & (1u << 31)) {}
        gicd(0x0) = (1 << 4) | (1 << 1) | 1;
    };

    void init_redist() {
        gicr(0x14) &= ~(1u << 1);
        while (gicr(0x14) & (1u << 2)) {};
        gicr(0x10180) = 0xFFFFFFFF;
        gicr(0x10080) = 0xFFFFFFFF;
        for (u32 i = 0; i < 32; i += 4) {
            gicr(0x10400 + i) = 0xA0A0A0A0;
        }
    };

    void init_cpu() {
        u64 sre;
        asm volatile("mrs %0, S3_0_C12_C12_5" : "=r"(sre));
        asm volatile("msr S3_0_C12_C12_5, %0\n\tisb" :: "r"(sre | 1));
        asm volatile("msr S3_0_C12_C12_4, %0" :: "r"(0ul));
        asm volatile("msr S3_0_C4_C6_0, %0" :: "r"(0xFFul));
        asm volatile("msr S3_0_C12_C12_7, %0\n\tisb" :: "r"(1ul));
    }

    struct IrqEntry {
        void (*interrupt)(u64 id);
    };
    
    static IrqEntry g_irqTable[1020];

    void handle() {
        for (;;) {
            u64 id;
            asm volatile("mrs %0, S3_0_C12_C12_0\n\tdsb sy" : "=r"(id));
            id &= 0xFFFFFF;
            if (id >= 1020) return;
            if (g_irqTable[id].interrupt) g_irqTable[id].interrupt(id);
            else Driver::GICV3::disable(id);
            asm volatile("msr S3_0_C12_C12_1, %0\n\tisb" :: "r"(id));
        }
    }

    bool init() {
        init_dist();
        init_redist();
        init_cpu();

        return true;
    };

    const IrqChip chip{init, Driver::GICV3::enable, Driver::GICV3::disable, handle};
};

namespace Driver::GICV3 {
    bool init_D_high() {
        DtbDevice dev;
        if (!dtb_find("arm,gic-v3", &dev)) return false;
        if (dev.addr != GICD_PHYS) return false;


        gicd_va = map(GICD_PHYS, GICD_SIZE);
        gicr_va = map(GICR_PHYS, GICR_SIZE);
        if (!gicd_va || !gicr_va) return false;

    
        u32 d = (gicd(0xFFE8) >> 4) & 0xF;
        u32 r = (gicr(0xFFE8) >> 4) & 0xF;
        if (d == 3 && r == 3) kprint("gicv3: ok\n\r");
        else { 
            kprint("gicv3: wrong version\n\r");
            return false;
        }

        g_irq = &chip;

        g_irq->init();

        kprint("gicv3: should be okay\n\r");

        return true;

    };

    void enable(u32 id, void (*interrupt)(u64 id))  { 
        if (id < 32) {
            g_irqTable[id].interrupt = interrupt;
            gicr(0x10100) = 1u << id;
        }
    }
    void disable(u32 id) {
        if (id < 32) {
            gicr(0x10180) = 1u << id;
            g_irqTable[id].interrupt = nullptr;
        }
    }
};

MOMI_NAMESPACE_END