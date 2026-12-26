// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

.equ STACK_SIZE, 0x4000 // 16 KiB per core

// SCTLR_EL1 with only the ARMv8.0 RES1 bits (29,28,23,22,20,11) set:
// MMU off, caches off, little-endian, no alignment check, no WXN
.equ SCTLR_EL1_BASE_LO, 0x0800
.equ SCTLR_EL1_BASE_HI, 0x30D0

.section ".text.boot"
.global _start

_start:
    b       .Lentry
    .long   0
    .quad   0
    .quad   KIMAGE_MEM_SIZE
    .quad   0xA
    .quad   0, 0, 0
    .ascii  "ARM\x64"
    .long   0

.balign 8
.Lload_base: .quad KIMAGE_LOAD_BASE
.Lfile_size: .quad KIMAGE_FILE_SIZE

.Lentry:
    mov     x20, x0 // DTB

    adr     x1, _start
    ldr     x2, .Lload_base
    cmp     x1, x2
    b.eq    .Lin_place
    ldr     x3, .Lfile_size
    add     x3, x2, x3
    mov     x4, x2
.Lcopy:
    ldp     x5, x6, [x1], #16
    stp     x5, x6, [x4], #16
    cmp     x4, x3
    b.lo    .Lcopy
    dsb     sy
    ic      iallu
    dsb     sy
    isb
    br      x2
.Lin_place:

    // drop from EL2 to EL1
    mrs     x0, CurrentEL
    lsr     x0, x0, #2
    cmp     x0, #2
    bne     .Lel1_entry                 // already in EL1

    // write known values instead of trusting what firmware left behind
    mov     x0, #(1 << 31)              // HCR_EL2.RW: EL1 is AArch64, nothing trapped
    msr     hcr_el2, x0

    mrs     x0, id_aa64pfr0_el1
    ubfx    x0, x0, #24, #4
    cbz     x0, 1f
    mrs     x0, S3_4_C12_C9_5
    orr     x0, x0, #1
    orr     x0, x0, #8
    msr     S3_4_C12_C9_5, x0
    isb
1:

    mov     x0, #3                      // CNTHCTL_EL2.EL1PCTEN|EL1PCEN: EL1 timer access
    msr     cnthctl_el2, x0
    msr     cntvoff_el2, xzr

    mov     x0, #0x33FF                 // CPTR_EL2: RES1 bits only, no FP/SIMD traps
    msr     cptr_el2, x0

    mov     x0, #SCTLR_EL1_BASE_LO
    movk    x0, #SCTLR_EL1_BASE_HI, lsl #16
    msr     sctlr_el1, x0

    mov     x0, #0x3C5
    msr     spsr_el2, x0

    adr     x0, .Lel1_entry
    msr     elr_el2, x0
    eret

.Lel1_entry:
    // known SCTLR_EL1: MMU and caches off
    mov     x0, #SCTLR_EL1_BASE_LO
    movk    x0, #SCTLR_EL1_BASE_HI, lsl #16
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

    // catch faults from here on (PA for now, kmain_high reinstalls the high VA)
    adrp    x1, exception_vectors
    add     x1, x1, :lo12:exception_vectors
    msr     vbar_el1, x1
    isb

    // Invalidate the whole data cache by set/way (core 0 only: L2 is shared).
    // Caches stay off until the MMU is enabled, so nothing allocates in the
    // meantime and the page tables written below are seen by the cacheable
    // table walker without stale lines in the way.
    mrs     x0, clidr_el1
    ubfx    w3, w0, #24, #3             // LoC
    lsl     w3, w3, #1                  // LoC * 2
    cbz     w3, 5f
    mov     w10, #0                     // level << 1
1:
    add     w2, w10, w10, lsr #1        // level * 3
    lsr     w1, w0, w2
    and     w1, w1, #7                  // cache type at this level
    cmp     w1, #2
    b.lt    4f                          // no data cache here
    msr     csselr_el1, x10
    isb
    mrs     x1, ccsidr_el1
    and     w2, w1, #7
    add     w2, w2, #4                  // log2(line bytes)
    ubfx    w4, w1, #3, #10             // max way
    clz     w5, w4                      // way field shift
    ubfx    w6, w1, #13, #15            // max set
2:
    mov     w7, w4
3:
    lsl     w8, w7, w5
    orr     w8, w8, w10
    lsl     w9, w6, w2
    orr     w8, w8, w9
    dc      cisw, x8
    subs    w7, w7, #1
    b.ge    3b
    subs    w6, w6, #1
    b.ge    2b
4:
    add     w10, w10, #2
    cmp     w3, w10
    b.gt    1b
5:
    msr     csselr_el1, xzr
    dsb     sy
    isb

    // clear bss only for core 0
    adrp    x0, __bss_start
    add     x0, x0, :lo12:__bss_start
    adrp    x1, __bss_end
    add     x1, x1, :lo12:__bss_end
6:
    cmp     x0, x1
    b.hs    7f
    str     xzr, [x0], #8
    b       6b
7:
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

.section .text.boot, "ax"
.global mmu_enable_and_jump
mmu_enable_and_jump:
    msr ttbr0_el1, x0
    msr ttbr1_el1, x1
    isb
    tlbi vmalle1
    dsb  nsh
    isb
    mrs  x4, sctlr_el1
    orr  x4, x4, #(1 << 0)
    orr  x4, x4, #(1 << 2)
    orr  x4, x4, #(1 << 12)
    msr  sctlr_el1, x4
    isb
    mov  x4, sp
    add  x4, x4, x3
    mov  sp, x4
    mov  x29, xzr
    mov  x30, xzr
    br   x2