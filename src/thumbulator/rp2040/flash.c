// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"
#include "jit.h"

#include <string.h>

enum {
    FLASH_COMMAND,
    FLASH_ADDRESS,
    FLASH_READ,
    FLASH_STATUS1,
    FLASH_STATUS2,
    FLASH_IGNORE,
    FLASH_QUAD_EXIT,
    FLASH_ID_DUMMY,
    FLASH_ID_READ,
    FLASH_WRITE_ENABLE,
    FLASH_WRITE_DISABLE,
    FLASH_ERASE_ADDRESS,
    FLASH_ERASE_READY,
    FLASH_PROGRAM_ADDRESS,
    FLASH_PROGRAM_DATA
};

rp2040_status rp2040_attach_flash(rp2040 *chip, const uint8_t *image, size_t size)
{
    if (chip == NULL || image == NULL || size != RP2040_FLASH_SIZE) {
        return RP2040_INVALID_ARGUMENT;
    }
    if (chip->peripherals.ssi.tx_active) {
        return RP2040_UNSUPPORTED_PERIPHERAL;
    }
    rp2040_jit_cache_invalidate(chip);
    chip->flash.image = image;
    chip->flash.writable_image = NULL;
    chip->flash.editor_program_image = NULL;
    chip->flash.status1 = 0;
    chip->flash.status2 = 2;
    chip->flash.status1_configured = true;
    chip->flash.status2_configured = true;
    {
        static const uint8_t test_id[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
        memcpy(chip->flash.unique_id, test_id, sizeof(test_id));
        chip->flash.unique_id_configured = true;
    }
    chip->flash.quad_continuous = false;
    chip->flash.xip_read_ready = false;
    chip->flash.phase = FLASH_COMMAND;
    chip->flash.write_enabled = false;
    rp2040_flash_deselect(chip);
    return RP2040_OK;
}

rp2040_status rp2040_set_flash_writable(rp2040 *chip, uint8_t *image, size_t size)
{
    if (chip == NULL || image == NULL || size != RP2040_FLASH_SIZE || chip->flash.image != image)
        return RP2040_INVALID_ARGUMENT;
    if (chip->peripherals.ssi.tx_active || chip->flash.phase != FLASH_COMMAND ||
        chip->flash.quad_continuous)
        return RP2040_UNSUPPORTED_PERIPHERAL;
    chip->flash.writable_image = image;
    return RP2040_OK;
}

rp2040_status rp2040_set_experimental_editor_flash_program(rp2040 *chip, uint8_t *image, size_t size)
{
    static const uint8_t table_entry[] = { 'R', 'P', 0xad, 0x23 };
    static const uint8_t hook[] = { 0x1b, 0xbe, 0x70, 0x47 };
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    if (image == NULL && size == 0) {
        chip->flash.editor_program_image = NULL;
        chip->flash.writable_image = NULL;
        return RP2040_OK;
    }
    if (image == NULL || size != RP2040_FLASH_SIZE || chip->flash.image != image)
        return RP2040_INVALID_ARGUMENT;
    if (memcmp(chip->bootrom + 0xb6, table_entry, sizeof(table_entry)) != 0 ||
        memcmp(chip->bootrom + 0x23ac, hook, sizeof(hook)) != 0)
        return RP2040_UNSUPPORTED_PERIPHERAL;
    chip->flash.writable_image = image;
    chip->flash.editor_program_image = image;
    return RP2040_OK;
}

rp2040_status rp2040_editor_flash_program(rp2040 *chip)
{
    uint32_t offset = chip->cpu.registers[0];
    uint32_t source = chip->cpu.registers[1];
    uint32_t count = chip->cpu.registers[2];
    if (chip->flash.writable_image == NULL || offset > RP2040_FLASH_SIZE ||
        count > RP2040_FLASH_SIZE - offset || source < RP2040_SRAM_BASE ||
        source - RP2040_SRAM_BASE > RP2040_SRAM_SIZE ||
        count > RP2040_SRAM_SIZE - (source - RP2040_SRAM_BASE))
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, chip->cpu.registers[REG_PC]);
    rp2040_jit_cache_invalidate(chip);
    memcpy(chip->flash.writable_image + offset,
           chip->sram + (source - RP2040_SRAM_BASE), count);
    return RP2040_OK;
}

rp2040_status rp2040_set_flash_unique_id(rp2040 *chip, const uint8_t id[8])
{
    if (chip == NULL || id == NULL || chip->flash.image == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    if (chip->flash.quad_continuous ||
        (chip->peripherals.ssi.tx_active && chip->flash.unique_id_configured) ||
        chip->flash.phase != FLASH_COMMAND) {
        return RP2040_UNSUPPORTED_PERIPHERAL;
    }
    memcpy(chip->flash.unique_id, id, sizeof(chip->flash.unique_id));
    chip->flash.unique_id_configured = true;
    return RP2040_OK;
}

rp2040_status rp2040_set_flash_status2(rp2040 *chip, uint8_t value)
{
    if (chip == NULL || chip->flash.image == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    if (chip->flash.quad_continuous ||
        (chip->peripherals.ssi.tx_active && chip->flash.status2_configured) ||
        chip->flash.phase != FLASH_COMMAND) {
        return RP2040_UNSUPPORTED_PERIPHERAL;
    }
    chip->flash.status2 = value;
    chip->flash.status2_configured = true;
    chip->flash.xip_read_ready = false;
    return RP2040_OK;
}

rp2040_status rp2040_set_flash_status1(rp2040 *chip, uint8_t value)
{
    if (chip == NULL || chip->flash.image == NULL || (value & 3u) != 0) {
        return RP2040_INVALID_ARGUMENT;
    }
    if (chip->flash.quad_continuous ||
        (chip->peripherals.ssi.tx_active && chip->flash.status1_configured) ||
        chip->flash.phase != FLASH_COMMAND) {
        return RP2040_UNSUPPORTED_PERIPHERAL;
    }
    chip->flash.status1 = value;
    chip->flash.status1_configured = true;
    return RP2040_OK;
}

void rp2040_flash_deselect(rp2040 *chip)
{
    unsigned i;
    chip->flash.xip_read_ready = false;
    if (chip->flash.phase == FLASH_QUAD_EXIT) {
        chip->flash.quad_continuous = false;
    } else if (chip->flash.phase == FLASH_WRITE_ENABLE) {
        chip->flash.write_enabled = true;
    } else if (chip->flash.phase == FLASH_WRITE_DISABLE) {
        chip->flash.write_enabled = false;
    } else if (chip->flash.phase == FLASH_ERASE_READY) {
        rp2040_jit_cache_invalidate(chip);
        memset(chip->flash.writable_image + (chip->flash.address & ~UINT32_C(4095)), 0xff, 4096);
        chip->flash.write_enabled = false;
    } else if (chip->flash.phase == FLASH_PROGRAM_DATA && chip->flash.program_has_data) {
        uint32_t page = chip->flash.address & ~UINT32_C(255);
        rp2040_jit_cache_invalidate(chip);
        for (i = 0; i < 256; ++i) {
            if (chip->flash.program_written[i])
                chip->flash.writable_image[page + i] &= chip->flash.program_data[i];
        }
        chip->flash.write_enabled = false;
    }
    chip->flash.phase = FLASH_COMMAND;
    chip->flash.address = 0;
    chip->flash.address_bytes = 0;
}

void rp2040_flash_qspi_changed(rp2040 *chip)
{
    uint32_t ss = chip->peripherals.io_qspi_ctrl[1];
    unsigned oe = (ss >> 12) & 3u;
    chip->flash.xip_read_ready = false;
    if ((ss & 0x31fu) != 0x200u || (oe != 0 && oe != 3) ||
        (chip->peripherals.pads_qspi[6] & 0x80u) != 0 ||
        (chip->peripherals.reset_control & (RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI)) != 0) {
        rp2040_flash_deselect(chip);
    }
}

static rp2040_status writable_status(const rp2040_flash_state *flash)
{
    if (!flash->status1_configured || !flash->status2_configured)
        return RP2040_INPUT_UNAVAILABLE;
    if (flash->writable_image == NULL || (flash->status1 & 0x7cu) != 0 ||
        (flash->status2 & 0x40u) != 0)
        return RP2040_UNSUPPORTED_PERIPHERAL;
    return RP2040_OK;
}

rp2040_status rp2040_flash_transfer(rp2040 *chip, uint8_t output, bool quad_high, uint8_t *input, bool *driven)
{
    rp2040_flash_state *flash = &chip->flash;
    *driven = false;
    if (flash->image == NULL) {
        return RP2040_UNSUPPORTED_PERIPHERAL;
    }
    if (flash->quad_continuous) {
        if ((flash->phase != FLASH_COMMAND && flash->phase != FLASH_QUAD_EXIT) || !quad_high) {
            return RP2040_UNSUPPORTED_PERIPHERAL;
        }
        flash->phase = FLASH_QUAD_EXIT;
        return RP2040_OK;
    }
    switch (flash->phase) {
    case FLASH_COMMAND:
        if (output == 0x03) {
            flash->phase = FLASH_ADDRESS;
        } else if (output == 0x05) {
            if (!flash->status1_configured) {
                return RP2040_INPUT_UNAVAILABLE;
            }
            flash->phase = FLASH_STATUS1;
        } else if (output == 0x35) {
            if (!flash->status2_configured) {
                return RP2040_INPUT_UNAVAILABLE;
            }
            flash->phase = FLASH_STATUS2;
        } else if (output == 0x4b) {
            if (!flash->unique_id_configured) {
                return RP2040_INPUT_UNAVAILABLE;
            }
            flash->phase = FLASH_ID_DUMMY;
        } else if (output == 0x06) {
            flash->phase = FLASH_WRITE_ENABLE;
        } else if (output == 0x04) {
            flash->phase = FLASH_WRITE_DISABLE;
        } else if (output == 0x20 || output == 0x02) {
            if (!flash->write_enabled) {
                flash->phase = FLASH_IGNORE;
            } else {
                rp2040_status status = writable_status(flash);
                if (status != RP2040_OK) return status;
                flash->phase = output == 0x20 ? FLASH_ERASE_ADDRESS : FLASH_PROGRAM_ADDRESS;
                flash->program_has_data = false;
                memset(flash->program_written, 0, sizeof(flash->program_written));
            }
        } else if (output == 0xff) {
            flash->phase = FLASH_IGNORE;
        } else {
            return RP2040_UNSUPPORTED_PERIPHERAL;
        }
        break;
    case FLASH_ADDRESS: {
        uint32_t next = (flash->address << 8) | output;
        if (flash->address_bytes == 2 && next >= RP2040_FLASH_SIZE) {
            return RP2040_UNSUPPORTED_PERIPHERAL;
        }
        flash->address = next;
        if (++flash->address_bytes == 3) {
            flash->phase = FLASH_READ;
        }
        break;
    }
    case FLASH_ERASE_ADDRESS: {
        uint32_t next = (flash->address << 8) | output;
        if (flash->address_bytes == 2 && next >= RP2040_FLASH_SIZE)
            return RP2040_UNSUPPORTED_PERIPHERAL;
        flash->address = next;
        if (++flash->address_bytes == 3) flash->phase = FLASH_ERASE_READY;
        break;
    }
    case FLASH_PROGRAM_ADDRESS: {
        uint32_t next = (flash->address << 8) | output;
        if (flash->address_bytes == 2 && next >= RP2040_FLASH_SIZE)
            return RP2040_UNSUPPORTED_PERIPHERAL;
        flash->address = next;
        if (++flash->address_bytes == 3) flash->phase = FLASH_PROGRAM_DATA;
        break;
    }
    case FLASH_PROGRAM_DATA: {
        unsigned offset = flash->address & 255u;
        flash->program_data[offset] = output;
        flash->program_written[offset] = true;
        flash->program_has_data = true;
        flash->address = (flash->address & ~UINT32_C(255)) | ((offset + 1u) & 255u);
        break;
    }
    case FLASH_READ:
        if (flash->address >= RP2040_FLASH_SIZE) {
            return RP2040_UNSUPPORTED_PERIPHERAL;
        }
        *input = flash->image[flash->address++];
        *driven = true;
        break;
    case FLASH_STATUS2:
        *input = flash->status2;
        *driven = true;
        break;
    case FLASH_STATUS1:
        *input = flash->status1 | (flash->write_enabled ? 2u : 0u);
        *driven = true;
        break;
    case FLASH_ID_DUMMY:
        if (++flash->address_bytes == 4) {
            flash->address_bytes = 0;
            flash->phase = FLASH_ID_READ;
        }
        break;
    case FLASH_ID_READ:
        if (flash->address_bytes == sizeof(flash->unique_id)) {
            return RP2040_UNSUPPORTED_PERIPHERAL;
        }
        *input = flash->unique_id[flash->address_bytes++];
        *driven = true;
        break;
    case FLASH_IGNORE:
        break;
    case FLASH_WRITE_ENABLE:
    case FLASH_WRITE_DISABLE:
    case FLASH_ERASE_READY:
        flash->phase = FLASH_IGNORE;
        break;
    default:
        return RP2040_UNSUPPORTED_PERIPHERAL;
    }
    return RP2040_OK;
}

rp2040_status rp2040_flash_quad_read(rp2040 *chip, uint32_t address_mode, uint32_t *value)
{
    rp2040_flash_state *flash = &chip->flash;
    uint32_t address = address_mode >> 8;
    if (flash->image == NULL || flash->quad_continuous) {
        return RP2040_UNSUPPORTED_PERIPHERAL;
    }
    if (!flash->status2_configured) {
        return RP2040_INPUT_UNAVAILABLE;
    }
    if ((flash->status2 & 2u) == 0 || (address_mode & 0x30u) != 0x20u ||
        address > RP2040_FLASH_SIZE - 4u) {
        return RP2040_UNSUPPORTED_PERIPHERAL;
    }
    *value = ((uint32_t)flash->image[address] << 24) |
             ((uint32_t)flash->image[address + 1] << 16) |
             ((uint32_t)flash->image[address + 2] << 8) |
             flash->image[address + 3];
    flash->quad_continuous = true;
    flash->xip_read_ready = false;
    return RP2040_OK;
}
