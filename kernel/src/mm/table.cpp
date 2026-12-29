// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only


#include "config.hpp"
#include "mm/allocator.hpp"
#include "mm/mem.hpp"
#include "spinlock.hpp"
#include "mm/table.hpp"
MOMI_NAMESPACE_BEGIN

namespace Memory {

    VMM kvmm;

    constexpr u8  START_LEVEL = 1;
    constexpr u64 PAGE_4K     = 1ull << 12;
    constexpr u64 BLOCK_2M    = 1ull << 21;
    constexpr u64 BLOCK_1G    = 1ull << 30;
    constexpr u64 OA_MASK     = 0x0000'FFFF'FFFF'F000ull;

    bool Table::init() {
        m_phys = palloc(0);
        if (m_phys == PA_INVALID) return false;
        m_virt = (u64*)phys_to_virt(m_phys);
        for (u32 i = 0; i < 512; ++i) m_virt[i] = 0;

        return true;
    };

    void Table::shutdown() {
        if (m_phys == PA_INVALID) return;
        pfree(m_phys);
        m_phys = PA_INVALID;
        m_virt = nullptr;
    };

    bool VMM::init() {
        return l1.init();
    };

    void VMM::shutdown() {
        l1.shutdown();
    }
    
    #define L1_IDX(va)  (((va) >> 30) & 0x1FF)
    #define L2_IDX(va)  (((va) >> 21) & 0x1FF)
    #define L3_IDX(va)  (((va) >> 12) & 0x1FF)
    #define OFFSET(va)  ((va) & 0xFFF)
    
    constexpr u64 level_size(u8 lvl)        { return 1ull << (12 + 9 * (3 - lvl)); }
    constexpr u64 align_up(u64 x, u64 a)    { return (x + a - 1) & ~(a - 1); }
    constexpr bool is_table(u64 r, u8 lvl)  { return lvl < 3 && (r & 0b11) == 0b11; }
    constexpr bool is_leaf(u64 r, u8 lvl)   { return (r & 1) && !is_table(r, lvl); }

    Entry VMM::walk(u64 va) {
        Table t = l1;
        for (u8 lvl = START_LEVEL; lvl <= 3; ++lvl) {
            Entry e = t.load(va_index(va, lvl));
            const u64 r = e.raw();
            if (!(r & 1))          return Entry(nullptr);
            if (!is_table(r, lvl)) return e;
            t = Table::from_phys(r & OA_MASK);
        }
        return Entry(nullptr);
    }

    u64 VMM::translate(uint64_t va) {
        LockGuard g(m_lock);
        Table t = l1;
        for (u8 lvl = START_LEVEL; lvl <= 3; ++lvl) {
            const u64 r = t.load(va_index(va, lvl)).raw();
            if (!(r & 1)) return PA_INVALID;
            if (!is_table(r, lvl)) {
                const u64 mask = level_size(lvl) - 1;
                return (r & OA_MASK & ~mask) | (va & mask);
            }
            t = Table::from_phys(r & OA_MASK);
        }
        return PA_INVALID;
    }
 
    constexpr bool attrs_ok(const PageAttrs& a) {
        const bool writable = a.access == Access::KernelRW || a.access == Access::UserRW;
        const bool device   = a.attr == Mairs::Dev_nGnRnE || a.attr == Mairs::Dev_nGnRE;
        if (writable && (!a.uxn || !a.pxn)) return false;
        if (device   && (!a.uxn || !a.pxn)) return false;
        return true;
    }

    u8 pick_level(u64 v, u64 p, u64 left) {
        if (START_LEVEL <= 1 && ((v | p) & (BLOCK_1G - 1)) == 0 && left >= BLOCK_1G) return 1;
        if (((v | p) & (BLOCK_2M - 1)) == 0 && left >= BLOCK_2M)                     return 2;
        return 3;
    }

