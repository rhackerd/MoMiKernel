// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"
#include "vfs.hpp"
MOMI_NAMESPACE_BEGIN

struct TR_Entry;

// Mainly a helper for drivers, so they just say SI_add instead of doing all the works this does themselfs
struct SI_Entry;

struct SI_Rect { u32 x, y, w, h; };


enum class PixelFormat : u8 {
    Unknown,
    XRGB8888,
    ARGB8888,
    RGB565,
    BGRX8888
};

struct SI_Mode_Desc {
    u32 width, height;
    u32 refreshRate;
};

inline int  si_nop_present(SI_Entry*, const SI_Rect*) { return E_NOSYS; }
inline int  si_nop_setMode(SI_Entry*, u32)            { return E_NOSYS; }
inline int  si_nop_blank  (SI_Entry*, bool)           { return E_NOSYS; }

struct SI_Ops {
    int (*present)(SI_Entry*, const SI_Rect*) = si_nop_present;
    int (*setMode)(SI_Entry*, u32 modeIndex)  = si_nop_setMode;
    int (*blank)  (SI_Entry*, bool on)        = si_nop_blank;
};

struct SI_Info {
    u32 size;
    u32 screenId;
    u32 width, height;
    u32 pitch;
    PixelFormat format;
    u8  reserved[3];
    u64 bufSize;
};
static_assert(sizeof(SI_Info) == 32, "SI_Info Layout change");

struct SI_Entry {
    SI_Info info;
    u64 bufPhys = 0;
    void* bufVirt = nullptr;
    bool mapped = false;
    const SI_Mode_Desc* modes = nullptr;
    u32 modeCount = 0, currentMode = 0;
    SI_Ops* ops = nullptr;
    SI_Entry* next = nullptr;

    void* owner     = nullptr;

    TR_Entry* entry;
};

constexpr u32 PixelFormat_Bpp(PixelFormat f) {
    switch (f) {
        case MoMi_Kernel::PixelFormat::RGB565: return 2;
        case MoMi_Kernel::PixelFormat::Unknown: return 0;
        default: return 4;
    }
}

bool        SI_Init();
SI_Entry*   SI_Alloc();
void        SI_Free(SI_Entry* si);
int         SI_Add(SI_Entry* si);

int         SI_Claim(SI_Entry* si, void* owner);
int         SI_Release(SI_Entry* si, void* owner);

int         SI_Remove(SI_Entry* si);
SI_Entry*   SI_Get(u32 id);
u32         SI_Count();

MOMI_NAMESPACE_END