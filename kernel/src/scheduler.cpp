// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "scheduler.hpp"
#include "config.hpp"
#include "exceptions.hpp"
#include "mm/allocator.hpp"
#include "mm/mem.hpp"
#include "mm/mmu.hpp"
#include "mm/slab_typed.hpp"
#include "mm/table.hpp"
#include "types.hpp"
#include "vfs.hpp"
MOMI_NAMESPACE_BEGIN

namespace {
    Memory::ObjectCache<Memory::VMM> g_vmms;
    Memory::ObjectCache<Process> g_processes;
};

constexpr u64 USER_STACK_TOP    = 0x80000000;
constexpr u64 USER_STACK_SIZE   = Memory::PAGE_SIZE;
constexpr u64 USER_CODE_BASE    = 0x400000;

Process* g_current = nullptr;

extern "C" [[noreturn]] void enter_frame(Arch::TrapFrame* f);

[[noreturn]] void enter_process(Process &p) {
    asm volatile("msr daifset, #2");

    u64 tcr;
    asm volatile("mrs %0, tcr_el1" : "=r"(tcr));
    tcr &= ~(1ull << 7);
    asm volatile(
        "msr ttbr0_el1, %0\n\tisb\n\t"
        "msr tcr_el1, %1\n\tisb\n\t"
        "tlbi vmalle1is\n\tdsb ish\n\tisb\n\t"
        "msr sp_el0, %2"
        :: "r"(p.pvmm->root()), "r"(tcr), "r"(p.user_sp) : "memory"
    );
    alignas(16) Arch::TrapFrame f = p.frame;
    g_current = &p;
    enter_frame(&f);
} 

bool map_user(Memory::VMM &vmm, uint64_t va, uint64_t size, const void *src, uint64_t src_size, const Memory::PageAttrs &attrs) {
    for (u64 off = 0; off < size; off += Memory::PAGE_SIZE) {
        const u64 pa = Memory::palloc(0);
        if (pa == Memory::PA_INVALID) return false;

        u8* page = static_cast<u8*>(phys_to_virt(pa));
        __builtin_memset(page, 0, Memory::PAGE_SIZE);
        if (off < src_size) {
            const u64 left = src_size - off;
            __builtin_memcpy(page, static_cast<const u8*>(src) + off, left < Memory::PAGE_SIZE ? left : Memory::PAGE_SIZE);
            if (!attrs.uxn) {
                const u64 start = reinterpret_cast<u64>(page);
                for (u64 p = start; p < start + Memory::PAGE_SIZE; p += 64) {
                    asm volatile("dc cvau, %0" :: "r"(p) : "memory");
                }
                asm volatile("dsb ish\n\tic ialluis\n\tdsb ish\n\tisb" ::: "memory");
            }
        }

        if (!vmm.map_range(va+off, pa, Memory::PAGE_SIZE, {attrs})) {
            Memory::pfree(pa); return false;
        }
    }
    return true;
}

void free_user(Memory::VMM &vmm, uint64_t va, uint64_t size) {
    for (u64 v = va; v < va + size; v += Memory::PAGE_SIZE) {
        const u64 pa = vmm.translate(v);
        if (pa == Memory::PA_INVALID) continue;
        vmm.unmap_range(v, Memory::PAGE_SIZE);
        Memory::pfree(pa);
    }
}

void init_scheduler(ProgramImage) {
    g_vmms.init();
    g_processes.init();
};

int create_process(ProgramImage program, Process &out) {
    if (!program.code || !program.code_size) return -1;
    // First make everything, and then make an entry. if it fails delete everything.
    Memory::VMM*vmm = g_vmms.create();
    if (!vmm) return -1;
    if (!vmm->init()) { g_vmms.destroy(vmm); return -1; }

    const u64 stack_va = USER_STACK_TOP - USER_STACK_SIZE;

    if (!map_user(*vmm, stack_va, USER_STACK_SIZE, nullptr, 0, {
        .attr   = Memory::Mairs::Norm,
        .access = Memory::Access::UserRW,
        .sh     = Memory::Shareability::Inner,
        .uxn    = true,
        .pxn    = true,
        .global = false, 
    })) {
        goto fail;
    }

    if (!map_user(*vmm, USER_CODE_BASE, program.code_size, program.code, program.code_size, {
        .attr   = Memory::Mairs::Norm,
        .access = Memory::Access::UserRO,
        .sh     = Memory::Shareability::Inner,
        .uxn    = false,
        .pxn    = true,
        .global = false, 
    })) {
        goto fail;
    }

    out.pvmm    = vmm;
    out.user_sp = USER_STACK_TOP;
    out.frame   = {};
    out.frame.elr   = USER_CODE_BASE;
    out.frame.spsr  = 0;
    return OK;

    // wanna try these
    fail:
        free_user(*vmm, USER_CODE_BASE, program.code_size);
        free_user(*vmm, stack_va, USER_STACK_SIZE);
        vmm->shutdown();
        g_vmms.destroy(vmm);

    return -1;
};

bool copy_from_user(Memory::VMM& vmm, void* dst, u64 va, u64 len) {
    constexpr u64 USER_END = 1ull << 39;
    if (va >= USER_END || len > USER_END - va) return false;

    u8* d = static_cast<u8*>(dst);
    while (len) {
        const u64 pa = vmm.translate(va);
        if (pa == Memory::PA_INVALID) return false;

        u64 n = Memory::PAGE_SIZE - (va & (Memory::PAGE_SIZE - 1));
        if (n > len) n = len;
        __builtin_memcpy(d, phys_to_virt(pa), n);
        d += n; va += n; len -= n;
    }
    return true;
}

MOMI_NAMESPACE_END