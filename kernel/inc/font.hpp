// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

struct TR_GlyphRange {
    u32 first, last;
    u32 index;
};;

enum class TR_FontFormat : u8 {
    Mono1,
    Cov8,
};

struct TR_Font {
    u8 cellW,       cellH;
    TR_FontFormat   fmt;
    u32             range_count;
    const TR_GlyphRange* ranges;
    const u8*       glyphs;
    u32             fallback;
};

constexpr u32 TR_MAX_CELL_W = 16;

inline u32 TR_FontGlyphBytes(const TR_Font* f) {
    return f->fmt == TR_FontFormat::Mono1 ? ((u32)(f->cellW + 7) / 8) * f->cellH : (u32)f->cellW * f->cellH;
};

inline const u8* TR_FontGlyph(const TR_Font* f, u32 cp) {
    u32 lo = 0, hi = f->range_count;
    while (lo < hi) {
        const u32 mid =         (lo + hi) / 2;
        const TR_GlyphRange&    r = f->ranges[mid];
        if (cp < r.first)       hi = mid;
        else if (cp > r.last)   lo = mid + 1;
        else return f->glyphs + (u64)(r.index + (cp - r.first)) * TR_FontGlyphBytes(f);
    }
    return f->glyphs + (u64)f->fallback * TR_FontGlyphBytes(f);
}

extern const TR_Font g_font8x16;
extern const TR_Font g_emerg8x16;

MOMI_NAMESPACE_END