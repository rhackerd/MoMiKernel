// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "mm/mmu.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

class SpinLock {
    public:
        SpinLock() = default;
        SpinLock(const SpinLock&) = delete;
        SpinLock& operator=(const SpinLock&) = delete;
    public:
        u64 lock() {
            u64 daif;
            asm volatile("mrs %0, daif" : "=r"(daif));
            asm volatile("msr daifset, #2" ::: "memory");
            if (!g_mmu_enabled) return daif;
            while (__atomic_exchange_n(&m_locked, 1u, __ATOMIC_ACQUIRE)) {
                asm volatile("yield");
            }
            return daif;
        }
        void unlock(u64 daif) {
            if (g_mmu_enabled) __atomic_store_n(&m_locked, 0u, __ATOMIC_RELEASE);
            asm volatile("msr daif, %0" :: "r"(daif) : "memory");
        };
    private:
        u32 m_locked = 0;
};

class LockGuard {
    public:
        explicit LockGuard(SpinLock& l) : m_lock(l), m_daif(l.lock()) {}
        ~LockGuard() { m_lock.unlock(m_daif); }
        LockGuard(const LockGuard&) = delete;
        LockGuard& operator=(const LockGuard&) = delete;

    private:
        SpinLock& m_lock;
        u64 m_daif;
};

MOMI_NAMESPACE_END
