// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include "config.hpp"
#include "exceptions.hpp"
#include "mm/slab_typed.hpp"
#include "mm/table.hpp"
#include "types.hpp"
#include "vfs.hpp"
MOMI_NAMESPACE_BEGIN

// If something is for a process it will have a prefix of P (PPD for example)

struct ProgramTB { // Dedicated process TB(Terminal Buffer)
    
};

struct ProgramImage {
    const void* code; u64 code_size;
};

struct File {
    Node* node = nullptr;
    u64 off = 0;
};

constexpr usize MAX_FILES = 64;

extern Memory::ObjectCache<File> g_openFiles;

struct Process {
    const char* name = "?";
    u32 id = 0;
    u64 user_sp = 0;
    Memory::VMM* pvmm = nullptr; // as kvmm there is pvmm-ofc specific to a process
    Arch::TrapFrame* frame = nullptr;
    u64 stack_pa = 0;
    bool dead = false;
    Process* next = nullptr;

    File* files[MAX_FILES] = {};
};

extern Process* g_current;

File* create_file();
void  destroy_file(File* f);

[[noreturn]] void enter_process(Process&);
void init_scheduler(ProgramImage); // For now ignore, will make programs in vfs
int create_process(ProgramImage program, Process& out);
Process* create_kthread(void (*fn)());
Arch::TrapFrame* yield(Arch::TrapFrame* f);

bool map_user(Memory::VMM& vmm, u64 va, u64 size, const void* src, u64 src_size, const Memory::PageAttrs& attrs);
void free_user(Memory::VMM& vmm, u64 va, u64 size);

bool copy_from_user(Memory::VMM& vmm, void* dst, u64 va, u64 len);
bool copy_to_user(Memory::VMM& vmm, u64 va, const void* src, u64 len);

MOMI_NAMESPACE_END