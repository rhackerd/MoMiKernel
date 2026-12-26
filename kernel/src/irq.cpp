// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "irq.hpp"
#include "config.hpp"
#include "klog.hpp"
#include "mm/table.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

const IrqChip* g_irq = nullptr;

MOMI_NAMESPACE_END