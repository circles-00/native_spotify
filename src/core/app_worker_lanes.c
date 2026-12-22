#include "app_workers_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Lane app_lane_for(Action action) {
    switch (action) {
    case ACTION_PREVIOUS:
    case ACTION_PLAY:
    case ACTION_PAUSE:
    case ACTION_NEXT:
    case ACTION_PLAY_ITEM:
    case ACTION_TRANSFER:
    case ACTION_SEEK:
    case ACTION_VOLUME:
    case ACTION_SHUFFLE:
    case ACTION_REPEAT:
    case ACTION_ENQUEUE:
    case ACTION_RADIO:
        return LANE_PLAYER;
    case ACTION_SYNC:
        return engine_has_local_playback() ? LANE_SYNC : LANE_STATE;
    case ACTION_QUEUE_PLAYLIST:
        return LANE_QUEUE;
    case ACTION_SEARCH_RADIO:
        return LANE_RADIO;
    case ACTION_PROFILE_TOP:
        return LANE_CONTENT;
    case ACTION_DEVICES:
    case ACTION_LIKE_STATUS:
    case ACTION_LIKED_SYNC:
    case ACTION_PLAYBACK_FOLLOWUP:
    case ACTION_SYNC_WEB:
        return LANE_STATE;
    case ACTION_ANNOUNCEMENTS:
    case ACTION_SAVE_DISMISSALS:
        return LANE_ANNOUNCEMENTS;
    case ACTION_LYRICS:
        return LANE_LYRICS;
    case ACTION_MESSAGES:
    case ACTION_JAM:
    case ACTION_QUEUE_CLEAR_SHARED:
    case ACTION_CHAT:
    case ACTION_FRIENDS_LOGIN:
    case ACTION_FRIENDS_FETCH:
    case ACTION_FRIENDS_UNSUBSCRIBE:
    case ACTION_FRIENDS_LOGOUT:
    case ACTION_CREDITS_FETCH:
    case ACTION_CREDITS_LOGIN:
    case ACTION_PROFILE_SOCIAL:
    case ACTION_PROFILE_PEOPLE:
        return LANE_FRIENDS;
    default:
        return LANE_CONTENT;
    }
}

bool app_player_command(Action action) {
    return app_lane_for(action) == LANE_PLAYER;
}

bool worker_transport(Action action) {
    return action == ACTION_PLAY || action == ACTION_PAUSE;
}

bool worker_same_transport(const Job *left, const Job *right) {
    return worker_transport(left->action) && worker_transport(right->action) &&
           left->session == right->session && left->target.has_device == right->target.has_device &&
           !strcmp(left->target.device_id, right->target.device_id);
}

bool worker_queued_action(const Worker *worker, Action action) {
    for (unsigned i = 0; i < worker->count; ++i) {
        if (worker->jobs[(worker->head + i) % worker->capacity].action == action) {
            return true;
        }
    }

    return false;
}

bool worker_supersedes(Action queued, Action incoming) {
    if (incoming == ACTION_BROWSE) {
        return queued == ACTION_BROWSE || queued == ACTION_MORE || queued == ACTION_QUEUE;
    }

    return queued == incoming &&
           (incoming == ACTION_SEARCH_RADIO || incoming == ACTION_HOME || incoming == ACTION_QUEUE_PLAYLIST ||
            incoming == ACTION_QUEUE_PANEL || incoming == ACTION_SEEK || incoming == ACTION_VOLUME ||
            incoming == ACTION_SYNC || incoming == ACTION_DEVICES || incoming == ACTION_SAVE_DISMISSALS ||
            incoming == ACTION_MORE || incoming == ACTION_QUEUE || incoming == ACTION_LYRICS ||
            incoming == ACTION_FRIENDS_FETCH || incoming == ACTION_CREDITS_FETCH ||
            incoming == ACTION_PLAYBACK_FOLLOWUP || incoming == ACTION_SYNC_WEB ||
            incoming == ACTION_REC_BUILD || incoming == ACTION_REC_SEED_SEARCH ||
            incoming == ACTION_REC_SEED_OPEN || incoming == ACTION_PROFILE_SOCIAL ||
            incoming == ACTION_PROFILE_PEOPLE || incoming == ACTION_PROFILE_TOP);
}

bool app_command_pending(void) {
    const Worker *worker = &app_state.workers[LANE_PLAYER];

    if (worker->active && app_player_command(worker->action)) {
        return true;
    }

    for (unsigned i = 0; i < worker->count; ++i) {
        if (app_player_command(worker->jobs[(worker->head + i) % worker->capacity].action)) {
            return true;
        }
    }

    return false;
}

void worker_lane_begin(Spotify *spotify) {
    platform_lock();
    spotify->rec_provider = app_state.view.settings.rec_provider;
    platform_unlock();

    platform_token_lock();
    spotify->tokens = app_state.tokens;

    if (!engine_has_local_playback() && spotify->tokens.refresh[0] &&
        spotify->tokens.expires_at <= platform_seconds() + 60) {
        spotify_ensure_token(spotify);
        app_state.tokens = spotify->tokens;
    }

    platform_token_unlock();
}

