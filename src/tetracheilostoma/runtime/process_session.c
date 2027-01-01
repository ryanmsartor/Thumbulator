// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "process_session.h"
#include "worker_files.h"
#include "game_storage.h"
#include "worker_clock.h"
#include "replay.h"
#include "checkpoint.h"
#include "storage_snapshot.h"
#include "game_storage.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

struct tetracheilostoma_process_session {
    tetracheilostoma_process_child child;
    tetracheilostoma_process_transport transport;
    tetracheilostoma_process_state state;
    int error;
    uint32_t clock_rate, requested_rate, requested_buttons;
    bool heartbeat_pending;
    uint64_t last_heartbeat_ns;
    char *filesystem_root;
    char *storage_root;
    uint8_t *storage_initial;
    size_t storage_initial_length;
    tetracheilostoma_replay replay;
    tetracheilostoma_replay replay_target;
    size_t replay_cursor;
    struct {
        uint8_t data[512];
        size_t length;
        uint32_t generation;
    } link_packets[8];
    size_t link_head, link_count;
    bool requested_link_connected, sent_link_connected;
    bool link_message_pending;
    bool link_status_pending, queued_link_connected, force_link_disconnected;
    uint32_t link_generation, queued_link_generation;
};

static uint64_t monotonic_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
}

int tetracheilostoma_process_session_create_with_saves(const char *worker, const tetracheilostoma_process_start *start,
                                                  const char *save_root, tetracheilostoma_process_session **out)
{
    tetracheilostoma_process_session *session;
    tetracheilostoma_process_start wire_start;
    uint8_t *payload;
    size_t size;
    int error;
    char *args[2];
    char game_directory[64] = { 0 };
    char import_path[512] = { 0 };
    if (out == NULL) return EINVAL;
    *out = NULL;
    if (worker == NULL || worker[0] == '\0' ||
        !tetracheilostoma_process_start_size(start, &size)) return EINVAL;
    error = tetracheilostoma_worker_files_stage_with_saves(start, save_root, game_directory, sizeof(game_directory));
    if (error != 0) return error;
    wire_start = *start;
    if (wire_start.random_seed == 0) {
        uint64_t source_hash = tetracheilostoma_replay_hash(start->source, start->source_length);
        wire_start.random_seed = source_hash ^ UINT64_C(0x6a09e667f3bcc909);
    }
    if (game_directory[0] != '\0') {
        error = tetracheilostoma_game_storage_prepare(start, game_directory, save_root,
                                                      import_path, sizeof(import_path));
        if (error != 0) {
            tetracheilostoma_worker_files_remove_directory(game_directory);
            return error;
        }
        wire_start.filesystem_import_path = import_path;
        wire_start.files = NULL;
        wire_start.file_count = 0;
        wire_start.filesystem_root = game_directory;
    }
    if (!tetracheilostoma_process_start_size(&wire_start, &size)) {
        tetracheilostoma_worker_files_remove_directory(game_directory);
        return EINVAL;
    }
    payload = malloc(size);
    if (payload == NULL) {
        tetracheilostoma_worker_files_remove_directory(game_directory);
        return ENOMEM;
    }
    if (!tetracheilostoma_process_start_write(&wire_start, payload, size)) {
        free(payload);
        tetracheilostoma_worker_files_remove_directory(game_directory);
        return EINVAL;
    }
    session = calloc(1, sizeof(*session));
    if (session == NULL) {
        free(payload);
        tetracheilostoma_worker_files_remove_directory(game_directory);
        return ENOMEM;
    }
    if (game_directory[0] != '\0') {
        if (save_root != NULL) {
            char storage_path[4096];
            int path_error = snprintf(storage_path, sizeof(storage_path),
                                      "%s/..", save_root);
            path_error = path_error < 0 || (size_t)path_error >= sizeof(storage_path) ?
                         ENAMETOOLONG : 0;
            if (path_error != 0) {
                free(session);
                free(payload);
                tetracheilostoma_worker_files_remove_directory(game_directory);
                return path_error;
            }
            session->storage_root = strdup(storage_path);
            if (session->storage_root == NULL) {
                free(session);
                free(payload);
                tetracheilostoma_worker_files_remove_directory(game_directory);
                return ENOMEM;
            }
            int snapshot_error = tetracheilostoma_storage_snapshot_capture(
                session->storage_root, &session->storage_initial,
                &session->storage_initial_length);
            if (snapshot_error != 0) {
                free(session->storage_root);
                free(session);
                free(payload);
                tetracheilostoma_worker_files_remove_directory(game_directory);
                return snapshot_error;
            }
        }
        size_t root_length = strlen(game_directory) + 1;
        session->filesystem_root = malloc(root_length);
        if (session->filesystem_root == NULL) {
            free(session->storage_initial);
            free(session->storage_root);
            free(session);
            free(payload);
            tetracheilostoma_worker_files_remove_directory(game_directory);
            return ENOMEM;
        }
        memcpy(session->filesystem_root, game_directory, root_length);
    }
    session->transport.fd = -1;
    session->clock_rate = session->requested_rate = TETRACHEILOSTOMA_CLOCK_ONE;
    {
        uint64_t source_hash = tetracheilostoma_replay_hash(start->source, start->source_length);
        tetracheilostoma_replay_init(&session->replay, source_hash, wire_start.random_seed);
    }
    args[0] = "thumbulator-native-worker";
    args[1] = NULL;
    error = tetracheilostoma_process_child_spawn(&session->child, worker, args);
    if (error != 0) {
        free(session->filesystem_root);
        free(session);
        free(payload);
        tetracheilostoma_worker_files_remove_directory(game_directory);
        return error;
    }
    error = tetracheilostoma_process_transport_init(&session->transport, session->child.socket_fd);
    if (error == 0)
        error = tetracheilostoma_process_transport_queue(&session->transport, TETRACHEILOSTOMA_PROCESS_START,
                                                    payload, (uint32_t)size);
    free(payload);
    session->error = error;
    session->state = error == 0 ? TETRACHEILOSTOMA_PROCESS_STARTING : TETRACHEILOSTOMA_PROCESS_FAILED;
    *out = session;
    return 0;
}

