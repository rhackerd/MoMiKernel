// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "dtbvfs.hpp"
#include "config.hpp"
#include "mm/slab_typed.hpp"
#include "types.hpp"

#include "mmfinder.hpp"
#include "vfs.hpp"
#include "kvfs.hpp"

MOMI_NAMESPACE_BEGIN

namespace {

    struct DtbProp {
        const u8* val;
        u32 len;
    };

    constexpr u32 MAX_DEPTH = 16;
    Memory::ObjectCache<DtbProp> g_props;

    long dtb_read(Node* n, u64 off, void* buf, usize len) {
        const DtbProp* d = static_cast<const DtbProp*>(FS_Data(n));
        if (!d) return E_INVAL;
        if (off >= d->len) return 0;
        u64 count = d->len - off;
        if (count > len) count = len;
        __builtin_memcpy(buf, d->val + off, count);
        return static_cast<long>(count);
    }

    NodeOps g_dtbOps = { . read = dtb_read, .release = FS_Release };
    long name_len(const u8* s, const u8* end) {
        for (const u8* c = s; c < end; c++) if (*c == 0) return c - s;
        return -1;
    }
};

int dtb_to_vfs(const void* blob) {
    using namespace Util;
    const u8* fdt = static_cast<const u8*>(blob);
    if (be32(fdt) != FDT_MAGIC)     return E_INVAL;
    if (!g_props.init())            return E_NOSPC;

    const u8* p         = fdt + be32(fdt + 8);
    const u8* end       = p + be32(fdt + 36);
    const u8* strings   = fdt + be32(fdt + 12);
    const u8* str_end   = strings + be32(fdt + 32);
    
    Node* stack[MAX_DEPTH];
    u32 depth = 0;

    while (end - p >= 4) {
        const u32 token = be32(p);
        p += 4;
        switch (token) {
            case FDT_BEGIN_NODE: {
                const char* name = reinterpret_cast<const char*>(p);
                long n = name_len(p, end);
                if (n < 0 || depth >= MAX_DEPTH) return E_INVAL;
                p += align4(n + 1);

                Node* parent = depth ? stack[depth - 1] : get_sys_node();
                if (depth == 0) { name = "dtb"; n = 3; }

                Node* dir = nullptr;
                int r = parent->ops->create(parent, name, n , NodeType::Dir, &dir);
                if (r != OK) return r;
                stack[depth++] = dir;
                break;
            }
            case FDT_PROP: {
                if (depth == 0 || end - p < 8) return E_INVAL;
                const u32 len = be32(p);
                const u32 nameoff = be32(p + 4);
                p += 8;
                if (len > end - p || nameoff >= str_end - strings) return E_INVAL;

                const u8* name = strings + nameoff;
                const long n = name_len(name, str_end);
                if (n < 0) return E_INVAL;

                DtbProp* d = g_props.create();
                if (!d) return E_NOSPC;
                d->val = p;
                d->len = len;
                int r = FS_AddFile(stack[depth - 1], reinterpret_cast<const char*>(name), n, &g_dtbOps, d, nullptr);
                if (r != OK) { g_props.destroy(d); return r; }
                p += align4(len);
                break;
            }
            case FDT_END_NODE: {
                if (depth == 0) return E_INVAL;
                FS_Release(stack[--depth]);
                break;
            }
            case FDT_NOP:   break;
            case FDT_END:   return depth == 0 ? OK : E_INVAL;
            default:        return E_INVAL;
        }
    }

    return E_INVAL;
};

namespace {
    struct Place {
        Node* dir;
        const Place* parent;
    };
};

usize text_len(const char*s) {
    usize n = 0;
    while (s[n]) n++;
    return n;
}

long prop_read(Node* dir, const char* name, u64 off, void* buf, usize len) {
    Node* f = nullptr;
    int r = dir->ops->lookup(dir, name, text_len(name), NodeType::File, &f);
    if (r != OK) return r;
    long n = f->ops->read(f, off, buf, len);
    f->ops->release(f);
    return n;
}

u32 prop_u32(Node* dir, const char* name, u32 fallback) {
    u8 b[4];
    return prop_read(dir, name, 0, b, 4) == 4 ? Util::be32(b) : fallback;
}

