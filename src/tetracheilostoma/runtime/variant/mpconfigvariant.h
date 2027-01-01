// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "../../../../deps/micropython/ports/unix/variants/standard/mpconfigvariant.h"

#undef MICROPY_PY_THREAD
#define MICROPY_PY_THREAD (1)

#undef MICROPY_PY_URANDOM_EXTRA_FUNCS
#define MICROPY_PY_URANDOM_EXTRA_FUNCS (1)

/* Allow random.seed() and random.seed(None) to use the Unix port's entropy. */
#include "../random_compat.h"
#define MICROPY_PY_URANDOM_SEED_INIT_FUNC (tetracheilostoma_mp_random_seed())

/* Match the Thumby MicroPython regex substitution API. */
#undef MICROPY_PY_URE_SUB
#define MICROPY_PY_URE_SUB (1)

/* Provide MicroPython's uname tuple without claiming to be RP2040 hardware. */
#define MICROPY_PY_UOS_UNAME (1)
#define MICROPY_HW_BOARD_NAME "Tetracheilostoma"
#define MICROPY_HW_MCU_NAME "native host"
/* Keep sys.implementation._machine consistent with the Unix port. */
#define MICROPY_BANNER_MACHINE MICROPY_PY_SYS_PLATFORM " [" MICROPY_PLATFORM_COMPILER "] version"
