// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

template <typename T, usize N>
    class RingBuffer {
    private:
        T buf[N];
        usize head = 0;
        usize tail = 0;
        usize count = 0;

    public:
        bool push(const T& v) {
            if (count == N) return false;
            buf[head] = v;
            head = (head + 1) % N;
            ++count;
            return true;
        };

        bool pop(T& out) {
            if (count == 0) return false;
            out = buf[tail];
            tail = (tail + 1) % N;
            --count;
            return true;
    };
};

MOMI_NAMESPACE_END