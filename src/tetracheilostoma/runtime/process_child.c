// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "process_child.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stddef.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

int tetracheilostoma_process_child_spawn(tetracheilostoma_process_child *child, const char *path, char *const argv[])
{
    posix_spawn_file_actions_t actions;
    int sockets[2], error, flags, i;
    pid_t pid;
    if (child == NULL || path == NULL || path[0] == '\0' || argv == NULL || argv[0] == NULL)
        return EINVAL;
#ifdef SOCK_CLOEXEC
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) != 0) return errno;
#else
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != 0) return errno;
    if (fcntl(sockets[0], F_SETFD, FD_CLOEXEC) < 0 || fcntl(sockets[1], F_SETFD, FD_CLOEXEC) < 0) {
        error = errno;
        close(sockets[0]);
        close(sockets[1]);
        return error;
    }
#endif
    for (i = 0; i < 2; ++i) {
        if (sockets[i] < 3) {
            int copy = fcntl(sockets[i], F_DUPFD_CLOEXEC, 3);
            if (copy < 0) {
                error = errno;
                close(sockets[0]);
                close(sockets[1]);
                return error;
            }
            close(sockets[i]);
            sockets[i] = copy;
        }
    }
    flags = fcntl(sockets[0], F_GETFL);
    if (flags < 0 || fcntl(sockets[0], F_SETFL, flags | O_NONBLOCK) < 0) {
        error = errno;
        close(sockets[0]);
        close(sockets[1]);
        return error;
    }
    error = posix_spawn_file_actions_init(&actions);
    if (error == 0) {
        error = posix_spawn_file_actions_addclose(&actions, sockets[0]);
        if (error == 0) error = posix_spawn_file_actions_adddup2(&actions, sockets[1], STDIN_FILENO);
        if (error == 0 && sockets[1] != STDIN_FILENO)
            error = posix_spawn_file_actions_addclose(&actions, sockets[1]);
        if (error == 0) error = posix_spawn(&pid, path, &actions, NULL, argv, environ);
        posix_spawn_file_actions_destroy(&actions);
    }
    close(sockets[1]);
    if (error != 0) {
        close(sockets[0]);
        return error;
    }
    *child = (tetracheilostoma_process_child){ .pid = pid, .socket_fd = sockets[0] };
    return 0;
}

int tetracheilostoma_process_child_poll(tetracheilostoma_process_child *child, bool *done)
{
    pid_t result;
    if (child == NULL || done == NULL || child->pid <= 0 || child->socket_fd < 0) return EINVAL;
    if (child->reaped) {
        *done = true;
        return child->reaped_elsewhere ? ECHILD : 0;
    }
    result = waitpid(child->pid, &child->wait_status, WNOHANG);
    if (result < 0) {
        int error = errno;
        if (error == ECHILD) {
            child->reaped = child->reaped_elsewhere = true;
            *done = true;
        }
        return error;
    }
    child->reaped = result == child->pid;
    *done = child->reaped;
    return 0;
}

int tetracheilostoma_process_child_wait(tetracheilostoma_process_child *child)
{
    pid_t result;
    if (child == NULL || child->pid <= 0 || child->socket_fd < 0) return EINVAL;
    if (child->reaped) return child->reaped_elsewhere ? ECHILD : 0;
    do {
        result = waitpid(child->pid, &child->wait_status, 0);
    } while (result < 0 && errno == EINTR);
    if (result < 0) {
        int error = errno;
        if (error == ECHILD) child->reaped = child->reaped_elsewhere = true;
        return error;
    }
    child->reaped = true;
    return 0;
}

int tetracheilostoma_process_child_wait_timeout(tetracheilostoma_process_child *child, unsigned timeout_ms)
{
    const struct timespec delay = { 0, 1000000L };
    struct timespec deadline, now;
    bool done;
    int error;
    if (child == NULL || child->pid <= 0 || child->socket_fd < 0) return EINVAL;
    if (clock_gettime(CLOCK_MONOTONIC, &deadline) != 0) return errno;
    deadline.tv_sec += (time_t)(timeout_ms / 1000u);
    deadline.tv_nsec += (long)(timeout_ms % 1000u) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        ++deadline.tv_sec;
        deadline.tv_nsec -= 1000000000L;
    }
    for (;;) {
        error = tetracheilostoma_process_child_poll(child, &done);
        if (error != 0) return error;
        if (done) return 0;
        if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return errno;
        if (now.tv_sec > deadline.tv_sec ||
            (now.tv_sec == deadline.tv_sec && now.tv_nsec >= deadline.tv_nsec)) return ETIMEDOUT;
        while (nanosleep(&delay, NULL) != 0 && errno == EINTR) {}
    }
}

int tetracheilostoma_process_child_terminate(tetracheilostoma_process_child *child)
{
    bool done;
    int error = tetracheilostoma_process_child_poll(child, &done);
    if (error != 0 || done) return error;
    if (kill(child->pid, SIGKILL) != 0) return errno;
    return 0;
}

int tetracheilostoma_process_child_close(tetracheilostoma_process_child *child)
{
    if (child == NULL || child->socket_fd < 0 || !child->reaped) return EINVAL;
    if (close(child->socket_fd) != 0) return errno;
    child->socket_fd = -1;
    child->pid = 0;
    return 0;
}
