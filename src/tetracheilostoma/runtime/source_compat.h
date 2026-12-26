// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_SOURCE_COMPAT_H
#define TETRACHEILOSTOMA_SOURCE_COMPAT_H

#include <stddef.h>

/* Returns an owned, same-length source copy with native and Viper decorators blanked. */
char *tetracheilostoma_source_strip_emit_decorators(const char *source, size_t length);

#endif
