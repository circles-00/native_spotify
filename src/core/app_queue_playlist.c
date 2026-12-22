#include "app_content_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The queue lives in one private playlist, found by its fixed name, so the
// phone and the desktop always read and write one shared queue over spclient.
// Local state (up_next) is only an optimistic view of that playlist: edits are
// written immediately, reads replace it, and a stale read never resurrects
// songs the other device already played. Without the bridge the queue stays
// local in app_queue.c and this file no-ops.

#define QUEUE_PLAYLIST_RETRY_MS 15000u
#define QUEUE_PLAYLIST_TIMEOUT_MS 8000u
#define QUEUE_WRITE_RETRY_STATUS "Queue changes have not synced to Spotify. Retrying."
// The bridge rootlist window; folder markers also count, so it is larger than the app's limit.
#define QUEUE_PLAYLIST_ROOTLIST 500
#define QUEUE_PLAYLIST_DESCRIPTION "Shared play queue for Native Spotify. Do not edit."

bool app_queue_playlist_available(void) {
    return bridge_built() && bridge_has_login();
}

bool app_queue_playlist_hidden(const CatalogItem *item) {
    return item && item->kind == ITEM_PLAYLIST && !strcmp(item->title, QUEUE_PLAYLIST_NAME);
}

bool app_queue_playlist_active_locked(void) {
    return app_state.shared_queue.available && app_state.shared_queue.active &&
           spotify_id_valid(app_state.shared_queue.id);
}

bool app_queue_playlist_mirror_locked(void) {
    return app_state.shared_queue.available && !app_state.view.jam.active;
}

// Every local queue change bumps the generation, so a sync that was already in
// flight can tell the playlist read it fetched is older than the local view.
static void touch_locked(void) {
    ++app_state.shared_queue.generation;
    app_state.shared_queue.dirty = true;
}

static void hide_items(CatalogItem *items, unsigned *count) {
    unsigned kept = 0;

    for (unsigned i = 0; i < *count; ++i) {
        if (!app_queue_playlist_hidden(&items[i])) {
            items[kept++] = items[i];
        }
    }

    *count = kept;
}

void app_queue_playlist_hide_page_locked(BrowsePage *page, BrowseKind kind) {
    if (!page) {
        return;
    }

    if (kind == BROWSE_PLAYLISTS || kind == BROWSE_PROFILE_PLAYLISTS || kind == BROWSE_SEARCH) {
        hide_items(page->items, &page->count);
    }

    if (kind == BROWSE_SEARCH) {
        hide_items(page->playlists, &page->playlist_count);

        if (page->has_top && app_queue_playlist_hidden(&page->top)) {
            page->has_top = false;
            page->top = (CatalogItem){0};
        }
    }
}

void app_queue_playlist_note_locked(const char *track_id, bool add) {
    SharedQueue *queue = &app_state.shared_queue;

    if (!spotify_id_valid(track_id) || !app_queue_playlist_mirror_locked()) {
        return;
    }

    if (queue->pending_count == SHARED_QUEUE_PENDING) {
        app_queue_playlist_replace_pending_locked();
        return;
    }

    touch_locked();

    if (!queue->replace_pending) {
        SharedQueuePending *entry = &queue->pending[queue->pending_count++];
        copy_utf8(entry->id, sizeof(entry->id), track_id);
        entry->add = add;
    }
}

void app_queue_playlist_replace_pending_locked(void) {
    touch_locked();
    app_state.shared_queue.retry_ms = 0;
    app_state.shared_queue.replace_pending = true;
    app_state.shared_queue.pending_count = 0;
}

void app_queue_playlist_session_locked(bool available) {
    SharedQueue *queue = &app_state.shared_queue;
    queue->available = available;

    if (!available) {
        return;
    }

    if (app_state.restored_radio_seed) {
        // A cached search belongs to the previous session. A fresh pick made
        // while connecting, even on the same song, belongs to this session.
        app_state.search_radio_seed = (CatalogItem){0};
        app_state.restored_radio_seed = false;
    } else if (app_state.search_transition_until_ms && !queue->active && !queue->replace_pending) {
        app_queue_playlist_replace_pending_locked();
    }
}