int tetracheilostoma_process_session_create(const char *worker, const tetracheilostoma_process_start *start,
                                            tetracheilostoma_process_session **out)
{
    return tetracheilostoma_process_session_create_with_saves(worker, start, NULL, out);
}

tetracheilostoma_process_state tetracheilostoma_process_session_state(const tetracheilostoma_process_session *session)
{
    return session == NULL ? TETRACHEILOSTOMA_PROCESS_FAILED : session->state;
}

static int fail(tetracheilostoma_process_session *session, int error)
{
    session->error = error;
    session->state = TETRACHEILOSTOMA_PROCESS_FAILED;
    return error;
}

static int accept_event(tetracheilostoma_process_session *session, const tetracheilostoma_process_event *event)
{
    if (event->type == TETRACHEILOSTOMA_PROCESS_FRAME) {
        session->state = TETRACHEILOSTOMA_PROCESS_FRAME_READY;
    } else if (event->type == TETRACHEILOSTOMA_PROCESS_FINISH) {
        if (tetracheilostoma_process_get_u32(event->payload) > TETRACHEILOSTOMA_EXCEPTION)
            return fail(session, EPROTO);
        session->state = TETRACHEILOSTOMA_PROCESS_FINISHED;
    } else if (event->type == TETRACHEILOSTOMA_PROCESS_TONE) {
        uint32_t frequency = tetracheilostoma_process_get_u32(event->payload + 1);
        uint32_t duration = tetracheilostoma_process_get_u32(event->payload + 5);
        if (event->payload[0] > 1 || (event->payload[0] == 0 && frequency == 0) ||
            (event->payload[0] == 1 && (frequency != 0 || duration != 0)))
            return fail(session, EPROTO);
    }
    return 0;
}

/* A worker may finish between an empty receive and the next heartbeat write. */
static int output_error(tetracheilostoma_process_session *session, int error,
                        tetracheilostoma_process_event *event, bool *available)
{
    if (error == EPIPE || error == ECONNRESET) {
        int read_error = tetracheilostoma_process_transport_receive(&session->transport, event, available);
        if (read_error == 0 && *available) return accept_event(session, event);
    }
    return fail(session, error);
}

