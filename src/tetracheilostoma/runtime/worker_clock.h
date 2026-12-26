// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#ifdef __linux__
void tetracheilostoma_worker_clock_wait(void);
void tetracheilostoma_worker_clock_resume(void);
#else
static inline void tetracheilostoma_worker_clock_wait(void) {}
static inline void tetracheilostoma_worker_clock_resume(void) {}
#endif