    PageDesc make_leaf(u64 pa, const PageAttrs& a, u8 lvl, bool first) {
        PageDesc d{};
        d.valid     = 1;
        d.type      = (lvl == 3) ? 1 : 0;
        d.attr_idx  = static_cast<u64>(a.attr);
        d.ap        = static_cast<u64>(a.access);
        d.sh        = static_cast<u64>(a.sh);
        d.af        = 1;
        d.ng        = a.global ? 0 : 1;
        d.oa        = (pa & OA_MASK) >> 12;
        d.pxn       = a.pxn;
        d.uxn       = a.uxn;
        d.main_page = first ? 1 : 0;
        return d;
    }

    BlockDesc make_table(u64 next_pa) {
        BlockDesc t{};
        t.valid = 1;
        t.type  = 1;
        t.next  = (next_pa & OA_MASK) >> 12;
        return t;
    }

    bool VMM::table_for(u64 va, u8 level, bool create, Table& out) {
        Table t = l1;

        for (u8 lvl = START_LEVEL; lvl < level; ++lvl) {
            Entry e   = t.load(va_index(va, lvl));
            u64   raw = e.raw();

            if (!(raw & 1)) {
                if (!create) return false;

                Table nt;
                if (!nt.init()) return false;

                dsb_ishst();
                e.store(make_table(nt.phys()));
                t = nt;
                continue;
            }
            if (!is_table(raw, lvl)) return false;

            t = Table::from_phys(raw & OA_MASK);
        }

        out = t;
        return true;
    }


    static bool table_empty(Table& t) {
        for (u32 i = 0; i < 512; ++i)
            if (t.load(i).raw()) return false;
        return true;
    }

    u8 VMM::descend(u64 va, Table (&tabs)[4]) {
        u8 lvl = START_LEVEL;
        tabs[lvl] = l1;
        for (;;) {
            const u64 r = tabs[lvl].load(va_index(va, lvl)).raw();
            if (!is_table(r, lvl)) return lvl;
            tabs[lvl + 1] = Table::from_phys(r & OA_MASK);
            ++lvl;
        }
    }

    void VMM::prune(u64 va, Table (&tabs)[4], u8 lvl) {
        while (lvl > START_LEVEL && table_empty(tabs[lvl])) {
            tabs[lvl - 1].load(va_index(va, lvl - 1)).clear();
            dsb_ishst();
            tlbi_va(va);        // non-last-level TLBI also drops cached walks
            dsb_ish();
            tabs[lvl].shutdown();
            --lvl;
        }
    }

    void VMM::clear_leaf(u64 va, Table (&tabs)[4], u8 lvl) {
        tabs[lvl].load(va_index(va, lvl)).clear();
        dsb_ishst();
        tlbi_va(va);
        dsb_ish();
        prune(va, tabs, lvl);
    }

    bool VMM::map_locked(u64 va, u64 pa, u64 size, const PageAttrs& a) {
        const u64 end = va + size;
        u64 v = va, p = pa;

        while (v < end) {
            const u8 lvl = pick_level(v, p, end - v);

            Table t;
            if (!table_for(v, lvl, true, t)) break;

            Entry e = t.load(va_index(v, lvl));
            if (e.raw() & 1) break;

            e.store(make_leaf(p, a, lvl, v == va));

            v += level_size(lvl);
            p += level_size(lvl);
        }

        if (v < end) {
            if (v > va) unmap_locked(va, v - va);
            // tables created for the failing step may be empty now
            Table tabs[4];
            const u8 lvl = descend(v, tabs);
            prune(v, tabs, lvl);
            isb();
            return false;
        }

        dsb_ishst();
        isb();
        return true;
    }

    void VMM::unmap_locked(u64 va, u64 size) {
        const u64 end = va + size;
        u64 v = va;

        while (v < end) {
            Table tabs[4];
            const u8  lvl   = descend(v, tabs);
            const u64 step  = level_size(lvl);
            const u64 start = v & ~(step - 1);

            if (is_leaf(tabs[lvl].load(va_index(v, lvl)).raw(), lvl) && start >= va && start + step <= end)
                clear_leaf(start, tabs, lvl);

            if (start + step <= start) break;   // wrapped past the top of the VA space
            v = start + step;
        }

        isb();
    }

