// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_PROCESS_TRANSPORT_H
#define THUMBULATOR_NATIVE_PROCESS_TRANSPORT_H

#include "process_protocol.h"

typedef struct {
    int fd;
    uint8_t *out;
    size_t out_length;
    size_t out_offset;
    thumbulator_process_reader reader;
    uint8_t payload[THUMBY_FRAMEBUFFER_2BPP_SIZE];
} thumbulator_process_transport;

typedef struct {
    thumbulator_process_message type;
    uint32_t length;
    uint8_t payload[THUMBY_FRAMEBUFFER_2BPP_SIZE];
} thumbulator_process_event;

/* All calls return zero or an errno value. The caller retains ownership of fd. */
int thumbulator_process_transport_init(thumbulator_process_transport *transport, int fd);
void thumbulator_process_transport_deinit(thumbulator_process_transport *transport);
/* Only one outbound message may be queued at a time; EBUSY means retry later. */
int thumbulator_process_transport_queue(thumbulator_process_transport *transport,
                                        thumbulator_process_message type, const void *payload, uint32_t length);
/* Flush and receive are nonblocking; complete/available describe progress. */
int thumbulator_process_transport_flush(thumbulator_process_transport *transport, bool *complete);
int thumbulator_process_transport_receive(thumbulator_process_transport *transport,
                                          thumbulator_process_event *event, bool *available);

#endif
