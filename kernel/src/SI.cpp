// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "SI.hpp"
#include "config.hpp"
#include "mm/slab_typed.hpp"
#include "spinlock.hpp"
#include "types.hpp"
#include "vfs.hpp"
#include "kvfs.hpp"
#include "rootfs.hpp"

MOMI_NAMESPACE_BEGIN

namespace {
    Memory::ObjectCache<SI_Entry> g_cache;
    bool        g_ready     = false;
    SI_Entry*   g_head      = nullptr;
    u32         g_nextId    = 0;

    SpinLock g_si_lock;

    SI_Ops      g_defaultOps;

    bool validate(const SI_Entry* si) {
        const SI_Info& i = si->info;

        if (i.format == PixelFormat::Unknown) return false;
        if (i.width == 0 || i.height == 0)    return false;

        const u64 bpp = PixelFormat_Bpp(i.format);
        if (i.pitch < (u64)i.width * bpp)     return false;
        if (i.bufSize < (u64)i.pitch * i.height) return false;

        if (si->modeCount != 0) {
            if (!si->modes)                    return false;
            if (si->currentMode >= si->modeCount) return false;
        }
        return true;
    }



    long si_read(Node*n, u64 off, void* buf, usize len) {
        const SI_Entry* si = static_cast<const SI_Entry*>(FS_Data(n));
        if (!si) return E_INVAL;

        constexpr u64 total = sizeof(SI_Info);
        if (off >= total) return 0;

        u64 n_bytes = total - off;
        if (n_bytes > len) n_bytes = len;

        __builtin_memcpy(buf, reinterpret_cast<const u8*>(&si->info) + off, n_bytes);
        return (long)n_bytes;
    }

    NodeOps g_siOps = { .read = si_read, .release = FS_Release };

    usize make_name(char* out, u32 id) {
        out[0] = 'S'; out[1] = 'I';
        char tmp[10]; usize t = 0;
        do { tmp[t++] = char('0' + id % 10); id /= 10; } while (id);
        usize len = 2;
        while (t) out[len++] = tmp[--t];
        out[len] = 0;
        return len; 
    };
};

bool SI_Init() {
    if (g_ready) return true;
    g_ready = g_cache.init();
    return g_ready;
}

SI_Entry* SI_Alloc() {
    return g_ready ? g_cache.create() : nullptr;
}

void SI_Free(SI_Entry *si) {
    if (si) g_cache.destroy(si);
}

int SI_Add(SI_Entry *si) {
    LockGuard g(g_si_lock);
    if (!si)            return E_INVAL;
    if (!validate(si))  return E_INVAL;

    for (SI_Entry* e = g_head; e; e = e->next) {
        if (e == si) return E_EXIST;
    }

    if (!si->ops) si->ops = &g_defaultOps;
    if (!si->ops->present)  si ->ops->present   = si_nop_present;
    if (!si->ops->setMode)  si->ops->setMode    = si_nop_setMode;
    if (!si->ops->blank)    si->ops->blank      = si_nop_blank;

    Node* dev = get_dev_node();
    if (!dev) return E_NOENT;

    si->info.size       = sizeof(SI_Info);
    si->info.screenId   = g_nextId;
    si->mapped          = false;

    char name[16];
    usize nlen = make_name(name, si->info.screenId);

    int r = FS_AddFile(dev, name, nlen, &g_siOps, si, nullptr);
    if (r != OK) return r;
    
    g_nextId++;
    si->next    = g_head;
    g_head      = si;
    return OK;        
}

int SI_Remove(SI_Entry* si) {
    return E_NOSYS;
}

SI_Entry* SI_Get(u32 id) {
    LockGuard g(g_si_lock);
    for (SI_Entry* e = g_head; e; e = e->next) {
        if (e->info.screenId == id) return e;
    }
    return nullptr;
}

u32 SI_Count() {
    LockGuard g(g_si_lock);
    u32 n = 0;
    for (SI_Entry* e = g_head; e; e = e->next) n++;
    return n;
}

int SI_Claim(SI_Entry *si, void *owner) {
    if (!si || !owner) return E_INVAL;

    void *expected  = nullptr;
    if (__atomic_compare_exchange_n(&si->owner, &expected, owner, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return OK;
    return expected == owner ? OK : E_BUSY;
}

int SI_Release(SI_Entry* si, void* owner) {
    if (!si || !owner) return E_INVAL;

    void* expected = owner;
    if (__atomic_compare_exchange_n(&si->owner, &expected, nullptr, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return OK;

    return E_INVAL;
}

MOMI_NAMESPACE_END