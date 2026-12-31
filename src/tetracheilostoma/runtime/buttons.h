// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_BUTTONS_H
#define TETRACHEILOSTOMA_BUTTONS_H

#include "runtime.h"

void tetracheilostoma_buttons_register(const tetracheilostoma_config *config);
void tetracheilostoma_buttons_detach(void);
void tetracheilostoma_buttons_update_all(void);
/* Resolve the active-low level of a physical Thumby button pin. */
bool tetracheilostoma_buttons_pin_level(unsigned pin, bool *level);

#endif
