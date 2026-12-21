#include "app_internal.h"

#include <stdlib.h>
#include <string.h>

// Spotify's own queue, as Connect knows it: who added what, where the songs
// people added end, and clearing them (docs/protocols/jams.md).

#ifdef HAVE_SPOTIFY_BRIDGE
extern int spotify_bridge_connect_queue(char *output, size_t capacity);
extern int spotify_bridge_connect_queue_dirty(void);
extern int spotify_bridge_queue_live(void);
extern int spotify_bridge_playback_dirty(void);
extern int spotify_bridge_clear_queue(char *output, size_t capacity);
#endif

#define CONNECT_QUEUE_CAPACITY 32768
#define STALE_EMPTY_MS 4000
#define RETRY_MS 1200

// Guarded by platform_lock, like app_state.
static uint64_t changed_ms;
static uint64_t retry_ms;

void app_queue_expect_push_locked(void) {
    if (!retry_ms) {
        retry_ms = platform_milliseconds() + 2000;
    }
}

void app_queue_note_change_locked(void) {
    changed_ms = platform_milliseconds();
}

bool app_queue_live_locked(void) {
#ifdef HAVE_SPOTIFY_BRIDGE
    return friends_available() && app_state.view.friends.connected && spotify_bridge_queue_live();
#else
    return false;
#endif
}

bool app_playback_changed_locked(void) {
#ifdef HAVE_SPOTIFY_BRIDGE
    return friends_available() && app_state.view.friends.connected && spotify_bridge_playback_dirty();
#else
    return false;
#endif
}

static const CatalogItem *known_item(const Queue *shown, const char *uri) {
    const char *id = uri ? strrchr(uri, ':') : NULL;

    if (!id || !id[1]) {
        return NULL;
    }

    if (shown->has_current && !strcmp(shown->current.id, id + 1)) {
        return &shown->current;
    }

    for (unsigned i = 0; i < shown->count; ++i) {
        if (!strcmp(shown->items[i].id, id + 1)) {
            return &shown->items[i];
        }
    }

    return NULL;
}

// Connect knows the order and attribution. Reuse titles and artwork for known songs.
bool app_queue_from_push_locked(Queue *queue, yyjson_val *root) {
    const View *view = &app_state.view;
    const char *target = view->playback.device_id[0] ? view->playback.device_id : view->engine_device_id;
    const char *device = yyjson_get_str(yyjson_obj_get(root, "device"));
    const char *playing = yyjson_get_str(yyjson_obj_get(root, "playing"));
    yyjson_val *next = yyjson_obj_get(root, "next");

    if (!view->jam.active || !target[0] || !device || strcmp(target, device) || !playing ||
        !yyjson_is_arr(next) || yyjson_arr_size(next) > QUEUE_LIMIT) {
        return false;
    }

    app_jam_connect_locked(playing, next);
    const CatalogItem *current = known_item(&view->queue, playing);

    if (!current) {
        return false;
    }

    *queue = (Queue){.has_current = true, .current = *current};

    for (unsigned i = 0; i < yyjson_arr_size(next); ++i) {
        yyjson_val *entry = yyjson_arr_get(next, i);
        const char *uri = yyjson_get_str(yyjson_obj_get(entry, "uri"));
        const CatalogItem *item = known_item(&view->queue, uri);

        if (!item) {
            return false;
        }

        queue->items[queue->count++] = *item;

        if (queue->added == i && yyjson_get_bool(yyjson_obj_get(entry, "queued"))) {
            ++queue->added;
        }
    }

    queue->received = queue->count;
    queue->total = queue->count;
    return true;
}

#ifdef HAVE_SPOTIFY_BRIDGE
static bool bridge_ready(void) {
    platform_lock();
    bool ready = friends_available() && app_state.view.friends.connected;
    platform_unlock();
    return ready;
}
#endif

bool app_fetch_queue(Spotify *spotify, Queue *queue, const Job *job) {
    char *json = NULL;
    bool cached = false;
    bool pushed = job->value != 0;
    yyjson_doc *doc = NULL;

#ifdef HAVE_SPOTIFY_BRIDGE
    if (bridge_ready()) {
        json = calloc(1, CONNECT_QUEUE_CAPACITY);

        if (json && !spotify_bridge_connect_queue(json, CONNECT_QUEUE_CAPACITY)) {
            doc = yyjson_read(json, strlen(json), 0);

            platform_lock();

            if (job->session == app_state.view.session_revision && app_queue_live_locked()) {
                // Refresh attribution on every read. Only a push can replace
                // the explicit refresh or missed-event recovery request.
                bool known = app_queue_from_push_locked(queue, yyjson_doc_get_root(doc));
                cached = pushed && known;
            }

            platform_unlock();
        }
    }
#endif

    bool ok = cached || spotify_queue(spotify, queue);

    if (ok && !cached) {
        if (!json || !queue_apply_connect(queue, json)) {
            queue->added = 0;
        }

        queue_trim_repeats(queue);
    }

    bool missing = false;

    if (ok && pushed && !cached && doc) {
        yyjson_val *root = yyjson_doc_get_root(doc);
        yyjson_val *rows = yyjson_obj_get(root, "next");

        for (unsigned i = 0; i < yyjson_arr_size(rows); ++i) {
            const char *uri = yyjson_get_str(yyjson_obj_get(yyjson_arr_get(rows, i), "uri"));

            if (i >= queue->count || known_item(queue, uri) == NULL) {
                missing = true;
                break;
            }
        }
    }

    platform_lock();

    if (job->session == app_state.view.session_revision && app_state.view.jam.active) {
        // A push may beat the Web API or encounter a network failure. Only
        // the original push can schedule this recovery, never its own retry.
        if (missing || (pushed && !ok && spotify->last_status != 429)) {
            retry_ms = platform_milliseconds() + RETRY_MS;
        }

        if (ok && queue->has_current) {
            const char *id = strrchr(app_state.view.playback.uri, ':');

            if (id && !strcmp(id + 1, queue->current.id)) {
                app_state.queue_track_due_ms = 0;
            }
        }
    }

    platform_unlock();
    yyjson_doc_free(doc);
    free(json);
    return ok;
}

