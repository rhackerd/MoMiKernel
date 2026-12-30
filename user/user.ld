/* Copyright 2026 rhacker. */
/* SPDX-License-Identifier: GPL-2.0-only */

ENTRY(_start)

SECTIONS
{
    . = 0x400000;               /* USER_CODE_BASE */

    .text : {
        KEEP(*(.text.start))
        *(.text .text.*)
        *(.rodata .rodata.*)
    }

    .data : { *(.data .data.*) }
    .bss  : { *(.bss .bss.*) *(COMMON) }

    ASSERT(SIZEOF(.data) + SIZEOF(.bss) == 0, "no writable globals yet, the code pages are read-only")

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}