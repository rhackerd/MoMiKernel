// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

// Global terms for aarch64 memory such as enums and such.

#pragma once

#include "config.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

namespace Memory {
    enum class Mairs : u8 {
        Dev_nGnRnE  = 0,
        Dev_nGnRE   = 1,
        Norm        = 2,
        Norm_NC     = 3,
        Norm_WT     = 4
    };

    enum class MemAttr : u8 {
        Dev_nGnRnE = 0x00,
        Dev_nGnRE  = 0x04,
        Dev_GRE    = 0x0C,
        Norm_NC    = 0x44,
        Norm_WT    = 0xBB,
        Norm_WB    = 0xFF
    };

    struct Mair {
        u64 value = 0;

        constexpr Mair& set(Mairs index, MemAttr attr) {
            const u64 shift = static_cast<u64>(index) * 8;
            value = (value & ~(static_cast<u64>(0xFF) << shift))
                    | (static_cast<u64>(attr) << shift);
            return *this;
        }

        static constexpr Mair standard() {
            Mair m;
            m.set(Mairs::Dev_nGnRnE, MemAttr::Dev_nGnRnE)
             .set(Mairs::Dev_nGnRE,  MemAttr::Dev_nGnRE)
             .set(Mairs::Norm,       MemAttr::Norm_WB)
             .set(Mairs::Norm_NC,    MemAttr::Norm_NC)
             .set(Mairs::Norm_WT,    MemAttr::Norm_WT);
            return m;
        }
    };

    enum class CacheAttr : u8 {
        NonCacheable    = 0,
        WriteBackWA     = 1,
        WriteThrough    = 2,
        WriteBackNoWA   = 3
    };

    enum class Shareability : u8 {
        None    = 0,
        Outer   = 2,
        Inner   = 3
    };

    enum class PhysSize : u8 {
        Bits32 = 0, Bits36 = 1, Bits40 = 2, Bits42 = 3,
        Bits44 = 4, Bits48 = 5, Bits52 = 6
    };

    struct Tcr {
        u64 value = 0;

        constexpr Tcr& t0sz(u8 bits)  { return field(0,  6, bits); }
        constexpr Tcr& t1sz(u8 bits)  { return field(16, 6, bits); }
        constexpr Tcr& epd0(bool off) { return field(7,  1, off); }
        constexpr Tcr& epd1(bool off) { return field(23, 1, off); }
        constexpr Tcr& tbi0(bool on)  { return field(37, 1, on); }
        constexpr Tcr& tbi1(bool on)  { return field(38, 1, on); }
        constexpr Tcr& ips(PhysSize s){ return field(32, 3, static_cast<u64>(s)); }

        constexpr Tcr& walk0(CacheAttr inner, CacheAttr outer, Shareability sh) {
            return field(8,  2, static_cast<u64>(inner))
                  .field(10, 2, static_cast<u64>(outer))
                  .field(12, 2, static_cast<u64>(sh));
        }
        constexpr Tcr& walk1(CacheAttr inner, CacheAttr outer, Shareability sh) {
            return field(24, 2, static_cast<u64>(inner))
                  .field(26, 2, static_cast<u64>(outer))
                  .field(28, 2, static_cast<u64>(sh));
        }

        constexpr Tcr& granule_4k() {
            return field(14, 2, 0b00).field(30, 2, 0b10);
        }

        static constexpr Tcr standard_4k(u8 va_bits, PhysSize ips_size) {
            Tcr t;
            const u8 sz = static_cast<u8>(64 - va_bits);
            t.t0sz(sz).t1sz(sz)
                .granule_4k()
                .walk0(CacheAttr::WriteBackWA, CacheAttr::WriteBackWA, Shareability::Inner)
                .walk1(CacheAttr::WriteBackWA, CacheAttr::WriteBackWA, Shareability::Inner)
                .ips(ips_size);
            return t;
        } 

        static constexpr Tcr standard_4k_48bit(PhysSize ips) { return standard_4k(48, ips);}
        static constexpr Tcr standard_4k_39bit(PhysSize ips) { return standard_4k(39, ips);}

    private:
        constexpr Tcr& field(u64 shift, u64 width, u64 v) {
            const u64 mask = ((static_cast<u64>(1) << width) - 1) << shift;
            value = (value & ~mask) | ((v << shift) & mask);
            return *this;
        }
    };

    enum class Access : u8 {
        KernelRW = 0,
        UserRW   = 1,
        KernelRO = 2,
        UserRO   = 3
    };

    struct PageAttrs {
        Mairs        attr   = Mairs::Norm;
        Access       access = Access::KernelRW;
        Shareability sh     = Shareability::Inner;
        bool         uxn    = true;
        bool         pxn    = true;
        bool         global = true;
    };

    struct Pte {
        u64 raw = 0;

        static constexpr u64 ADDR_MASK = 0x0000FFFFFFFFF000;

        constexpr Pte() = default;
        constexpr explicit Pte(u64 r) : raw(r) {}

        constexpr bool valid() const { return (raw & 1) != 0; }

        static constexpr Pte table(u64 next_table_pa) {
            return Pte((next_table_pa & ADDR_MASK) | 0b11);
        }

        static constexpr Pte block(u64 pa, const PageAttrs& a, u64 block_size) {
            // assert((pa & (block_size - 1)) == 0);
            return Pte(leaf(pa & ~(block_size - 1), a, 0b01));
        }

        static constexpr Pte page(u64 pa, const PageAttrs& a) {
            return Pte(leaf(pa, a, 0b11));
        }

    private:
        static constexpr u64 leaf(u64 pa, const PageAttrs& a, u64 type) {
            u64 v = (pa & ADDR_MASK) | type;
            v |= static_cast<u64>(a.attr)   << 2;
            v |= static_cast<u64>(a.access) << 6;
            v |= static_cast<u64>(a.sh)     << 8;
            v |= static_cast<u64>(1)        << 10;
            if (!a.global) v |= static_cast<u64>(1) << 11;
            if (a.pxn)     v |= static_cast<u64>(1) << 53;
            if (a.uxn)     v |= static_cast<u64>(1) << 54;
            return v;
        }
    };

    struct alignas(4096) PageTable {
        Pte entries[512];
    };
    static_assert(sizeof(PageTable) == 4096);

    constexpr u64 va_index(u64 va, u8 level) {
        return (va >> (12 + 9 * (3 - level))) & 0x1FF;
    }

};

MOMI_NAMESPACE_END