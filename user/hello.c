/**
 * Copyright 2026 rhacker.
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "momi.h"

int main(void) {
    print("Hello from C!\n");
    long fd = open("/app/info");
    if (fd < 0) {
        print("Cant open /app/info\n");
        return 1;
    }

    char buf[64];
    long n;
    while ((n = read(fd, buf, sizeof (buf))) > 0) write(buf, n);

    print("Hi again\n");

    close(fd);
    return 0;
};