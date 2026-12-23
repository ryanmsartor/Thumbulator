// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"

thumby_machine_status thumby_machine_init(thumby_machine *machine,
                                         const uint8_t *bootrom, size_t bootrom_size,
                                         const uint8_t *flash, size_t flash_size)
{
    if (machine == NULL) return THUMBY_MACHINE_INVALID_ARGUMENT;
    machine->initialized = false;
    if (bootrom == NULL || bootrom_size != RP2040_BOOTROM_SIZE || flash == NULL || flash_size != RP2040_FLASH_SIZE)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    machine->display_status = THUMBY_DISPLAY_OK;
    machine->cpu_status = rp2040_init(&machine->chip, bootrom, bootrom_size);
    if (machine->cpu_status != RP2040_OK) return THUMBY_MACHINE_CPU_ERROR;
    machine->cpu_status = rp2040_attach_flash(&machine->chip, flash, flash_size);
    if (machine->cpu_status != RP2040_OK) return THUMBY_MACHINE_CPU_ERROR;
    machine->display_status = thumby_display_init(&machine->display);
    if (machine->display_status != THUMBY_DISPLAY_OK) return THUMBY_MACHINE_DISPLAY_ERROR;
    machine->initialized = true;
    return THUMBY_MACHINE_OK;
}

thumby_machine_status thumby_machine_step(thumby_machine *machine, uint16_t spi_input)
{
    if (machine == NULL || !machine->initialized) return THUMBY_MACHINE_INVALID_ARGUMENT;
    machine->cpu_status = rp2040_step(&machine->chip);
    if (machine->cpu_status != RP2040_OK) return THUMBY_MACHINE_CPU_ERROR;
    machine->display_status = thumby_display_poll(&machine->display, &machine->chip, spi_input);
    return machine->display_status == THUMBY_DISPLAY_OK ? THUMBY_MACHINE_OK : THUMBY_MACHINE_DISPLAY_ERROR;
}
