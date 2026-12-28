// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

/* Run one case per process: a non-cooperative session is deliberately left
 * running when the observation window ends. This is not a production runner. */
#define _POSIX_C_SOURCE 200809L
#include "session.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static const struct {
    const char *name;
    const char *source;
} cases[] = {
    { "bytecode", "import thumby\nthumby.audio.play(440,5)\nwhile True: pass\n" },
    { "catch", "import thumby\nthumby.audio.play(440,5)\nwhile True:\n try:\n  while True: pass\n except KeyboardInterrupt: pass\n" },
    { "sleep", "import thumby,time\nthumby.audio.play(440,5)\ntime.sleep(5)\n" },
    { "native", "import thumby\nthumby.audio.play(440,5)\nsum(range(100000000))\n" }
};

static void delay_ms(unsigned ms)
{
    struct timespec delay = { (time_t)(ms / 1000), (long)(ms % 1000) * 1000000L };
    nanosleep(&delay, NULL);
}

static long elapsed_ms(const struct timespec *start, const struct timespec *end)
{
    return (long)(end->tv_sec - start->tv_sec) * 1000L + (end->tv_nsec - start->tv_nsec) / 1000000L;
}

int main(int argc, char **argv)
{
    tetracheilostoma_session *session = NULL;
    tetracheilostoma_session_state state = TETRACHEILOSTOMA_SESSION_READY;
    tetracheilostoma_status result = TETRACHEILOSTOMA_OK;
    tetracheilostoma_session_tone tone;
    bool available = false;
    struct timespec start, now;
    size_t i;
    if (argc != 2) { fprintf(stderr, "usage: %s bytecode|catch|sleep|native\n", argv[0]); return 2; }
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
        if (strcmp(argv[1], cases[i].name) == 0) break;
    if (i == sizeof(cases) / sizeof(cases[0])) return 2;
    if (tetracheilostoma_session_create("stop-probe.py", cases[i].source, strlen(cases[i].source), &session) != TETRACHEILOSTOMA_SESSION_OK ||
        tetracheilostoma_session_resume(session, 0) != TETRACHEILOSTOMA_SESSION_OK) return 1;
    for (unsigned tries = 0; tries < 2000 && !available; ++tries) {
        if (tetracheilostoma_session_take_tone(session, &tone, &available) != TETRACHEILOSTOMA_SESSION_OK) return 1;
        if (!available) delay_ms(1);
    }
    if (!available) { fputs("guest did not reach marker\n", stderr); return 1; }
    delay_ms(50);
    if (clock_gettime(CLOCK_MONOTONIC, &start) != 0 ||
        tetracheilostoma_session_stop(session) != TETRACHEILOSTOMA_SESSION_OK) return 1;
    do {
        if (tetracheilostoma_session_state_get(session, &state, &result) != TETRACHEILOSTOMA_SESSION_OK ||
            clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 1;
        if (state == TETRACHEILOSTOMA_SESSION_FINISHED) break;
        delay_ms(1);
    } while (elapsed_ms(&start, &now) < 250);
    if (state == TETRACHEILOSTOMA_SESSION_FINISHED)
        printf("%s: finished after %ld ms (result %d)\n", cases[i].name, elapsed_ms(&start, &now), result);
    else
        printf("%s: still running after %ld ms\n", cases[i].name, elapsed_ms(&start, &now));
    fflush(stdout);
    _Exit(0);
}
