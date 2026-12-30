// Copyright 2026 rhacker.
// SPDX-License-Identifier: GPL-2.0-only

.section ".text.start"
.global _start
_start:
    bl  main
1:
    b   1b