// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "mm/mmu.hpp"
#include "mm/allocator.hpp"
#include "mm/slab.hpp"
#include "config.hpp"
#include "types.hpp"

extern "C" void* memset(void* d, int c, usize n);

MOMI_NAMESPACE_BEGIN

namespace Memory {
    struct SlabFree { SlabFree* next; };

    struct SlabHdr {
        Cache*      cache;
        SlabFree*   free;
        u32         inuse;
        SlabHdr*    next;
        SlabHdr*    prev;
    };

    constexpr u64 HDR_SIZE = 64;
    static_assert(sizeof(SlabHdr) <= HDR_SIZE);

    namespace {
        u32 g_slab_lock;

        inline u64 lock() {
            u64 daif;
            asm volatile("mrs %0, daif" : "=r"(daif));
            asm volatile("msr daifset, #2" ::: "memory");
            while (__atomic_exchange_n(&g_slab_lock, 1u, __ATOMIC_ACQUIRE))
                asm volatile("yield");
            return daif;
        }

        inline void unlock(u64 daif) {
            __atomic_store_n(&g_slab_lock, 0u, __ATOMIC_RELEASE);
            asm volatile("msr daif, %0" :: "r"(daif) : "memory");
        }

        void list_add(Cache& c, SlabHdr* h) {
            h->prev = nullptr;
            h->next = c.partial;
            if (c.partial) c.partial->prev = h;
            c.partial = h;
        }

        void list_del(Cache& c, SlabHdr* h) {
            if (h->prev)    h->prev->next   = h->next;
            else            c.partial       = h->next;
            if (h->next)    h->next->prev   = h->prev;
            h->next = h->prev = nullptr;
        }

        SlabHdr* new_slab(Cache& c) {
            const u64 pa = palloc(0);
            if (pa == PA_INVALID) return nullptr;

            u8* base = static_cast<u8*>(phys_to_virt(pa));
            auto* h = reinterpret_cast<SlabHdr*>(base);
            h->cache    = &c;
            h->free     = nullptr;
            h->inuse    = 0;
            h->next     = h->prev = nullptr;

            for (u32 i = c.per_slab; i-- > 0; ) {
                auto* f = reinterpret_cast<SlabFree*>(base + HDR_SIZE + u64(i) * c.obj_size);
                f->next = h->free;
                h->free = f;
            }
            return h;
        }

        constexpr u32 K_CLASSES = 9;
        constexpr u32 K_SIZES[K_CLASSES] = {16, 32, 64, 128, 256, 512, 1024, 1344, 2016};
        Cache g_kcache[K_CLASSES];
    };

    bool cache_init(Cache &c, uint32_t obj_size) {
        if (obj_size < 16) obj_size = 16;
        obj_size = (obj_size + 15u) & ~15u;
        if (obj_size > PAGE_SIZE - HDR_SIZE) return false;

        c.obj_size = obj_size;
        c.per_slab = u32((PAGE_SIZE - HDR_SIZE) / obj_size);
        c.partial = nullptr;
        return true;
    }

    void* cache_alloc(Cache& c) {
        const u64 f = lock();
        SlabHdr* h = c.partial;
        if (!h) {
            h = new_slab(c);
            if (!h) { unlock(f); return nullptr; }
            list_add(c, h);
        }

        SlabFree* o = h->free;
        h->free = o->next;
        if (++h->inuse == c.per_slab) list_del(c, h);

        unlock(f);
        memset(o, 0, c.obj_size);
        return o;
    };

    void cache_free(void* p) {
        if (!p) return;

        auto*h=reinterpret_cast<SlabHdr*>(reinterpret_cast<u64>(p) & ~(PAGE_SIZE-1));
        Cache& c = *h->cache;

        const u64 f = lock();

        auto*o = static_cast<SlabFree*>(p);
        o->next = h->free;
        h->free = o;

        const bool was_full = (h->inuse == c.per_slab);
        --h->inuse;

        if (was_full) {
            list_add(c, h);
        } else if(h->inuse == 0 && (h->prev || h->next)) {
            list_del(c, h);
            unlock(f);
            pfree(virt_to_phys(h));
            return;
        }
        unlock(f);
    };

    bool kmalloc_init() {
        for (u32 i = 0; i < K_CLASSES; ++i) {
            if (!cache_init(g_kcache[i], K_SIZES[i])) return false;
        }
        return true;
    }

    void* kmalloc(usize size) {
        for (u32 i = 0; i < K_CLASSES; ++i) {
            if (size <= K_SIZES[i]) return cache_alloc(g_kcache[i]);
        }
        u32 order = 0;
        while (order < MAX_ORDER && (PAGE_SIZE << order) < size) ++order;
        const u64 pa = palloc(order);
        if (pa == PA_INVALID) return nullptr;
        void* p = phys_to_virt(pa);
        memset(p, 0, PAGE_SIZE << order);
        return p;
    }

    void kfree(void* p) {
        if (!p) return;
        if ((reinterpret_cast<u64>(p) & (PAGE_SIZE - 1)) == 0) pfree(virt_to_phys(p));
        else cache_free(p);
    }
};

MOMI_NAMESPACE_END