// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

#include "syscall.hpp"
#include "config.hpp"
#include "klog.hpp"
#include "rootfs.hpp"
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

File* get_file(u64 fd) {
    return fd < MAX_FILES ? g_current->files[fd] : nullptr;
}

long sys_read(u64 fd, u64 va, u64 len) {
    File* f = get_file(fd);
    if (!f) return E_BADF;

    char buf[128];
    if (len > sizeof(buf)) len = sizeof(buf);
    const long n = f->node->ops->read(f->node, f->off, buf, len);
    if (n <= 0) return n;

    if (!copy_to_user(*g_current->pvmm, va, buf, n)) return E_FAULT;
    f->off += n;
    return n;
}

long sys_open(u64 path_va, u64 len) {
    char path[128];
    if (len == 0 || len > sizeof(path)) return E_INVAL;
    if (!copy_from_user(*g_current->pvmm, path, path_va, len)) return E_FAULT;

    u32 fd = 0;
    while (fd < MAX_FILES && g_current->files[fd]) fd++;
    if (fd == MAX_FILES) return E_MFILE;

    File* f = create_file();
    if (!f) return E_NOSPC;
    const int r = FS_Open(path, len, &f->node);
    if (r != OK) { destroy_file(f); return r; }

    g_current->files[fd] = f;
    return fd;
}

long sys_close(u64 fd) {
    File* f = get_file(fd);
    if (!f) return E_BADF;
    g_current->files[fd] = nullptr;
    f->node->ops->release(f->node);
    destroy_file(f);
    return OK;
}

void syscall(MoMi_Kernel::Arch::TrapFrame *f){
    switch (f->x[8]) {
        case 1:                                     // write(buf, len)
            f->x[0] = sys_write(f->x[0], f->x[1]);
            break;
        case 2:                                     // read(fd, buf, len)
            f->x[0] = sys_read(f->x[0], f->x[1], f->x[2]);
            break;
        case 3:                                     // open(path, len)
            f->x[0] = sys_open(f->x[0], f->x[1]);
            break;
        case 4:                                     // close(fd)
            f->x[0] = sys_close(f->x[0]);
            break;
        default:
            f->x[0] = ~0ull;
            kprint("Unknown syscall called\n\r");
            break;
    }
}
MOMI_NAMESPACE_END