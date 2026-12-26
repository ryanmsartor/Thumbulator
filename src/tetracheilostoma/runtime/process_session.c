// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process_session.h"
#include "worker_files.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct tetracheilostoma_process_session {
    tetracheilostoma_process_child child;
    tetracheilostoma_process_transport transport;
    tetracheilostoma_process_state state;
    int error;
    char *filesystem_root;
};

int tetracheilostoma_process_session_create(const char *worker, const tetracheilostoma_process_start *start,
                                       tetracheilostoma_process_session **out)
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
    error = tetracheilostoma_worker_files_stage(start, game_directory, sizeof(game_directory));
    if (error != 0) return error;
    wire_start = *start;
    if (game_directory[0] != '\0') {
        tetracheilostoma_process_file first_file;
        const char *file_name;
        const char *slash;
        if (start->files != NULL) file_name = start->files[0].name;
        else if (tetracheilostoma_process_start_file(start, 0, &first_file)) file_name = first_file.name;
        else {
            tetracheilostoma_worker_files_remove_directory(game_directory);
            return EPROTO;
        }
        slash = strrchr(file_name, '/');
        if (slash != NULL) {
            size_t path_length = (size_t)(slash - file_name);
            if (path_length + 2 > sizeof(import_path)) {
                tetracheilostoma_worker_files_remove_directory(game_directory);
                return ENAMETOOLONG;
            }
            import_path[0] = '/';
            memcpy(import_path + 1, file_name, path_length);
            import_path[path_length + 1] = '\0';
            wire_start.filesystem_import_path = import_path;
        }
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
        size_t root_length = strlen(game_directory) + 1;
        session->filesystem_root = malloc(root_length);
        if (session->filesystem_root == NULL) {
            free(session);
            free(payload);
            tetracheilostoma_worker_files_remove_directory(game_directory);
            return ENOMEM;
        }
        memcpy(session->filesystem_root, game_directory, root_length);
    }
    session->transport.fd = -1;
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
    if (error != 0) return fail(session, error);
    if (!complete) return 0;
    if (session->state == TETRACHEILOSTOMA_PROCESS_STARTING) {
        session->state = TETRACHEILOSTOMA_PROCESS_READY;
        return 0;
    }
    error = tetracheilostoma_process_transport_receive(&session->transport, event, available);
    if (error != 0) return fail(session, error);
    if (*available) {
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
    }
    return 0;
}

int tetracheilostoma_process_session_resume(tetracheilostoma_process_session *session, uint32_t buttons)
{
    uint8_t payload[4];
    bool complete;
    int error;
    if (session == NULL || (buttons & ~THUMBULATOR_BUTTON_ALL) != 0) return EINVAL;
    if (session->state != TETRACHEILOSTOMA_PROCESS_READY && session->state != TETRACHEILOSTOMA_PROCESS_FRAME_READY)
        return EBUSY;
    tetracheilostoma_process_put_u32(payload, buttons);
    error = tetracheilostoma_process_transport_queue(&session->transport, TETRACHEILOSTOMA_PROCESS_RESUME,
                                                payload, sizeof(payload));
    if (error != 0) return fail(session, error);
    session->state = TETRACHEILOSTOMA_PROCESS_RUNNING;
    /* Wake the worker this tick. The next pump retries any partial write. */
    error = tetracheilostoma_process_transport_flush(&session->transport, &complete);
    if (error != 0) return fail(session, error);
    return 0;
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
    if (session->child.socket_fd >= 0) {
        (void)close(session->child.socket_fd);
        session->child.socket_fd = -1;
    }
    tetracheilostoma_process_transport_deinit(&session->transport);
    free(session);
    return 0;
}
