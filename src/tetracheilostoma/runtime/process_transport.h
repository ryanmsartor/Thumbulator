// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_PROCESS_TRANSPORT_H
#define TETRACHEILOSTOMA_PROCESS_TRANSPORT_H

#include "process_protocol.h"

typedef struct {
    int fd;
    uint8_t *out;
    size_t out_length;
    size_t out_offset;
    tetracheilostoma_process_reader reader;
    uint8_t payload[THUMBY_FRAMEBUFFER_2BPP_SIZE];
} tetracheilostoma_process_transport;

typedef struct {
    tetracheilostoma_process_message type;
    uint32_t length;
    uint8_t payload[THUMBY_FRAMEBUFFER_2BPP_SIZE];
} tetracheilostoma_process_event;

/* All calls return zero or an errno value. The caller retains ownership of fd. */
int tetracheilostoma_process_transport_init(tetracheilostoma_process_transport *transport, int fd);
void tetracheilostoma_process_transport_deinit(tetracheilostoma_process_transport *transport);
/* Only one outbound message may be queued at a time; EBUSY means retry later. */
int tetracheilostoma_process_transport_queue(tetracheilostoma_process_transport *transport,
                                        tetracheilostoma_process_message type, const void *payload, uint32_t length);
/* Flush and receive are nonblocking; complete/available describe progress. */
int tetracheilostoma_process_transport_flush(tetracheilostoma_process_transport *transport, bool *complete);
int tetracheilostoma_process_transport_receive(tetracheilostoma_process_transport *transport,
                                          tetracheilostoma_process_event *event, bool *available);

#endif
