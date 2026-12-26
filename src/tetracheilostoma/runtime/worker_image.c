// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _GNU_SOURCE
#include "worker_image.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

/* Linux UAPI constants, repeated for minimal/older toolchain headers. */
#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#endif
#ifndef MFD_ALLOW_SEALING
#define MFD_ALLOW_SEALING 0x0002U
#endif
#ifndef MFD_EXEC
#define MFD_EXEC 0x0010U
#endif
#ifndef F_ADD_SEALS
#define F_ADD_SEALS 1033
#endif
#ifndef F_SEAL_SEAL
#define F_SEAL_SEAL 0x0001
#endif
#ifndef F_SEAL_SHRINK
#define F_SEAL_SHRINK 0x0002
#endif
#ifndef F_SEAL_GROW
#define F_SEAL_GROW 0x0004
#endif
#ifndef F_SEAL_WRITE
#define F_SEAL_WRITE 0x0008
#endif
#ifndef SYS_memfd_create
#if defined(__NR_memfd_create)
#define SYS_memfd_create __NR_memfd_create
#elif defined(__aarch64__)
#define SYS_memfd_create 279
#elif defined(__arm__)
#define SYS_memfd_create 385
#else
#error "memfd_create syscall number is unavailable for this Linux architecture"
#endif
#endif

static int tetracheilostoma_memfd_create(const char *name, unsigned int flags)
{
    return (int)syscall(SYS_memfd_create, name, flags);
}

int tetracheilostoma_worker_image_open(const uint8_t *image, size_t size, int *out)
{
    size_t written = 0;
    int fd, error, flags = MFD_CLOEXEC | MFD_ALLOW_SEALING;
    if (out == NULL) return EINVAL;
    *out = -1;
    if (image == NULL || size == 0) return EINVAL;
#ifdef MFD_EXEC
    fd = tetracheilostoma_memfd_create("thumbulator-worker", flags | MFD_EXEC);
    if (fd < 0 && errno == EINVAL) fd = tetracheilostoma_memfd_create("thumbulator-worker", flags);
#else
    fd = tetracheilostoma_memfd_create("thumbulator-worker", flags);
#endif
    if (fd < 0) return errno;
    if (fd < 3) {
        int copy = fcntl(fd, F_DUPFD_CLOEXEC, 3);
        error = copy < 0 ? errno : 0;
        close(fd);
        if (error != 0) return error;
        fd = copy;
    }
    while (written < size) {
        size_t remaining = size - written;
        ssize_t count = write(fd, image + written, remaining > SSIZE_MAX ? SSIZE_MAX : remaining);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            error = count < 0 ? errno : EIO;
            close(fd);
            return error;
        }
        written += (size_t)count;
    }
    if (fchmod(fd, 0500) != 0 ||
        fcntl(fd, F_ADD_SEALS, F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL) != 0) {
        error = errno;
        close(fd);
        return error;
    }
    *out = fd;
    return 0;
}
