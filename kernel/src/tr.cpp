// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "TR.hpp"
#include "config.hpp"
#include "SI.hpp"
#include "font.hpp"
#include "types.hpp"
#include "vfs.hpp"
MOMI_NAMESPACE_BEGIN

namespace {

    constexpr u32 EMERG_FG = 0x00FFFFFF;
    constexpr u32 EMERG_BG = 0x00600000;

    struct Target {
        u8* base;
        u64 pitch;
        u32 bpp;
        u32 width, height;
        PixelFormat fmt;
    };

    bool target(const SI_Entry* si, Target& t) {
        if (!si || !si->bufVirt) return false;

        t.fmt   = si->info.format;
        t.bpp   = PixelFormat_Bpp(t.fmt);
        t.pitch = si->info.pitch;
        t.width = si->info.width;
        t.height= si->info.height;
        t.base  = static_cast<u8*>(si->bufVirt);

        if (t.bpp != 2 && t.bpp != 4)       return false;
        if (t.width == 0 || t.height == 0)  return false;

        if (reinterpret_cast<u64>(t.base) % t.bpp)  return false;
        if (t.pitch % t.bpp)                        return false;
        if (t.pitch < (u64)t.width * t.bpp)         return false;
        return true;
    };

    inline u32 chan(u32 c, u32 shift) { return (c >> shift) & 0xFF; }

    inline u32 blend(u32 fg, u32 bg, u32 a) {
        const u32 ia = 255 - a;
        const u32 r = (chan(fg, 16) * a + chan(bg, 16) * ia + 127) / 255;
        const u32 g = (chan(fg,  8) * a + chan(bg,  8) * ia + 127) / 255;
        const u32 b = (chan(fg,  0) * a + chan(bg,  0) * ia + 127) / 255;
        return (r << 16) | (g << 8) | b;
    };

    inline void store_row(u8* dst, u32 bpp, const u32* px, u32 n) {
        if (bpp == 4) {
            u32* p = reinterpret_cast<u32*>(dst);
            for (u32 i = 0; i < n; i++) p[i] = px[i];
        } else {
            u16* p = reinterpret_cast<u16*>(dst);
            for (u32 i = 0; i < n; i++) p[i] = static_cast<u16>(px[i]);
        }
    };

    void draw_cell(const Target& t, const TR_Font* font, u32 col, u32 row, u32 cp, u32 fg, u32 bg, u16 attrs) {
        if (attrs & TR_REVERSE) { const u32 x = fg; fg = bg; bg = x;}
        if (attrs & TR_BOLD)    fg = blend(fg, 0x00FFFFFF, 90);
        if (attrs & TR_FAINT)   fg = (fg >> 1) & 0x7F7F7F;

        const u32 cw = font->cellW, ch = font->cellH;
        const u8* glyph = TR_FontGlyph(font, cp);
        const u32 rowBytes = font->fmt == TR_FontFormat::Mono1 ? (cw + 7) / 8 : cw;

        const u32 pfg = TR_Pack(t.fmt, fg);
        const u32 pbg = TR_Pack(t.fmt, bg);

        u8* dst = t.base + (u64)row * ch * t.pitch + (u64)col * cw * t.bpp;

        for (u32 y = 0; y < ch; y++, dst += t.pitch) {
            u32 px[TR_MAX_CELL_W];
            const u8* g = glyph + (u64)y * rowBytes;

            if ((attrs & TR_UNDERLINE) && y == ch - 1) {
                for (u32 x = 0; x < cw; x++) px[x] = pfg;
            } else if((attrs & TR_STRIKE) && y == ch / 2) {
                for (u32 x = 0; x < cw; x++) px[x] = pfg;
            }else if(font->fmt == TR_FontFormat::Mono1) {
                u32 bits = 0;
                for (u32 b = 0; b < rowBytes; b++) bits = (bits << 8) | g[b];
                const u32 total = rowBytes * 8;
                for (u32 x = 0;x < cw; x++) {
                    px[x] = (bits >> (total - 1 - x)) & 1 ? pfg : pbg;
                }
            }else {
                for (u32 x = 0; x < cw; x++) {
                    u32 a = g[x];
                    if (a == 0) px[x] = pbg;
                    else if(a == 255)   px[x] = pfg;
                    else                px[x] = TR_Pack(t.fmt, blend(fg, bg, a));
                }
            }
            store_row(dst, t.bpp, px, cw);
        }
    };

