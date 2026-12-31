// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#define _POSIX_C_SOURCE 200809L
#include "process_session.h"
#include "../file_helpers.h"
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

static int run_case(const char *worker, const char *name, const char *source,
                    const uint8_t *driver, size_t driver_length)
{
    tetracheilostoma_process_file file = { "Games/AnotherGame/ssd1306grey.py", driver, driver_length };
    tetracheilostoma_process_start start = {
        .name = name, .source = source, .source_length = strlen(source), .files = &file, .file_count = 1
    };
    tetracheilostoma_process_session *session;
    tetracheilostoma_process_event event;
    const struct timespec delay = { 0, 1000000 };
    bool available, saw_frame = false, saw_finish = false;
    int status;
    CHECK(tetracheilostoma_process_session_create(worker, &start, &session) == 0);
    for (unsigned i = 0; i < 5000; ++i) {
        CHECK(tetracheilostoma_process_session_pump(session, &event, &available) == 0);
        tetracheilostoma_process_state state = tetracheilostoma_process_session_state(session);
        if (available && event.type == TETRACHEILOSTOMA_PROCESS_FRAME) {
            CHECK(!saw_frame && ((event.payload[0] | event.payload[THUMBY_FRAMEBUFFER_SIZE]) & 1) != 0);
            saw_frame = true;
        } else if (available && event.type == TETRACHEILOSTOMA_PROCESS_FINISH) {
            CHECK(tetracheilostoma_process_get_u32(event.payload) == TETRACHEILOSTOMA_OK);
            saw_finish = true;
        }
        if (state == TETRACHEILOSTOMA_PROCESS_READY || state == TETRACHEILOSTOMA_PROCESS_FRAME_READY)
            CHECK(tetracheilostoma_process_session_resume(session, 0) == 0);
        if (state == TETRACHEILOSTOMA_PROCESS_FINISHED) break;
        nanosleep(&delay, NULL);
    }
    CHECK(saw_frame && saw_finish);
    CHECK(tetracheilostoma_process_session_wait_timeout(session, 3000, &status) == 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    CHECK(tetracheilostoma_process_session_close(session) == 0);
    return 0;
}

int main(int argc, char **argv)
{
    static const char other_driver[] = "sentinel = 123\n";
    static const char other_game[] =
        "import ssd1306grey, thumby\n"
        "assert ssd1306grey.sentinel == 123\n"
        "thumby.display.setPixel(0, 0, 1)\n"
        "thumby.display.update()\n";
    static const char compatible_game[] =
        "from ssd1306grey import SSD1306_SPI_Grey\n"
        "display = SSD1306_SPI_Grey(True)\n"
        "display.fill(0)\n"
        "display.pixel(0, 0, 1)\n"
        "display.show()\n";
    CHECK(argc == 2 || argc == 3);
    /* A formerly special entrypoint must still import an unrelated driver. */
    CHECK(run_case(argv[1], "Journey3Dg.py", other_game, (const uint8_t *)other_driver,
                   sizeof(other_driver) - 1) == 0);
    if (argc == 3) {
        size_t length;
        unsigned char *driver = read_file(argv[2], &length);
        CHECK(driver != NULL);
        /* The supported driver works under an unrelated entrypoint name. */
        CHECK(run_case(argv[1], "DifferentGame.py", compatible_game, driver, length) == 0);
        free(driver);
    }
    return 0;
}
