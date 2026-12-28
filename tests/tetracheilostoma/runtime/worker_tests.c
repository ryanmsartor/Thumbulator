// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "process_child.h"
#include "process_protocol.h"
#include "runtime.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static bool transfer(int fd, void *data, size_t length, bool writing)
{
    size_t offset = 0;
    while (offset < length) {
        struct pollfd pollfd = { fd, writing ? POLLOUT : POLLIN, 0 };
        ssize_t n;
        if (poll(&pollfd, 1, 3000) <= 0) return false;
        n = writing ? write(fd, (uint8_t *)data + offset, length - offset) :
                      read(fd, (uint8_t *)data + offset, length - offset);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (n <= 0) return false;
        offset += (size_t)n;
    }
    return true;
}

int main(int argc, char **argv)
{
    static const char source[] =
        "import thumby, sys\n"
        "sys.path.append('/Games/TimePlanner')\n"
        "import events\n"
        "assert sys.stdin.read(1) == ''\n"
        "with open('asset.bin', 'rb') as asset: assert asset.read() == b'\\x00\\xff'\n"
        "thumby.display.setPixel(events.X, 2, 1)\n"
        "thumby.display.update()\n"
        "assert thumby.buttonA.pressed()\n";
    static const char event_source[] = "X = 1\n";
    static const uint8_t asset_data[] = { 0, 255 };
    const tetracheilostoma_process_file files[] = {
        { "Games/TimePlanner/events.py", (const uint8_t *)event_source, sizeof(event_source) - 1 },
        { "Games/TimePlanner/asset.bin", asset_data, sizeof(asset_data) }
    };
    tetracheilostoma_process_start start = {
        .name = "test.py", .source = source, .source_length = sizeof(source) - 1,
        .files = files, .file_count = sizeof(files) / sizeof(files[0])
    };
    tetracheilostoma_process_child child;
    tetracheilostoma_process_message type;
    uint8_t header[8], payload[THUMBY_FRAMEBUFFER_2BPP_SIZE], button[4];
    uint32_t length;
    size_t size;
    char *args[] = { NULL, NULL };
    const struct timespec delay = { 0, 1000000 };
    bool done = false;
    unsigned i;
    CHECK(argc == 2);
    args[0] = argv[1];
    CHECK(tetracheilostoma_process_start_size(&start, &size) && size <= sizeof(payload));
    CHECK(tetracheilostoma_process_start_write(&start, payload, size));
    CHECK(tetracheilostoma_process_child_spawn(&child, argv[1], args) == 0);
    CHECK(tetracheilostoma_process_header_write(header, TETRACHEILOSTOMA_PROCESS_START, (uint32_t)size));
    CHECK(transfer(child.socket_fd, header, sizeof(header), true));
    CHECK(transfer(child.socket_fd, payload, size, true));
    CHECK(tetracheilostoma_process_header_write(header, TETRACHEILOSTOMA_PROCESS_RESUME, 4));
    tetracheilostoma_process_put_u32(button, 0);
    CHECK(transfer(child.socket_fd, header, sizeof(header), true));
    CHECK(transfer(child.socket_fd, button, sizeof(button), true));
    CHECK(transfer(child.socket_fd, header, sizeof(header), false));
    CHECK(tetracheilostoma_process_header_read(header, &type, &length) && type == TETRACHEILOSTOMA_PROCESS_FRAME);
    CHECK(transfer(child.socket_fd, payload, length, false));
    CHECK((payload[1] & (1u << 2)) != 0);
    CHECK(tetracheilostoma_process_header_write(header, TETRACHEILOSTOMA_PROCESS_RESUME, 4));
    tetracheilostoma_process_put_u32(button, THUMBULATOR_BUTTON_A);
    CHECK(transfer(child.socket_fd, header, sizeof(header), true));
    CHECK(transfer(child.socket_fd, button, sizeof(button), true));
    CHECK(transfer(child.socket_fd, header, sizeof(header), false));
    CHECK(tetracheilostoma_process_header_read(header, &type, &length) && type == TETRACHEILOSTOMA_PROCESS_FINISH);
    CHECK(transfer(child.socket_fd, payload, length, false));
    CHECK(tetracheilostoma_process_get_u32(payload) == TETRACHEILOSTOMA_OK);
    for (i = 0; i < 3000 && !done; ++i) {
        CHECK(tetracheilostoma_process_child_poll(&child, &done) == 0);
        if (!done) nanosleep(&delay, NULL);
    }
    CHECK(done && tetracheilostoma_process_child_close(&child) == 0);
    {
        static const char busy[] =
            "import thumby\n"
            "thumby.audio.play(440, 5)\n"
            "while True:\n"
            "    try:\n"
            "        while True: pass\n"
            "    except KeyboardInterrupt: pass\n";
        tetracheilostoma_process_start busy_start = { "busy.py", busy, sizeof(busy) - 1, NULL, 0 };
        CHECK(tetracheilostoma_process_start_size(&busy_start, &size) && size <= sizeof(payload));
        CHECK(tetracheilostoma_process_start_write(&busy_start, payload, size));
        CHECK(tetracheilostoma_process_child_spawn(&child, argv[1], args) == 0);
        CHECK(tetracheilostoma_process_header_write(header, TETRACHEILOSTOMA_PROCESS_START, (uint32_t)size));
        CHECK(transfer(child.socket_fd, header, sizeof(header), true));
        CHECK(transfer(child.socket_fd, payload, size, true));
        CHECK(tetracheilostoma_process_header_write(header, TETRACHEILOSTOMA_PROCESS_RESUME, 4));
        CHECK(transfer(child.socket_fd, header, sizeof(header), true));
        CHECK(transfer(child.socket_fd, button, sizeof(button), true));
        CHECK(transfer(child.socket_fd, header, sizeof(header), false));
        CHECK(tetracheilostoma_process_header_read(header, &type, &length) && type == TETRACHEILOSTOMA_PROCESS_TONE);
        CHECK(transfer(child.socket_fd, payload, length, false));
        CHECK(close(child.socket_fd) == 0);
        child.socket_fd = open("/dev/null", O_RDONLY);
        CHECK(child.socket_fd >= 0);
        done = false;
        for (i = 0; i < 3000 && !done; ++i) {
            CHECK(tetracheilostoma_process_child_poll(&child, &done) == 0);
            if (!done) nanosleep(&delay, NULL);
        }
        CHECK(done && WIFEXITED(child.wait_status) && WEXITSTATUS(child.wait_status) != 0);
        CHECK(tetracheilostoma_process_child_close(&child) == 0);
    }
    CHECK(tetracheilostoma_process_start_size(&start, &size) && size <= sizeof(payload));
    CHECK(tetracheilostoma_process_start_write(&start, payload, size));
    tetracheilostoma_process_put_u32(payload + 4, TETRACHEILOSTOMA_PROCESS_PROTOCOL_VERSION + 1);
    CHECK(tetracheilostoma_process_child_spawn(&child, argv[1], args) == 0);
    CHECK(tetracheilostoma_process_header_write(header, TETRACHEILOSTOMA_PROCESS_START, (uint32_t)size));
    CHECK(transfer(child.socket_fd, header, sizeof(header), true));
    CHECK(transfer(child.socket_fd, payload, size, true));
    done = false;
    for (i = 0; i < 3000 && !done; ++i) {
        CHECK(tetracheilostoma_process_child_poll(&child, &done) == 0);
        if (!done) nanosleep(&delay, NULL);
    }
    CHECK(done && WIFEXITED(child.wait_status) && WEXITSTATUS(child.wait_status) != 0);
    CHECK(tetracheilostoma_process_child_close(&child) == 0);
    return 0;
}
