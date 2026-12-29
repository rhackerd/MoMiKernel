// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "mm/allocator.hpp"
#include "mm/mem.hpp"
#include "spinlock.hpp"
#include "types.hpp"
#include "mm/mmu.hpp"
MOMI_NAMESPACE_BEGIN

namespace Memory {
    // Physical table manager
    constexpr u64 KDIRECT_MAP_BASE = 0xFFFF'FF80'0000'0000;          // existing
    constexpr u64 KDIRECT_MAP_SIZE = 64ull  << 30;                   // 64 GiB, covers any OPi5+ RAM size
    constexpr u64 VMALLOC_BASE     = KDIRECT_MAP_BASE + KDIRECT_MAP_SIZE; // 0xFFFF'FF90'0000'0000
    constexpr u64 VMALLOC_SIZE     = 128ull << 30;                   // 128 GiB
    constexpr u64 VMALLOC_END      = VMALLOC_BASE + VMALLOC_SIZE;    // 0xFFFF'FFB0'0000'0000

    inline void dsb_ishst() { asm volatile("dsb ishst" ::: "memory"); }
    inline void dsb_ish()   { asm volatile("dsb ish"   ::: "memory"); }
    inline void isb()       { asm volatile("isb"       ::: "memory"); }
    inline void tlbi_va(u64 va) { u64 op = (va >> 12) & ((1ull << 44) - 1); asm volatile("tlbi vae1is, %0" :: "r"(op) : "memory"); }

    struct PageDesc { // Yes generated from AI
        u64 valid    : 1;   // 0
        u64 type     : 1;   // 1   0 = block (L1/L2), 1 = page (L3)
        u64 attr_idx : 3;   // 2-4 MAIR index
        u64 ns       : 1;   // 5 Non Secure
        u64 ap       : 2;   // 6-7 [0]=EL0 access, [1]=read-only
        u64 sh       : 2;   // 8-9 0=non, 2=outer, 3=inner
        u64 af       : 1;   // 10  must be 1
        u64 ng       : 1;   // 11
        u64 oa       : 36;  // 12-47 output PA >> 12
        u64 _res0    : 2;   // 48-49
        u64 gp       : 1;   // 50  BTI guarded page
        u64 dbm      : 1;   // 51
        u64 cont     : 1;   // 52
        u64 pxn      : 1;   // 53
        u64 uxn      : 1;   // 54
        // SW
        u64 main_page: 1;   // 55 says if the page is the start of a mapping
        u64 sw       : 3;   // 56-58 free for OS use
        // \SW
        u64 _ign     : 5;   // 59-63
    };
    static_assert(sizeof(PageDesc) == 8);

    // Table descriptor (L0-L2 -> next level)
    struct BlockDesc {
        u64 valid     : 1;   // 0
        u64 type      : 1;   // 1   must be 1
        u64 _ign0     : 10;  // 2-11
        u64 next      : 36;  // 12-47 next table PA >> 12
        u64 _res0     : 4;   // 48-51
        u64 _ign1     : 7;   // 52-58
        u64 pxn_table : 1;   // 59
        u64 uxn_table : 1;   // 60
        u64 ap_table  : 2;   // 61-62
        u64 ns_table  : 1;   // 63
    };
    static_assert(sizeof(BlockDesc) == 8);
    // end of AI section

    class Entry {
        public:    
            explicit Entry(u64*p) : addr(p) {}

            void store(PageDesc d) { *addr = __builtin_bit_cast(u64, d); }
            void store(BlockDesc d) { *addr = __builtin_bit_cast(u64, d); }
            void clear()            { *addr = 0; }

            PageDesc loadPage() const { return __builtin_bit_cast(PageDesc, static_cast<u64>(*addr)); }
            BlockDesc loadBlock() const { return __builtin_bit_cast(BlockDesc, static_cast<u64>(*addr)); }

            // a missing entry (walk() miss) reads as an invalid descriptor
            bool isBlock()  const   { return (raw() & 0b11) == 0b01; }
            bool isTable()  const   { return (raw() & 0b11) == 0b11; }
            bool isValid()  const   { return (raw() & 1) != 0; }
            bool exists()   const   { return addr != nullptr; }
            u64  raw()      const   { return addr ? *addr : 0; }
        private:
            volatile u64* addr = nullptr;
    };

    static_assert(sizeof(Entry) == 8);

    class Table {
        public:
            bool init();
            static Table from_phys(u64 pa) {
                Table t;
                t.m_phys = pa;
                t.m_virt = static_cast<u64*>(phys_to_virt(pa));
                return t;
            }
            void shutdown();

            u64* getPointer()           { return m_virt; }
            inline void switch_addr()   { m_virt = static_cast<u64*>(phys_to_virt(m_phys)); } // switches from PA to VA using phys_to_virt
            Entry load(u32 idx)         { return Entry(&m_virt[idx]); }
            u64 phys() const            { return m_phys; }

        private:
            
            u64* m_virt = nullptr;
            u64 m_phys = PA_INVALID;
    };

    class VMM {
        public:
            bool init();
            void shutdown();

            Entry walk(u64 va);
            u64 translate(u64 va);

            u64 valloc(u64 pa, u64 size_order, const PageAttrs& a); // returns VA
            void vfree(u64 va);


        public:
            bool table_for(u64 va, u8 level, bool create, Table& out);
            bool map_locked(u64 va, u64 pa, u64 size, const PageAttrs& a);
            void unmap_locked(u64 va, u64 size);
            bool map_range(uint64_t va, uint64_t pa, uint64_t size, const PageAttrs &a) {
                LockGuard g(m_lock);
                return map_locked(va, pa, size, a);
            }
            void unmap_range(uint64_t va, uint64_t size) {
                LockGuard g(m_lock);
                unmap_locked(va, size);
            }
            u64 va_reserve(u64 size, u64 align);
            void va_release(u64 va, u64 size);
            u64 root() const { return l1.phys(); }
            bool adopt(u64 root_pa)   { l1 = Table::from_phys(root_pa); return true; }
            // call once after the MMU is on: root table switches to its direct-map VA
            void on_mmu_enabled()     { l1.switch_addr(); }
            u64  release();            // gives up ownership, returns the root PA
        private:
            static constexpr u32 MAX_VA_HOLES = 64;
            struct VaHole { u64 start, end; };   // [start, end), sorted, below m_va_next

            u8   descend(u64 va, Table (&tabs)[4]);           // returns level of the entry for va
            void prune(u64 va, Table (&tabs)[4], u8 lvl);     // free now-empty tables up the path
            void clear_leaf(u64 va, Table (&tabs)[4], u8 lvl);
            void hole_insert(u32 i, u64 start, u64 end);
            void hole_remove(u32 i);

            Table l1;
            u64 m_va_next = VMALLOC_BASE;
            VaHole m_holes[MAX_VA_HOLES] = {};
            u32 m_nholes = 0;
            SpinLock m_lock;
    };

    // The kernel's TTBR1 address space. Usable from anywhere.
    extern VMM kvmm;
};

MOMI_NAMESPACE_END