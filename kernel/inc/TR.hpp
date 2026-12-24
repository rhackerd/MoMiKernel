// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "SI.hpp"
#include "font.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

constexpr u32 TR_BLACK  = 0x000000;
constexpr u32 TR_WHITE  = 0xFFFFFF;
constexpr u32 TR_GRAY   = 0xC0C0C0;
constexpr u32 TR_RED    = 0xFF5555;
constexpr u32 TR_GREEN  = 0x80FF80;
constexpr u32 TR_BLUE   = 0x55AAFF;
constexpr u32 TR_YELLOW = 0xFFDD55;

enum : u16 {
    TR_BOLD     = 1u << 0,
    TR_FAINT    = 1u << 1,
    TR_UNDERLINE= 1u << 2,
    TR_REVERSE  = 1u << 3,
    TR_STRIKE   = 1u << 4,
};

struct TR_Cell {
    u32 ch;
    u32 fg;
    u32 bg;
    u16 attrs;
    u16 pad;
};
static_assert(sizeof(TR_Cell) == 16, "TR_Cell layout change");

u32 TR_Cols(const SI_Entry* si);
u32 TR_Rows(const SI_Entry* si);

int TR_DrawCell(SI_Entry* si, u32 col, u32 row, const TR_Cell& cell);
int TR_DrawText(SI_Entry* si, u32 col, u32 row, const char* s, u32 fg, u32 bg, u16 attrs);
int TR_Fill(SI_Entry* si, u32 xrgb);
void TR_Emergency(const char* msg);

u32 TR_Pack(PixelFormat fmt, u32 xrgb);
constexpr u32 TR_RGB(u32 r, u32 g, u32 b) { return ((r & 0xFF) << 16) | ((g & 0xFF) << 8) | (b & 0xFF); }

int TR_Init_Vfs(SI_Entry* SI);

MOMI_NAMESPACE_END