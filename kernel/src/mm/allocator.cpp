// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "mm/allocator.hpp"
#include "config.hpp"
#include "types.hpp"
#include "mm/mmu.hpp"

MOMI_NAMESPACE_BEGIN

namespace Memory {
    constexpr u32 NIL = 0xFFFF'FFFFu;

    // per-page metadata byte. only the head page of a block carries flags
    // inner pages stay 0
    constexpr u8 M_FREE     = 0x80; // head of a free block
    constexpr u8 M_ALLOC    = 0x40; // head of an allocated block
    constexpr u8 M_ORDER    = 0x1F;

    struct Link { u32 next, prev; };

    struct Zone {
        u64 base_pfn, npages;
        u64 data_pfn;
        u64 meta_pa, links_pa, meta_end;
        u32 head[MAX_ORDER];
        u64 nfree;
    };

    Zone    g_zones[MAX_ZONES];
    u32     g_nzones;
    u32     g_lock;

    // spinlock. for pfree() calls from an IRQ handler
    // DAIF.I around this
    // Before the MMU is on every access is Device memory, where exclusives
    // (ldaxr/stxr) are UNPREDICTABLE, so the atomic is skipped. Only core 0
    // runs at that point, so masking IRQs is enough.
    inline u64 lock() {
        u64 daif;
        asm volatile("mrs %0, daif" : "=r"(daif));
        asm volatile("msr daifset, #2" ::: "memory");
        if (!g_mmu_enabled) return daif;
        while (__atomic_exchange_n(&g_lock, 1u, __ATOMIC_ACQUIRE))
            while (__atomic_load_n(&g_lock, __ATOMIC_RELAXED)) 
                asm volatile("yield");
        return daif; 
    }
    inline void unlock(u64 daif) {
        if (g_mmu_enabled) __atomic_store_n(&g_lock, 0u, __ATOMIC_RELEASE);
        asm volatile("msr daif, %0" :: "r"(daif) : "memory");
    }

    struct Guard {
        u64 daif;
        Guard() : daif(lock()) {}
        ~Guard() { unlock(daif); }
        Guard(const Guard&) = delete;
        Guard& operator=(const Guard&) = delete;
    };

    inline u8*      meta(Zone& z)   { return static_cast<u8*>(phys_to_virt(z.meta_pa));}
    inline Link*    links(Zone& z)  { return static_cast<Link*>(phys_to_virt(z.links_pa));}

    inline u64  align_up(uint64_t v, uint64_t a)    { return (v + a - 1) & ~(a - 1); }
    inline u64  min64(uint64_t a, uint64_t b)       { return a < b ? a : b; }
    inline u64  max64(uint64_t a, uint64_t b)       { return a > b ? a : b; }
    inline u64  zone_end(const Zone& z)             { return z.base_pfn + z.npages; }

    Zone* zone_of(u64 pfn) {
        for (u32 i = 0; i < g_nzones; ++i) {
            Zone& z = g_zones[i];
            if (pfn >= z.base_pfn && pfn < z.base_pfn + z.npages) return &z;
        }
        return nullptr;
    }

    void list_push(Zone& z, u32 order, u32 idx) {
        Link* l = links(z);
        l[idx].prev = NIL;
        l[idx].next = z.head[order];
        if (z.head[order] != NIL) l[z.head[order]].prev = idx;
        z.head[order] = idx;
        meta(z)[idx] = u8(M_FREE | order);
    }

    void list_remove(Zone& z, uint32_t order, uint32_t idx) {
        Link* l = links(z);
        if (l[idx].prev != NIL) l[l[idx].prev].next = l[idx].next;
        else                    z.head[order]       = l[idx].next;
        if (l[idx].next != NIL) l[l[idx].next].prev = l[idx].prev;
        meta(z)[idx] = 0;
    }

    void free_block(Zone& z, u64 pfn, u32 order) {
        u8* m = meta(z);
        while (order + 1 < MAX_ORDER) {
            u64 buddy = pfn ^ (1ull << order);
            // metadata pages never carry M_FREE, so no special case for them
            if (buddy < z.base_pfn || buddy + (1ull << order) > zone_end(z)) break;
            u32 bidx = u32(buddy - z.base_pfn);
            if (m[bidx] != u8(M_FREE | order)) break;
            list_remove(z, order, bidx);
            pfn &= ~(1ull << order);
            ++order;
        }
        list_push(z, order, u32(pfn - z.base_pfn));
    }

    static bool overlaps(u64 a0, u64 a1, u64 b0, u64 b1) { return a0 < b1 && b0 < a1; }

