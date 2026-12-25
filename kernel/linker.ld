/* Copyright 2026 rhacker. */
/* SPDX-License-Identifier: GPL-2.0-only */

ENTRY(_start)

KIMAGE_BASE = 0xFFFFFFF000000000;
LOAD_BASE   = 0x400000;
STACK_SIZE  = 0x4000;
NUM_CORES   = 4;

SECTIONS
{
    /* Linked (VMA) high, loaded (LMA) low: high VA = KIMAGE_BASE + PA */
    . = KIMAGE_BASE + LOAD_BASE;

    __kernel_start = .;
    __text_start = .;

    .boot : AT(ADDR(.boot) - KIMAGE_BASE) {
        KEEP(*(.text.boot))
    }

    .text ALIGN(4K) : AT(ADDR(.text) - KIMAGE_BASE) {
        *(.text .text.*)
    }

    . = ALIGN(4K);
    __text_end = .;
    __rodata_start = .;

    .rodata ALIGN(4K) : AT(ADDR(.rodata) - KIMAGE_BASE) {
        *(.rodata .rodata.*)
    }

    . = ALIGN(4K);
    __rodata_end = .;
    __data_start = .;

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

    . = ALIGN(4K);

    __kernel_end = .;

    KIMAGE_LOAD_BASE = LOAD_BASE;
    KIMAGE_FILE_SIZE = __bss_start - __kernel_start;
    KIMAGE_MEM_SIZE  = __kernel_end - __kernel_start;

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}