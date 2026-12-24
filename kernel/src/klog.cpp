// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "klog.hpp"
#include "config.hpp"
MOMI_NAMESPACE_BEGIN

namespace {
    static void (*g_kprint_fn)(const char* text, usize len);
};

void _kprint(const char *text, unsigned long len) {
    if (g_kprint_fn) {
        return g_kprint_fn(text, len);
    }
}

void set_kprint_fn(void (*kprint_fn)(const char* text, usize len)) {
    g_kprint_fn = kprint_fn;
}

MOMI_NAMESPACE_END