// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

.section ".rodata"
.balign 4
.global test_program_start
.global test_program_end

test_program_start:
    .incbin "build/user/hello.bin"
test_program_end: