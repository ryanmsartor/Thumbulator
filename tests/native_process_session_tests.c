// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "process_session.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static bool wait_state(thumbulator_process_session *session, thumbulator_process_state expected,
                       thumbulator_process_event *event, bool *got)
{
    const struct timespec delay = { 0, 1000000 };
    unsigned i;
    *got = false;
    for (i = 0; i < 3000; ++i) {
        bool available;
        if (thumbulator_process_session_pump(session, event, &available) != 0) return false;
        if (available) *got = true;
        if (thumbulator_process_session_state(session) == expected) return true;
        if (available) return false;
        nanosleep(&delay, NULL);
    }
    return false;
}

static int forced_stop(const char *worker, const char *source)
{
    thumbulator_process_start start = { "stuck.py", source, strlen(source), NULL, 0 };
    thumbulator_process_session *session;
    thumbulator_process_event event;
    const struct timespec delay = { 0, 1000000 };
    bool got, done = false;
    int status;
    unsigned i;
    CHECK(thumbulator_process_session_create(worker, &start, &session) == 0);
    CHECK(wait_state(session, THUMBULATOR_PROCESS_READY, &event, &got));
    CHECK(thumbulator_process_session_resume(session, 0) == 0);
    for (i = 0; i < 3000; ++i) {
        CHECK(thumbulator_process_session_pump(session, &event, &got) == 0);
        if (got) break;
        nanosleep(&delay, NULL);
    }
    CHECK(got && event.type == THUMBULATOR_PROCESS_TONE);
    {
        const struct timespec settle = { 0, 50000000 };
        nanosleep(&settle, NULL);
        CHECK(thumbulator_process_session_reap(session, &done, &status) == 0 && !done);
    }
    CHECK(thumbulator_process_session_stop(session) == 0);
    for (i = 0; i < 3000 && !done; ++i) {
        CHECK(thumbulator_process_session_reap(session, &done, &status) == 0);
        if (!done) nanosleep(&delay, NULL);
    }
    CHECK(done && WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
    CHECK(thumbulator_process_session_close(session) == 0);
    return 0;
}

int main(int argc, char **argv)
{
    static const char source[] =
        "import thumby\n"
        "thumby.audio.play(250, 4)\n"
        "thumby.display.setPixel(1, 2, 1)\n"
        "thumby.display.update()\n"
        "assert thumby.buttonA.pressed()\n";
    thumbulator_process_start start = { "test.py", source, sizeof(source) - 1, NULL, 0 };
    thumbulator_process_session *session;
    thumbulator_process_event event;
    bool got, done = false;
    int wait_status;
    unsigned i;
    const struct timespec delay = { 0, 1000000 };
    CHECK(argc == 2);
    CHECK(thumbulator_process_session_create(argv[1], &start, &session) == 0);
    {
        thumbulator_process_session *invalid = session;
        CHECK(thumbulator_process_session_create(NULL, &start, &invalid) == EINVAL && invalid == NULL);
        invalid = session;
        CHECK(thumbulator_process_session_create(argv[1], NULL, &invalid) == EINVAL && invalid == NULL);
    }
    CHECK(wait_state(session, THUMBULATOR_PROCESS_READY, &event, &got) && !got);
    CHECK(thumbulator_process_session_resume(session, 0) == 0);
    for (i = 0; i < 3000; ++i) {
        CHECK(thumbulator_process_session_pump(session, &event, &got) == 0);
        if (got) break;
        nanosleep(&delay, NULL);
    }
    CHECK(got && event.type == THUMBULATOR_PROCESS_TONE &&
          thumbulator_process_get_u32(event.payload + 1) == 250);
    CHECK(wait_state(session, THUMBULATOR_PROCESS_FRAME_READY, &event, &got) && got &&
          event.type == THUMBULATOR_PROCESS_FRAME && (event.payload[1] & 4) != 0);
    CHECK(thumbulator_process_session_resume(session, THUMBULATOR_BUTTON_A) == 0);
    CHECK(wait_state(session, THUMBULATOR_PROCESS_FINISHED, &event, &got) && got &&
          thumbulator_process_get_u32(event.payload) == THUMBULATOR_NATIVE_OK);
    for (i = 0; i < 3000 && !done; ++i) {
        CHECK(thumbulator_process_session_reap(session, &done, &wait_status) == 0);
        if (!done) nanosleep(&delay, NULL);
    }
    CHECK(done && thumbulator_process_session_close(session) == 0);
    CHECK(forced_stop(argv[1],
                      "import thumby\nthumby.audio.play(440, 5)\n"
                      "while True:\n"
                      "    try:\n"
                      "        while True: pass\n"
                      "    except KeyboardInterrupt:\n"
                      "        pass\n") == 0);
    CHECK(forced_stop(argv[1],
                      "import thumby, time\nthumby.audio.play(440, 5)\n"
                      "time.sleep(60)\n") == 0);
    return 0;
}
