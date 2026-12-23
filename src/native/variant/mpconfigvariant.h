// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "../../../deps/micropython/ports/unix/variants/standard/mpconfigvariant.h"

#undef MICROPY_PY_URANDOM_EXTRA_FUNCS
#define MICROPY_PY_URANDOM_EXTRA_FUNCS (1)

#undef MICROPY_PY_FRAMEBUF
#define MICROPY_PY_FRAMEBUF (1)