    bool init_zone(u64 base_pa, u64 size, const Range* rsv, u32 nrsv) {
        u64 start   = align_up(base_pa, PAGE_SIZE);
        u64 end     = (base_pa + size) & ~(PAGE_SIZE - 1);
        if (end <= start) return false;

        Guard g;
        if (g_nzones == MAX_ZONES) return false;

        Zone& z     = g_zones[g_nzones];
        z.base_pfn  = start >> PAGE_SHIFT;
        z.npages    = (end - start) >> PAGE_SHIFT;

        u64 links_off   = align_up(z.npages, alignof(Link));
        u64 need        = align_up(links_off + z.npages * sizeof(Link), PAGE_SIZE);

        u64 cand = max64(start, 2ull << 20);
        for (bool moved = true; moved; ) {
            moved = false;
            if (cand + need > end) return false;
            for (u32 r = 0; r < nrsv; ++r)
                if (overlaps(cand, cand + need, rsv[r].start, rsv[r].end)) {
                    cand = align_up(rsv[r].end, PAGE_SIZE);
                    moved = true;
                }
        }

        z.meta_pa  = cand;
        z.links_pa = cand + links_off;
        z.meta_end = cand + need;
        z.data_pfn = z.meta_end >> PAGE_SHIFT;   // first allocatable page, past metadata

        u8* m = meta(z);
        for (u64 i = 0; i < z.npages; ++i) m[i] = 0;
        for (u32 o = 0; o < MAX_ORDER; ++o) z.head[o] = NIL;
        z.nfree = 0;

        ++g_nzones;
        return true;
    }

    static void release_pfns(Zone& z, u64 pfn, u64 hi) {
        while (pfn < hi) {
            u32 order = MAX_ORDER - 1;
            while (order > 0 && ((pfn & ((1ull << order) -1 )) || pfn + (1ull << order) > hi))
                --order;
            z.nfree += 1ull << order;
            free_block(z, pfn, order);
            pfn += 1ull << order;
        }
    }

    void release_range(u64 start_pa, u64 end_pa) {
        Guard g;
        for (u32 i = 0; i < g_nzones; ++i) {
            Zone& z = g_zones[i];
            u64 lo = max64(align_up(start_pa, PAGE_SIZE) >> PAGE_SHIFT, z.base_pfn);
            u64 hi = min64(end_pa >> PAGE_SHIFT, zone_end(z));
            u64 mlo = z.meta_pa >> PAGE_SHIFT;
            u64 mhi = z.meta_end >> PAGE_SHIFT;
            release_pfns(z, lo, min64(hi, mlo));
            release_pfns(z, max64(lo, mhi), hi);
        }
    }

    u64 palloc(u32 order, u64 limit_pa) {
        if (order >= MAX_ORDER) return PA_INVALID;

        Guard g;
        for (u32 i = 0; i < g_nzones; ++i) { 
            Zone& z = g_zones[i];
            if ((zone_end(z) << PAGE_SHIFT) > limit_pa) continue;

            u32 o = order;
            while (o < MAX_ORDER && z.head[o] == NIL) ++o;
            if (o == MAX_ORDER) continue;

            u32 idx = z.head[o];
            list_remove(z, o, idx);
            while (o > order) {
                --o;
                list_push(z, o, idx + (1u << o));
            }

            meta(z)[idx] = u8(M_ALLOC | order);
            z.nfree -= 1ull << order;
            return (z.base_pfn + idx) << PAGE_SHIFT;
        }
        return PA_INVALID;
    };

    void pfree(uint64_t pa) {
        if (pa == PA_INVALID || (pa & (PAGE_SIZE - 1))) return;

        u64 pfn = pa >> PAGE_SHIFT;
        Guard g;

        Zone* z = zone_of(pfn);
        if (!z) return;
        if (pfn >= (z->meta_pa >> PAGE_SHIFT) && pfn < (z->meta_end >> PAGE_SHIFT)) return;
        
        u32 idx = u32(pfn - z->base_pfn);
        u8* m   = meta(*z);
        if (!(m[idx] & M_ALLOC)) return;

        u32 order = m[idx] & M_ORDER;
        m[idx] = 0;
        z->nfree += 1ull << order;
        free_block(*z, pfn, order);
    }

    u64 free_pages() {
        Guard g;
        u64 n = 0;
        for (u32 i = 0; i < g_nzones; ++i) n += g_zones[i].nfree;
        return n;
    }

    bool metadata_extent(u32 zone, u64 *pa, u64 *size) {
        if (zone >= g_nzones) return false;
        const Zone& z = g_zones[zone];
        if (pa)     *pa = z.meta_pa;
        if (size) *size = z.meta_end - z.meta_pa;
        return true;
    }
};

MOMI_NAMESPACE_END