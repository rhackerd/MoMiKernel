// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "SI.hpp"
#include "TR.hpp"
#include "app_info.hpp"
#include "config.hpp"
#include "devices/ns16550.hpp"
#include "devices/pl011.hpp"
#include "drivers/opi5+/watchdog.hpp"
#include "drivers/rpi4b/fb/fb.hpp"
#include "dtbvfs.hpp"
#include "irq.hpp"
#include "klog.hpp"
#include "kvfs.hpp"
#include "mm/allocator.hpp"
#include "mm/slab.hpp"
#include "mm/table.hpp"
#include "mmfinder.hpp"
#include "rootfs.hpp"
#include "scheduler.hpp"
#include "types.hpp"
#include "mm/mem.hpp"
#include "mm/mmu.hpp"
#include "exceptions.hpp"
#include "uart_shell.hpp"
#include "vfs.hpp"
#include "devices/gicv3.hpp"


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

u64 g_dtb_pa = 0;

extern "C" void kmain(u64 dtb_pa) {

    g_dtb_pa = dtb_pa;

    using namespace MoMi_Kernel::Driver::PL011;

    const void*dtb = reinterpret_cast<const void*>(dtb_pa);
    if (MoMi_Kernel::Util::fdt_scan_memory(dtb, &g_mem_info) != MoMi_Kernel::Util::FDT_OK) {
        early_put("Error while detecting ram zones\n\r");
        halt();
    }

    for (u32 i = 0; i < g_mem_info.rsv_count; ++i) add_rsv(g_mem_info.rsv[i].base, g_mem_info.rsv[i].base + g_mem_info.rsv[i].size);
    add_rsv(0, 0x1000);
    add_rsv(u64(__kernel_start), u64(__kernel_end));
    add_rsv(dtb_pa, dtb_pa + be32(static_cast<const u8*>(dtb) + 4));
    sort_rsv();

    for (u32 i = 0; i < g_mem_info.mem_count; ++i) {
        early_put("mem ");   early_hex_put(g_mem_info.mem[i].base);
        early_put(" size "); early_hex_put(g_mem_info.mem[i].size); early_putc('\n\r');
        if (!MoMi_Kernel::Memory::init_zone(g_mem_info.mem[i].base, g_mem_info.mem[i].size, g_rsv, g_nrsv))
            early_put("  zone skipped (empty, too many zones, or no room for metadata)\n\r");
    }

    for (u32 i = 0; i < g_mem_info.mem_count; ++i) release_gaps(g_mem_info.mem[i].base, g_mem_info.mem[i].size);

    for (u32 z = 0; ; ++z) {
        u64 pa, sz;
        if (!MoMi_Kernel::Memory::metadata_extent(z, &pa, &sz)) break;
        early_put("meta ");  early_hex_put(pa);
        early_put(" size "); early_hex_put(sz); early_putc('\n\r');
    }


    constexpr u64 mair  = MoMi_Kernel::Memory::Mair::standard().value;
    constexpr u64 tcr   = MoMi_Kernel::Memory::Tcr::standard_4k_39bit(MoMi_Kernel::Memory::PhysSize::Bits40).value;
    MoMi_Kernel::Memory::set_mair(mair);
    MoMi_Kernel::Memory::set_tcr(tcr);

    using namespace MoMi_Kernel::Memory;

    const u64 text_pa   = (u64)__text_start;     // PC-relative => PA pre-MMU
    const u64 rodata_pa = (u64)__rodata_start;
    const u64 data_pa   = (u64)__data_start;


    if (!kvmm.init()) { early_put("vmm init failed\n\r"); halt(); }


        // .text + .boot = 
    if (!kvmm.map_range(text_pa + KERNEL_IMAGE_BASE, text_pa,
                        __text_end - __text_start,
                        {Mairs::Norm, Access::KernelRO, Shareability::Inner,
                            true, false, true})) { early_put("map text failed\n\r"); halt(); }

        // .rodata — read-only, no execute
    if (!kvmm.map_range(rodata_pa + KERNEL_IMAGE_BASE, rodata_pa,
                    __rodata_end - __rodata_start,
                    {Mairs::Norm, Access::KernelRO, Shareability::Inner,
                        true, true, true}))  { early_put("map rodata failed\n\r"); halt(); }

        // .data + .bss + .stack — read-write, no execute
    if (!kvmm.map_range(data_pa + KERNEL_IMAGE_BASE, data_pa,
                    __kernel_end - __data_start,
                    {Mairs::Norm, Access::KernelRW, Shareability::Inner,
                        true, true, true}))  { early_put("map data failed\n\r"); halt(); }
    
    

    const u64 id_root = build_identity(text_pa);
    if (!id_root) {early_put("Identity map failed\n\r"); halt(); }
    g_id_root = id_root;

    early_put("jumping\n\r");

    dsb_ish();
    
    early_put("ttbr0  "); early_hex_put(id_root);     early_putc('\n\r');
    early_put("ttbr1  "); early_hex_put(kvmm.root());  early_putc('\n\r');
    early_put("target "); early_hex_put((u64)&kmain_high + KERNEL_IMAGE_BASE);      early_putc('\n\r');
    early_put("kimage "); early_hex_put(KERNEL_IMAGE_BASE); early_putc('\n\r');

    for (u32 i = 0; i < g_mem_info.mem_count; ++i) {
    const u64 base = g_mem_info.mem[i].base;
    if (base >= KDIRECT_MAP_SIZE) { early_put("RAM above direct map, skipped\n\r"); continue; }
    u64 size = g_mem_info.mem[i].size;
    if (size > KDIRECT_MAP_SIZE - base) {   // would run into the vmalloc window
        early_put("RAM clipped to direct map\n\r");
        size = KDIRECT_MAP_SIZE - base;
    }
    if (!kvmm.map_range(KDIRECT_MAP_BASE + base, base, size,
                        {Mairs::Norm, Access::KernelRW, Shareability::Inner,
                            true, true, true})) { early_put("direct map failed\n\r"); halt(); }
    }

    mmu_enable_and_jump(id_root, kvmm.root(),
                    (u64)&kmain_high + KERNEL_IMAGE_BASE,
                    KERNEL_IMAGE_BASE);
};

