// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "process_transport.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static ssize_t write_without_sigpipe(int fd, const void *buffer, size_t length)
{
    sigset_t blocked, previous, pending;
    struct timespec timeout = { 0, 0 };
    bool was_pending = false;
    int mask_error, saved_errno;
    ssize_t result;

    if (sigemptyset(&blocked) != 0 || sigaddset(&blocked, SIGPIPE) != 0) {
        errno = EINVAL;
        return -1;
    }
    mask_error = pthread_sigmask(SIG_BLOCK, &blocked, &previous);
    if (mask_error != 0) {
        errno = mask_error;
        return -1;
    }
    if (sigpending(&pending) == 0) was_pending = sigismember(&pending, SIGPIPE) == 1;
    result = write(fd, buffer, length);
    saved_errno = errno;
    if (result < 0 && saved_errno == EPIPE && !was_pending &&
        sigismember(&previous, SIGPIPE) != 1) {
        while (sigtimedwait(&blocked, NULL, &timeout) < 0 && errno == EINTR) {}
    }
    (void)pthread_sigmask(SIG_SETMASK, &previous, NULL);
    errno = saved_errno;
    return result;
}

int tetracheilostoma_process_transport_init(tetracheilostoma_process_transport *transport, int fd)
{
    int flags;
    if (transport == NULL || fd < 0) return EINVAL;
    flags = fcntl(fd, F_GETFL);
    if (flags < 0) return errno;
    if ((flags & O_NONBLOCK) == 0) return EINVAL;
#if !defined(MSG_NOSIGNAL) && defined(SO_NOSIGPIPE)
    {
        int enabled = 1;
        if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) != 0) return errno;
    }
#elif !defined(MSG_NOSIGNAL)
    return ENOTSUP;
#endif
    memset(transport, 0, sizeof(*transport));
    transport->fd = fd;
    return 0;
}

void tetracheilostoma_process_transport_deinit(tetracheilostoma_process_transport *transport)
{
    if (transport == NULL) return;
    free(transport->out);
    transport->out = NULL;
    transport->out_length = 0;
    transport->out_offset = 0;
    transport->fd = -1;
}

int tetracheilostoma_process_transport_queue(tetracheilostoma_process_transport *transport,
                                        tetracheilostoma_process_message type, const void *payload, uint32_t length)
{
    uint8_t header[TETRACHEILOSTOMA_PROCESS_HEADER_SIZE];
    if (transport == NULL || transport->fd < 0 || payload == NULL ||
        (type != TETRACHEILOSTOMA_PROCESS_START && type != TETRACHEILOSTOMA_PROCESS_RESUME &&
         type != TETRACHEILOSTOMA_PROCESS_CONTROL &&
         type != TETRACHEILOSTOMA_PROCESS_LINK_RECEIVE &&
         type != TETRACHEILOSTOMA_PROCESS_LINK_STATUS) ||
        !tetracheilostoma_process_header_write(header, type, length)) return EINVAL;
    if (transport->out != NULL) return EBUSY;
    transport->out_length = sizeof(header) + (size_t)length;
    transport->out = malloc(transport->out_length);
    if (transport->out == NULL) {
        transport->out_length = 0;
        return ENOMEM;
    }
    memcpy(transport->out, header, sizeof(header));
    memcpy(transport->out + sizeof(header), payload, length);
    transport->out_offset = 0;
    return 0;
}

int tetracheilostoma_process_transport_flush(tetracheilostoma_process_transport *transport, bool *complete)
{
    if (transport == NULL || transport->fd < 0 || complete == NULL) return EINVAL;
    while (transport->out != NULL) {
        ssize_t n;
#ifdef MSG_NOSIGNAL
        n = send(transport->fd, transport->out + transport->out_offset,
                 transport->out_length - transport->out_offset, MSG_NOSIGNAL);
        if (n < 0 && errno == EPERM)
            n = write_without_sigpipe(transport->fd, transport->out + transport->out_offset,
                                      transport->out_length - transport->out_offset);
#else
        n = write_without_sigpipe(transport->fd, transport->out + transport->out_offset,
                                  transport->out_length - transport->out_offset);
#endif
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            *complete = false;
            return 0;
        }
        if (n < 0) return errno;
        if (n == 0) return EPIPE;
        transport->out_offset += (size_t)n;
        if (transport->out_offset == transport->out_length) {
            free(transport->out);
            transport->out = NULL;
            transport->out_offset = transport->out_length = 0;
        }
    }
    *complete = true;
    return 0;
}

int tetracheilostoma_process_transport_receive(tetracheilostoma_process_transport *transport,
                                          tetracheilostoma_process_event *event, bool *available)
{
    uint8_t buffer[THUMBY_FRAMEBUFFER_2BPP_SIZE];
    if (transport == NULL || transport->fd < 0 || event == NULL || available == NULL) return EINVAL;
    *available = false;
    for (;;) {
        tetracheilostoma_process_reader *reader = &transport->reader;
        size_t remaining, consumed;
        ssize_t n;
        tetracheilostoma_process_read_status status;
        if (reader->header_used < TETRACHEILOSTOMA_PROCESS_HEADER_SIZE)
            remaining = TETRACHEILOSTOMA_PROCESS_HEADER_SIZE - reader->header_used;
        else
            remaining = reader->length - reader->payload_used;
        if (remaining > sizeof(buffer)) return EPROTO;
        n = recv(transport->fd, buffer, remaining, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
        if (n < 0) return errno;
        if (n == 0) return ECONNRESET;
        status = tetracheilostoma_process_reader_feed(reader, transport->payload, sizeof(transport->payload),
                                                  buffer, (size_t)n, &consumed);
        if (status == TETRACHEILOSTOMA_PROCESS_BAD_MESSAGE || consumed != (size_t)n) return EPROTO;
        if (status == TETRACHEILOSTOMA_PROCESS_MESSAGE_READY) {
            if (reader->type != TETRACHEILOSTOMA_PROCESS_FRAME && reader->type != TETRACHEILOSTOMA_PROCESS_TONE &&
                reader->type != TETRACHEILOSTOMA_PROCESS_AUDIO &&
                reader->type != TETRACHEILOSTOMA_PROCESS_POLY &&
                reader->type != TETRACHEILOSTOMA_PROCESS_LINK_SEND &&
                reader->type != TETRACHEILOSTOMA_PROCESS_THREAD_STATUS &&
                reader->type != TETRACHEILOSTOMA_PROCESS_BRIGHTNESS &&
                reader->type != TETRACHEILOSTOMA_PROCESS_FINISH) return EPROTO;
            event->type = reader->type;
            event->length = reader->length;
            memcpy(event->payload, transport->payload, reader->length);
            tetracheilostoma_process_reader_reset(reader);
            *available = true;
            return 0;
        }
    }
}
