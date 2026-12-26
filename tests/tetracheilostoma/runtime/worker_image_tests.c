// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _GNU_SOURCE
#include "worker_image.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static int fail_create, fail_write, zero_write, fail_chmod, fail_seal, fail_dup, interrupt_write, short_write;
static int created_fd = -1;

long __real_syscall(long number, ...);
long __wrap_syscall(long number, ...)
{
    va_list args;
    va_start(args, number);
    const char *name = va_arg(args, const char *);
    unsigned flags = va_arg(args, unsigned);
    va_end(args);
    if (fail_create) {
        errno = ENOSYS;
        return -1;
    }
    created_fd = (int)__real_syscall(number, name, flags);
    return created_fd;
}

ssize_t __real_write(int fd, const void *data, size_t count);
ssize_t __wrap_write(int fd, const void *data, size_t count)
{
    if (fail_write) {
        errno = ENOSPC;
        return -1;
    }
    if (zero_write) return 0;
    if (interrupt_write) {
        interrupt_write = 0;
        errno = EINTR;
        return -1;
    }
    if (short_write && count > 1) count = 1;
    return __real_write(fd, data, count);
}

int __real_fchmod(int fd, mode_t mode);
int __wrap_fchmod(int fd, mode_t mode)
{
    if (fail_chmod) {
        errno = EPERM;
        return -1;
    }
    return __real_fchmod(fd, mode);
}

int __real_fcntl(int fd, int command, ...);
int __wrap_fcntl(int fd, int command, ...)
{
    va_list args;
    int value;
    if (command == F_GETFD || command == F_GET_SEALS) return __real_fcntl(fd, command);
    va_start(args, command);
    value = va_arg(args, int);
    va_end(args);
    if (command == F_ADD_SEALS && fail_seal) {
        errno = EPERM;
        return -1;
    }
    if (command == F_DUPFD_CLOEXEC && fail_dup) {
        errno = EMFILE;
        return -1;
    }
    return __real_fcntl(fd, command, value);
}

int main(void)
{
    static const uint8_t bytes[] = { 1, 2, 3, 4 };
    uint8_t result[sizeof(bytes)];
    struct stat status;
    int fd = 9, saved_stdin;
    CHECK(tetracheilostoma_worker_image_open(bytes, sizeof(bytes), NULL) == EINVAL);
    CHECK(tetracheilostoma_worker_image_open(NULL, sizeof(bytes), &fd) == EINVAL && fd == -1);
    CHECK(tetracheilostoma_worker_image_open(bytes, 0, &fd) == EINVAL && fd == -1);
    fail_create = 1;
    CHECK(tetracheilostoma_worker_image_open(bytes, sizeof(bytes), &fd) == ENOSYS && fd == -1);
    fail_create = 0;
    fail_write = 1;
    CHECK(tetracheilostoma_worker_image_open(bytes, sizeof(bytes), &fd) == ENOSPC && fd == -1);
    CHECK(fcntl(created_fd, F_GETFD) == -1 && errno == EBADF);
    fail_write = 0;
    zero_write = 1;
    CHECK(tetracheilostoma_worker_image_open(bytes, sizeof(bytes), &fd) == EIO && fd == -1);
    CHECK(fcntl(created_fd, F_GETFD) == -1 && errno == EBADF);
    zero_write = 0;
    fail_chmod = 1;
    CHECK(tetracheilostoma_worker_image_open(bytes, sizeof(bytes), &fd) == EPERM && fd == -1);
    CHECK(fcntl(created_fd, F_GETFD) == -1 && errno == EBADF);
    fail_chmod = 0;
    fail_seal = 1;
    CHECK(tetracheilostoma_worker_image_open(bytes, sizeof(bytes), &fd) == EPERM && fd == -1);
    CHECK(fcntl(created_fd, F_GETFD) == -1 && errno == EBADF);
    fail_seal = 0;
    saved_stdin = fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, 3);
    CHECK(saved_stdin >= 3 || errno == EBADF);
    if (saved_stdin >= 3) CHECK(close(STDIN_FILENO) == 0);
    fail_dup = 1;
    CHECK(tetracheilostoma_worker_image_open(bytes, sizeof(bytes), &fd) == EMFILE && fd == -1);
    CHECK(created_fd == STDIN_FILENO && fcntl(created_fd, F_GETFD) == -1 && errno == EBADF);
    fail_dup = 0;
    if (saved_stdin >= 3)
        CHECK(dup2(saved_stdin, STDIN_FILENO) == STDIN_FILENO && close(saved_stdin) == 0);
    interrupt_write = short_write = 1;
    CHECK(tetracheilostoma_worker_image_open(bytes, sizeof(bytes), &fd) == 0);
    CHECK(pread(fd, result, sizeof(result), 0) == sizeof(result));
    CHECK(memcmp(result, bytes, sizeof(bytes)) == 0);
    CHECK(fstat(fd, &status) == 0 && (status.st_mode & 0777) == 0500);
    CHECK((fcntl(fd, F_GETFD) & FD_CLOEXEC) != 0);
    CHECK((fcntl(fd, F_GET_SEALS) & (F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL)) ==
          (F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL));
    CHECK(pwrite(fd, bytes, 1, 0) == -1 && errno == EPERM);
    CHECK(ftruncate(fd, sizeof(bytes) - 1) == -1 && errno == EPERM);
    CHECK(ftruncate(fd, sizeof(bytes) + 1) == -1 && errno == EPERM);
    CHECK(fcntl(fd, F_ADD_SEALS, F_SEAL_WRITE) == -1 && errno == EPERM);
    CHECK(close(fd) == 0);
    return 0;
}
