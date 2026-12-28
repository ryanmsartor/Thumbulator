// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

/* Keep the suspension experiment single-threaded, independently of the
 * production runtime's MicroPython thread configuration. */
#include "../../../../src/tetracheilostoma/runtime/variant/mpconfigvariant.h"
#undef MICROPY_PY_THREAD
#define MICROPY_PY_THREAD (0)