void worker_lane_end(Spotify *spotify) {
    platform_token_lock();

    bool refreshed = spotify->tokens.refresh[0] && spotify->tokens.expires_at > app_state.tokens.expires_at;
    bool revoked = !spotify->tokens.refresh[0] && app_state.tokens.refresh[0] && spotify->last_status == 400;

    if (refreshed) {
        app_state.tokens = spotify->tokens;
    }

    if (revoked) {
        platform_wipe(&app_state.tokens, sizeof(app_state.tokens));
    }

    platform_token_unlock();
    platform_wipe(&spotify->tokens, sizeof(spotify->tokens));

    if (revoked) {
        platform_lock();
        app_state.view.authenticated = false;
        snprintf(app_state.view.status, sizeof(app_state.view.status),
                 "Your Spotify session expired. Log in again.");
        platform_unlock();
    }
}

void app_replace_tokens(const Tokens *replacement) {
    platform_token_lock();
    app_state.tokens = *replacement;
    platform_token_unlock();
}

bool app_signed_in(void) {
    platform_token_lock();
    bool ok = app_state.tokens.refresh[0] != 0;
    platform_token_unlock();
    return ok;
}

bool app_access_token(char *out, size_t capacity) {
    if (!out || capacity < 2) {
        return false;
    }

    out[0] = 0;

    Spotify spotify = {0};

    platform_lock();
    snprintf(spotify.client_id, sizeof(spotify.client_id), "%s", app_state.view.settings.client_id);
    platform_unlock();

    if (!spotify.client_id[0]) {
        return false;
    }

    platform_token_lock();
    spotify.tokens = app_state.tokens;

    bool ok = false;

    if (spotify.tokens.refresh[0]) {
        bool expired = !spotify.tokens.access[0] || spotify.tokens.expires_at <= platform_seconds() + 60;
        bool fresh = !expired;

        if (expired && spotify_ensure_token(&spotify)) {
            app_state.tokens = spotify.tokens;
            fresh = true;
        }

        if (fresh && spotify.tokens.access[0]) {
            size_t len = strlen(spotify.tokens.access);

            if (len < capacity) {
                memcpy(out, spotify.tokens.access, len + 1);
                ok = true;
            }
        }
    }

    platform_token_unlock();
    platform_wipe(&spotify.tokens, sizeof(spotify.tokens));
    return ok;
}

void app_set_status(unsigned session, const char *message) {
    platform_lock();

    if (session == app_state.view.session_revision) {
        snprintf(app_state.view.status, sizeof(app_state.view.status), "%s", message);
    }

    platform_unlock();
}

typedef struct {
    char key[ENGINE_KEY_CAPACITY];
    size_t size;
} PendingKey;

static void save_key(void *argument) {
    PendingKey *pending = argument;
    bool ok = engine_set_key(pending->key, pending->size);

    platform_wipe(pending, sizeof(*pending));
    free(pending);

    if (!ok) {
        platform_lock();
        snprintf(app_state.view.engine_message, sizeof(app_state.view.engine_message),
                 "Could not save the key to your credential storage. Check it and try again.");
        app_state.view.engine = ENGINE_FAILED;
        platform_unlock();
        app_wake();
    }
}

bool app_workers_save_key(const char *key, size_t size) {
    PendingKey *pending = calloc(1, sizeof(*pending));

    if (!pending) {
        return false;
    }

    memcpy(pending->key, key, size);
    pending->size = size;

    platform_lock();
    app_state.view.engine = ENGINE_STARTING;
    snprintf(app_state.view.engine_message, sizeof(app_state.view.engine_message), "Saving your key…");
    platform_unlock();
    app_wake();

    if (!platform_start_thread(save_key, pending)) {
        platform_wipe(pending, sizeof(*pending));
        free(pending);
        return false;
    }

    return true;
}

static void forget_key(void *argument) {
    (void)argument;
    engine_forget();
    engine_start();
}

void app_workers_forget_key(void) {
    platform_start_thread(forget_key, NULL);
}

static void login_progress(const char *message) {
    platform_lock();
    snprintf(app_state.view.status, sizeof(app_state.view.status), "%s", message);
    platform_unlock();
    app_wake();
}

void worker_configure_lanes(void) {
    if (!app_state.worker_storage) {
        app_state.worker_storage = calloc(1, sizeof(*app_state.worker_storage));
    }

    if (!app_state.worker_storage) {
        return;
    }

    Job *next = app_state.worker_storage->jobs;

    for (unsigned i = 0; i < LANE_COUNT; ++i) {
        Worker *worker = &app_state.workers[i];
        worker->jobs = next;
        worker->capacity = i >= LANE_QUEUE ? 1 : LANE_CAPACITY;
        next += worker->capacity;

        worker->spotify = &app_state.worker_storage->clients[i];
        snprintf(worker->spotify->client_id, sizeof(worker->spotify->client_id), "%s",
                 app_state.view.settings.client_id);
        worker->spotify->notify = login_progress;
    }
}
