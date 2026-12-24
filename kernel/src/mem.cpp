// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "types.hpp"

extern "C" {
    __attribute__((no_builtin("memcpy")))
    void* memcpy(void* d, const void* s, usize n) {
        auto* dp = (u8*)d; auto* sp = (const u8*)s;
        while (n--) *dp++ = *sp++;
        return d;
    }

    __attribute__((no_builtin("memset")))
    void* memset(void* d, int c, usize n) {
        auto* dp = (u8*)d;
        while (n--) *dp++ = (u8)c;
        return d;
    }

    __attribute__((no_builtin("memmove")))
    void* memmove(void* d, const void* s, usize n) {
        auto* dp = (u8*)d; auto* sp = (const u8*)s;
        if (dp < sp) while (n--) *dp++ = *sp++;
        else { dp += n; sp += n; while (n--) *--dp = *--sp; }
        return d;
    }

    __attribute__((no_builtin("memcmp")))
    int memcmp(const void* a, const void* b, usize n) {
        auto* x = (const u8*)a; auto* y = (const u8*)b;
        for (; n; --n, ++x, ++y) if (*x != *y) return *x - *y;
        return 0;
    }

    __attribute__((no_builtin("strlen")))
    usize strlen(const char* s) {
        usize n = 0;
        while (s[n]) n++;
        return n;
    }
}