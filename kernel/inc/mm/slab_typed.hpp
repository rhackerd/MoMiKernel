// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once
#include "mm/slab.hpp"
#include "mm/allocator.hpp"


#ifndef MOMI_PLACEMENT_NEW
#define MOMI_PLACEMENT_NEW
    inline void* operator new(decltype(sizeof(0)), void* p) noexcept { return p; }
#endif

namespace MoMi_Kernel::Memory {

    template <typename T>
    class ObjectCache {
        static_assert(sizeof(T) <= PAGE_SIZE - 64, "object too big for a one-page slab");
        static_assert(alignof(T) <= 16, "slab objects are only 16-byte aligned");

    public:
        bool init() { return cache_init(m_cache, sizeof(T)); }

        // Allocates and constructs a T (zeroed memory first, then constructor).
        template <typename... Args>
        T* create(Args&&... args) {
            void* p = cache_alloc(m_cache);
            if (!p) return nullptr;
            return new (p) T(static_cast<Args&&>(args)...);
        }

        // Runs the destructor and returns the memory.
        void destroy(T* obj) {
            if (!obj) return;
            obj->~T();
            cache_free(obj);
        }

    private:
        Cache m_cache{};
    };

    // kmalloc-backed new/delete for small types (<= 1024 bytes).
    template <typename T, typename... Args>
    T* knew(Args&&... args) {
        void* p = kmalloc(sizeof(T));
        return p ? new (p) T(static_cast<Args&&>(args)...) : nullptr;
    }

    template <typename T>
    void kdelete(T* obj) {
        if (!obj) return;
        obj->~T();
        kfree(obj);
    }

} // namespace MoMi_Kernel::Memory