int tetracheilostoma_process_session_pump(tetracheilostoma_process_session *session,
                                    tetracheilostoma_process_event *event, bool *available)
{
    bool complete;
    int error;
    if (session == NULL || event == NULL || available == NULL) return EINVAL;
    *available = false;
    if (session->state == TETRACHEILOSTOMA_PROCESS_FAILED) return session->error;
    if (session->state != TETRACHEILOSTOMA_PROCESS_STARTING && session->state != TETRACHEILOSTOMA_PROCESS_RUNNING)
        return 0;
    error = tetracheilostoma_process_transport_flush(&session->transport, &complete);
    if (error != 0) return output_error(session, error, event, available);
    if (!complete) return 0;
    if (session->link_message_pending) {
        if (session->link_status_pending)
            session->sent_link_connected = session->queued_link_connected;
        else if (session->link_count != 0 &&
                 session->link_packets[session->link_head].generation ==
                     session->queued_link_generation) {
            session->link_head = (session->link_head + 1) % 8;
            --session->link_count;
        }
        session->link_message_pending = false;
        session->link_status_pending = false;
    }
    if (session->sent_link_connected !=
            (session->force_link_disconnected ? false : session->requested_link_connected)) {
        bool connected = session->force_link_disconnected ?
                         false : session->requested_link_connected;
        uint8_t wire_connected = connected ? 1 : 0;
        error = tetracheilostoma_process_transport_queue(
            &session->transport, TETRACHEILOSTOMA_PROCESS_LINK_STATUS, &wire_connected, 1);
        if (error == EBUSY) return 0;
        if (error != 0) return fail(session, error);
        session->link_message_pending = true;
        session->link_status_pending = true;
        session->queued_link_connected = connected;
        if (!connected) session->force_link_disconnected = false;
        error = tetracheilostoma_process_transport_flush(&session->transport, &complete);
        if (error != 0) return output_error(session, error, event, available);
        return 0;
    }
    if (session->link_count != 0) {
        size_t index = session->link_head;
        error = tetracheilostoma_process_transport_queue(
            &session->transport, TETRACHEILOSTOMA_PROCESS_LINK_RECEIVE,
            session->link_packets[index].data,
            (uint32_t)session->link_packets[index].length);
        if (error == EBUSY) return 0;
        if (error != 0) return fail(session, error);
        session->link_message_pending = true;
        session->queued_link_generation = session->link_packets[index].generation;
        error = tetracheilostoma_process_transport_flush(&session->transport, &complete);
        if (error != 0) return output_error(session, error, event, available);
        return 0;
    }
    if (session->state == TETRACHEILOSTOMA_PROCESS_STARTING) {
        session->state = TETRACHEILOSTOMA_PROCESS_READY;
        return 0;
    }
    {
        uint64_t now = monotonic_ns();
        uint64_t interval = UINT64_C(25000000) * TETRACHEILOSTOMA_CLOCK_ONE / session->requested_rate;
        if (now != 0 && (session->last_heartbeat_ns == 0 || now < session->last_heartbeat_ns ||
                         now - session->last_heartbeat_ns >= interval))
            session->heartbeat_pending = true;
    }
    error = tetracheilostoma_process_transport_receive(&session->transport, event, available);
    if (error != 0) return fail(session, error);
    if (*available) {
        return accept_event(session, event);
    } else if (session->clock_rate != session->requested_rate || session->heartbeat_pending) {
        uint8_t payload[8];
        tetracheilostoma_process_put_u32(payload, session->requested_rate);
        tetracheilostoma_process_put_u32(payload + 4, session->requested_buttons);
        error = tetracheilostoma_process_transport_queue(&session->transport, TETRACHEILOSTOMA_PROCESS_CONTROL,
                                                          payload, sizeof(payload));
        if (error != 0) return fail(session, error);
        session->clock_rate = session->requested_rate;
        session->heartbeat_pending = false;
        session->last_heartbeat_ns = monotonic_ns();
        error = tetracheilostoma_process_transport_flush(&session->transport, &complete);
        if (error != 0) return output_error(session, error, event, available);
    }
    return 0;
}