bool prop_has(Node* dir, const char* name, const char* want) {
    char buf[256];
    const long n = prop_read(dir, name, 0, buf, sizeof(buf));
    const long w = text_len(want) + 1;
    for (long i = 0; i + w <= n;) {
        if (__builtin_memcmp(buf + i, want, w) == 0) return true;
        while (i < n && buf[i]) i++;
        i++;
    }
    return false;
};

bool enabled(Node* dir) {
    u8 b;
    if (prop_read(dir, "status", 0, &b, 1) < 0) return true;
    return prop_has(dir, "status", "okay") || prop_has(dir, "status", "ok");
};

bool to_cpu(const Place* bus, u64* addr) {
    for (; bus->parent; bus = bus->parent) {
        const u32 ac = prop_u32(bus->dir, "#address-cells", 2);
        const u32 sc = prop_u32(bus->dir, "#size-cells", 1);
        const u32 pc = prop_u32(bus->parent->dir, "#address-cells", 2);
        if (ac > 2 || sc > 2 || pc > 2) return false;

        u8 e[24];
        const long entry = (ac + pc + sc) * 4;
        long n = prop_read(bus->dir, "ranges", 0, e, entry);
        if (n < 0)  return false;
        if (n == 0) continue;

        bool found = false;
        for (u64 off = 0; n == entry; off += entry, n = prop_read(bus->dir, "ranges", off, e, entry)) {
            const u64 from = Util::read_cells(e, ac);
            const u64 to   = Util::read_cells(e + ac * 4, pc);
            const u64 size = Util::read_cells(e + (ac + pc) * 4, sc);
            if (*addr < from || *addr - from >= size) continue;
            *addr = *addr - from + to;
            found = true;
            break;
        }
        if (!found) return false;
    }
    return true;
}

bool find_in(const Place* here, const char* compatible, DtbDevice* out) {
    u64 cookie = 0;
    DirEntry de;
    while (here->dir->ops->readdir(here->dir, &cookie, &de) == OK) {
        if (de.type != NodeType::Dir) continue;

        Node* child = nullptr;
        if (here->dir->ops->lookup(here->dir, de.name, de.nameLen, NodeType::Dir, &child) != OK) continue;

        bool found = false;
        if (enabled(child)) {
            if (prop_has(child, "compatible", compatible)) {
                const u32 ac = prop_u32(here->dir, "#address-cells", 2);
                const u32 sc = prop_u32(here->dir, "#size-cells", 1);
                u8 reg[16];
                const long need = (ac + sc) * 4;
                if (ac <= 2 && sc <= 2 && need && prop_read(child, "reg", 0, reg, need) == need) {
                    out->addr = Util::read_cells(reg, ac);
                    out->size = Util::read_cells(reg + ac * 4, sc);
                    found = to_cpu(here, &out->addr);
                }
            }
            if (!found) {
                const Place place = { child, here };
                found = find_in(&place, compatible, out);
            }
        }
        child->ops->release(child);
        if (found) return true;
    }
    return false;
}

bool dtb_find(const char* compatible, DtbDevice* out) {
    Node* sys = get_sys_node();
    Node* dtb = nullptr;
    if (!sys || sys->ops->lookup(sys, "dtb", 3, NodeType::Dir, &dtb) != OK) return false;

    const Place root = { dtb, nullptr };
    const bool found = find_in(&root, compatible, out);
    dtb->ops->release(dtb);
    return found;
}

bool dtb_has(const char* name, usize len, const char* compatible) {
    Node* sys = get_sys_node();
    Node* dtb = nullptr;
    if (!sys || sys->ops->lookup(sys, "dtb", 3, NodeType::Dir, &dtb) != OK) return false;

    Node* dev = nullptr;
    bool found = false;
    if (dtb->ops->lookup(dtb, name, len, NodeType::Dir, &dev) == OK) {
        found = prop_has(dev, "compatible", compatible);
        dev->ops->release(dev);
    }
    dtb->ops->release(dtb);
    return found;
}

MOMI_NAMESPACE_END