// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

typedef unsigned long u64;

static inline long syscall3(u64 nr, u64 a, u64 b, u64 c) {
    register u64 x8 asm("x8") = nr;
    register u64 x0 asm("x0") = a;
    register u64 x1 asm("x1") = b;
    register u64 x2 asm("x2") = c;
    asm volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
    return (long)x0;
}

static inline u64 str_len(const char* s) {
    u64 n = 0;
    while (s[n]) n++;
    return n;
}

static inline long write(const void* buf, u64 len)      { return syscall3(1, (u64)buf, len, 0); }
static inline long read(long fd, void* buf, u64 len)    { return syscall3(2, fd, (u64)buf, len); }
static inline long open(const char* path)               { return syscall3(3, (u64)path, str_len(path), 0); }
static inline long close(long fd)                       { return syscall3(4, fd, 0, 0); }
static inline void print(const char* s)                 { write(s, str_len(s)); }