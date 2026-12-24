// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process_session.h"
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>

struct thumbulator_process_session {
    thumbulator_process_child child;
    thumbulator_process_transport transport;
    thumbulator_process_state state;
    int error;
};

int thumbulator_process_session_create(const char *worker, const thumbulator_process_start *start,
                                       thumbulator_process_session **out)
{
    thumbulator_process_session *session;
    uint8_t *payload;
    size_t size;
    int error;
    char *args[2];
    if (out == NULL) return EINVAL;
    *out = NULL;
    if (worker == NULL || worker[0] == '\0' ||
        !thumbulator_process_start_size(start, &size)) return EINVAL;
    payload = malloc(size);
    if (payload == NULL) return ENOMEM;
    if (!thumbulator_process_start_write(start, payload, size)) {
        free(payload);
        return EINVAL;
    }
    session = calloc(1, sizeof(*session));
    if (session == NULL) {
        free(payload);
        return ENOMEM;
    }
    session->transport.fd = -1;
    args[0] = "thumbulator-native-worker";
    args[1] = NULL;
    error = thumbulator_process_child_spawn(&session->child, worker, args);
    if (error != 0) {
        free(session);
        free(payload);
        return error;
    }
    error = thumbulator_process_transport_init(&session->transport, session->child.socket_fd);
    if (error == 0)
        error = thumbulator_process_transport_queue(&session->transport, THUMBULATOR_PROCESS_START,
                                                    payload, (uint32_t)size);
    free(payload);
    session->error = error;
    session->state = error == 0 ? THUMBULATOR_PROCESS_STARTING : THUMBULATOR_PROCESS_FAILED;
    *out = session;
    return 0;
}

thumbulator_process_state thumbulator_process_session_state(const thumbulator_process_session *session)
{
    return session == NULL ? THUMBULATOR_PROCESS_FAILED : session->state;
}

static int fail(thumbulator_process_session *session, int error)
{
    session->error = error;
    session->state = THUMBULATOR_PROCESS_FAILED;
    return error;
}

int thumbulator_process_session_pump(thumbulator_process_session *session,
                                    thumbulator_process_event *event, bool *available)
{
    bool complete;
    int error;
    if (session == NULL || event == NULL || available == NULL) return EINVAL;
    *available = false;
    if (session->state == THUMBULATOR_PROCESS_FAILED) return session->error;
    if (session->state != THUMBULATOR_PROCESS_STARTING && session->state != THUMBULATOR_PROCESS_RUNNING)
        return 0;
    error = thumbulator_process_transport_flush(&session->transport, &complete);
    if (error != 0) return fail(session, error);
    if (!complete) return 0;
    if (session->state == THUMBULATOR_PROCESS_STARTING) {
        session->state = THUMBULATOR_PROCESS_READY;
        return 0;
    }
    error = thumbulator_process_transport_receive(&session->transport, event, available);
    if (error != 0) return fail(session, error);
    if (*available) {
        if (event->type == THUMBULATOR_PROCESS_FRAME) {
            session->state = THUMBULATOR_PROCESS_FRAME_READY;
        } else if (event->type == THUMBULATOR_PROCESS_FINISH) {
            if (thumbulator_process_get_u32(event->payload) > THUMBULATOR_NATIVE_EXCEPTION)
                return fail(session, EPROTO);
            session->state = THUMBULATOR_PROCESS_FINISHED;
        } else if (event->type == THUMBULATOR_PROCESS_TONE) {
            uint32_t frequency = thumbulator_process_get_u32(event->payload + 1);
            uint32_t duration = thumbulator_process_get_u32(event->payload + 5);
            if (event->payload[0] > 1 || (event->payload[0] == 0 && frequency == 0) ||
                (event->payload[0] == 1 && (frequency != 0 || duration != 0)))
                return fail(session, EPROTO);
        }
    }
    return 0;
}

int thumbulator_process_session_resume(thumbulator_process_session *session, uint32_t buttons)
{
    uint8_t payload[4];
    int error;
    if (session == NULL || (buttons & ~THUMBULATOR_BUTTON_ALL) != 0) return EINVAL;
    if (session->state != THUMBULATOR_PROCESS_READY && session->state != THUMBULATOR_PROCESS_FRAME_READY)
        return EBUSY;
    thumbulator_process_put_u32(payload, buttons);
    error = thumbulator_process_transport_queue(&session->transport, THUMBULATOR_PROCESS_RESUME,
                                                payload, sizeof(payload));
    if (error != 0) return fail(session, error);
    session->state = THUMBULATOR_PROCESS_RUNNING;
    return 0;
}

int thumbulator_process_session_stop(thumbulator_process_session *session)
{
    int error;
    if (session == NULL) return EINVAL;
    error = thumbulator_process_child_terminate(&session->child);
    if (error != 0) return error;
    session->state = THUMBULATOR_PROCESS_STOPPING;
    return 0;
}

int thumbulator_process_session_reap(thumbulator_process_session *session, bool *done, int *wait_status)
{
    int error;
    if (session == NULL || done == NULL || wait_status == NULL) return EINVAL;
    error = thumbulator_process_child_poll(&session->child, done);
    if (error == 0 && *done) *wait_status = session->child.wait_status;
    return error;
}

int thumbulator_process_session_wait(thumbulator_process_session *session, int *wait_status)
{
    int error;
    if (session == NULL || wait_status == NULL) return EINVAL;
    error = thumbulator_process_child_wait(&session->child);
    if (error == 0) *wait_status = session->child.wait_status;
    return error;
}

int thumbulator_process_session_wait_timeout(thumbulator_process_session *session, unsigned timeout_ms,
                                             int *wait_status)
{
    int error;
    if (session == NULL || wait_status == NULL) return EINVAL;
    error = thumbulator_process_child_wait_timeout(&session->child, timeout_ms);
    if (error == 0) *wait_status = session->child.wait_status;
    return error;
}

int thumbulator_process_session_close(thumbulator_process_session *session)
{
    int error;
    if (session == NULL || !session->child.reaped) return EINVAL;
    error = thumbulator_process_child_close(&session->child);
    if (error != 0) return error;
    thumbulator_process_transport_deinit(&session->transport);
    free(session);
    return 0;
}

int thumbulator_process_session_abandon(thumbulator_process_session *session)
{
    if (session == NULL) return EINVAL;
    (void)thumbulator_process_child_terminate(&session->child);
    if (session->child.socket_fd >= 0) {
        (void)close(session->child.socket_fd);
        session->child.socket_fd = -1;
    }
    thumbulator_process_transport_deinit(&session->transport);
    free(session);
    return 0;
}
