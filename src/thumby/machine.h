// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_THUMBY_MACHINE_H
#define THUMBULATOR_THUMBY_MACHINE_H

#include "display.h"

typedef enum {
    THUMBY_MACHINE_OK,
    THUMBY_MACHINE_INVALID_ARGUMENT,
    THUMBY_MACHINE_CPU_ERROR,
    THUMBY_MACHINE_DISPLAY_ERROR
} thumby_machine_status;

typedef struct {
    rp2040 chip;
    thumby_display display;
    rp2040_status cpu_status;
    thumby_display_status display_status;
    bool initialized;
} thumby_machine;

/* The decoded flash image is borrowed and must outlive the machine. Failed
 * initialization leaves the machine unusable. */
thumby_machine_status thumby_machine_init(thumby_machine *machine,
                                         const uint8_t *bootrom, size_t bootrom_size,
                                         const uint8_t *flash, size_t flash_size);
/* Execute one instruction, then service one display transfer. A display error
 * occurs after the instruction has executed. The caller supplies the SPI input;
 * clocks and external pin levels are not advanced. */
thumby_machine_status thumby_machine_step(thumby_machine *machine, uint16_t spi_input);

#endif
