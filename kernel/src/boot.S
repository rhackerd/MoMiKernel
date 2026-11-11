// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

.equ STACK_SIZE, 0x4000 // 16 KiB per core

.section ".text.boot"
.global _start

_start:
    mov     x20, x0 // DTB

    // drop from EL2 to EL1
    mrs     x0, CurrentEL
    lsr     x0, x0, #2
    cmp     x0, #2
    bne     .Lel1_entry                 // already in EL1

    mrs     x0, hcr_el2
    orr     x0, x0, #(1 << 31)
    msr     hcr_el2, x0

    mov     x0, #0x3C5
    msr     spsr_el2, x0

    adr     x0, .Lel1_entry
    msr     elr_el2, x0
    eret

.Lel1_entry:
    // disable MMU and caches off
    mrs     x0, sctlr_el1
    bic     x0, x0, #(1 << 0)           // M
    bic     x0, x0, #(1 << 2)           // C
    bic     x0, x0, #(1 << 12)          // I
    msr     sctlr_el1, x0
    isb

    mov     x0, #(3 << 20)
    msr     cpacr_el1, x0
    isb

    tlbi    vmalle1
    ic      iallu
    dsb     sy
    isb

    // per-core stack stack_top - core_id * STACK_SIZE
    mrs     x0, mpidr_el1
    and     x0, x0, #0xFF               // core id

    adrp    x1, stack_top               // physical address
    add     x1, x1, :lo12:stack_top
    mov     x2, #STACK_SIZE
    msub    x1, x0, x2, x1              // = stack_top - core * STACK_SIZE
    and     x1, x1, #~0xF
    mov     sp, x1

    cbnz    x0, .Lsecondary_boot

    // clear bss only for core 0
    adrp    x0, __bss_start
    add     x0, x0, :lo12:__bss_start
    adrp    x1, __bss_end
    add     x1, x1, :lo12:__bss_end
1:
    cmp     x0, x1
    b.hs    2f
    str     xzr, [x0], #8
    b       1b
2:
    mov     x0, x20                     // dtb phys address
    bl      kmain
    b       .Lhalt

.Lsecondary_boot:
    bl      sstart

.Lhalt:
    wfe
    b       .Lhalt

.Lpark:
    wfe
    adrp    x1, spin_address
    add     x1, x1, :lo12:spin_address
    ldr     x1, [x1]
    cbz     x1, .Lpark
    br      x1

.section ".text"
.global enter_high
enter_high:
    adr     x1, enter_high
    ldr     x2, =enter_high
    sub     x2, x2, x1

    add     sp, sp, x2
    mov     x29, xzr
    mov     x30, xzr

    ldr     x1, =kmain_high
    br      x1

    .ltorg