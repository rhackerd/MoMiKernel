// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "drivers/rpi4b/fb/fb.hpp"
#include "SI.hpp"
#include "config.hpp"
#include "dtbvfs.hpp"
#include "mm/mem.hpp"
#include "mm/mmu.hpp"
#include "mm/table.hpp"
#include "types.hpp"
#include "mm/allocator.hpp"
MOMI_NAMESPACE_BEGIN

namespace Driver::RPI4B::FB {
    namespace {
        constexpr u64 MBOX_PA       = 0xFE00B880;
        constexpr u64 MBOX_PAGE     = MBOX_PA & ~(Memory::PAGE_SIZE - 1);
        constexpr u64 MBOX_OFF      = MBOX_PA - MBOX_PAGE;

        constexpr u32 MBOX_READ     = 0x00;     // mailbox 0
        constexpr u32 MBOX_STATUS   = 0x18;     // mailbox 0: bit 30 = empty
        constexpr u32 MBOX_WRITE    = 0x20;     // mailbox 1
        constexpr u32 MBOX_WSTATUS  = 0x38;     // mailbox 1: bit 31 = full
        constexpr u32 MBOX_EMPTY    = 1u << 30;
        constexpr u32 MBOX_FULL     = 1u << 31;
        constexpr u32 CH_PROP       = 8;
        constexpr u32 SPIN_LIMIT    = 1u << 24;

        // property tags
        constexpr u32 TAG_SET_PHYS_WH   = 0x00048003;
        constexpr u32 TAG_SET_VIRT_WH   = 0x00048004;
        constexpr u32 TAG_SET_DEPTH     = 0x00048005;
        constexpr u32 TAG_SET_ORDER     = 0x00048006;
        constexpr u32 TAG_SET_VIRT_OFF  = 0x00048009;
        constexpr u32 TAG_ALLOC_BUFFER  = 0x00040001;
        constexpr u32 TAG_GET_PITCH     = 0x00040008;
        constexpr u32 RESP_OK           = 0x80000000;

        constexpr u32 PIXEL_ORDER       = 0;

        constexpr u32 MSG_WORDS         = 35;

        const char* g_err   = "ok";
        u64         g_mbox_va= 0;
        SI_Entry*   g_si    = nullptr;

        inline void dsb_sy() { asm volatile("dsb sy" ::: "memory"); }

        void dcache_clean_inval(const void* p, usize n) {
            u64 ctr;
            asm volatile("mrs %0, ctr_el0" : "=r"(ctr));
            const u64 line = 4ull << ((ctr >> 16) & 0xF);
            u64 a = reinterpret_cast<u64>(p) & ~(line - 1);
            const u64 end = reinterpret_cast<u64>(p) + n;
            for (; a < end; a += line) asm volatile("dc civac, %0" :: "r"(a) : "memory");
            dsb_sy();
        };

        inline volatile u32& mbox(u32 off) {
            return *reinterpret_cast<volatile u32*>(g_mbox_va + MBOX_OFF + off);
        };

        bool mbox_call(u64 msg_pa) {
            const u32 value = static_cast<u32>(msg_pa & ~0xFull) | CH_PROP;

            u32 spin = 0;
            while (mbox(MBOX_WSTATUS) & MBOX_FULL) if (++spin > SPIN_LIMIT) return false;

            dsb_sy();
            mbox(MBOX_WRITE) = value;

            for (;;) {
                spin = 0;
                while (mbox(MBOX_STATUS) & MBOX_EMPTY) if (++spin > SPIN_LIMIT) return false;
                const u32 r = mbox(MBOX_READ);
                if (r == value) { dsb_sy(); return true; }
            }
        }

        int fb_present(SI_Entry*, const SI_Rect*) { return OK; }

        SI_Mode_Desc    g_mode;
        SI_Ops          g_ops = { .present = fb_present};

        
    };

    const char* Last_Error()    { return g_err; }
    SI_Entry*   Screen()        { return g_si; }