    void VMM::hole_insert(u32 i, u64 start, u64 end) {
        if (m_nholes == MAX_VA_HOLES) return;   // full: leak the range rather than lose state
        for (u32 j = m_nholes; j > i; --j) m_holes[j] = m_holes[j - 1];
        m_holes[i] = {start, end};
        ++m_nholes;
    }

    void VMM::hole_remove(u32 i) {
        for (u32 j = i + 1; j < m_nholes; ++j) m_holes[j - 1] = m_holes[j];
        --m_nholes;
    }

    // First fit from the free list, else bump. Alignment padding skipped by
    // the bump pointer goes on the free list too.
    u64 VMM::va_reserve(u64 size, u64 align) {
        if (!size) return 0;

        for (u32 i = 0; i < m_nholes; ++i) {
            const u64 hs = m_holes[i].start, he = m_holes[i].end;
            const u64 s  = align_up(hs, align);
            if (s < hs || s + size < s || s + size > he) continue;

            const u64 e = s + size;
            if (hs == s && e == he) hole_remove(i);
            else if (hs == s)       m_holes[i].start = e;
            else if (e == he)       m_holes[i].end   = s;
            else { m_holes[i].end = s; hole_insert(i + 1, e, he); }
            return s;
        }

        const u64 va = align_up(m_va_next, align);
        if (va < m_va_next || va + size < va || va + size > VMALLOC_END) return 0;
        if (va > m_va_next) va_release(m_va_next, va - m_va_next);
        m_va_next = va + size;
        return va;
    }

    void VMM::va_release(u64 va, u64 size) {
        if (!size || va < VMALLOC_BASE || va + size > VMALLOC_END) return;
        const u64 s = va, e = va + size;

        if (e == m_va_next) {                   // give it back to the bump pointer
            m_va_next = s;
            if (m_nholes && m_holes[m_nholes - 1].end == m_va_next) {
                m_va_next = m_holes[m_nholes - 1].start;
                --m_nholes;
            }
            return;
        }

        u32 i = 0;
        while (i < m_nholes && m_holes[i].start < s) ++i;
        const bool left  = i > 0 && m_holes[i - 1].end == s;
        const bool right = i < m_nholes && m_holes[i].start == e;

        if (left && right) { m_holes[i - 1].end = m_holes[i].end; hole_remove(i); }
        else if (left)     m_holes[i - 1].end = e;
        else if (right)    m_holes[i].start   = s;
        else               hole_insert(i, s, e);
    }

    u64 VMM::valloc(u64 pa, u64 size, const PageAttrs& a) {
        LockGuard g(m_lock);
        if (!attrs_ok(a) || (pa & (PAGE_4K - 1))) return 0;

        size = align_up(size, PAGE_4K);
        if (size == 0) return 0;

        u64 align = PAGE_4K;
        if ((pa & (BLOCK_2M - 1)) == 0 && size >= BLOCK_2M) align = BLOCK_2M;
        if ((pa & (BLOCK_1G - 1)) == 0 && size >= BLOCK_1G) align = BLOCK_1G;

        const u64 va = va_reserve(size, align);
        if (!va) return 0;

        if (!map_locked(va, pa, size, a)) {
            va_release(va, size);
            return 0;
        }
        return va;
    }

    void VMM::vfree(u64 va) {
        LockGuard g(m_lock);
        // only valloc() mappings: main_page is also set on the direct map
        // and the kernel image, which must never be torn down from here
        if (va < VMALLOC_BASE || va >= VMALLOC_END) return;

        u64 v = va;
        bool first = true;

        while (v < VMALLOC_END) {
            Table tabs[4];
            const u8 lvl = descend(v, tabs);
            Entry e = tabs[lvl].load(va_index(v, lvl));

            if (!is_leaf(e.raw(), lvl)) break;
            if (v & (level_size(lvl) - 1)) return;      // not the start of a mapping

            const PageDesc d = e.loadPage();
            if (first  && !d.main_page) return;
            if (!first &&  d.main_page) break;

            clear_leaf(v, tabs, lvl);

            v += level_size(lvl);
            first = false;
        }

        isb();
        va_release(va, v - va);
    }
};

MOMI_NAMESPACE_END