int tetracheilostoma_process_session_resume_at_rate(tetracheilostoma_process_session *session, uint32_t buttons,
                                                    uint32_t clock_rate)
{
    uint8_t payload[8];
    bool complete;
    int error;
    if (session == NULL || (buttons & ~THUMBULATOR_BUTTON_ALL) != 0 ||
        clock_rate < TETRACHEILOSTOMA_CLOCK_MIN) return EINVAL;
    if (session->state != TETRACHEILOSTOMA_PROCESS_READY && session->state != TETRACHEILOSTOMA_PROCESS_FRAME_READY)
        return EBUSY;
    if (!tetracheilostoma_replay_append(&session->replay, buttons, clock_rate))
        return fail(session, ENOMEM);
    tetracheilostoma_process_put_u32(payload, buttons);
    tetracheilostoma_process_put_u32(payload + 4, clock_rate);
    error = tetracheilostoma_process_transport_queue(&session->transport, TETRACHEILOSTOMA_PROCESS_RESUME,
                                                payload, sizeof(payload));
    if (error != 0) return fail(session, error);
    session->state = TETRACHEILOSTOMA_PROCESS_RUNNING;
    session->clock_rate = session->requested_rate = clock_rate;
    session->requested_buttons = buttons;
    session->heartbeat_pending = false;
    session->last_heartbeat_ns = monotonic_ns();
    /* Wake the worker this tick. The next pump retries any partial write. */
    error = tetracheilostoma_process_transport_flush(&session->transport, &complete);
    if (error != 0) return fail(session, error);
    return 0;
}

size_t tetracheilostoma_process_session_replay_size(const tetracheilostoma_process_session *session)
{
    return session == NULL ? 0 : tetracheilostoma_replay_size(&session->replay);
}

bool tetracheilostoma_process_session_replay_restore(
    tetracheilostoma_process_session *session, const void *data, size_t size)
{
    tetracheilostoma_replay replay;
    tetracheilostoma_replay_init(&replay, 0, 0);
    if (session == NULL || !tetracheilostoma_replay_read(data, size, &replay) ||
        replay.source_hash != session->replay.source_hash) {
        tetracheilostoma_replay_destroy(&replay);
        return false;
    }
    tetracheilostoma_replay_destroy(&session->replay_target);
    session->replay_target = replay;
    session->replay_cursor = 0;
    return true;
}

bool tetracheilostoma_process_session_replay_next(
    tetracheilostoma_process_session *session, uint32_t *buttons,
    uint32_t *clock_rate, bool *available)
{
    tetracheilostoma_replay_frame *frame;
    if (session == NULL || buttons == NULL || clock_rate == NULL || available == NULL)
        return false;
    *available = session->replay_cursor < session->replay_target.frame_count;
    if (!*available) return true;
    frame = &session->replay_target.frames[session->replay_cursor++];
    *buttons = frame->buttons;
    *clock_rate = frame->clock_rate;
    return true;
}

bool tetracheilostoma_process_session_replay_exhausted(
    const tetracheilostoma_process_session *session)
{
    return session != NULL && session->replay_target.frame_count != 0 &&
           session->replay_cursor >= session->replay_target.frame_count;
}

uint64_t tetracheilostoma_process_session_replay_framebuffer_hash(
    const tetracheilostoma_process_session *session)
{
    return session == NULL ? 0 : session->replay_target.framebuffer_hash;
}

uint64_t tetracheilostoma_process_session_replay_audio_hash(
    const tetracheilostoma_process_session *session)
{
    return session == NULL ? 0 : session->replay_target.audio_hash;
}

void tetracheilostoma_process_session_replay_finish(
    tetracheilostoma_process_session *session)
{
    if (session == NULL) return;
    tetracheilostoma_replay_destroy(&session->replay_target);
    session->replay_cursor = 0;
}

void tetracheilostoma_process_session_replay_set_hashes(
    tetracheilostoma_process_session *session, uint64_t framebuffer_hash,
    uint64_t audio_hash)
{
    if (session == NULL) return;
    session->replay.framebuffer_hash = framebuffer_hash;
    session->replay.audio_hash = audio_hash;
}

bool tetracheilostoma_process_session_replay_write(
    tetracheilostoma_process_session *session, void *data, size_t size)
{
    if (session == NULL) return false;
    session->replay.checkpoint_frames = (uint32_t)session->replay.frame_count;
    return tetracheilostoma_replay_write(&session->replay, data, size);
}

