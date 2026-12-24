// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _GNU_SOURCE
#include "worker_image.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

int tetracheilostoma_worker_image_open(const uint8_t *image, size_t size, int *out)
{
    size_t written = 0;
    int fd, error, flags = MFD_CLOEXEC | MFD_ALLOW_SEALING;
    if (out == NULL) return EINVAL;
    *out = -1;
    if (image == NULL || size == 0) return EINVAL;
#ifdef MFD_EXEC
    fd = memfd_create("thumbulator-worker", flags | MFD_EXEC);
    if (fd < 0 && errno == EINVAL) fd = memfd_create("thumbulator-worker", flags);
#else
    fd = memfd_create("thumbulator-worker", flags);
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
