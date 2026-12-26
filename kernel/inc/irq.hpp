// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

struct IrqChip {
    bool (*init)();
    void (*enable)(u32 intid, void (*interrupt)(u64 id));
    void (*disable)(u32 intid);
    void (*handle)();
};

using IrqHandler = void (*)(void* arg);

extern const IrqChip* g_irq;

MOMI_NAMESPACE_END