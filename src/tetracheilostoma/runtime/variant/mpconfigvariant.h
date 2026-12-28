// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "../../../../deps/micropython/ports/unix/variants/standard/mpconfigvariant.h"

#undef MICROPY_PY_THREAD
#define MICROPY_PY_THREAD (1)

#undef MICROPY_PY_URANDOM_EXTRA_FUNCS
#define MICROPY_PY_URANDOM_EXTRA_FUNCS (1)

/* Allow random.seed() and random.seed(None) to use the Unix port's entropy. */
#define MICROPY_PY_URANDOM_SEED_INIT_FUNC (mp_urandom_seed_init())

/* Match the Thumby MicroPython regex substitution API. */
#undef MICROPY_PY_URE_SUB
#define MICROPY_PY_URE_SUB (1)
