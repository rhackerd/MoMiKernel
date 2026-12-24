// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

void _kprint(const char* text, usize len);
inline void kprint(const char* text) {
    _kprint(text, __builtin_strlen(text));
};
void set_kprint_fn(void (*kprint_fn)(const char* text, usize len));

MOMI_NAMESPACE_END