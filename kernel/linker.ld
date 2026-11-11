/* Copyright 2026 rhacker. */
/* SPDX-License-Identifier: GPL-2.0-only */

ENTRY(_start)

KIMAGE_BASE = 0xFFFFFFF000000000;
LOAD_BASE   = 0x80000;
STACK_SIZE  = 0x4000;
NUM_CORES   = 4;

SECTIONS
{
    /* Linked (VMA) high, loaded (LMA) low: high VA = KIMAGE_BASE + PA */
    . = KIMAGE_BASE + LOAD_BASE;

    _kernel_start = .;

    .boot : AT(ADDR(.boot) - KIMAGE_BASE) {
        KEEP(*(.text.boot))
    }

    .text ALIGN(4K) : AT(ADDR(.text) - KIMAGE_BASE) {
        *(.text .text.*)
    }

    .rodata ALIGN(4K) : AT(ADDR(.rodata) - KIMAGE_BASE) {
        *(.rodata .rodata.*)
    }

    .data ALIGN(4K) : AT(ADDR(.data) - KIMAGE_BASE) {
        *(.data .data.*)
    }

    .bss ALIGN(4K) (NOLOAD) : AT(ADDR(.bss) - KIMAGE_BASE) {
        __bss_start = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(8);
        __bss_end = .;
    }

    .stack ALIGN(16) (NOLOAD) : AT(ADDR(.stack) - KIMAGE_BASE) {
        . = . + (NUM_CORES * STACK_SIZE);
        stack_top = .;
    }

    _kernel_end = .;

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}