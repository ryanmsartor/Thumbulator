// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _GNU_SOURCE
#include "process_session.h"
#include "replay.h"
#include "worker_clock.h"
#ifdef __linux__
#include "worker_image.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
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

static bool wait_state(tetracheilostoma_process_session *session, tetracheilostoma_process_state expected,
                       tetracheilostoma_process_event *event, bool *got)
{
    const struct timespec delay = { 0, 1000000 };
    unsigned i;
    *got = false;
    for (i = 0; i < 3000; ++i) {
        bool available;
        {
            int error = tetracheilostoma_process_session_pump(session, event, &available);
            if (error != 0) {
                fprintf(stderr, "process pump error=%d state=%d expected=%d\n", error,
                        tetracheilostoma_process_session_state(session), expected);
                return false;
            }
        }
        if (available) *got = true;
        if (tetracheilostoma_process_session_state(session) == expected) return true;
        if (available) return false;
        nanosleep(&delay, NULL);
    }
    return false;
}

static int forced_stop(const char *worker, const char *source)
{
    tetracheilostoma_process_start start = { "stuck.py", source, strlen(source), NULL, 0 };
    tetracheilostoma_process_session *session;
    tetracheilostoma_process_event event;
    const struct timespec delay = { 0, 1000000 };
    bool got, done = false;
    int status;
    unsigned i;
    struct timespec stop_start, stop_end;
    CHECK(tetracheilostoma_process_session_create(worker, &start, &session) == 0);
    CHECK(wait_state(session, TETRACHEILOSTOMA_PROCESS_READY, &event, &got));
    CHECK(tetracheilostoma_process_session_resume(session, 0) == 0);
    for (i = 0; i < 3000; ++i) {
        CHECK(tetracheilostoma_process_session_pump(session, &event, &got) == 0);
        if (got) break;
        nanosleep(&delay, NULL);
    }
    CHECK(got && event.type == TETRACHEILOSTOMA_PROCESS_TONE);
    {
        const struct timespec settle = { 0, 50000000 };
        nanosleep(&settle, NULL);
        CHECK(tetracheilostoma_process_session_reap(session, &done, &status) == 0 && !done);
    }
    CHECK(tetracheilostoma_process_session_wait_timeout(session, 10, &status) == ETIMEDOUT);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &stop_start) == 0);
    CHECK(tetracheilostoma_process_session_stop(session) == 0);
    CHECK(tetracheilostoma_process_session_wait_timeout(session, 3000, &status) == 0);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &stop_end) == 0);
    fprintf(stderr, "stuck worker SIGKILL-to-reap: elapsed=%lldms\n",
            (long long)(stop_end.tv_sec - stop_start.tv_sec) * 1000LL +
            (stop_end.tv_nsec - stop_start.tv_nsec) / 1000000LL);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
    CHECK(tetracheilostoma_process_session_close(session) == 0);
    return 0;
}

static int wait_through_sleep(const char *worker)
{
    static const char source[] = "import time, thumby\ntime.sleep_ms(150)\nthumby.display.update()\n";
    tetracheilostoma_process_start start = { "sleep.py", source, sizeof(source) - 1, NULL, 0 };
    tetracheilostoma_process_session *session;
    tetracheilostoma_process_event event;
    bool got;
    int status;
    CHECK(tetracheilostoma_process_session_create(worker, &start, &session) == 0);
    CHECK(wait_state(session, TETRACHEILOSTOMA_PROCESS_READY, &event, &got));
    CHECK(tetracheilostoma_process_session_resume(session, 0) == 0);
    CHECK(wait_state(session, TETRACHEILOSTOMA_PROCESS_FRAME_READY, &event, &got) && got &&
          event.type == TETRACHEILOSTOMA_PROCESS_FRAME);
    CHECK(tetracheilostoma_process_session_stop(session) == 0);
    CHECK(tetracheilostoma_process_session_wait_timeout(session, 3000, &status) == 0);
    CHECK(tetracheilostoma_process_session_close(session) == 0);
    return 0;
}