static bool waiting_for_station(const SharedQueue *queue) {
    return queue->replace_pending && !app_state.up_next_count && app_state.view.settings.search_radio &&
           app_state.view.playback.repeat == REPEAT_OFF &&
           app_state.search_transition_until_ms > platform_milliseconds();
}

static bool pending(const SharedQueue *queue) {
    return queue->replace_pending || queue->pending_count;
}

void app_queue_playlist_flush_pending(void) {
    platform_lock();
    const SharedQueue *queue = &app_state.shared_queue;
    bool due = pending(queue) && !waiting_for_station(queue) && app_queue_playlist_mirror_locked() &&
               queue->retry_ms <= platform_milliseconds() && !queue->writing;
    unsigned session = app_state.view.session_revision;
    platform_unlock();

    if (due) {
        app_submit((Job){.action = ACTION_QUEUE_PLAYLIST, .session = session});
    }
}

void app_queue_playlist_save_locked(yyjson_mut_doc *doc, yyjson_mut_val *root) {
    const SharedQueue *queue = &app_state.shared_queue;

    if (spotify_id_valid(queue->id)) {
        yyjson_mut_obj_add_str(doc, root, "queue_playlist_id", queue->id);
    }

    if (queue->synced) {
        yyjson_mut_obj_add_bool(doc, root, "queue_playlist_synced", true);
    }
}

void app_queue_playlist_restore_locked(yyjson_val *root) {
    const char *id = yyjson_get_str(yyjson_obj_get(root, "queue_playlist_id"));

    if (spotify_id_valid(id)) {
        copy_utf8(app_state.shared_queue.id, sizeof(app_state.shared_queue.id), id);
    }

    app_state.shared_queue.synced = yyjson_is_true(yyjson_obj_get(root, "queue_playlist_synced"));
}

// Only the queue lane runs these jobs. Resolve the account's canonical
// playlist on each login, even if this device cached a different ID.
static bool resolve_playlist(char id[23]) {
    CatalogItem *items = calloc(QUEUE_PLAYLIST_ROOTLIST, sizeof(*items));

    if (!items) {
        return false;
    }

    char account[256] = {0};
    char error[160] = {0};
    unsigned count = bridge_rootlist_account(items, QUEUE_PLAYLIST_ROOTLIST, account, sizeof(account),
                                             QUEUE_PLAYLIST_TIMEOUT_MS, error, sizeof(error));

    for (unsigned i = 0; i < count; ++i) {
        if (app_queue_playlist_hidden(&items[i]) && !items[i].public_playlist &&
            !strcmp(items[i].owner_id, account)) {
            copy_utf8(id, 23, items[i].id);
            break;
        }
    }

    free(items);

    if (!account[0] || error[0]) {
        return false;
    }

    return spotify_id_valid(id) ||
           bridge_playlist_create(QUEUE_PLAYLIST_NAME, QUEUE_PLAYLIST_DESCRIPTION, id, error, sizeof(error));
}

// Keep the operation prefix until Spotify accepts it. Edits during a write
// append to the tail, or supersede the whole batch with a replacement.
bool app_queue_playlist_batch_locked(Job *batch) {
    SharedQueue *queue = &app_state.shared_queue;

    if (!pending(queue) || queue->writing || waiting_for_station(queue)) {
        return false;
    }

    queue->writing = true;
    *batch = (Job){.action = ACTION_QUEUE_PLAYLIST, .session = app_state.view.session_revision};

    if (queue->replace_pending) {
        batch->value = QUEUE_PLAYLIST_REPLACE;
        batch->track_count = app_state.up_next_count;

        for (unsigned i = 0; i < batch->track_count; ++i) {
            copy_utf8(batch->track_ids[i], sizeof(batch->track_ids[i]), app_state.up_next[i].id);
        }

        queue->replace_pending = false;
    } else {
        bool add = queue->pending[0].add;
        batch->value = add ? QUEUE_PLAYLIST_ADD : QUEUE_PLAYLIST_REMOVE;

        for (unsigned i = 0; i < queue->pending_count && i < SONG_RADIO_LIMIT; ++i) {
            if (queue->pending[i].add != add) {
                break;
            }

            copy_utf8(batch->track_ids[i], sizeof(batch->track_ids[i]), queue->pending[i].id);
            ++batch->track_count;
        }
    }

    return true;
}

