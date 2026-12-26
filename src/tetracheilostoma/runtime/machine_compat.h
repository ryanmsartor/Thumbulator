// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_MACHINE_COMPAT_H
#define TETRACHEILOSTOMA_MACHINE_COMPAT_H

#include <stdbool.h>
#include <stdint.h>

typedef bool (*tetracheilostoma_pwm_play_fn)(void *context, uint32_t frequency_hz, uint32_t duration_ms);
typedef bool (*tetracheilostoma_pwm_stop_fn)(void *context);

void tetracheilostoma_machine_compat_register(void);
void tetracheilostoma_machine_compat_set_audio(tetracheilostoma_pwm_play_fn play,
                                               tetracheilostoma_pwm_stop_fn stop, void *context);
void tetracheilostoma_machine_compat_detach(void);
bool tetracheilostoma_machine_reset_requested(void);
bool tetracheilostoma_machine_soft_reset_requested(void);
void tetracheilostoma_machine_compat_poll(void);

#endif