static int link_roundtrip(const char *worker)
{
    static const char source[] =
        "import thumby\n"
        "assert thumby.link.send(b'out')\n"
        "while thumby.link.receive() != b'in':\n"
        "    pass\n"
        "thumby.display.setPixel(0, 0, 1)\n"
        "thumby.display.update()\n";
    tetracheilostoma_process_start start = {
        .name = "link.py", .source = source, .source_length = sizeof(source) - 1,
        .link_connected = true
    };
    tetracheilostoma_process_session *session;
    tetracheilostoma_process_event event;
    bool got, sent = false, received = false;
    int status;
    CHECK(tetracheilostoma_process_session_create(worker, &start, &session) == 0);
    CHECK(wait_state(session, TETRACHEILOSTOMA_PROCESS_READY, &event, &got));
    CHECK(tetracheilostoma_process_session_resume(session, 0) == 0);
    for (unsigned i = 0; i < 3000 && !received; ++i) {
        struct timespec delay = { 0, 1000000 };
        int pump_error = tetracheilostoma_process_session_pump(session, &event, &got);
        if (pump_error != 0)
            fprintf(stderr, "link pump error=%d state=%d\n", pump_error,
                    tetracheilostoma_process_session_state(session));
        CHECK(pump_error == 0);
        if (got && event.type == TETRACHEILOSTOMA_PROCESS_LINK_SEND) {
            CHECK(event.length == 3 && memcmp(event.payload, "out", 3) == 0);
            sent = true;
            CHECK(tetracheilostoma_process_session_link_receive(session, "in", 2) == 0);
        } else if (got && event.type == TETRACHEILOSTOMA_PROCESS_FRAME) {
            received = sent;
        }
        nanosleep(&delay, NULL);
    }
    CHECK(sent && received);
    CHECK(tetracheilostoma_process_session_stop(session) == 0);
    CHECK(tetracheilostoma_process_session_wait_timeout(session, 3000, &status) == 0);
    CHECK(tetracheilostoma_process_session_close(session) == 0);
    return 0;
}

int main(int argc, char **argv)
{
    static const char source[] =
        "import thumby, sys\n"
        "import events\n"
        "thumby.audio.play(250, 4)\n"
        "with open('asset.bin', 'rb') as asset: assert asset.read() == b'\\x00\\xff'\n"
        "with open('/Games/TimePlanner/nested/asset.bin', 'rb') as asset: assert asset.read() == b'nested'\n"
        "thumby.display.setPixel(events.X, 2, 1)\n"
        "thumby.display.update()\n"
        "assert thumby.buttonA.pressed()\n";
    static const char event_source[] = "X = 1\n";
    static const uint8_t asset_data[] = { 0, 255 };
    const tetracheilostoma_process_file files[] = {
        { "Games/TimePlanner/nested/asset.bin", (const uint8_t *)"nested", 6 },
        { "Games/TimePlanner/events.py", (const uint8_t *)event_source, sizeof(event_source) - 1 },
        { "Games/TimePlanner/asset.bin", asset_data, sizeof(asset_data) }
    };
    tetracheilostoma_process_start start = {
        .name = "test.py", .source = source, .source_length = sizeof(source) - 1,
        .files = files, .file_count = sizeof(files) / sizeof(files[0])
    };
    tetracheilostoma_process_session *session;
    tetracheilostoma_process_event event;
    bool got;
    int wait_status;
    unsigned i;
    const char *worker;
#ifdef __linux__
    char image_path[64];
    int image_fd = -1;
#endif
    const struct timespec delay = { 0, 1000000 };
    CHECK(argc == 2 || (argc == 3 &&
          (strcmp(argv[2], "image") == 0 || strcmp(argv[2], "image-stdin") == 0 ||
           strcmp(argv[2], "image-stdout") == 0 || strcmp(argv[2], "image-stderr") == 0 ||
           strcmp(argv[2], "image-stdio") == 0)));
    worker = argv[1];
#ifdef __linux__
    if (argc == 3) {
        struct stat st;
        void *bytes;
        int source_fd = open(worker, O_RDONLY);
        CHECK(source_fd >= 0 && fstat(source_fd, &st) == 0 && st.st_size > 0);
        bytes = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, source_fd, 0);
        CHECK(bytes != MAP_FAILED && close(source_fd) == 0);
        if (strcmp(argv[2], "image-stdin") == 0 || strcmp(argv[2], "image-stdio") == 0)
            CHECK(close(STDIN_FILENO) == 0);
        if (strcmp(argv[2], "image-stdout") == 0 || strcmp(argv[2], "image-stdio") == 0)
            CHECK(close(STDOUT_FILENO) == 0);
        if (strcmp(argv[2], "image-stderr") == 0 || strcmp(argv[2], "image-stdio") == 0)
            CHECK(close(STDERR_FILENO) == 0);
        CHECK(tetracheilostoma_worker_image_open(bytes, (size_t)st.st_size, &image_fd) == 0);
        CHECK(munmap(bytes, (size_t)st.st_size) == 0);
        CHECK(image_fd >= 3);
        CHECK((fcntl(image_fd, F_GETFD) & FD_CLOEXEC) != 0);
        CHECK((fcntl(image_fd, F_GET_SEALS) & (F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK)) ==
              (F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK));
        CHECK(snprintf(image_path, sizeof(image_path), "/proc/self/fd/%d", image_fd) < (int)sizeof(image_path));
        worker = image_path;
    }