using namespace MoMi_Kernel;

static void ls(Node* dir) {
    if (!dir || !dir->ops || !dir->ops->readdir) { early_put("ls: no readdir\n\r"); return; }

    u64 cookie = 0;
    DirEntry de;
    while (dir->ops->readdir(dir, &cookie, &de) == OK) {
        kprint(de.type == NodeType::Dir ? "  d " : "  f ");
        kprint(de.name);
        kprint("\n\r");
    }
}

static void tree(Node* dir, u32 depth = 0) {
    u64 cookie = 0;
    DirEntry de;
    while (dir->ops->readdir(dir, &cookie, &de) == OK) {
        for (u32 i = 0; i < depth; i++) kprint("  ");
        kprint(de.name);

        if (de.type != NodeType::Dir) { kprint("\n\r"); continue; }
        kprint("/\n\r");

        Node* child = nullptr;
        if (dir->ops->lookup(dir, de.name, de.nameLen, NodeType::Dir, &child) != OK) continue;
        tree(child, depth + 1);
        child->ops->release(child);
    }
}

    volatile u64 ticks = 0;

void timer_arm() {
    u64 hz;
    asm volatile("mrs %0, cntfrq_el0" : "=r"(hz));
    asm volatile("msr cntv_tval_el0, %0\n\tisb" :: "r"(hz * 3 / 1000));
}

void on_timer(u64) { 
    ticks = ticks + 1; timer_arm();
    Driver::OPI5P::update_watchdog();
    if (Driver::NS16550::_getc() == 'r') Driver::OPI5P::reboot(); 
}

extern "C" const char test_program_start[];
extern "C" const char test_program_end[];

static Process g_first; 

    static void spin() { for (volatile u64 i = 0; i < 2; i = i + 1) {} }
    static void thread_a() { for (;;) { spin(); } }
    static void thread_b() { for (;;) { spin(); } }