void app_queue_playlist_finish_locked(const Job *batch, bool ok) {
    SharedQueue *queue = &app_state.shared_queue;
    queue->writing = false;

    if (!ok) {
        if (batch->value == QUEUE_PLAYLIST_REPLACE) {
            app_queue_playlist_replace_pending_locked();
        }

        // A rejected write is not a failed read. Keep the batch and the
        // playlist identity until the edit lands or a newer edit replaces it.
        unsigned delay = queue->failures == 0 ? 1000 : queue->failures == 1 ? 3000 : QUEUE_PLAYLIST_RETRY_MS;
        queue->retry_ms = platform_milliseconds() + delay;
        ++queue->failures;

        if (queue->failures >= 2 && !app_state.view.status[0]) {
            copy_utf8(app_state.view.status, sizeof(app_state.view.status), QUEUE_WRITE_RETRY_STATUS);
        }

        return;
    }

    if (!strcmp(app_state.view.status, QUEUE_WRITE_RETRY_STATUS)) {
        app_state.view.status[0] = 0;
    }

    queue->retry_ms = 0;
    queue->failures = 0;

    if (batch->value != QUEUE_PLAYLIST_REPLACE && !queue->replace_pending) {
        queue->pending_count -= batch->track_count;
        memmove(queue->pending, queue->pending + batch->track_count,
                queue->pending_count * sizeof(queue->pending[0]));
    }
}

static bool write_batch(const char *id, const Job *batch) {
    char reason[160] = {0};
    const char (*ids)[23] = batch->track_ids;

    if (batch->value == QUEUE_PLAYLIST_ADD) {
        return bridge_playlist_add(id, ids, batch->track_count, reason, sizeof(reason));
    }

    if (batch->value == QUEUE_PLAYLIST_REMOVE) {
        return bridge_playlist_remove(id, ids, batch->track_count, reason, sizeof(reason));
    }

    return bridge_playlist_replace(id, ids, batch->track_count, reason, sizeof(reason));
}

bool app_queue_playlist_publish_locked(const BridgePlaylistPage *page, unsigned generation) {
    SharedQueue *queue = &app_state.shared_queue;

    if (!queue->available || generation != queue->generation || queue->writing || pending(queue) ||
        app_state.view.jam.active || page->count != page->track_ids || page->count > UP_NEXT_LIMIT) {
        return false;
    }

    if (app_state.handoff_id[0] && (!page->count || strcmp(app_state.handoff_id, page->items[0].id))) {
        app_state.handoff_id[0] = 0;
    }

    bool changed = app_state.up_next_count != page->count;

    for (unsigned i = 0; !changed && i < page->count; ++i) {
        changed = strcmp(app_state.up_next[i].id, page->items[i].id) != 0;
    }

    if (changed) {
        // A remote change supersedes station results still loading for an older queue.
        ++app_state.up_next_generation;
    }

    bool save = changed || !queue->active || queue->dirty;
    queue->dirty = false;
    app_state.up_next_count = page->count;
    memcpy(app_state.up_next, page->items, page->count * sizeof(page->items[0]));
    ++app_state.up_next_revision;
    queue->synced = true;
    queue->active = true;
    queue->failures = 0;

    if (save) {
        app_save_playback_locked(true);
    }

    return true;
}

