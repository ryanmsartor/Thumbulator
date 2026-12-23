// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <unistd.h>

int main(void)
{
    char byte;
    if (signal(SIGTERM, SIG_IGN) == SIG_ERR || write(STDIN_FILENO, "R", 1) != 1) return 1;
    while (read(STDIN_FILENO, &byte, 1) > 0) {}
    return 0;
}
