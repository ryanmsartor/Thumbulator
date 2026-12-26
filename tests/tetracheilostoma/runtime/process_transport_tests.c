// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process_transport.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void)
{
    static uint8_t large[65536];
    tetracheilostoma_process_transport transport;
    tetracheilostoma_process_event event;
    int sockets[2];
    uint8_t wire[12], button[4] = { 1, 0, 0, 0 };
    int buffer_size = 1024;
    bool available, complete;
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    CHECK(fcntl(sockets[0], F_SETFL, O_NONBLOCK) == 0);
    CHECK(tetracheilostoma_process_transport_init(&transport, sockets[0]) == 0);
    CHECK(tetracheilostoma_process_header_write(wire, TETRACHEILOSTOMA_PROCESS_FINISH, 4));
    tetracheilostoma_process_put_u32(wire + 8, 3);
    CHECK(write(sockets[1], wire, 3) == 3);
    CHECK(tetracheilostoma_process_transport_receive(&transport, &event, &available) == 0 && !available);
    CHECK(write(sockets[1], wire + 3, 9) == 9);
    CHECK(tetracheilostoma_process_transport_receive(&transport, &event, &available) == 0 && available);
    CHECK(event.type == TETRACHEILOSTOMA_PROCESS_FINISH && tetracheilostoma_process_get_u32(event.payload) == 3);
    CHECK(tetracheilostoma_process_transport_queue(&transport, TETRACHEILOSTOMA_PROCESS_RESUME, button, 4) == 0);
    CHECK(tetracheilostoma_process_transport_queue(&transport, TETRACHEILOSTOMA_PROCESS_RESUME, button, 4) == EBUSY);
    CHECK(tetracheilostoma_process_transport_flush(&transport, &complete) == 0 && complete);
    CHECK(read(sockets[1], wire, sizeof(wire)) == sizeof(wire));
    CHECK(tetracheilostoma_process_get_u32(wire) == TETRACHEILOSTOMA_PROCESS_RESUME &&
          tetracheilostoma_process_get_u32(wire + 8) == 1);
    if (setsockopt(sockets[0], SOL_SOCKET, SO_SNDBUF, &buffer_size, sizeof(buffer_size)) == 0) {
        CHECK(tetracheilostoma_process_transport_queue(&transport, TETRACHEILOSTOMA_PROCESS_START,
                                                      large, sizeof(large)) == 0);
        CHECK(tetracheilostoma_process_transport_flush(&transport, &complete) == 0 && !complete);
        CHECK(close(sockets[1]) == 0);
        {
            int error = tetracheilostoma_process_transport_flush(&transport, &complete);
            CHECK(error == EPIPE || error == ECONNRESET);
        }
    } else {
        CHECK(errno == EPERM);
        CHECK(close(sockets[1]) == 0);
        CHECK(tetracheilostoma_process_transport_queue(&transport, TETRACHEILOSTOMA_PROCESS_START,
                                                      large, sizeof(large)) == 0);
        {
            int error = tetracheilostoma_process_transport_flush(&transport, &complete);
            CHECK(error == EPIPE || error == ECONNRESET);
        }
    }
    tetracheilostoma_process_transport_deinit(&transport);
    CHECK(close(sockets[0]) == 0);
    return 0;
}