bool tetracheilostoma_process_session_checkpoint_capture(
    tetracheilostoma_process_session *session, uint8_t **data, size_t *length)
{
    uint8_t *replay = NULL, *storage = NULL, *checkpoint = NULL;
    size_t replay_length, storage_length = 0, checkpoint_length;
    if (session == NULL || data == NULL || length == NULL ||
        session->state == TETRACHEILOSTOMA_PROCESS_STARTING ||
        session->state == TETRACHEILOSTOMA_PROCESS_RUNNING)
        return false;
    *data = NULL;
    *length = 0;
    replay_length = tetracheilostoma_process_session_replay_size(session);
    replay = malloc(replay_length);
    if (replay == NULL) goto failed;
    if (session->storage_root != NULL) {
        uint8_t *current_storage = NULL;
        size_t current_storage_length = 0;
        if (tetracheilostoma_storage_snapshot_capture(
                session->storage_root, &current_storage,
                &current_storage_length) != 0)
            goto failed;
        session->replay.storage_hash = tetracheilostoma_replay_hash(
            current_storage, current_storage_length);
        storage = session->storage_initial;
        storage_length = session->storage_initial_length;
        free(current_storage);
    }
    if (!tetracheilostoma_process_session_replay_write(
            session, replay, replay_length))
        goto failed;
    checkpoint_length = tetracheilostoma_checkpoint_size(replay_length, storage_length);
    checkpoint = malloc(checkpoint_length);
    if (checkpoint == NULL ||
        !tetracheilostoma_checkpoint_write(checkpoint, checkpoint_length,
                                           replay, replay_length,
                                           storage, storage_length))
        goto failed;
    free(replay);
    *data = checkpoint;
    *length = checkpoint_length;
    return true;
failed:
    free(replay);
    free(checkpoint);
    return false;
}

bool tetracheilostoma_process_session_checkpoint_restore(
    tetracheilostoma_process_session *session, const uint8_t *data, size_t length)
{
    const uint8_t *replay, *storage;
    uint8_t *initial = NULL;
    size_t replay_length, storage_length;
    if (session == NULL ||
        session->state == TETRACHEILOSTOMA_PROCESS_STARTING ||
        session->state == TETRACHEILOSTOMA_PROCESS_RUNNING ||
        !tetracheilostoma_checkpoint_read(data, length, &replay, &replay_length,
                                          &storage, &storage_length))
        return false;
    if ((session->storage_root == NULL) != (storage_length == 0))
        return false;
    if (!tetracheilostoma_process_session_replay_restore(
            session, replay, replay_length))
        return false;
    if (session->storage_root != NULL) {
        initial = malloc(storage_length == 0 ? 1 : storage_length);
        if (initial == NULL) return false;
        if (storage_length != 0) memcpy(initial, storage, storage_length);
    }
    if (session->storage_root != NULL &&
        !tetracheilostoma_storage_snapshot_restore(
            session->storage_root, storage, storage_length)) {
        free(initial);
        return false;
    }
    if (session->storage_root != NULL) {
        free(session->storage_initial);
        session->storage_initial = initial;
        session->storage_initial_length = storage_length;
    }
    return true;
}

bool tetracheilostoma_process_session_replay_storage_matches(
    tetracheilostoma_process_session *session)
{
    uint8_t *current = NULL;
    size_t length = 0;
    bool matches;
    if (session == NULL || session->storage_root == NULL)
        return session != NULL && session->replay_target.storage_hash == 0;
    if (tetracheilostoma_storage_snapshot_capture(
            session->storage_root, &current, &length) != 0)
        return false;
    matches = tetracheilostoma_replay_hash(current, length) ==
              session->replay_target.storage_hash;
    free(current);
    return matches;
}

int tetracheilostoma_process_session_set_control(tetracheilostoma_process_session *session,
                                                uint32_t buttons, uint32_t clock_rate)
{
    if (session == NULL || (buttons & ~THUMBULATOR_BUTTON_ALL) != 0 ||
        clock_rate < TETRACHEILOSTOMA_CLOCK_MIN) return EINVAL;
    session->requested_buttons = buttons;
    session->requested_rate = clock_rate;
    session->heartbeat_pending = true;
    return 0;
}

