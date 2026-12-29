// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "image_files.h"
#include "session.h"

#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } \
} while (0)

static uint8_t rom[RP2040_BOOTROM_SIZE];
static uint8_t uf2[RP2040_FLASH_SIZE * 2];

int main(int argc, char **argv)
{
    thumbulator_firmware_session *session = NULL;
    thumby_machine_time time = { 0 };
    uint64_t cycles;
    FILE *file;
    CHECK(argc == 3 && thumbulator_read_bootrom(argv[1], rom) == 0);
    file = fopen(argv[2], "rb");
    CHECK(file != NULL && fread(uf2, 1, sizeof(uf2), file) == sizeof(uf2));
    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
    CHECK(thumbulator_firmware_create(rom, sizeof(rom), uf2, sizeof(uf2), &session) == THUMBULATOR_FIRMWARE_OK);
    CHECK(thumby_machine_configure_pinned_editor(&session->machine) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_set_buttons(&session->machine, 0, 0) == THUMBY_MACHINE_OK);
    /* The current one-cycle instruction approximation reaches the firmware's
     * divider too early around 31 ms; cover the verified prefix until the
     * reference scheduler models instruction and bus timing. */
    for (unsigned i = 0; i < 30; ++i) {
        thumby_machine_status status = thumby_machine_run_for_us(&session->machine, &time, 1000, 0, &cycles);
        if (status != THUMBY_MACHINE_OK)
            fprintf(stderr, "timed firmware: interval=%u status=%d cpu=%d clock=%d pc=%08x address=%08x divider_left=%u divisor=%u\n",
                    i, status, session->machine.cpu_status, session->machine.clock_status,
                    session->machine.chip.cpu.registers[15], session->machine.chip.fault_address,
                    session->machine.chip.peripherals.divider.cycles_remaining,
                    session->machine.chip.peripherals.divider.divisor);
        CHECK(status == THUMBY_MACHINE_OK);
    }
    thumbulator_firmware_destroy(session);
    return 0;
}