    void fill_all(const Target& t, u32 xrgb) {
        const u32 p = TR_Pack(t.fmt, xrgb);
        for (u32 y = 0; y < t.height; y++) {
            u8* row = t.base + (u64)y * t.pitch;
            if (t.bpp == 4) {
                u32* d = reinterpret_cast<u32*>(row);
                for (u32 x = 0; x < t.width; x++) d[x] = p;
            }else {
                u16* d = reinterpret_cast<u16*>(row);
                for (u32 x = 0; x < t.width; x++) d[x] = static_cast<u16>(p);
            }
        }
    };

}

u32 TR_Pack(PixelFormat fmt, uint32_t c) {
    const u32 r = chan(c, 16), g = chan(c, 8), b = chan(c, 0);
    switch (fmt) {
        case PixelFormat::XRGB8888: return c & 0x00FFFFFF;
        case PixelFormat::ARGB8888: return 0xFF000000u | (c & 0x00FFFFFF);
        case PixelFormat::BGRX8888: return (b << 24) | (g << 16) | (r << 8);
        case PixelFormat::RGB565:   return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
        default:                    return 0;
    }
};

u32 TR_Cols(const SI_Entry* si) {
    Target t;
    return target(si, t) ? t.width / g_font8x16.cellW : 0;
};

u32 TR_Rows(const SI_Entry* si) {
    Target t;
    return target(si, t) ? t.height / g_font8x16.cellH : 0;
};

int TR_DrawCell(SI_Entry *si, uint32_t col, uint32_t row, const TR_Cell &c) {
    Target t;
    if (!target(si, t))     return E_INVAL; // can't align this
    if (si->owner)              return E_BUSY;

    const TR_Font* font = &g_font8x16;
    if (col >= t.width / font->cellW || row >= t.height / font->cellH) return E_INVAL;

    draw_cell(t, font, col, row, c.ch, c.fg, c.bg, c.attrs);
    return OK;
};

int TR_Fill(SI_Entry* si, u32 xrgb) {
    Target t;
    if (!target(si, t))     return E_INVAL;
    if (si->owner)          return E_BUSY;

    fill_all(t, xrgb);
    return OK;
};

void TR_Emergency(const char *msg) {
    const TR_Font* font = &g_emerg8x16;

    for (u32 id = 0; id < 16; id++) {
        SI_Entry* si = SI_Get(id);
        Target t;
        if (!target(si, t)) continue;

        fill_all(t, EMERG_BG);

        const u32 cols = t.width / font->cellW, rows = t.height / font->cellH;
        u32 col = 0, row = 0;

        for (const char* p = msg; p && *p && row < rows; p++) {
            const u8 c = static_cast<u8>(*p);
            if (c == '\r') continue;
            if (c == '\n') { col = 0; row++; continue; }
            if (col >= cols) { col = 0; row++; if (row >= rows) break; }

            draw_cell(t, font, col, row, c < 0x80 ? c : '?', EMERG_FG, EMERG_BG, 0);
            col++;
        }
    };
};

constexpr u32 REPLACEMENT_CP = 0xFFFD;

int TR_DrawText(SI_Entry* si, u32 col, u32 row, const char* s, u32 fg, u32 bg, u16 attrs) {
    if (!s) return E_INVAL;

    u32 n = 0;
    while (*s) {
        const u8 b = static_cast<u8>(*s++);
        u32 cp = REPLACEMENT_CP;

        if (b < 0x80) {
            cp = b;
        } else {
            u32 extra = 0, v = 0;
            if      (b >= 0xC2 && b <= 0xDF) { extra = 1; v = b & 0x1F; }
            else if ((b & 0xF0) == 0xE0)     { extra = 2; v = b & 0x0F; }
            else if (b >= 0xF0 && b <= 0xF4) { extra = 3; v = b & 0x07; }

            u32 got = 0;
            while (got < extra && (static_cast<u8>(*s) & 0xC0) == 0x80) {
                v = (v << 6) | (static_cast<u8>(*s) & 0x3F);
                s++; got++;
            }
            if (extra && got == extra && v >= 0x80 && v <= 0x10FFFF && !(v >= 0xD800 && v <= 0xDFFF))
                cp = v;
        }

        const int r = TR_DrawCell(si, col + n, row, TR_Cell{cp, fg, bg, attrs, 0});
        if (r != OK) return n ? static_cast<int>(n) : r;
        n++;
    }
    return static_cast<int>(n);
}

namespace {

    long tr_write(Node* n, u64 off, const void* buf, usize len) {
        return OK;
    }

    NodeOps g_tr_ops = {
        .write = tr_write
    };

}

int TR_Init_Vfs(SI_Entry *SI) {
    return OK;
}

MOMI_NAMESPACE_END