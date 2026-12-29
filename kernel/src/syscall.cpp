// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "syscall.hpp"
#include "config.hpp"
#include "klog.hpp"
#include "scheduler.hpp"
MOMI_NAMESPACE_BEGIN

u64 sys_write(u64 va, u64 len) {
    char buf[128];
    u64 done = 0;
    while (done < len) {
        u64 n = len - done;
        if (n > sizeof(buf) - 1) n = sizeof(buf) - 1;
        if (!copy_from_user(*g_current->pvmm, buf, va + done, n)) return ~0ull;
        buf[n] = 0;
        kprint(buf);
        done += n;
    }
    return done;
}

void syscall(MoMi_Kernel::Arch::TrapFrame *f){
    switch (f->x[8]) {
        case 1:
            f->x[0] = sys_write(f->x[0], f->x[1]);
            break;
        default:
            f->x[0] = ~0ull;
            kprint("Unknown syscall called\n\r");
            break;
    }
}
MOMI_NAMESPACE_END