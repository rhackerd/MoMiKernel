// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

// Finds the memory size from the 

#include "config.hpp"
#include "types.hpp"

MOMI_NAMESPACE_BEGIN
namespace Util {

    #define FDT_MAGIC       0xD00DFEED
    #define FDT_BEGIN_NODE  1
    #define FDT_END_NODE    2
    #define FDT_PROP        3
    #define FDT_NOP         4
    #define FDT_END         9

    #define FDT_MAX_RANGES  16


    struct fdt_range { u64 base, size;}; 

    struct fdt_mem_info {
        fdt_range   mem[FDT_MAX_RANGES]; // usable ram;
        u32         mem_count;
        u64         mem_total;

        fdt_range   rsv[FDT_MAX_RANGES];
        u32         rsv_count;
    };

    enum Result {
        FDT_OK          = 0,
        FDT_ERR_MAGIC   = -1,
        FDT_ERR_VERSION = -2,
        FDT_ERR_BOUNDS  = -3,
        FDT_ERR_TOKEN   = -4,
        FDT_ERR_CELLS   = -5,
        FDT_ERR_FULL    = -6,
    };

    static inline u32 be32(const u8*p) {
        return  ((u32)p[0] << 24)   | ((u32)p[1] << 16) |
                ((u32)p[2] << 8)    | (u32)p[3];
    }

    static inline u64 be64(const u8*p) {
        return ((u64)be32(p) << 32) | be32(p + 4);
    }

    static inline u64 read_cells(const u8* p, u32 cells) {
        u64 v = 0;
        for (u32 i = 0; i < cells; i++)
            v = (v << 32) | be32(p + 4 * i);
        return v;
    }

    static int str_eq(const char*a, const char*b) {
        while (*a && *a == *b) {a++; b++; }
        return *a == *b;
    }

    static int is_memory_name(const char*n) {
        const char*m = "memory";
        while (*m && *n == *m) {n++; m++; }
        return *m == '\0' && (*n == '\0' || *n == '@');
    }

    static inline u32 align4(u32 x) { return (x + 3u) & ~3u; }

    // append every (base, size) pair of a reg property to arr
    static int add_reg(fdt_range* arr, u32* count, u64* total,
                       const u8*reg, u32 len, u32 ac, u32 sc) {
        u32 entry = (ac + sc) * 4;
        if (entry == 0)
            return FDT_ERR_CELLS;

        for (u32 off = 0; off + entry <= len; off += entry) {
            u64 base = read_cells(reg+off, ac);
            u64 size = read_cells(reg+off+ac * 4, sc);
            if (size == 0) continue;
            if (*count >= FDT_MAX_RANGES) return FDT_ERR_FULL;
            arr[(*count)++] = (fdt_range) { base, size };
            if (total) *total += size;
        }
        return FDT_OK;
    }