bool app_queue_prefetch_locked(const Playback *playback) {
    PlayerSync *sync = &app_state.sync;
    const Queue *shown = &app_state.view.queue;
    const char *id = strrchr(playback->uri, ':');
    bool normal = !app_state.view.jam.active;
    bool context_changed = normal && (sync->queue_invalidated ||
                                      strcmp(app_state.view.playback.context_uri, playback->context_uri));

    if (!id || (!context_changed && !strcmp(sync->prefetched_uri, playback->uri))) {
        return false;
    }

    copy_utf8(sync->prefetched_uri, sizeof(sync->prefetched_uri), playback->uri);
    sync->queue_invalidated = false;

    bool fetch = context_changed || !shown->has_current || strcmp(id + 1, shown->current.id);
    if (normal) {
        app_state.queue_track_due_ms = 0;
    }

    sync->queue_retry_available = normal && fetch;
    return fetch;
}

// Right after a queue change Spotify can briefly answer with an empty queue.
// Keep what is shown and ask again instead of flashing "Your queue is empty".
bool app_queue_keep_stale_locked(const Queue *fetched, uint64_t now) {
    const View *view = &app_state.view;
    const Queue *shown = &view->queue;
    const char *id = strrchr(view->playback.uri, ':');

    // The local player can advance before the queue endpoint catches up.
    // Never publish rows for the previous track. Retry once per transition.
    if (!view->jam.active && !app_state.restored_pending && id) {
        bool mismatch = fetched->has_current && strcmp(id + 1, fetched->current.id);
        bool missing = !fetched->has_current && !fetched->count;

        if (app_state.sync.queue_retry_available && (mismatch || missing)) {
            app_state.sync.queue_retry_available = false;
            app_state.queue_track_due_ms = now + RETRY_MS;
            return true;
        }

        if (mismatch) {
            return true;
        }

        app_state.queue_track_due_ms = 0;
        app_state.sync.queue_retry_available = false;
    }

    bool same_song =
        fetched->has_current && shown->has_current && !strcmp(fetched->current.id, shown->current.id);
    bool recent = changed_ms && now - changed_ms < STALE_EMPTY_MS;

    if (fetched->count || !shown->count || !same_song || !recent) {
        return false;
    }

    retry_ms = now + RETRY_MS;
    return true;
}

// A pushed Connect change, or a retry after a stale answer, refreshes the queue.
bool app_shared_queue_due_locked(uint64_t now, uint64_t *deadline, bool *pushed) {
    bool due = false;
    *pushed = false;

#ifdef HAVE_SPOTIFY_BRIDGE
    if (friends_available() && app_state.view.friends.connected && spotify_bridge_connect_queue_dirty()) {
        *pushed = true;
        retry_ms = 0;
        due = true;
    }
#endif

    if (app_state.queue_track_due_ms) {
        if (now >= app_state.queue_track_due_ms) {
            app_state.queue_track_due_ms = 0;
            due = true;
        } else if (app_state.queue_track_due_ms < *deadline) {
            *deadline = app_state.queue_track_due_ms;
        }
    }

    if (retry_ms) {
        if (now >= retry_ms) {
            retry_ms = 0;
            due = true;
        } else if (retry_ms < *deadline) {
            *deadline = retry_ms;
        }
    }

    return due;
}

void app_run_clear_shared_queue(const Job *job) {
    bool cleared = false;
    char message[128] = "Spotify couldn't clear the queue.";

#ifdef HAVE_SPOTIFY_BRIDGE
    if (bridge_ready() && bridge_connect(NULL, 0, NULL)) {
        cleared = !spotify_bridge_clear_queue(message, sizeof(message));
    }
#endif

    platform_lock();

    if (job->session == app_state.view.session_revision && !cleared) {
        copy_utf8(app_state.view.status, sizeof(app_state.view.status), message);
    }

    changed_ms = platform_milliseconds();
    bool full = app_state.view.list.request.kind == BROWSE_QUEUE;
    platform_unlock();

    // Either way Spotify's answer replaces the optimistic view.
    app_submit((Job){.action = full ? ACTION_QUEUE : ACTION_QUEUE_PANEL, .session = job->session});
    app_wake();
}