void app_run_queue_playlist(const Job *job) {
    SharedQueue *queue = &app_state.shared_queue;
    bool available = app_queue_playlist_available();
    char id[23] = {0};

    platform_lock();

    if (job->session != app_state.view.session_revision || app_state.view.jam.active) {
        platform_unlock();
        return;
    }

    if (!available) {
        *queue = (SharedQueue){.sync_ms = platform_milliseconds() + QUEUE_PLAYLIST_RETRY_MS};
        platform_unlock();
        app_wake();
        return;
    }

    if (queue->retry_ms > platform_milliseconds()) {
        platform_unlock();
        return;
    }

    queue->available = true;
    bool shown = app_state.queue_visible || app_state.view.list.request.kind == BROWSE_QUEUE;
    queue->sync_ms =
        platform_milliseconds() + (shown ? QUEUE_PLAYLIST_VISIBLE_MS : QUEUE_PLAYLIST_BACKGROUND_MS);

    if (queue->active) {
        copy_utf8(id, sizeof(id), queue->id);
    }

    platform_unlock();

    bool ok = spotify_id_valid(id) || resolve_playlist(id);
    platform_lock();

    if (job->session != app_state.view.session_revision || app_state.view.jam.active || !queue->available) {
        platform_unlock();
        return;
    }

    if (ok) {
        copy_utf8(queue->id, sizeof(queue->id), id);
    }

    // A search replaces the list once, when the station is ready. Publishing an
    // intermediate clear makes every other device show an empty queue.
    if (ok && waiting_for_station(queue)) {
        queue->active = true;
        platform_unlock();
        return;
    }

    Job batch;

    while (ok && app_queue_playlist_batch_locked(&batch)) {
        platform_unlock();
        ok = write_batch(id, &batch);
        platform_lock();

        if (job->session != app_state.view.session_revision) {
            platform_unlock();
            return;
        }

        app_queue_playlist_finish_locked(&batch, ok);

        if (!ok || app_state.view.jam.active || !queue->available) {
            platform_unlock();
            app_wake();
            return;
        }
    }

    unsigned generation = queue->generation;
    platform_unlock();

    BridgePlaylistPage page = {0};
    char error[160] = {0};
    ok = ok &&
         bridge_playlist_page(id, 0, TRACKS_PAGE_SIZE, true, QUEUE_PLAYLIST_TIMEOUT_MS, &page, error,
                              sizeof(error)) &&
         page.count == page.track_ids;

    platform_lock();
    bool reopen = false;

    if (job->session == app_state.view.session_revision) {
        if (!ok) {
            queue->retry_ms = platform_milliseconds() + QUEUE_PLAYLIST_RETRY_MS;

            if (++queue->failures >= 3) {
                // Fall back locally. A later reconnect must read the playlist
                // before accepting any more edits from this device.
                *queue = (SharedQueue){.sync_ms = queue->retry_ms};
            }
        } else if (app_queue_playlist_publish_locked(&page, generation)) {
            queue->retry_ms = 0;
            reopen = app_state.view.list.loaded && app_state.view.list.request.kind == BROWSE_QUEUE;
        }
    }

    platform_unlock();

    if (reopen) {
        app_submit((Job){.action = ACTION_QUEUE, .session = job->session});
    }

    app_wake();
}

// Playing a list becomes: play its first song, keep the rest in the queue.
bool app_queue_playlist_take_play_order_locked(Job *job) {
    if (!app_queue_playlist_mirror_locked() || !app_state.play_order_count) {
        return false;
    }

    const CatalogItem *first = &app_state.play_order[0];

    if (first->kind != ITEM_TRACK || !spotify_id_valid(first->id)) {
        return false;
    }

    app_state.up_next_count = 0;

    for (unsigned i = 1; i < app_state.play_order_count && app_state.up_next_count < UP_NEXT_LIMIT; ++i) {
        const CatalogItem *item = &app_state.play_order[i];

        if (item->kind == ITEM_TRACK && spotify_id_valid(item->id)) {
            app_state.up_next[app_state.up_next_count++] = *item;
        }
    }

    // Spotify would have shuffled the playlist context; shuffle the copied queue instead.
    if (app_state.view.playback.shuffle && app_state.up_next_count > 1) {
        unsigned seed = (unsigned)platform_milliseconds() ^ (unsigned)first->id[0];

        for (unsigned i = app_state.up_next_count - 1; i > 0; --i) {
            seed = seed * 1103515245u + 12345u;
            unsigned j = seed % (i + 1);
            CatalogItem swap = app_state.up_next[i];
            app_state.up_next[i] = app_state.up_next[j];
            app_state.up_next[j] = swap;
        }
    }

    // The copied queue is now the context; keeping the old order would show it twice.
    app_state.play_order_count = 0;
    app_state.play_order_pos = 0;
    app_state.play_order_follow = false;
    app_state.play_order_followed = 0;
    app_state.play_order_context[0] = 0;

    ++app_state.up_next_revision;
    // An in-flight sync of the old queue must not publish over this one.
    app_queue_playlist_replace_pending_locked();

    job->item = *first;
    // A single track can use the local engine's direct play command.
    job->track_count = 0;
    job->browse = (BrowseRequest){0};

    return true;
}
