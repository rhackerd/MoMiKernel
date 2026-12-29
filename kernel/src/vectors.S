// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

// EL1 exception vector table. Every entry builds a TrapFrame (see
// exceptions.hpp) on the current stack and calls exception_dispatch(kind, frame).
// If the handler returns, the frame is restored and we eret.

.equ FRAME_SIZE, 36 * 8     // x0-x30, elr, spsr, esr, far, kind

.macro VENTRY kind
    .balign 0x80
    sub     sp, sp, #FRAME_SIZE
    stp     x0, x1, [sp, #0]
    mov     x0, #\kind
    b       exc_common
.endm

.section ".text"
.balign 2048
.global exception_vectors
exception_vectors:
    VENTRY 0    // current EL, SP_EL0: sync
    VENTRY 1    //                      irq
    VENTRY 2    //                      fiq
    VENTRY 3    //                      serror
    VENTRY 4    // current EL, SP_ELx: sync
    VENTRY 5
    VENTRY 6
    VENTRY 7
    VENTRY 8    // lower EL, AArch64
    VENTRY 9
    VENTRY 10
    VENTRY 11
    VENTRY 12   // lower EL, AArch32
    VENTRY 13
    VENTRY 14
    VENTRY 15

exc_common:
    stp     x2,  x3,  [sp, #16]
    stp     x4,  x5,  [sp, #32]
    stp     x6,  x7,  [sp, #48]
    stp     x8,  x9,  [sp, #64]
    stp     x10, x11, [sp, #80]
    stp     x12, x13, [sp, #96]
    stp     x14, x15, [sp, #112]
    stp     x16, x17, [sp, #128]
    stp     x18, x19, [sp, #144]
    stp     x20, x21, [sp, #160]
    stp     x22, x23, [sp, #176]
    stp     x24, x25, [sp, #192]
    stp     x26, x27, [sp, #208]
    stp     x28, x29, [sp, #224]
    str     x30,      [sp, #240]

    mrs     x1, elr_el1
    mrs     x2, spsr_el1
    stp     x1, x2, [sp, #248]
    mrs     x1, esr_el1
    mrs     x2, far_el1
    stp     x1, x2, [sp, #264]
    str     x0,     [sp, #280]

    mov     x1, sp
    bl      exception_dispatch

exc_restore:
    ldp     x1, x2, [sp, #248]
    msr     elr_el1, x1
    msr     spsr_el1, x2

    ldp     x2,  x3,  [sp, #16]
    ldp     x4,  x5,  [sp, #32]
    ldp     x6,  x7,  [sp, #48]
    ldp     x8,  x9,  [sp, #64]
    ldp     x10, x11, [sp, #80]
    ldp     x12, x13, [sp, #96]
    ldp     x14, x15, [sp, #112]
    ldp     x16, x17, [sp, #128]
    ldp     x18, x19, [sp, #144]
    ldp     x20, x21, [sp, #160]
    ldp     x22, x23, [sp, #176]
    ldp     x24, x25, [sp, #192]
    ldp     x26, x27, [sp, #208]
    ldp     x28, x29, [sp, #224]
    ldr     x30,      [sp, #240]
    ldp     x0,  x1,  [sp, #0]
    add     sp, sp, #FRAME_SIZE
    eret

.global enter_frame
enter_frame:
    mov sp, x0
    b   exc_restore