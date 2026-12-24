// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_WORKER_IMAGE_H
#define TETRACHEILOSTOMA_WORKER_IMAGE_H

#include <stddef.h>
#include <stdint.h>

/* Returns errno or zero. The caller owns the close-on-exec descriptor. */
int tetracheilostoma_worker_image_open(const uint8_t *image, size_t size, int *out);

#endif
