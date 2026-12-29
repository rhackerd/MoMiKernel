// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "exceptions.hpp"
MOMI_NAMESPACE_BEGIN

void syscall(MoMi_Kernel::Arch::TrapFrame* f);

MOMI_NAMESPACE_END