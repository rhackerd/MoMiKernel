// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

.section ".rodata"
.balign 4
.global test_program_start
.global test_program_end

test_program_start:
    mov x8, #1
    adr x0, msg
    mov x1, #(msg_end - msg) 
    svc #0
1:
    b   1b
msg:
    .ascii "Hello from a string\n\r"
msg_end:
test_program_end: