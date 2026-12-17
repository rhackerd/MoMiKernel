// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"

MOMI_NAMESPACE_BEGIN

namespace Arch {

    // Layout must match vectors.S
    struct TrapFrame {
        u64 x[31];
        u64 elr, spsr;
        u64 esr, far;
        u64 kind;       // vector index 0..15
    };
    static_assert(sizeof(TrapFrame) == 36 * 8);

    // Point VBAR_EL1 at the vector table. The table's address is taken
    // PC-relative, so this installs the PA before the MMU is on and the
    // high VA when called from kmain_high.
    void install_vectors();
};

MOMI_NAMESPACE_END