extern "C" [[noreturn]] void kmain_high() {
    using namespace MoMi_Kernel::Memory;
    namespace UART = MoMi_Kernel::Driver::PL011;

    // From here on phys_to_virt() hands out direct-map VAs, and the VMM
    // walks its tables through them instead of through the identity map.
    g_mmu_enabled = true;
    kvmm.on_mmu_enabled();
    MoMi_Kernel::Arch::install_vectors();   // VBAR -> high VA before TTBR0 goes away

    // Identity map no longer needed: everything lives in TTBR1 now.
    disable_ttbr0();
    if (g_id_root != PA_INVALID) { pfree(g_id_root); g_id_root = PA_INVALID; }

    // Smoke test: buddy allocator + VMM, all through TTBR1.
    const u64 pg = palloc(0);
    if (pg == PA_INVALID) { halt(); }
    auto* direct = static_cast<volatile u64*>(phys_to_virt(pg));
    *direct = 0x4D6F4D69ull;                           // via direct map

    const u64 va = kvmm.valloc(pg, PAGE_SIZE, {});     // second alias in vmalloc
    if (!va) { halt(); }

    kvmm.vfree(va);
    const u64 va2 = kvmm.valloc(pg, PAGE_SIZE, {});    // freed VA gets reused
    kvmm.vfree(va2);
    kvmm.vfree(KDIRECT_MAP_BASE);                      // must be ignored
    pfree(pg);

    using namespace MoMi_Kernel;

    if (!Memory::kmalloc_init())    halt();
    if (!FS_Init())                 halt();

    Node* root = FS_Root();

    if (!KVFS_Init(root)) halt();

    if (!AppInfoVfsInit()) halt();

    if (dtb_to_vfs(phys_to_virt(g_dtb_pa)) != OK) halt();

    Driver::PL011::init_D_high();
    Driver::NS16550::init_D_high();

    Node* sys = get_sys_node();
    Node* v = nullptr;
    int r = sys->ops->lookup(sys, "version", 7, NodeType::File, &v);
    if (r != OK) {
        kprint("lookup version FAILED\n\r");
    } else {
        char buf[5];
        u64 off = 0;
        kprint("/sys/version: ");
        for (;;) {
            long n = v->ops->read(v, off, buf, sizeof(buf) - 1);
            if (n <= 0) break;
            buf[n] = 0;
            kprint(buf);
            off += n;
        }
        v->ops->release(v);
    }

    kprint(Driver::OPI5P::init_watchdog() ? "watchdog: ok\n\r" : "watchdog: not found\n\r");

    SI_Init();

    if (!Driver::RPI4B::FB::Init()) {
        kprint("FB: "); kprint(Driver::RPI4B::FB::Last_Error()); kprint("\n\r");
    }

    kprint("/sys/dev:\n\r"); ls(get_dev_node());
    kprint("/sys:\n\r");     ls(get_sys_node());

    SI_Entry* s = SI_Get(0);
    if (!s) {
        kprint("no screen\n\r");
    } else {
        TR_DrawText(s, 0, 0, "Welcome in NovaOS", TR_WHITE, TR_BLACK, 0);
    }

    Driver::GICV3::init_D_high();

    if (g_irq) {
        g_irq->enable(27, on_timer);
        timer_arm();
        asm volatile("msr cntv_ctl_el0, %0\n\tisb" :: "r"(1ul));
        asm volatile("msr daifclr, #2");
    }

    // Test program
    ProgramImage img{
        test_program_start,
        static_cast<u64>(test_program_end - test_program_start)
    };

    init_scheduler(img);

    if (create_process(img, g_first) != OK) {
        kprint("process: failed\n\r");
    }else {
        kprint("process: ok\n\r");
    }

    const u64 pa = g_first.pvmm->translate(0x400000);
    if (pa == Memory::PA_INVALID) {
        kprint("code: not mapped\n\r");
    } else {
        const u32 got  = *static_cast<const u32*>(phys_to_virt(pa));
        const u32 want = *reinterpret_cast<const u32*>(test_program_start);
        kprint(got == want ? "code: ok\n\r" : "code: wrong\n\r");
    }

    // before enter_process(g_first):
    if (!create_kthread(thread_a) || !create_kthread(thread_b)) kprint("threads: failed\n\r");
    enter_process(g_first);

    bool restart = 0;
    char ch;
    kprint("\n\r>");
    while (true) {
        int c = Driver::NS16550::_getc();
        if (c >= 0) {
            ch = static_cast<char>(c);
            shell_step(ch);
        }
        Driver::OPI5P::update_watchdog();
    }

    for (;;) asm volatile("wfe");
}
