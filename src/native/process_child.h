// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_PROCESS_CHILD_H
#define THUMBULATOR_NATIVE_PROCESS_CHILD_H

#include <stdbool.h>
#include <sys/types.h>

typedef struct {
    pid_t pid;
    int socket_fd;
    bool reaped;
    bool reaped_elsewhere;
    int wait_status;
} thumbulator_process_child;

/* Returns an errno value, or zero. argv must include argv[0]. The child gets
 * the other end of the socket as stdin; the host end is nonblocking.
 * The host must not reap this child or alter SIGCHLD disposition concurrently. */
int thumbulator_process_child_spawn(thumbulator_process_child *child, const char *path, char *const argv[]);
/* Poll is nonblocking; done indicates the child has been reaped. ECHILD
 * indicates external reaping: its status is unavailable, but close is safe. */
int thumbulator_process_child_poll(thumbulator_process_child *child, bool *done);
/* Blocking wait for use only where the host accepts an unbounded wait. */
int thumbulator_process_child_wait(thumbulator_process_child *child);
/* Requests SIGKILL for this owned child. Poll until reaped before closing. */
int thumbulator_process_child_terminate(thumbulator_process_child *child);
int thumbulator_process_child_close(thumbulator_process_child *child);

#endif
