// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "SI.hpp"
#include "config.hpp"
#include "devices/pl011.hpp"
#include "drivers/rpi4b/fb/fb.hpp"
#include "kvfs.hpp"
#include "mm/allocator.hpp"
#include "mm/slab.hpp"
#include "mm/table.hpp"
#include "mmfinder.hpp"
#include "rootfs.hpp"
#include "types.hpp"
#include "mm/mem.hpp"
#include "mm/mmu.hpp"
#include "exceptions.hpp"
#include "vfs.hpp"

volatile u64 spin_address = 0;

extern "C" char __kernel_start[], __kernel_end[];
extern "C" char __text_start[],   __text_end[];
extern "C" char __rodata_start[], __rodata_end[];
extern "C" char __data_start[];
u64 KERNEL_IMAGE_BASE = 0xFFFFFFF000000000;

extern "C" void sstart() {
    for (;;) asm volatile("wfi");
}

MoMi_Kernel::Util::fdt_mem_info g_mem_info;

namespace {
    using MoMi_Kernel::Memory::Range;
    constexpr u32 MAX_RSV = 32;
    Range g_rsv[MAX_RSV];
    u32 g_nrsv;

    void add_rsv(u64 start, u64 end) {
        if (g_nrsv < MAX_RSV) g_rsv[g_nrsv++] = { start & ~0xFFFull, (end + 0xFFF) & ~0xFFFull };
    }

    void sort_rsv() {
        for (u32 i = 1; i < g_nrsv; ++i)
            for (u32 j = i; j && g_rsv[j].start < g_rsv[j-1].start; --j) {
                Range t = g_rsv[j]; g_rsv[j] = g_rsv[j-1]; g_rsv[j-1] = t;
            }
    }

    void release_gaps(u64 base, u64 size) {
        u64 cur = base, end = base + size;
        for (u32 i = 0; i < g_nrsv && cur < end; ++i) {
            if (g_rsv[i].end <= cur) continue;
            if (g_rsv[i].start >= end) break;
            if (g_rsv[i].start > cur) MoMi_Kernel::Memory::release_range(cur, g_rsv[i].start);
            if (g_rsv[i].end > cur) cur = g_rsv[i].end;
        }
        if (cur < end) MoMi_Kernel::Memory::release_range(cur, end);
    };

    u32 be32(const void* p) {
        auto b = static_cast<const u8*>(p);
        return (u32(b[0]) << 24) | (u32(b[1]) << 16) | (u32(b[2]) << 8) | b[3];
    }

    [[noreturn]] void halt() { for (;;) asm volatile("wfe"); }
};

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

static void id_block(MoMi_Kernel::Memory::Table& t, u64 pa,
                     MoMi_Kernel::Memory::Mairs attr, bool device) {
    using namespace MoMi_Kernel::Memory;

    const u64 idx = pa >> 30;

    PageDesc d{};
    d.valid    = 1;
    d.type     = 0;                    // block descriptor, not page
    d.attr_idx = (u64)attr;
    d.ap       = (u64)Access::KernelRW;
    d.sh       = device ? (u64)Shareability::None : (u64)Shareability::Inner;
    d.af       = 1;
    d.oa       = (idx << 30) >> 12;
    d.pxn      = device ? 1 : 0;       // only execute from the code block
    d.uxn      = 1;

    t.load(idx).store(d);
}

static u64 build_identity(u64 here_pa) {
    using namespace MoMi_Kernel::Memory;

    constexpr u64 PERIPH_BASE = 0xFE000000;   // BCM2711 low-peripheral mode

    Table id;
    if (!id.init()) return 0;

    id_block(id, here_pa,     Mairs::Norm,      false);   // block 0 — kernel image
    id_block(id, PERIPH_BASE, Mairs::Dev_nGnRE, true);    // block 3 — all MMIO

    return id.phys();
}

extern "C" [[noreturn]] void mmu_enable_and_jump(u64 ttbr0, u64 ttbr1, u64 target, u64 kimage);

extern "C" [[noreturn]] void kmain_high();

using MoMi_Kernel::Memory::kvmm;

// identity-map root (TTBR0), freed by kmain_high once we run from TTBR1
static u64 g_id_root = MoMi_Kernel::Memory::PA_INVALID;

