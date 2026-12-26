// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

namespace Driver::GICV3 {
    bool init_D_high();
    void enable(u32 id, void (*interrupt)(u64 id));
    void disable(u32 id);
};

MOMI_NAMESPACE_END