int tetracheilostoma_process_session_link_receive(tetracheilostoma_process_session *session,
                                                  const void *data, size_t length)
{
    size_t index;
    if (session == NULL || data == NULL || length > 512) return EINVAL;
    if (session->link_count == 8) return ENOSPC;
    index = (session->link_head + session->link_count) % 8;
    memcpy(session->link_packets[index].data, data, length);
    session->link_packets[index].length = length;
    session->link_packets[index].generation = session->link_generation;
    ++session->link_count;
    return 0;
}

int tetracheilostoma_process_session_link_status(tetracheilostoma_process_session *session,
                                                 bool connected)
{
    if (session == NULL) return EINVAL;
    if (!connected) {
        session->link_head = session->link_count = 0;
        ++session->link_generation;
        if (session->sent_link_connected || session->queued_link_connected)
            session->force_link_disconnected = true;
    }
    session->requested_link_connected = connected;
    return 0;
}

int tetracheilostoma_process_session_resume(tetracheilostoma_process_session *session, uint32_t buttons)
{
    return tetracheilostoma_process_session_resume_at_rate(session, buttons, TETRACHEILOSTOMA_CLOCK_ONE);
}

int tetracheilostoma_process_session_stop(tetracheilostoma_process_session *session)
{
    int error;
    if (session == NULL) return EINVAL;
    error = tetracheilostoma_process_child_terminate(&session->child);
    if (error != 0) return error;
    session->state = TETRACHEILOSTOMA_PROCESS_STOPPING;
    return 0;
}

int tetracheilostoma_process_session_reap(tetracheilostoma_process_session *session, bool *done, int *wait_status)
{
    int error;
    if (session == NULL || done == NULL || wait_status == NULL) return EINVAL;
    error = tetracheilostoma_process_child_poll(&session->child, done);
    if (error == 0 && *done) *wait_status = session->child.wait_status;
    return error;
}

int tetracheilostoma_process_session_wait(tetracheilostoma_process_session *session, int *wait_status)
{
    int error;
    if (session == NULL || wait_status == NULL) return EINVAL;
    error = tetracheilostoma_process_child_wait(&session->child);
    if (error == 0) *wait_status = session->child.wait_status;
    return error;
}

int tetracheilostoma_process_session_wait_timeout(tetracheilostoma_process_session *session, unsigned timeout_ms,
                                             int *wait_status)
{
    int error;
    if (session == NULL || wait_status == NULL) return EINVAL;
    error = tetracheilostoma_process_child_wait_timeout(&session->child, timeout_ms);
    if (error == 0) *wait_status = session->child.wait_status;
    return error;
}

int tetracheilostoma_process_session_close(tetracheilostoma_process_session *session)
{
    int error;
    if (session == NULL || !session->child.reaped) return EINVAL;
    error = tetracheilostoma_process_child_close(&session->child);
    if (error != 0) return error;
    tetracheilostoma_process_transport_deinit(&session->transport);
    tetracheilostoma_worker_files_remove_directory(session->filesystem_root);
    free(session->filesystem_root);
    free(session->storage_root);
    free(session->storage_initial);
    tetracheilostoma_replay_destroy(&session->replay);
    tetracheilostoma_replay_destroy(&session->replay_target);
    free(session);
    return 0;
}

int tetracheilostoma_process_session_abandon(tetracheilostoma_process_session *session)
{
    bool done = false;
    if (session == NULL) return EINVAL;
    (void)tetracheilostoma_process_child_terminate(&session->child);
    if (tetracheilostoma_process_child_poll(&session->child, &done) == 0 && done) {
        tetracheilostoma_worker_files_remove_directory(session->filesystem_root);
    }
    free(session->filesystem_root);
    free(session->storage_root);
    free(session->storage_initial);
    tetracheilostoma_replay_destroy(&session->replay);
    tetracheilostoma_replay_destroy(&session->replay_target);
    if (session->child.socket_fd >= 0) {
        (void)close(session->child.socket_fd);
        session->child.socket_fd = -1;
    }
    tetracheilostoma_process_transport_deinit(&session->transport);
    free(session);
    return 0;
}
