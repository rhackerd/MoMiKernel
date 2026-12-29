// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "exceptions.hpp"
#include "mm/table.hpp"
#include "types.hpp"
MOMI_NAMESPACE_BEGIN

struct ProgramImage {
    const void* code; u64 code_size;
};


struct Process {
    u64 user_sp = 0;
    Memory::VMM* pvmm = nullptr; // as kvmm there is pvmm-ofc specific to a process
    Arch::TrapFrame frame;
};

extern Process* g_current;

[[noreturn]] void enter_process(Process&);
void init_scheduler(ProgramImage); // For now ignore, will make programs in vfs
int create_process(ProgramImage program, Process& out);

bool map_user(Memory::VMM& vmm, u64 va, u64 size, const void* src, u64 src_size, const Memory::PageAttrs& attrs);
void free_user(Memory::VMM& vmm, u64 va, u64 size);

bool copy_from_user(Memory::VMM& vmm, void* dst, u64 va, u64 len);

MOMI_NAMESPACE_END