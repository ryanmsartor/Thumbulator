// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _GNU_SOURCE
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(int argc, char **argv)
{
    struct stat core_stat, worker_stat;
    const unsigned char *core, *worker, *image;
    void *core_mapping, *worker_mapping;
    int core_fd, worker_fd;
    size_t remaining;
    CHECK(argc == 3);
    core_fd = open(argv[1], O_RDONLY);
    worker_fd = open(argv[2], O_RDONLY);
    CHECK(core_fd >= 0 && worker_fd >= 0);
    CHECK(fstat(core_fd, &core_stat) == 0 && fstat(worker_fd, &worker_stat) == 0);
    CHECK(worker_stat.st_size > 0 && core_stat.st_size >= worker_stat.st_size);
    CHECK((uintmax_t)core_stat.st_size <= SIZE_MAX);
    core_mapping = mmap(NULL, (size_t)core_stat.st_size, PROT_READ, MAP_PRIVATE, core_fd, 0);
    worker_mapping = mmap(NULL, (size_t)worker_stat.st_size, PROT_READ, MAP_PRIVATE, worker_fd, 0);
    CHECK(core_mapping != MAP_FAILED && worker_mapping != MAP_FAILED);
    core = core_mapping;
    worker = worker_mapping;
    CHECK(close(core_fd) == 0 && close(worker_fd) == 0);
    image = memmem(core, (size_t)core_stat.st_size, worker, (size_t)worker_stat.st_size);
    CHECK(image != NULL);
    remaining = (size_t)core_stat.st_size - (size_t)(image + 1 - core);
    CHECK(memmem(image + 1, remaining, worker, (size_t)worker_stat.st_size) == NULL);
    CHECK(munmap(core_mapping, (size_t)core_stat.st_size) == 0);
    CHECK(munmap(worker_mapping, (size_t)worker_stat.st_size) == 0);
    return 0;
}
