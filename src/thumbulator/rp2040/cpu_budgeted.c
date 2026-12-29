// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

/* Reuse the decoder with cycle-budget accounting and safe batch boundaries. */
#define THUMBULATOR_TIMED_CPU 1
#define THUMBULATOR_BUDGET_CPU 1
#include "cpu_execute.inc"