#else
    CHECK(argc == 2);
#endif
    CHECK(tetracheilostoma_process_session_create(worker, &start, &session) == 0);
#ifdef __linux__
    if (argc == 3 && (strcmp(argv[2], "image-stdin") == 0 || strcmp(argv[2], "image-stdio") == 0))
        CHECK(fcntl(STDIN_FILENO, F_GETFD) == -1 && errno == EBADF);
    if (argc == 3 && (strcmp(argv[2], "image-stdout") == 0 || strcmp(argv[2], "image-stdio") == 0))
        CHECK(fcntl(STDOUT_FILENO, F_GETFD) == -1 && errno == EBADF);
    if (argc == 3 && (strcmp(argv[2], "image-stderr") == 0 || strcmp(argv[2], "image-stdio") == 0))
        CHECK(fcntl(STDERR_FILENO, F_GETFD) == -1 && errno == EBADF);
#endif
    {
        tetracheilostoma_process_session *invalid = session;
        CHECK(tetracheilostoma_process_session_create(NULL, &start, &invalid) == EINVAL && invalid == NULL);
        invalid = session;
        CHECK(tetracheilostoma_process_session_create(worker, NULL, &invalid) == EINVAL && invalid == NULL);
    }
    CHECK(wait_state(session, TETRACHEILOSTOMA_PROCESS_READY, &event, &got) && !got);
    CHECK(tetracheilostoma_process_session_resume(session, 0) == 0);
    for (i = 0; i < 3000; ++i) {
        CHECK(tetracheilostoma_process_session_pump(session, &event, &got) == 0);
        if (got) break;
        nanosleep(&delay, NULL);
    }
    CHECK(got && event.type == TETRACHEILOSTOMA_PROCESS_TONE &&
          tetracheilostoma_process_get_u32(event.payload + 1) == 250);
    CHECK(wait_state(session, TETRACHEILOSTOMA_PROCESS_FRAME_READY, &event, &got) && got &&
          event.type == TETRACHEILOSTOMA_PROCESS_FRAME && (event.payload[1] & 4) != 0);
    {
        uint8_t *checkpoint;
        size_t checkpoint_length;
        tetracheilostoma_process_session *restored_session;
        uint32_t restored_buttons, restored_rate;
        bool available;
        CHECK(tetracheilostoma_process_session_checkpoint_capture(
                  session, &checkpoint, &checkpoint_length));
        CHECK(tetracheilostoma_process_session_create(worker, &start, &restored_session) == 0);
        CHECK(wait_state(restored_session, TETRACHEILOSTOMA_PROCESS_READY,
                         &event, &got) && !got);
        CHECK(tetracheilostoma_process_session_checkpoint_restore(
                  restored_session, checkpoint, checkpoint_length));
        CHECK(tetracheilostoma_process_session_replay_next(
                  restored_session, &restored_buttons, &restored_rate, &available) &&
              available && restored_buttons == 0 &&
              restored_rate == TETRACHEILOSTOMA_CLOCK_ONE);
        CHECK(tetracheilostoma_process_session_replay_next(
                  restored_session, &restored_buttons, &restored_rate, &available) &&
              !available);
        CHECK(tetracheilostoma_process_session_stop(restored_session) == 0);
        CHECK(tetracheilostoma_process_session_wait_timeout(
                  restored_session, 3000, &wait_status) == 0);
        CHECK(tetracheilostoma_process_session_close(restored_session) == 0);
        free(checkpoint);
    }
    CHECK(tetracheilostoma_process_session_resume(session, THUMBULATOR_BUTTON_A) == 0);
    {
        size_t replay_size = tetracheilostoma_process_session_replay_size(session);
        uint8_t *serialized = malloc(replay_size);
        tetracheilostoma_replay replay;
        tetracheilostoma_process_session *restored_session;
        uint32_t restored_buttons, restored_rate;
        bool available;
        CHECK(serialized != NULL);
        CHECK(tetracheilostoma_process_session_replay_write(
                  session, serialized, replay_size));
        CHECK(tetracheilostoma_replay_read(serialized, replay_size, &replay));
        CHECK(replay.source_hash ==
                  tetracheilostoma_replay_hash((const uint8_t *)source,
                                               sizeof(source) - 1) &&
              replay.frame_count == 2 && replay.checkpoint_frames == 2 &&
              replay.frames[0].buttons == 0 &&
              replay.frames[0].clock_rate == TETRACHEILOSTOMA_CLOCK_ONE &&
              replay.frames[1].buttons == THUMBULATOR_BUTTON_A &&
              replay.frames[1].clock_rate == TETRACHEILOSTOMA_CLOCK_ONE);
        CHECK(tetracheilostoma_process_session_create(worker, &start, &restored_session) == 0);
        CHECK(tetracheilostoma_process_session_replay_restore(
                  restored_session, serialized, replay_size));
        CHECK(tetracheilostoma_process_session_replay_next(
                  restored_session, &restored_buttons, &restored_rate, &available) &&
              available && restored_buttons == 0 &&
              restored_rate == TETRACHEILOSTOMA_CLOCK_ONE);
        CHECK(tetracheilostoma_process_session_replay_next(
                  restored_session, &restored_buttons, &restored_rate, &available) &&
              available && restored_buttons == THUMBULATOR_BUTTON_A &&
              restored_rate == TETRACHEILOSTOMA_CLOCK_ONE);
        CHECK(tetracheilostoma_process_session_replay_next(
                  restored_session, &restored_buttons, &restored_rate, &available) &&
              !available);
        CHECK(tetracheilostoma_process_session_stop(restored_session) == 0);
        CHECK(tetracheilostoma_process_session_wait_timeout(
                  restored_session, 3000, &wait_status) == 0);
        CHECK(tetracheilostoma_process_session_close(restored_session) == 0);
        tetracheilostoma_replay_destroy(&replay);
        free(serialized);
    }
    /* The game exits on A. Wait without pumping so a deferred resume fails
     * even if the next pump would have flushed the queued message. */
    CHECK(tetracheilostoma_process_session_wait_timeout(session, 1000, &wait_status) == 0);
    CHECK(WIFEXITED(wait_status) && WEXITSTATUS(wait_status) == 0);
    CHECK(wait_state(session, TETRACHEILOSTOMA_PROCESS_FINISHED, &event, &got) && got &&
          tetracheilostoma_process_get_u32(event.payload) == TETRACHEILOSTOMA_OK);
    CHECK(tetracheilostoma_process_session_close(session) == 0);
    CHECK(wait_through_sleep(worker) == 0);
    CHECK(link_roundtrip(worker) == 0);
    CHECK(forced_stop(worker,
                      "import thumby\nthumby.audio.play(440, 5)\n"
                      "while True:\n"
                      "    try:\n"
                      "        while True: pass\n"
                      "    except KeyboardInterrupt:\n"
                      "        pass\n") == 0);
    CHECK(forced_stop(worker,
                      "import thumby, time\nthumby.audio.play(440, 5)\n"
                      "time.sleep(60)\n") == 0);
#ifdef __linux__
    if (image_fd >= 0) CHECK(close(image_fd) == 0);
#endif
    return 0;
}