extern "C" void kmain(u64 dtb_pa) {

    using namespace MoMi_Kernel::Driver::PL011;

    const void*dtb = reinterpret_cast<const void*>(dtb_pa);
    if (MoMi_Kernel::Util::fdt_scan_memory(dtb, &g_mem_info) != MoMi_Kernel::Util::FDT_OK) {
        early_put("Error while detecting ram zones\n");
        halt();
    }

    for (u32 i = 0; i < g_mem_info.rsv_count; ++i) add_rsv(g_mem_info.rsv[i].base, g_mem_info.rsv[i].base + g_mem_info.rsv[i].size);
    add_rsv(0, 0x1000);
    add_rsv(u64(__kernel_start), u64(__kernel_end));
    add_rsv(dtb_pa, dtb_pa + be32(static_cast<const u8*>(dtb) + 4));
    sort_rsv();

    for (u32 i = 0; i < g_mem_info.mem_count; ++i) {
        early_put("mem ");   early_hex_put(g_mem_info.mem[i].base);
        early_put(" size "); early_hex_put(g_mem_info.mem[i].size); early_putc('\n');
        if (!MoMi_Kernel::Memory::init_zone(g_mem_info.mem[i].base, g_mem_info.mem[i].size, g_rsv, g_nrsv))
            early_put("  zone skipped (empty, too many zones, or no room for metadata)\n");
    }

    for (u32 i = 0; i < g_mem_info.mem_count; ++i) release_gaps(g_mem_info.mem[i].base, g_mem_info.mem[i].size);

    for (u32 z = 0; ; ++z) {
        u64 pa, sz;
        if (!MoMi_Kernel::Memory::metadata_extent(z, &pa, &sz)) break;
        early_put("meta ");  early_hex_put(pa);
        early_put(" size "); early_hex_put(sz); early_putc('\n');
    }


    constexpr u64 mair  = MoMi_Kernel::Memory::Mair::standard().value;
    constexpr u64 tcr   = MoMi_Kernel::Memory::Tcr::standard_4k_39bit(MoMi_Kernel::Memory::PhysSize::Bits40).value;
    MoMi_Kernel::Memory::set_mair(mair);
    MoMi_Kernel::Memory::set_tcr(tcr);

    using namespace MoMi_Kernel::Memory;

    const u64 text_pa   = (u64)__text_start;     // PC-relative => PA pre-MMU
    const u64 rodata_pa = (u64)__rodata_start;
    const u64 data_pa   = (u64)__data_start;


    if (!kvmm.init()) { early_put("vmm init failed\n"); halt(); }


        // .text + .boot = 
    if (!kvmm.map_range(text_pa + KERNEL_IMAGE_BASE, text_pa,
                        __text_end - __text_start,
                        {Mairs::Norm, Access::KernelRO, Shareability::Inner,
                            true, false, true})) { early_put("map text failed\n"); halt(); }

        // .rodata — read-only, no execute
    if (!kvmm.map_range(rodata_pa + KERNEL_IMAGE_BASE, rodata_pa,
                    __rodata_end - __rodata_start,
                    {Mairs::Norm, Access::KernelRO, Shareability::Inner,
                        true, true, true}))  { early_put("map rodata failed\n"); halt(); }

        // .data + .bss + .stack — read-write, no execute
    if (!kvmm.map_range(data_pa + KERNEL_IMAGE_BASE, data_pa,
                    __kernel_end - __data_start,
                    {Mairs::Norm, Access::KernelRW, Shareability::Inner,
                        true, true, true}))  { early_put("map data failed\n"); halt(); }
    
    

    const u64 id_root = build_identity(text_pa);
    if (!id_root) {early_put("Identity map failed\n"); halt(); }
    g_id_root = id_root;

    early_put("jumping\n");

    dsb_ish();
    
    early_put("ttbr0  "); early_hex_put(id_root);     early_putc('\n');
    early_put("ttbr1  "); early_hex_put(kvmm.root());  early_putc('\n');
    early_put("target "); early_hex_put((u64)&kmain_high + KERNEL_IMAGE_BASE);      early_putc('\n');
    early_put("kimage "); early_hex_put(KERNEL_IMAGE_BASE); early_putc('\n');

    for (u32 i = 0; i < g_mem_info.mem_count; ++i) {
    const u64 base = g_mem_info.mem[i].base;
    if (base >= KDIRECT_MAP_SIZE) { early_put("RAM above direct map, skipped\n"); continue; }
    u64 size = g_mem_info.mem[i].size;
    if (size > KDIRECT_MAP_SIZE - base) {   // would run into the vmalloc window
        early_put("RAM clipped to direct map\n");
        size = KDIRECT_MAP_SIZE - base;
    }
    if (!kvmm.map_range(KDIRECT_MAP_BASE + base, base, size,
                        {Mairs::Norm, Access::KernelRW, Shareability::Inner,
                            true, true, true})) { early_put("direct map failed\n"); halt(); }
    }

    mmu_enable_and_jump(id_root, kvmm.root(),
                    (u64)&kmain_high + KERNEL_IMAGE_BASE,
                    KERNEL_IMAGE_BASE);
};

using namespace MoMi_Kernel;

static void ls(Node* dir) {
    if (!dir || !dir->ops || !dir->ops->readdir) { early_put("ls: no readdir\n"); return; }

    u64 cookie = 0;
    DirEntry de;
    while (dir->ops->readdir(dir, &cookie, &de) == OK) {
        early_put(de.type == NodeType::Dir ? "  d " : "  f ");
        for (u8 i = 0; i < de.nameLen; i++) early_putc(de.name[i]);
        early_putc('\n');
    }
}

