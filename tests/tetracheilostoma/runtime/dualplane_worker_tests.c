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
    tetracheilostoma_process_file file = { "Games/AnotherGame/display.py", driver, driver_length };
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
        "import display, thumby\n"
        "assert display.sentinel == 123\n"
        "thumby.display.setPixel(0, 0, 1)\n"
        "thumby.display.update()\n";
    static const char compatible_game[] =
        "from display import display, display_buffer\n"
        "assert len(display.buffer) == 360 and len(display_buffer) == 720\n"
        "display.buffer[0] = 1\n"
        "display_buffer[360] = 2\n"
        "display.update()\n";
    CHECK(argc == 2 || argc == 3);
    /* Unrelated modules named display must retain their own behavior. */
    CHECK(run_case(argv[1], "Other.py", other_game, (const uint8_t *)other_driver,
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
