// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "viper_word.h"
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(void)
{
    /* Reference cases are also executed on the pinned RP2040 firmware in
     * tests/thumbulator/libretro/viper_reference_tests.c. */
    CHECK(tetracheilostoma_viper_lshift(1, UINT32_MAX) == 0);
    CHECK(tetracheilostoma_viper_lshift(1, 0) == 1);
    CHECK(tetracheilostoma_viper_lshift(1, 32) == 0);
    CHECK(tetracheilostoma_viper_lshift(1, 256) == 1);
    CHECK(tetracheilostoma_viper_lshift(UINT32_MAX, 31) == UINT32_C(0x80000000));
    CHECK(tetracheilostoma_viper_rshift(UINT32_C(0xfffffffe), 1, false) == UINT32_MAX);
    CHECK(tetracheilostoma_viper_rshift(UINT32_C(0xfffffffe), 1, true) == UINT32_C(0x7fffffff));
    CHECK(tetracheilostoma_viper_rshift(UINT32_C(0xfffffffe), 32, false) == UINT32_MAX);
    CHECK(tetracheilostoma_viper_rshift(UINT32_C(0xfffffffe), 32, true) == 0);
    CHECK(tetracheilostoma_viper_rshift(UINT32_C(0x80000000), 256, false) == UINT32_C(0x80000000));
    CHECK(tetracheilostoma_viper_rshift(UINT32_C(0x80000000), 31, false) == UINT32_MAX);
    CHECK(tetracheilostoma_viper_signed(0) == 0);
    CHECK(tetracheilostoma_viper_signed(UINT32_C(0x7fffffff)) == INT64_C(2147483647));
    CHECK(tetracheilostoma_viper_signed(UINT32_C(0x80000000)) == -INT64_C(2147483648));
    CHECK(tetracheilostoma_viper_signed(UINT32_MAX) == -1);
    return 0;
}
