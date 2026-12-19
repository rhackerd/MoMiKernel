// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "SI.hpp"
#include "config.hpp"

MOMI_NAMESPACE_BEGIN

namespace Driver::RPI4B::FB {
    bool Init(u32 width = 1280, u32 height = 720);
    const char* Last_Error();
};

MOMI_NAMESPACE_END