    inline int fdt_scan_memory(const void *blob, struct fdt_mem_info*out) {
        const u8* fdt = static_cast<const u8*>(blob);

        out->mem_count = out->rsv_count = 0;
        out->mem_total = 0;

        if (be32(fdt + 0) != FDT_MAGIC) return FDT_ERR_MAGIC;
        u32 total_size = be32(fdt + 4);
        u32 off_struct = be32(fdt + 8);
        u32 off_strings= be32(fdt + 12);
        u32 off_rsvmap = be32(fdt + 16);
        u32 version    = be32(fdt + 20);
        if (version<17) return FDT_ERR_VERSION;
        u32 size_strings = be32(fdt+32);
        u32 size_structs = be32(fdt + 36);

        if (off_struct + size_structs > total_size ||
            off_strings + size_strings > total_size ||
            off_rsvmap + 16 > total_size)
            return FDT_ERR_BOUNDS;
        for (const u8*r = fdt + off_rsvmap; r+16 <= fdt + off_struct; r+=16) {
            u64 addr = be64(r), size = be64(r+8);
            if (addr == 0 && size == 0) break;
            if (out->rsv_count >= FDT_MAX_RANGES) return FDT_ERR_FULL;
            out->rsv[out->rsv_count++] = (fdt_range){ addr, size };
        }

        const u8*p = fdt + off_struct;
        const u8*end = p + size_structs;
        const char * strings = (const char*)fdt + off_strings;

        u32 ac = 2, sc = 1;
        int depth = 0;
        int node_is_mem = 0;
        
        const u8* reg = nullptr;
        u32 reg_len = 0;

        // /reserved-memory children with a reg are carved out of usable RAM.
        // Dynamic ones (size + alloc-ranges only, e.g. CMA) have no reg and are skipped.
        int in_resmem = 0;
        u32 rac = 2, rsc = 1;
        const u8* rreg = nullptr;
        u32 rreg_len = 0;


        while (p + 4 <= end) {
            u32 tok = be32(p);
            p += 4;

            switch (tok) {
                case FDT_BEGIN_NODE: {
                    const char* name = (const char*)p;
                    u32 n = 0;
                    while (p+n < end && name[n]) n++;
                    if (p + n >= end) return FDT_ERR_BOUNDS;
                    p += align4(n + 1);

                    depth++;
                    if (depth == 2) {
                        node_is_mem = is_memory_name(name);
                        reg = nullptr;
                        reg_len = 0;
                        in_resmem = str_eq(name, "reserved-memory");
                        rac = ac; rsc = sc;
                    } else if (depth == 3 && in_resmem) {
                        rreg = nullptr;
                        rreg_len = 0;
                    }
                    break;
                }
                case FDT_END_NODE: {
                    if (depth == 2 && node_is_mem && reg) {
                        int err = add_reg(out->mem, &out->mem_count, &out->mem_total,
                                          reg, reg_len, ac, sc);
                        if (err) return err;
                    }
                    if (depth == 3 && in_resmem && rreg) {
                        int err = add_reg(out->rsv, &out->rsv_count, nullptr,
                                          rreg, rreg_len, rac, rsc);
                        if (err) return err;
                    }
                    if (depth == 2) { node_is_mem = 0; in_resmem = 0; }
                    if (--depth == 0) return FDT_OK;
                    break;
                }
                case FDT_PROP: {
                    if (p + 8 > end) return FDT_ERR_BOUNDS;
                    u32 len = be32(p);
                    u32 nameoff = be32(p + 4);
                    const u8*val = p + 8;
                    p = val + align4(len);
                    if (p > end || nameoff >= size_strings) return FDT_ERR_BOUNDS;
                    const char*pname = strings + nameoff;
                    if (depth == 1) {
                        if (str_eq(pname, "#address-cells") && len == 4) ac = be32(val);
                        else if(str_eq(pname, "#size-cells") && len == 4) sc = be32(val);
                        if (ac > 2 || sc > 2) return FDT_ERR_CELLS;
                    } else if (depth == 2 && in_resmem) {
                        if (str_eq(pname, "#address-cells") && len == 4) rac = be32(val);
                        else if (str_eq(pname, "#size-cells") && len == 4) rsc = be32(val);
                        if (rac > 2 || rsc > 2) return FDT_ERR_CELLS;
                    } else if (depth == 3 && in_resmem) {
                        if (str_eq(pname, "reg")) { rreg = val; rreg_len = len; }
                    }else if (depth == 2) {
                        if (str_eq(pname, "device_type") && len >= 7 && str_eq((const char*)val, "memory")) node_is_mem = 1;
                        else if(str_eq(pname, "reg")) { reg = val; reg_len = len;}
                    }
                    break;
                }
                case FDT_NOP:
                    break;
                case FDT_END:
                    return FDT_OK;
                default:
                    return FDT_ERR_TOKEN;
            }
        }
        return FDT_ERR_BOUNDS;
    }
};

MOMI_NAMESPACE_END