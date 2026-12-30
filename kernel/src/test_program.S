// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

.section ".rodata"
.balign 4
.global test_program_start
.global test_program_end

test_program_start:
    sub sp, sp, #64             // buf

    mov x8, #3                  // fd = open("/app/info")
    adr x0, path
    mov x1, #(path_end - path)
    svc #0
    mov x19, x0                 // keep the fd
    tbnz x0, #63, 3f            // negative = error
1:
    mov x8, #2                  // n = read(fd, buf, 64)
    mov x0, x19
    mov x1, sp
    mov x2, #64
    svc #0
    cmp x0, #0
    b.le 2f                     // 0 = end of the file

    mov x1, x0                  // write(buf, n)
    mov x8, #1
    mov x0, sp
    svc #0
    b   1b
2:
    mov x8, #4                  // close(fd)
    mov x0, x19
    svc #0
3:
    b   3b                      // done
path:
    .ascii "/app/info"
path_end:
test_program_end: