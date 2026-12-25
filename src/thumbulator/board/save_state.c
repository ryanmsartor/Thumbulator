// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"

#include <stdlib.h>
#include <string.h>

enum {
    THUMBY_SAVE_HEADER_SIZE = 64,
    THUMBY_SAVE_VERSION = 1,
    THUMBY_SAVE_MAGIC_SIZE = 8,
    THUMBY_SAVE_CPU_SIZE = 152,
    THUMBY_SAVE_SSD1306_SIZE = 5232
};

static const uint8_t thumby_save_magic[THUMBY_SAVE_MAGIC_SIZE] = {
    'T', 'H', 'U', 'M', 'B', 'Y', 'S', '1'
};

typedef struct {
    uint8_t *bytes;
    size_t size;
    size_t offset;
} thumby_save_writer;

static void put_u32_le(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

static void put_u64_le(uint8_t *bytes, uint64_t value)
{
    unsigned i;
    for (i = 0; i < 8; ++i) bytes[i] = (uint8_t)(value >> (i * 8));
}

static uint32_t get_u32_le(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static uint64_t get_u64_le(const uint8_t *bytes)
{
    uint64_t value = 0;
    unsigned i;
    for (i = 0; i < 8; ++i) value |= (uint64_t)bytes[i] << (i * 8);
    return value;
}

static void write_bytes(thumby_save_writer *writer, const void *data, size_t size)
{
    memcpy(writer->bytes + writer->offset, data, size);
    writer->offset += size;
}

static void write_u32(thumby_save_writer *writer, uint32_t value)
{
    put_u32_le(writer->bytes + writer->offset, value);
    writer->offset += 4;
}

static void write_u64(thumby_save_writer *writer, uint64_t value)
{
    put_u64_le(writer->bytes + writer->offset, value);
    writer->offset += 8;
}

static void write_cpu(thumby_save_writer *writer, const rp2040_cpu *cpu)
{
    unsigned i;
    for (i = 0; i < 16; ++i) write_u32(writer, cpu->registers[i]);
    write_u32(writer, cpu->vector_table_offset);
    write_u32(writer, cpu->system_control);
    for (i = 0; i < 8; ++i) write_u32(writer, cpu->interrupt_priority[i]);
    write_u32(writer, cpu->interrupt_pending);
    write_u32(writer, cpu->interrupt_enabled);
    write_u32(writer, cpu->active_exception);
    write_u32(writer, cpu->primask ? 1u : 0u);
    write_u32(writer, cpu->negative ? 1u : 0u);
    write_u32(writer, cpu->zero ? 1u : 0u);
    write_u32(writer, cpu->carry ? 1u : 0u);
    write_u32(writer, cpu->overflow ? 1u : 0u);
    write_u32(writer, cpu->event_pending ? 1u : 0u);
    write_u32(writer, cpu->event_state_known ? 1u : 0u);
    write_u32(writer, cpu->waiting_for_event ? 1u : 0u);
    write_u32(writer, cpu->waiting_for_interrupt ? 1u : 0u);
}

static void write_ssd1306(thumby_save_writer *writer, const ssd1306 *display)
{
    unsigned i, j;
    for (i = 0; i < 8; ++i) write_bytes(writer, display->ram[i], 128);
    for (i = 0; i < 8; ++i)
        for (j = 0; j < 128; ++j)
            write_u32(writer, display->ram_valid[i][j] ? 1u : 0u);
    write_u32(writer, display->column_start);
    write_u32(writer, display->column_end);
    write_u32(writer, display->column);
    write_u32(writer, display->page_start);
    write_u32(writer, display->page_end);
    write_u32(writer, display->page);
    write_u32(writer, display->addressing_mode);
    write_u32(writer, display->command);
    write_u32(writer, display->argument);
    write_u32(writer, display->arguments_remaining);
    write_u32(writer, display->start_line);
    write_u32(writer, display->display_offset);
    write_u32(writer, display->multiplex);
    write_u32(writer, display->contrast);
    write_u32(writer, display->clock);
    write_u32(writer, display->precharge);
    write_u32(writer, display->com_pins);
    write_u32(writer, display->vcomh);
    write_u32(writer, display->charge_pump);
    write_u32(writer, display->ssd1315_iref);
    write_u32(writer, display->ssd1315_iref_enabled ? 1u : 0u);
    write_u32(writer, display->experimental_short_multiplex ? 1u : 0u);
    write_u32(writer, display->experimental_grayscale_nop ? 1u : 0u);
    write_u32(writer, display->segment_remap ? 1u : 0u);
    write_u32(writer, display->com_remap ? 1u : 0u);
    write_u32(writer, display->entire_display_on ? 1u : 0u);
    write_u32(writer, display->inverse ? 1u : 0u);
    write_u32(writer, display->display_on ? 1u : 0u);
}

static size_t peripherals_save_size(void)
{
    size_t size = 0;
    unsigned i;
    size += 2 * 4 * 2;
    size += 2 * 4 * 2;
    size += 2 * 4;
    size += 2 * 4;
    size += 2 * 4;
    size += 2 * 4;
    size += 4 * 4;
    size += 3 * 4;
    size += 4;
    size += 4 * 4;
    size += 2 * 4;
    size += 4 * 3;
    size += 4;
    size += 4;
    size += 4;
    size += 4 * 2;
    size += 33 * 4;
    size += 30 * 4;
    size += 4 * 3;
    size += 4 * 8;
    size += 4 * 4;
    size += 4;
    size += 6 * 4;
    size += 7 * 4;
    size += 8;
    size += 4 * 4;
    size += 4;
    size += 4 * 4;
    size += 4;
    size += 4 * 4;
    size += 8;
    size += 8 * 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4 * 2;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 8;
    size += 4 * 2;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 4;
    size += 3 * 4;
    size += 2 * 4;
    size += 2 * 4;
    size += 2 * (8 * 2 + 8 * 2 + 8);
    size += 12 * 5 * 4;
    size += 4;
    size += 8 * (7 * 4);
    size += 4;
    size += 16 * 4;
    size += 4 * 13;
    size += RP2040_USBCTRL_DPRAM_SIZE;
    size += RP2040_USBCTRL_DPRAM_SIZE;
    size += 2 * 32 * 2;
    size += 2 * 32 * 4;
    size += 7 * 4;
    size += 16 * 4;
    size += 4;
    size += 2 * (8 * 4 + 8 * 4 + 4 * 6);
    size += 4;
    (void)i;
    return size;
}

static uint32_t checksum(const uint8_t *bytes, size_t size)
{
    uint32_t value = UINT32_C(2166136261);
    size_t i;
    for (i = 0; i < size; ++i)
        value = (value ^ bytes[i]) * UINT32_C(16777619);
    return value;
}

static uint64_t fingerprint(const uint8_t *bytes, size_t size)
{
    uint64_t value = UINT64_C(14695981039346656037);
    size_t i;
    for (i = 0; i < size; ++i)
        value = (value ^ bytes[i]) * UINT64_C(1099511628211);
    return value;
}

static size_t flash_image_size(const thumby_machine *machine)
{
    if (machine == NULL) return 0;
    if (machine->chip.flash.writable_image != NULL) return RP2040_FLASH_SIZE;
    if (machine->chip.flash.image != NULL) return RP2040_FLASH_SIZE;
    return 0;
}

size_t thumby_machine_save_size(const thumby_machine *machine)
{
    size_t size = THUMBY_SAVE_HEADER_SIZE;
    if (machine == NULL) return 0;
    (void)peripherals_save_size;
    size += RP2040_BOOTROM_SIZE;
    if (flash_image_size(machine) != RP2040_FLASH_SIZE) return 0;
    size += RP2040_FLASH_SIZE;
    size += RP2040_SRAM_SIZE;
    size += THUMBY_SAVE_CPU_SIZE * 2;
    size += sizeof(rp2040_peripherals);
    size += sizeof(rp2040_divider_state);
    size += sizeof(rp2040_intercore_fifo) * 2;
        size += sizeof(uint32_t) * 2;
    size += sizeof(uint32_t) * 8;
        size += sizeof(uint32_t) * 13;
        size += sizeof(machine->chip.flash.unique_id);
        size += sizeof(machine->chip.flash.program_data);
        size += sizeof(machine->chip.flash.program_written) * 4;
        size += THUMBY_SAVE_SSD1306_SIZE;
        size += sizeof(uint32_t) * 7;
        size += sizeof(uint32_t) * 9;
    return size;
}

thumby_machine_status thumby_machine_save(const thumby_machine *machine,
                                         uint8_t *data, size_t size)
{
    thumby_save_writer writer;
    uint64_t bootrom_fingerprint;
    uint64_t flash_fingerprint;
    uint32_t payload_size;
    uint32_t checksum_value;
    const uint8_t *flash;
    uint32_t machine_state_size;
    unsigned i;

    if (machine == NULL || !machine->initialized) return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (data == NULL || size != thumby_machine_save_size(machine))
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    flash = machine->chip.flash.image;
    if (flash == NULL) return THUMBY_MACHINE_INVALID_ARGUMENT;

    memset(data, 0, size);
    memcpy(data, thumby_save_magic, THUMBY_SAVE_MAGIC_SIZE);
    put_u32_le(data + 8, THUMBY_SAVE_VERSION);
    put_u32_le(data + 12, THUMBY_SAVE_HEADER_SIZE);
    payload_size = (uint32_t)(size - THUMBY_SAVE_HEADER_SIZE);
    put_u32_le(data + 16, payload_size);
    bootrom_fingerprint = fingerprint(machine->chip.bootrom, RP2040_BOOTROM_SIZE);
    flash_fingerprint = fingerprint(flash, RP2040_FLASH_SIZE);
    put_u64_le(data + 20, bootrom_fingerprint);
    put_u64_le(data + 28, flash_fingerprint);
    put_u32_le(data + 40, THUMBY_SAVE_HEADER_SIZE);
    machine_state_size = payload_size;
    put_u32_le(data + 44, machine_state_size);
    put_u32_le(data + 48, UINT32_C(1));
    put_u32_le(data + 52, THUMBY_SAVE_CPU_SIZE);
    put_u32_le(data + 56, (uint32_t)sizeof(rp2040_peripherals));
    put_u32_le(data + 60, THUMBY_SAVE_SSD1306_SIZE);

    writer.bytes = data;
    writer.size = size;
    writer.offset = THUMBY_SAVE_HEADER_SIZE;
    write_bytes(&writer, machine->chip.bootrom, RP2040_BOOTROM_SIZE);
    write_bytes(&writer, flash, RP2040_FLASH_SIZE);
    write_bytes(&writer, machine->chip.sram, RP2040_SRAM_SIZE);
    write_cpu(&writer, &machine->chip.cpu);
    write_cpu(&writer, &machine->chip.core1);
    write_bytes(&writer, &machine->chip.peripherals, sizeof(rp2040_peripherals));
    write_bytes(&writer, &machine->chip.core1_divider, sizeof(rp2040_divider_state));
    write_bytes(&writer, &machine->chip.intercore_fifo, sizeof(rp2040_intercore_fifo) * 2);
    write_bytes(&writer, &machine->chip.intercore_errors, sizeof(uint32_t) * 2);
    write_u32(&writer, machine->chip.active_core);
    write_u32(&writer, machine->chip.experimental_multicore ? 1u : 0u);
    write_u32(&writer, machine->chip.experimental_core1_dormant ? 1u : 0u);
    write_u32(&writer, machine->chip.qspi_input_levels);
    write_u32(&writer, machine->chip.qspi_inputs_configured ? 1u : 0u);
    write_u32(&writer, machine->chip.usb_disconnected ? 1u : 0u);
    write_u32(&writer, machine->chip.fault_address);
    write_u32(&writer, machine->chip.fault_instruction);

    write_u32(&writer, machine->chip.flash.address);
    write_u32(&writer, machine->chip.flash.phase);
    write_u32(&writer, machine->chip.flash.address_bytes);
    write_u32(&writer, machine->chip.flash.status1);
    write_u32(&writer, machine->chip.flash.status2);
    write_u32(&writer, machine->chip.flash.status1_configured ? 1u : 0u);
    write_u32(&writer, machine->chip.flash.status2_configured ? 1u : 0u);
    write_u32(&writer, machine->chip.flash.unique_id_configured ? 1u : 0u);
    write_u32(&writer, machine->chip.flash.quad_continuous ? 1u : 0u);
    write_u32(&writer, machine->chip.flash.write_enabled ? 1u : 0u);
    write_u32(&writer, machine->chip.flash.program_has_data ? 1u : 0u);
    write_u32(&writer, machine->chip.flash.writable_image != NULL ? 1u : 0u);
    write_u32(&writer, machine->chip.flash.editor_program_image != NULL ? 1u : 0u);
    write_bytes(&writer, machine->chip.flash.unique_id, sizeof(machine->chip.flash.unique_id));
    write_bytes(&writer, machine->chip.flash.program_data, sizeof(machine->chip.flash.program_data));
    for (i = 0; i < sizeof(machine->chip.flash.program_written); ++i)
        write_u32(&writer, machine->chip.flash.program_written[i] ? 1u : 0u);

    write_ssd1306(&writer, &machine->display.controller);
    write_u32(&writer, machine->display.reset_asserted ? 1u : 0u);
    write_u32(&writer, machine->display.experimental_ssd1315_iref ? 1u : 0u);
    write_u32(&writer, machine->display.experimental_short_multiplex ? 1u : 0u);
    write_u32(&writer, machine->display.experimental_grayscale_nop ? 1u : 0u);
    write_u32(&writer, machine->display.short_multiplex_seen ? 1u : 0u);
    write_u32(&writer, (uint32_t)machine->display.spi_status);
    write_u32(&writer, machine->display.rejected_frame);

    write_u32(&writer, (uint32_t)machine->cpu_status);
    write_u32(&writer, (uint32_t)machine->display_status);
    write_u32(&writer, (uint32_t)machine->clock_status);
    write_u32(&writer, machine->gpio_levels);
    write_u32(&writer, machine->gpio_configured ? 1u : 0u);
    write_u32(&writer, machine->core1_pending ? 1u : 0u);
    write_u32(&writer, machine->core0_waiting ? 1u : 0u);
    write_u32(&writer, machine->fault_core);
    write_u32(&writer, machine->initialized ? 1u : 0u);

    if (writer.offset != size) return THUMBY_MACHINE_INVALID_ARGUMENT;
    checksum_value = checksum(data + THUMBY_SAVE_HEADER_SIZE,
                               size - THUMBY_SAVE_HEADER_SIZE);
    put_u32_le(data + 36, checksum_value);
    return THUMBY_MACHINE_OK;
}

typedef struct {
    const uint8_t *bytes;
    size_t size;
    size_t offset;
} thumby_save_reader;

static const uint8_t *read_bytes(thumby_save_reader *reader, size_t size)
{
    const uint8_t *result;
    if (reader->offset > reader->size || size > reader->size - reader->offset)
        return NULL;
    result = reader->bytes + reader->offset;
    reader->offset += size;
    return result;
}

static uint32_t read_u32(thumby_save_reader *reader)
{
    const uint8_t *bytes = read_bytes(reader, 4);
    return bytes != NULL ? get_u32_le(bytes) : 0;
}

static uint64_t read_u64(thumby_save_reader *reader)
{
    const uint8_t *bytes = read_bytes(reader, 8);
    return bytes != NULL ? get_u64_le(bytes) : 0;
}

static thumby_save_reader *read_cpu(thumby_save_reader *reader, rp2040_cpu *cpu)
{
    unsigned i;
    for (i = 0; i < 16; ++i) cpu->registers[i] = read_u32(reader);
    cpu->vector_table_offset = read_u32(reader);
    cpu->system_control = read_u32(reader);
    for (i = 0; i < 8; ++i) cpu->interrupt_priority[i] = read_u32(reader);
    cpu->interrupt_pending = read_u32(reader);
    cpu->interrupt_enabled = read_u32(reader);
    cpu->active_exception = read_u32(reader);
    cpu->primask = read_u32(reader) != 0;
    cpu->negative = read_u32(reader) != 0;
    cpu->zero = read_u32(reader) != 0;
    cpu->carry = read_u32(reader) != 0;
    cpu->overflow = read_u32(reader) != 0;
    cpu->event_pending = read_u32(reader) != 0;
    cpu->event_state_known = read_u32(reader) != 0;
    cpu->waiting_for_event = read_u32(reader) != 0;
    cpu->waiting_for_interrupt = read_u32(reader) != 0;
    return reader;
}

static thumby_save_reader *read_ssd1306(thumby_save_reader *reader, ssd1306 *display)
{
    unsigned i, j;
    const uint8_t *bytes;
    for (i = 0; i < 8; ++i) {
        bytes = read_bytes(reader, 128);
        if (bytes == NULL) return NULL;
        memcpy(display->ram[i], bytes, 128);
    }
    for (i = 0; i < 8; ++i)
        for (j = 0; j < 128; ++j)
            display->ram_valid[i][j] = read_u32(reader) != 0;
    display->column_start = (uint8_t)read_u32(reader);
    display->column_end = (uint8_t)read_u32(reader);
    display->column = (uint8_t)read_u32(reader);
    display->page_start = (uint8_t)read_u32(reader);
    display->page_end = (uint8_t)read_u32(reader);
    display->page = (uint8_t)read_u32(reader);
    display->addressing_mode = (uint8_t)read_u32(reader);
    display->command = (uint8_t)read_u32(reader);
    display->argument = (uint8_t)read_u32(reader);
    display->arguments_remaining = (uint8_t)read_u32(reader);
    display->start_line = (uint8_t)read_u32(reader);
    display->display_offset = (uint8_t)read_u32(reader);
    display->multiplex = (uint8_t)read_u32(reader);
    display->contrast = (uint8_t)read_u32(reader);
    display->clock = (uint8_t)read_u32(reader);
    display->precharge = (uint8_t)read_u32(reader);
    display->com_pins = (uint8_t)read_u32(reader);
    display->vcomh = (uint8_t)read_u32(reader);
    display->charge_pump = (uint8_t)read_u32(reader);
    display->ssd1315_iref = (uint8_t)read_u32(reader);
    display->ssd1315_iref_enabled = read_u32(reader) != 0;
    display->experimental_short_multiplex = read_u32(reader) != 0;
    display->experimental_grayscale_nop = read_u32(reader) != 0;
    display->segment_remap = read_u32(reader) != 0;
    display->com_remap = read_u32(reader) != 0;
    display->entire_display_on = read_u32(reader) != 0;
    display->inverse = read_u32(reader) != 0;
    display->display_on = read_u32(reader) != 0;
    return reader;
}

static thumby_machine_status validate_loaded_machine(const thumby_machine *machine)
{
    if (machine == NULL) return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (!machine->initialized || machine->chip.active_core > 1)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (machine->chip.qspi_input_levels > UINT32_C(0x3f))
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (machine->chip.flash.address > RP2040_FLASH_SIZE ||
        machine->chip.flash.address_bytes > 3 ||
        machine->chip.flash.phase > 13)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (machine->fault_core > 1)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    return THUMBY_MACHINE_OK;
}

thumby_machine_status thumby_machine_load(thumby_machine *machine,
                                         const uint8_t *data, size_t size)
{
    thumby_machine temp;
    thumby_save_reader reader;
    uint8_t *flash_backing;
    uint8_t *temp_flash;
    const uint8_t *section;
    uint32_t payload_size, checksum_value, machine_state_size;
    uint64_t bootrom_fingerprint;
    uint64_t saved_flash_fingerprint;
    unsigned i;

    if (machine == NULL || !machine->initialized || data == NULL)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (size != thumby_machine_save_size(machine))
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (memcmp(data, thumby_save_magic, THUMBY_SAVE_MAGIC_SIZE) != 0)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (get_u32_le(data + 8) != THUMBY_SAVE_VERSION ||
        get_u32_le(data + 12) != THUMBY_SAVE_HEADER_SIZE ||
        get_u32_le(data + 48) != UINT32_C(1))
        return THUMBY_MACHINE_INVALID_ARGUMENT;

    payload_size = get_u32_le(data + 16);
    machine_state_size = get_u32_le(data + 44);
    if (payload_size != size - THUMBY_SAVE_HEADER_SIZE ||
        machine_state_size != payload_size ||
        get_u32_le(data + 52) != THUMBY_SAVE_CPU_SIZE ||
        get_u32_le(data + 56) != sizeof(rp2040_peripherals) ||
        get_u32_le(data + 60) != THUMBY_SAVE_SSD1306_SIZE)
        return THUMBY_MACHINE_INVALID_ARGUMENT;

    checksum_value = get_u32_le(data + 36);
    if (checksum(data + THUMBY_SAVE_HEADER_SIZE, size - THUMBY_SAVE_HEADER_SIZE) != checksum_value)
        return THUMBY_MACHINE_INVALID_ARGUMENT;

    bootrom_fingerprint = get_u64_le(data + 20);
    if (bootrom_fingerprint != fingerprint(machine->chip.bootrom, RP2040_BOOTROM_SIZE))
        return THUMBY_MACHINE_INVALID_ARGUMENT;

    flash_backing = machine->chip.flash.writable_image;
    if (flash_backing == NULL) return THUMBY_MACHINE_INVALID_ARGUMENT;
    saved_flash_fingerprint = get_u64_le(data + 28);
    if (fingerprint(flash_backing, RP2040_FLASH_SIZE) != saved_flash_fingerprint)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (fingerprint(data + THUMBY_SAVE_HEADER_SIZE + RP2040_BOOTROM_SIZE,
                    RP2040_FLASH_SIZE) != saved_flash_fingerprint)
        return THUMBY_MACHINE_INVALID_ARGUMENT;

    temp_flash = (uint8_t *)malloc(RP2040_FLASH_SIZE);
    if (temp_flash == NULL) return THUMBY_MACHINE_INVALID_ARGUMENT;
    temp = *machine;

    reader.bytes = data;
    reader.size = size;
    reader.offset = THUMBY_SAVE_HEADER_SIZE;

    section = read_bytes(&reader, RP2040_BOOTROM_SIZE);
    if (section == NULL) goto invalid;
    memcpy(temp.chip.bootrom, section, RP2040_BOOTROM_SIZE);

    section = read_bytes(&reader, RP2040_FLASH_SIZE);
    if (section == NULL) goto invalid;
    memcpy(temp_flash, section, RP2040_FLASH_SIZE);

    section = read_bytes(&reader, RP2040_SRAM_SIZE);
    if (section == NULL) goto invalid;
    memcpy(temp.chip.sram, section, RP2040_SRAM_SIZE);

    read_cpu(&reader, &temp.chip.cpu);
    read_cpu(&reader, &temp.chip.core1);
    section = read_bytes(&reader, sizeof(rp2040_peripherals));
    if (section == NULL) goto invalid;
    memcpy(&temp.chip.peripherals, section, sizeof(rp2040_peripherals));
    section = read_bytes(&reader, sizeof(rp2040_divider_state));
    if (section == NULL) goto invalid;
    memcpy(&temp.chip.core1_divider, section, sizeof(rp2040_divider_state));
    section = read_bytes(&reader, sizeof(rp2040_intercore_fifo) * 2);
    if (section == NULL) goto invalid;
    memcpy(temp.chip.intercore_fifo, section, sizeof(rp2040_intercore_fifo) * 2);
    section = read_bytes(&reader, sizeof(uint32_t) * 2);
    if (section == NULL) goto invalid;
    memcpy(temp.chip.intercore_errors, section, sizeof(uint32_t) * 2);

    temp.chip.active_core = read_u32(&reader);
    temp.chip.experimental_multicore = read_u32(&reader) != 0;
    temp.chip.experimental_core1_dormant = read_u32(&reader) != 0;
    temp.chip.qspi_input_levels = read_u32(&reader);
    temp.chip.qspi_inputs_configured = read_u32(&reader) != 0;
    temp.chip.usb_disconnected = read_u32(&reader) != 0;
    temp.chip.fault_address = read_u32(&reader);
    temp.chip.fault_instruction = (uint16_t)read_u32(&reader);

    temp.chip.flash.address = read_u32(&reader);
    temp.chip.flash.phase = read_u32(&reader);
    temp.chip.flash.address_bytes = read_u32(&reader);
    temp.chip.flash.status1 = (uint8_t)read_u32(&reader);
    temp.chip.flash.status2 = (uint8_t)read_u32(&reader);
    temp.chip.flash.status1_configured = read_u32(&reader) != 0;
    temp.chip.flash.status2_configured = read_u32(&reader) != 0;
    temp.chip.flash.unique_id_configured = read_u32(&reader) != 0;
    temp.chip.flash.quad_continuous = read_u32(&reader) != 0;
    temp.chip.flash.write_enabled = read_u32(&reader) != 0;
    temp.chip.flash.program_has_data = read_u32(&reader) != 0;
    (void)read_u32(&reader);
    temp.chip.flash.writable_image = temp_flash;
    temp.chip.flash.editor_program_image =
        read_u32(&reader) != 0 ? temp_flash : NULL;
    section = read_bytes(&reader, sizeof(temp.chip.flash.unique_id));
    if (section == NULL) goto invalid;
    memcpy(temp.chip.flash.unique_id, section, sizeof(temp.chip.flash.unique_id));
    section = read_bytes(&reader, sizeof(temp.chip.flash.program_data));
    if (section == NULL) goto invalid;
    memcpy(temp.chip.flash.program_data, section, sizeof(temp.chip.flash.program_data));
    for (i = 0; i < sizeof(temp.chip.flash.program_written); ++i)
        temp.chip.flash.program_written[i] = read_u32(&reader) != 0;

    if (read_ssd1306(&reader, &temp.display.controller) == NULL) goto invalid;
    temp.display.reset_asserted = read_u32(&reader) != 0;
    temp.display.experimental_ssd1315_iref = read_u32(&reader) != 0;
    temp.display.experimental_short_multiplex = read_u32(&reader) != 0;
    temp.display.experimental_grayscale_nop = read_u32(&reader) != 0;
    temp.display.short_multiplex_seen = read_u32(&reader) != 0;
    temp.display.spi_status = (rp2040_status)read_u32(&reader);
    temp.display.rejected_frame = (uint16_t)read_u32(&reader);

    temp.cpu_status = (rp2040_status)read_u32(&reader);
    temp.display_status = (thumby_display_status)read_u32(&reader);
    temp.clock_status = (rp2040_status)read_u32(&reader);
    temp.gpio_levels = read_u32(&reader);
    temp.gpio_configured = read_u32(&reader) != 0;
    temp.core1_pending = read_u32(&reader) != 0;
    temp.core0_waiting = read_u32(&reader) != 0;
    temp.fault_core = read_u32(&reader);
    temp.initialized = read_u32(&reader) != 0;

    if (reader.offset != size) goto invalid;
    if (validate_loaded_machine(&temp) != THUMBY_MACHINE_OK) goto invalid;

    memcpy(flash_backing, temp_flash, RP2040_FLASH_SIZE);
    temp.chip.flash.image = flash_backing;
    temp.chip.flash.writable_image = flash_backing;
    temp.chip.flash.editor_program_image =
        temp.chip.flash.editor_program_image != NULL ? flash_backing : NULL;
    *machine = temp;
    free(temp_flash);
    return THUMBY_MACHINE_OK;

invalid:
    free(temp_flash);
    return THUMBY_MACHINE_INVALID_ARGUMENT;
}
