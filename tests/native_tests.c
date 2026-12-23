// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime.h"
#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void)
{
    CHECK(thumbulator_native_run(NULL) == THUMBULATOR_NATIVE_INVALID_ARGUMENT);
    CHECK(thumbulator_native_run("assert sum(range(10)) == 45") == THUMBULATOR_NATIVE_OK);
    CHECK(thumbulator_native_run("raise ValueError('expected')") == THUMBULATOR_NATIVE_EXCEPTION);
    CHECK(thumbulator_native_run("assert 2 + 2 == 4") == THUMBULATOR_NATIVE_OK);
    return 0;
}
