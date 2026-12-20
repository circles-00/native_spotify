#include "app_internal.h"

#include <stdlib.h>
#include <string.h>

// Spotify's own queue, as Connect knows it: who added what, where the songs
// people added end, and clearing them (docs/protocols/jams.md).

#ifdef HAVE_SPOTIFY_BRIDGE
extern int spotify_bridge_connect_queue(char *output, size_t capacity);
extern int spotify_bridge_connect_queue_dirty(void);
extern int spotify_bridge_clear_queue(char *output, size_t capacity);
#endif

#define CONNECT_QUEUE_CAPACITY 32768
#define STALE_EMPTY_MS 4000
#define RETRY_MS 1200

// Guarded by platform_lock, like app_state.
static uint64_t changed_ms;
static uint64_t retry_ms;

void app_queue_note_change_locked(void) {
    changed_ms = platform_milliseconds();
}

#ifdef HAVE_SPOTIFY_BRIDGE
static bool bridge_ready(void) {
    platform_lock();
    bool ready = friends_available() && app_state.view.friends.connected;
    platform_unlock();
    return ready;
}
#endif

void app_queue_reconcile(Queue *queue) {
    bool applied = false;

#ifdef HAVE_SPOTIFY_BRIDGE
    if (bridge_ready()) {
        char *json = calloc(1, CONNECT_QUEUE_CAPACITY);

        if (json && !spotify_bridge_connect_queue(json, CONNECT_QUEUE_CAPACITY)) {
            applied = queue_apply_connect(queue, json);
        }

        free(json);
    }
#endif

    if (!applied) {
        queue->added = 0;
    }

    queue_trim_repeats(queue);
}

// Right after a queue change Spotify can briefly answer with an empty queue.
// Keep what is shown and ask again instead of flashing "Your queue is empty".
bool app_queue_keep_stale_locked(const Queue *fetched, uint64_t now) {
    const Queue *shown = &app_state.view.queue;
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
bool app_shared_queue_due_locked(uint64_t now, uint64_t *deadline) {
    bool due = false;

#ifdef HAVE_SPOTIFY_BRIDGE
    if (friends_available() && app_state.view.friends.connected && spotify_bridge_connect_queue_dirty()) {
        due = true;
    }
#endif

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