    bool Init(uint32_t width, u32 height) {
        DtbDevice dev;
        if (!dtb_find("brcm,bcm2835-mbox", &dev)) { g_err = "no mailbox"; return false; }

        if (g_si) return true;
        if (width == 0 || height == 0) { g_err = "bad size"; return false; };

        if (!g_mbox_va) {
            g_mbox_va = Memory::kvmm.valloc(MBOX_PAGE, Memory::PAGE_SIZE,{Memory::Mairs::Dev_nGnRE, Memory::Access::KernelRW, Memory::Shareability::None, true, true, true});
            if (!g_mbox_va) { g_err = "mailbox map failed"; return false; }
        }

        const u64 msg_pa = Memory::palloc(0);
        if (msg_pa == Memory::PA_INVALID) { g_err = "palloc failed"; return false; }

        dcache_clean_inval(phys_to_virt(msg_pa), Memory::PAGE_SIZE);
        const u64 msg_va = Memory::kvmm.valloc(msg_pa, Memory::PAGE_SIZE, {Memory::Mairs::Norm_NC, Memory::Access::KernelRW, Memory::Shareability::Outer, true, true, true});
        if (!msg_va) { Memory::pfree(msg_pa); g_err = "message map failed"; return false; }

        volatile u32* m = reinterpret_cast<volatile u32*>(msg_va);
        for (u32 i = 0; i < MSG_WORDS; i++) m[i] = 0;

        m[0]  = MSG_WORDS * 4;
        m[1]  = 0;

        m[2]  = TAG_SET_PHYS_WH;  m[3]  = 8; m[4]  = 0; m[5]  = width; m[6]  = height;
        m[7]  = TAG_SET_VIRT_WH;  m[8]  = 8; m[9]  = 0; m[10] = width; m[11] = height;
        m[12] = TAG_SET_VIRT_OFF; m[13] = 8; m[14] = 0; m[15] = 0;     m[16] = 0;
        m[17] = TAG_SET_DEPTH;    m[18] = 4; m[19] = 0; m[20] = 32;
        m[21] = TAG_SET_ORDER;    m[22] = 4; m[23] = 0; m[24] = PIXEL_ORDER;
        m[25] = TAG_ALLOC_BUFFER; m[26] = 8; m[27] = 0; m[28] = 16;    m[29] = 0;   // in: alignment
        m[30] = TAG_GET_PITCH;    m[31] = 4; m[32] = 0; m[33] = 0;
        m[34] = 0;

        const bool called = mbox_call(msg_pa);

        const u32 code    = m[1];
        const u32 got_w   = m[5];
        const u32 got_h   = m[6];
        const u32 got_d   = m[20];
        const u32 fb_bus  = m[28];
        const u32 fb_size = m[29];
        const u32 pitch   = m[33];

        Memory::kvmm.vfree(msg_va);
        Memory::pfree(msg_pa);

        if (!called)                { g_err = "mailbox timeout";           return false; }
        if (code != RESP_OK)        { g_err = "mailbox message rejected";  return false; }
        if (got_d != 32)            { g_err = "GPU did not give 32 bit";   return false; }
        if (!fb_bus || !fb_size)    { g_err = "GPU gave no buffer";        return false; }
        if (!got_w || !got_h || pitch < got_w * 4 || fb_size < pitch * got_h) { g_err = "GPU answer makes no sense"; return false; }

        const u64 fb_pa   = fb_bus & 0x3FFFFFFFull;
        const u64 pa_page = fb_pa & ~(Memory::PAGE_SIZE - 1);
        const u64 off     = fb_pa - pa_page;
        const u64 map_len = (off + fb_size + Memory::PAGE_SIZE - 1) & ~(Memory::PAGE_SIZE - 1);

        const u64 fb_va = Memory::kvmm.valloc(pa_page, map_len, {Memory::Mairs::Norm_NC, Memory::Access::KernelRW, Memory::Shareability::Outer, true, true, true});

        if (!fb_va) { g_err = "framebuffer map failed"; return false; }

        SI_Entry* e = SI_Alloc();
        if (!e) { Memory::kvmm.vfree(fb_va); g_err = "SI_Alloc failed (SI_Init not called?)"; return false; }

        g_mode.width = got_w; g_mode.height = got_h; g_mode.refreshRate = 60;

        e->info.width   = got_w;
        e->info.height  = got_h;
        e->info.pitch   = pitch;
        e->info.format  = PixelFormat::XRGB8888;
        e->info.bufSize = fb_size;
        e->bufPhys      = fb_pa;
        e->bufVirt      = reinterpret_cast<void*>(fb_va + off);
        e->modes        = &g_mode;
        e->modeCount    = 1;
        e->currentMode  = 0;
        e->ops          = &g_ops;

        if (SI_Add(e) != OK) {
            SI_Free(e);
            Memory::kvmm.vfree(fb_va);
            g_err = "SI_Add failed";
            return false;
        }

        g_si  = e;
        g_err = "ok";
        return true;

    }
};

MOMI_NAMESPACE_END