extern "C" [[noreturn]] void kmain_high() {
    using namespace MoMi_Kernel::Memory;
    namespace UART = MoMi_Kernel::Driver::PL011;

    // From here on phys_to_virt() hands out direct-map VAs, and the VMM
    // walks its tables through them instead of through the identity map.
    g_mmu_enabled = true;
    kvmm.on_mmu_enabled();
    MoMi_Kernel::Arch::install_vectors();   // VBAR -> high VA before TTBR0 goes away

    // Move the UART into the vmalloc window so it survives losing TTBR0.
    const u64 uart_va = kvmm.valloc(UART::UART0_PA, PAGE_SIZE,
                                    {Mairs::Dev_nGnRE, Access::KernelRW, Shareability::None,
                                     true, true, true});
    if (!uart_va) { early_put("uart remap failed\n"); halt(); }
    UART::set_base(uart_va);

    // Identity map no longer needed: everything lives in TTBR1 now.
    disable_ttbr0();
    if (g_id_root != PA_INVALID) { pfree(g_id_root); g_id_root = PA_INVALID; }

    early_put("high\n");
    early_put("sp ");  u64 sp; asm volatile("mov %0, sp" : "=r"(sp));
    early_hex_put(sp); early_putc('\n');
    early_put("free pages "); early_hex_put(free_pages()); early_putc('\n');

    // Smoke test: buddy allocator + VMM, all through TTBR1.
    const u64 pg = palloc(0);
    if (pg == PA_INVALID) { early_put("palloc failed\n"); halt(); }
    auto* direct = static_cast<volatile u64*>(phys_to_virt(pg));
    *direct = 0x4D6F4D69ull;                           // via direct map

    const u64 va = kvmm.valloc(pg, PAGE_SIZE, {});     // second alias in vmalloc
    if (!va) { early_put("valloc failed\n"); halt(); }
    early_put("valloc "); early_hex_put(va);
    early_put(" -> ");    early_hex_put(*reinterpret_cast<volatile u64*>(va)); early_putc('\n');

    kvmm.vfree(va);
    const u64 va2 = kvmm.valloc(pg, PAGE_SIZE, {});    // freed VA gets reused
    early_put("reuse: "); early_put(va2 == va ? "ok\n" : "FAILED\n");
    kvmm.vfree(va2);
    kvmm.vfree(KDIRECT_MAP_BASE);                      // must be ignored
    early_put("direct map still there: "); early_hex_put(*direct); early_putc('\n');
    pfree(pg);
    early_put("free pages "); early_hex_put(free_pages()); early_putc('\n');

    using namespace MoMi_Kernel;

    if (!Memory::kmalloc_init())    early_put("kmalloc_init FAILED\n");
    if (!FS_Init())                 early_put("FS_Init FAILED\n");

    early_put(" --- Early init done ---\n");

    Node* root = FS_Root();

    if (!KVFS_Init(root)) early_put("KVFS_Init Failed");

    Node* sys = get_sys_node();
    Node* v = nullptr;
    int r = sys->ops->lookup(sys, "version", 7, NodeType::File, &v);
    if (r != OK) {
        early_put("lookup version FAILED\n");
    } else {
        char buf[5];
        u64 off = 0;
        early_put("/sys/version: ");
        for (;;) {
            long n = v->ops->read(v, off, buf, sizeof(buf) - 1);
            if (n <= 0) break;
            buf[n] = 0;
            early_put(buf);
            off += n;
        }
        v->ops->release(v);
    }

    SI_Init();

    if (!Driver::RPI4B::FB::Init()) {
        early_put("FB: "); early_put(Driver::RPI4B::FB::Last_Error()); early_putc('\n');
    }

    early_put("/sys/dev:\n"); ls(get_dev_node());
    early_put("/sys:\n");     ls(get_sys_node());

    SI_Entry* s = SI_Get(0);
    if (!s) {
        early_put("no screen\n");
    } else {
        const u32 W = s->info.width, H = s->info.height;
        early_put("screen "); early_hex_put(W); early_put(" x "); early_hex_put(H);
        early_put(" pitch "); early_hex_put(s->info.pitch); early_putc('\n');

        auto px = [&](u32 x, u32 y) -> u32* {
            return reinterpret_cast<u32*>(static_cast<u8*>(s->bufVirt) + (u64)y * s->info.pitch) + x;
        };

        for (u32 y = 0; y < H; y++)                       // black background
            for (u32 x = 0; x < W; x++) *px(x, y) = 0x00000000;

        for (u32 y = 40; y < 160; y++)                    // red, green, blue blocks
            for (u32 x = 0; x < 200; x++) {
                *px(40 + x,  y) = 0x00FF0000;
                *px(260 + x, y) = 0x0000FF00;
                *px(480 + x, y) = 0x000000FF;
            }

        for (u32 x = 0; x < W; x++) { *px(x, 0) = 0x00FFFFFF; *px(x, H - 1) = 0x00FFFFFF; }   // top and bottom edge
        for (u32 y = 0; y < H; y++) { *px(0, y) = 0x00FFFFFF; *px(W - 1, y) = 0x00FFFFFF; }   // left and right edge

        SI_Rect all{0, 0, W, H};
        s->ops->present(s, &all);
    }

    for (;;) asm volatile("wfe");
}
