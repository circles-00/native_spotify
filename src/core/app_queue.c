#include "app_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// NOTE: App-managed queue because Spotify's Web API cannot remove queued tracks.

#define HANDOFF_LEAD_MS 20000
#define STALE_TTL_MS (30 * 60 * 1000)

// A Connect observer must not feed its saved queue to another player.
// Only an explicit action on this client selects a remote queue target.
// Guarded by platform_lock and reset with the session.
static char remote_queue_device[DEVICE_ID_CAPACITY];

void app_queue_target_locked(const char *id) {
    const char *remote = strcmp(id, app_state.view.engine_device_id) ? id : "";
    copy_utf8(remote_queue_device, sizeof(remote_queue_device), remote);
}

bool app_queue_controls_locked(const Playback *playback) {
    if (!playback->device_id[0]) {
        return !playback->has_device;
    }

    if (!strcmp(playback->device_id, app_state.view.engine_device_id)) {
        return true;
    }

    return !strcmp(playback->device_id, remote_queue_device);
}

static unsigned find(const char *id) {
    for (unsigned i = 0; i < app_state.up_next_count; ++i) {
        if (!strcmp(app_state.up_next[i].id, id)) {
            return i;
        }
    }

    return app_state.up_next_count;
}

static void remove_at(unsigned index) {
    if (index >= app_state.up_next_count) {
        return;
    }

    --app_state.up_next_count;
    memmove(app_state.up_next + index, app_state.up_next + index + 1,
            (app_state.up_next_count - index) * sizeof(*app_state.up_next));
}

static bool is_stale(const char *id) {
    uint64_t now = platform_milliseconds();

    for (unsigned i = 0; i < UP_NEXT_STALE_LIMIT; ++i) {
        const StaleHandoff *stale = &app_state.stale_handoffs[i];

        if (stale->id[0] && stale->until_ms > now && !strcmp(stale->id, id)) {
            return true;
        }
    }

    return false;
}

static void forget_stale(const char *id) {
    for (unsigned i = 0; i < UP_NEXT_STALE_LIMIT; ++i) {
        if (!strcmp(app_state.stale_handoffs[i].id, id)) {
            app_state.stale_handoffs[i] = (StaleHandoff){0};
        }
    }
}

static void abandon_handoff(void) {
    if (!app_state.handoff_id[0]) {
        return;
    }

    StaleHandoff *slot = &app_state.stale_handoffs[0];

    for (unsigned i = 0; i < UP_NEXT_STALE_LIMIT; ++i) {
        if (!app_state.stale_handoffs[i].id[0]) {
            slot = &app_state.stale_handoffs[i];
            break;
        }
    }

    copy_utf8(slot->id, sizeof(slot->id), app_state.handoff_id);
    slot->until_ms = platform_milliseconds() + STALE_TTL_MS;
    app_state.handoff_id[0] = 0;
}

static void changed(void) {
    ++app_state.up_next_revision;

    if (!app_queue_playlist_mirror_locked()) {
        app_save_playback_locked(true);
    }
}

bool app_enqueue_item(const CatalogItem *item) {
    if (!item || !item_can_play(item) || item->kind != ITEM_TRACK) {
        return false;
    }

    platform_lock();

    // A Jam uses Spotify's queue. Also send a single remote addition directly
    // when adopting the remote player would bring along an unrelated local list.
    bool jam = app_state.view.jam.active;
    bool parked = !app_queue_playlist_mirror_locked() && app_state.up_next_count &&
                  !app_queue_controls_locked(&app_state.view.playback);

    if (app_state.view.authenticated && (jam || parked) && app_state.view.playback.has_device) {
        Job job = {.action = ACTION_ENQUEUE,
                   .item = *item,
                   .target = app_state.view.playback,
                   .session = app_state.view.session_revision};
        app_state.view.status[0] = 0;
        app_queue_note_change_locked();
        platform_unlock();

        bool sent = app_submit(job);

        if (!sent) {
            platform_lock();
            snprintf(app_state.view.status, sizeof(app_state.view.status), "%s",
                     jam ? "Could not add to the Jam queue." : "Could not add to the device queue.");
            platform_unlock();
        }

        app_wake();
        return sent;
    }

    bool ok = app_state.view.authenticated && app_state.up_next_count < UP_NEXT_LIMIT;

    if (ok) {
        app_queue_target_locked(app_state.view.playback.device_id);
        app_state.up_next[app_state.up_next_count++] = *item;
        changed();
        // The shared playlist learns about this song on the next tick.
        app_queue_playlist_note_locked(item->id, true);
    }

    snprintf(app_state.view.status, sizeof(app_state.view.status), "%s",
             ok ? "" : app_state.view.authenticated ? "Your queue is full." : "Connect your Spotify account first.");
    platform_unlock();
    app_wake();
    return ok;
}

bool app_dequeue(const char *id) {
    platform_lock();
    unsigned index = find(id);
    bool ok = index < app_state.up_next_count;

    if (ok && !strcmp(app_state.handoff_id, id)) {
        abandon_handoff();
    }

    if (ok) {
        remove_at(index);
        changed();
        app_queue_playlist_note_locked(id, false);
    }

    platform_unlock();
    app_wake();
    return ok;
}

bool app_clear_queue(void) {
    platform_lock();
    Queue *spotify = &app_state.view.queue;
    unsigned shared = spotify->added <= spotify->count ? spotify->added : spotify->count;
    bool playlist = app_queue_playlist_mirror_locked();

    if (playlist) {
        shared = 0;
    }

    bool local = app_state.up_next_count && (playlist || app_state.view.jam.active ||
                                             app_queue_controls_locked(&app_state.view.playback));
    bool ok = local || shared > 0;

    if (local) {
        app_replace_up_next_locked();
    }

    // Songs people added through Spotify leave the shared queue as well, and from view right away.
    if (shared) {
        memmove(spotify->items, spotify->items + shared, (spotify->count - shared) * sizeof(*spotify->items));
        spotify->count -= shared;
        spotify->received = spotify->count;
        spotify->added = 0;
        app_queue_note_change_locked();
    }

    platform_unlock();

    if (shared && !app_submit((Job){.action = ACTION_QUEUE_CLEAR_SHARED})) {
        app_submit((Job){.action = ACTION_QUEUE_PANEL});
    }

    app_wake();
    return ok;
}

bool app_play_queued(const char *id) {
    platform_lock();

    if (!app_jam_allows_locked(ACTION_NEXT)) {
        platform_unlock();
        app_wake();
        return false;
    }

    unsigned index = find(id);
    bool ok = index < app_state.up_next_count && app_state.view.playback.has_device;

    if (ok && app_queue_playlist_mirror_locked()) {
        app_queue_target_locked(app_state.view.playback.device_id);
    }

    if (ok && strcmp(app_state.handoff_id, id) != 0) {
        abandon_handoff();
    }

    for (unsigned i = 0; ok && i < index; ++i) {
        // Skipped songs leave the shared playlist too, or the next sync brings them back.
        app_queue_playlist_note_locked(app_state.up_next[0].id, false);
        remove_at(0);
    }

    if (ok) {
        changed();
    }

    platform_unlock();

    if (ok) {
        app_action(ACTION_NEXT);
    }

    return ok;
}

unsigned app_up_next_release_locked(CatalogItem *out, unsigned limit) {
    unsigned released = 0;

    // The handed off song is already in Spotify's queue; forget it without skipping it later.
    if (app_state.handoff_id[0]) {
        remove_at(find(app_state.handoff_id));
        app_state.handoff_id[0] = 0;
    }

    while (released < limit && app_state.up_next_count) {
        out[released++] = app_state.up_next[0];
        app_queue_playlist_note_locked(app_state.up_next[0].id, false);
        remove_at(0);
    }

    if (released) {
        ++app_state.up_next_generation;
        changed();
    }

    return released;
}

void app_up_next_restore_front_locked(const CatalogItem *items, unsigned count) {
    unsigned room = UP_NEXT_LIMIT - app_state.up_next_count;

    if (count > room) {
        count = room;
    }

    memmove(app_state.up_next + count, app_state.up_next,
            app_state.up_next_count * sizeof(*app_state.up_next));
    memcpy(app_state.up_next, items, count * sizeof(*items));
    app_state.up_next_count += count;

    for (unsigned i = 0; i < count; ++i) {
        app_queue_playlist_note_locked(items[i].id, true);
    }

    changed();
}

void app_replace_up_next_locked(void) {
    abandon_handoff();
    app_state.search_transition_until_ms = 0;
    ++app_state.up_next_generation;

    if (app_queue_playlist_mirror_locked()) {
        app_queue_playlist_replace_pending_locked();
    }

    if (app_state.up_next_count) {
        app_state.up_next_count = 0;
        changed();
    }
}

void app_explicit_play_locked(const char *id) {
    forget_stale(id);
}

void app_append_up_next_locked(const CatalogItem *items, unsigned count) {
    unsigned before = app_state.up_next_count;

    for (unsigned i = 0; i < count && app_state.up_next_count < UP_NEXT_LIMIT; ++i) {
        if (item_can_play(&items[i]) && find(items[i].id) == app_state.up_next_count) {
            app_state.up_next[app_state.up_next_count++] = items[i];
        }
    }

    // Autoplay radio lands here; write it through so a sync cannot drop it.
    for (unsigned i = before; i < app_state.up_next_count; ++i) {
        app_queue_playlist_note_locked(app_state.up_next[i].id, true);
    }

    changed();
}

static bool reserve_order(unsigned needed) {
    if (needed > PLAY_ORDER_LIMIT) {
        return false;
    }

    if (needed <= app_state.play_order_capacity) {
        return true;
    }

    unsigned capacity = needed + 32;

    if (capacity > PLAY_ORDER_LIMIT) {
        capacity = PLAY_ORDER_LIMIT;
    }

    CatalogItem *grown = realloc(app_state.play_order, capacity * sizeof(*grown));

    if (!grown) {
        return false;
    }

    app_state.play_order = grown;
    app_state.play_order_capacity = capacity;
    return true;
}

static void append_order(const CatalogItem *item) {
    if (item_can_play(item) && reserve_order(app_state.play_order_count + 1)) {
        app_state.play_order[app_state.play_order_count++] = *item;
    }
}

void app_capture_play_order_locked(const Job *job) {
    const BrowseRequest *source = &app_state.play_order_source;

    if (app_state.play_order_follow && app_state.play_order_count && job->item.kind == ITEM_TRACK &&
        job->browse.kind == source->kind && !strcmp(job->browse.id, source->id) && !job->track_count) {
        return;
    }

    app_state.play_order_count = 0;
    app_state.play_order_pos = 0;
    app_state.play_order_follow = false;
    app_state.play_order_context[0] = 0;

    BrowseKind kind = job->browse.kind;
    bool track_list = kind == BROWSE_PLAYLIST_TRACKS || kind == BROWSE_SAVED_TRACKS || kind == BROWSE_ALBUM_TRACKS ||
                      kind == BROWSE_ARTIST_LIKES || kind == BROWSE_SONG_RADIO;
    bool whole = job->item.kind == ITEM_PLAYLIST || job->item.kind == ITEM_ALBUM;

    if (!track_list || kind != app_state.view.list.request.kind ||
        strcmp(job->browse.id, app_state.view.list.request.id) != 0 ||
        (!whole && !item_can_play(&job->item))) {
        free(app_state.play_order);
        app_state.play_order = NULL;
        app_state.play_order_capacity = 0;
        return;
    }

    if (job->track_count) {
        if (app_state.play_order_capacity > job->track_count + 32) {
            free(app_state.play_order);
            app_state.play_order = NULL;
            app_state.play_order_capacity = 0;
        }

        for (unsigned i = 0; i < job->track_count; ++i) {
            for (unsigned j = 0; j < app_state.view.list.count; ++j) {
                const CatalogItem *row = app_list_item(j);

                if (!strcmp(row->id, job->track_ids[i])) {
                    append_order(row);
                    break;
                }
            }
        }

        return;
    }

    for (unsigned i = 0; i < app_state.view.list.count; ++i) {
        const CatalogItem *row = app_list_item(i);

        if (!whole && !app_state.play_order_count && strcmp(row->id, job->item.id) != 0) {
            continue;
        }

        append_order(row);
    }

    bool arranged = app_state.view.list.sort != LIST_SORT_NONE || app_state.view.list.filter[0];
    app_state.play_order_source = app_state.view.list.request;
    app_state.play_order_followed = app_state.collection_count;
    app_state.play_order_follow = !arranged;

    if (kind == BROWSE_PLAYLIST_TRACKS || kind == BROWSE_ALBUM_TRACKS) {
        snprintf(app_state.play_order_context, sizeof(app_state.play_order_context), "spotify:%s:%s",
                 kind == BROWSE_PLAYLIST_TRACKS ? "playlist" : "album", job->browse.id);
    }

    if (kind == BROWSE_SAVED_TRACKS && job->browse.owner_id[0]) {
        snprintf(app_state.play_order_context, sizeof(app_state.play_order_context), "spotify:user:%.64s:collection",
                 job->browse.owner_id);
    }
}

// NOTE: Playing a fixed list of songs (an artist's popular tracks) has no Spotify context, so the
// shown queue follows this list until playback leaves it.
void app_capture_play_order_items_locked(const CatalogItem *items, unsigned count) {
    app_state.play_order_count = 0;
    app_state.play_order_pos = 0;
    app_state.play_order_follow = false;
    app_state.play_order_context[0] = 0;
    app_state.play_order_source = (BrowseRequest){0};

    for (unsigned i = 0; items && i < count; ++i) {
        append_order(&items[i]);
    }
}

void app_follow_play_order_locked(bool append) {
    const BrowseRequest *source = &app_state.play_order_source;
    const BrowseRequest *list = &app_state.view.list.request;

    if (!app_state.play_order_follow || source->kind != list->kind || strcmp(source->id, list->id) != 0) {
        return;
    }

    if (!append) {
        app_state.play_order_count = 0;
        app_state.play_order_followed = 0;
    }

    for (unsigned i = app_state.play_order_followed; i < app_state.collection_count; ++i) {
        append_order(&app_state.collection[i]);
    }

    app_state.play_order_followed = app_state.collection_count;
}

static bool order_next(unsigned *next) {
    const Playback *playback = &app_state.view.playback;
    unsigned prefix = !strncmp(playback->uri, "spotify:track:", 14) ? 14
                      : !strncmp(playback->uri, "spotify:episode:", 16) ? 16
                                                                      : 0;

    // A Jam's queue belongs to everyone in it, so it is always shown as Spotify has it.
    if (app_state.view.jam.active) {
        return false;
    }

    if (!app_state.play_order_count || playback->shuffle || !prefix ||
        strcmp(playback->context_uri, app_state.play_order_context) != 0) {
        return false;
    }

    const char *id = playback->uri + prefix;
    unsigned count = app_state.play_order_count;
    unsigned start = app_state.play_order_pos < count ? app_state.play_order_pos : 0;

    for (unsigned step = 0; step < count; ++step) {
        unsigned index = (start + step) % count;

        if (!strcmp(app_state.play_order[index].id, id)) {
            app_state.play_order_pos = index;
            *next = index + 1;
            return true;
        }
    }

    return false;
}

// A Jam can still have local songs waiting for the next handover batch.
// Only show them once Spotify includes them in the shared queue.
static unsigned local_queue_count(void) {
    if (app_state.view.jam.active || !app_queue_controls_locked(&app_state.view.playback)) {
        return 0;
    }

    return app_state.up_next_count;
}

static bool spotify_row_shown(const CatalogItem *item) {
    if (app_state.view.jam.active || !app_queue_controls_locked(&app_state.view.playback)) {
        return true;
    }

    bool handed_off = app_state.handoff_id[0] && !strcmp(item->id, app_state.handoff_id);
    return !handed_off && !is_stale(item->id);
}

unsigned app_queue_total_locked(const Queue *spotify) {
    if (app_queue_playlist_active_locked() && !app_state.view.jam.active) {
        return app_state.up_next_count;
    }

    unsigned next = 0;

    if (order_next(&next)) {
        return local_queue_count() + app_state.play_order_count - next;
    }

    unsigned shown = 0;

    for (unsigned i = 0; i < spotify->count; ++i) {
        shown += spotify_row_shown(&spotify->items[i]);
    }

    return local_queue_count() + shown;
}

const CatalogItem *app_queue_next_locked(void) {
    const Playback *playback = &app_state.view.playback;

    if (app_queue_playlist_active_locked() && !app_state.view.jam.active) {
        return app_state.up_next_count ? &app_state.up_next[0] : NULL;
    }

    if (local_queue_count()) {
        return &app_state.up_next[0];
    }

    if (playback->shuffle) {
        return NULL;
    }

    unsigned next = 0;

    if (order_next(&next)) {
        return next < app_state.play_order_count ? &app_state.play_order[next] : NULL;
    }

    const Queue *queue = &app_state.view.queue;
    const char *id = strrchr(playback->uri, ':');

    if (!queue->has_current || !id || strcmp(id + 1, queue->current.id) != 0) {
        return NULL;
    }

    for (unsigned i = 0; i < queue->count; ++i) {
        if (spotify_row_shown(&queue->items[i])) {
            return &queue->items[i];
        }
    }

    return NULL;
}

const CatalogItem *app_queue_at_locked(const Queue *spotify, unsigned index) {
    if (app_queue_playlist_active_locked() && !app_state.view.jam.active) {
        return index < app_state.up_next_count ? &app_state.up_next[index] : NULL;
    }

    if (index < local_queue_count()) {
        return &app_state.up_next[index];
    }

    index -= local_queue_count();
    unsigned next = 0;

    if (order_next(&next)) {
        return next + index < app_state.play_order_count ? &app_state.play_order[next + index] : NULL;
    }

    for (unsigned i = 0; i < spotify->count; ++i) {
        if (!spotify_row_shown(&spotify->items[i])) {
            continue;
        }

        if (!index) {
            return &spotify->items[i];
        }

        --index;
    }

    return NULL;
}

void app_compose_queue_locked(const Queue *spotify, Queue *out, unsigned first) {
    // With the shared playlist the app queue is the queue: show exactly it on
    // every client instead of mixing in each device's own Spotify context.
    if (app_queue_playlist_active_locked() && !app_state.view.jam.active) {
        Queue shared = {.current = spotify->current,
                        .has_current = spotify->has_current,
                        .queued = app_state.up_next_count,
                        .total = app_state.up_next_count};

        shared.first = first < shared.total ? first : 0;

        for (unsigned i = shared.first; i < shared.total && shared.count < QUEUE_LIMIT; ++i) {
            shared.items[shared.count++] = app_state.up_next[i];
        }

        shared.received = shared.count;
        *out = shared;
        return;
    }

    unsigned total = app_queue_total_locked(spotify);
    unsigned next = 0;
    Queue composed = {.current = spotify->current,
                      .has_current = spotify->has_current,
                      .queued = local_queue_count(),
                      .added = order_next(&next) ? 0 : spotify->added,
                      .total = total};

    composed.first = first < total ? first : 0;

    for (unsigned i = composed.first; i < total && composed.count < QUEUE_LIMIT; ++i) {
        const CatalogItem *item = app_queue_at_locked(spotify, i);

        if (!item) {
            break;
        }

        composed.items[composed.count++] = *item;
    }

    composed.received = composed.count;
    composed.truncated = spotify->truncated;
    *out = composed;
}

void app_queue_viewport(unsigned first) {
    platform_lock();
    app_state.queue_first = first;
    platform_unlock();
}

static bool hand_off(Spotify *spotify, const Playback *target, unsigned session) {
    platform_lock();
    bool claim = session == app_state.view.session_revision && app_queue_controls_locked(target) &&
                 target->device_id[0] && app_state.up_next_count &&
                 !app_state.handoff_id[0] && !app_state.handoff_inflight;
    CatalogItem item = claim ? app_state.up_next[0] : (CatalogItem){0};
    unsigned generation = app_state.up_next_generation;
    app_state.handoff_inflight = app_state.handoff_inflight || claim;
    platform_unlock();

    if (!claim) {
        return false;
    }

    bool ok = app_enqueue_command(spotify, target, &item, session);

    platform_lock();
    app_state.handoff_inflight = false;

    if (ok && (generation != app_state.up_next_generation || find(item.id) == app_state.up_next_count)) {
        copy_utf8(app_state.handoff_id, sizeof(app_state.handoff_id), item.id);
        abandon_handoff();
        ok = false;
    } else if (ok) {
        copy_utf8(app_state.handoff_id, sizeof(app_state.handoff_id), item.id);
    }

    platform_unlock();
    return ok;
}

bool app_up_next_skip(Spotify *spotify, const Playback *target, unsigned session) {
    hand_off(spotify, target, session);
    return app_skip_command(spotify, target, "next", session);
}

void app_up_next_sync(Spotify *spotify, const Playback *playback, const char *previous_uri, unsigned session) {
    if (strncmp(playback->uri, "spotify:track:", 14) != 0) {
        return;
    }

    const char *id = playback->uri + 14;
    bool started = strcmp(previous_uri, playback->uri) != 0;

    platform_lock();
    bool current = session == app_state.view.session_revision && app_queue_controls_locked(playback) &&
                   !strcmp(playback->device_id, app_state.view.playback.device_id);
    bool skip = current && started && is_stale(id);

    if (skip) {
        forget_stale(id);
    }

    bool handed = app_state.handoff_id[0] && !strcmp(app_state.handoff_id, id);
    bool transferred = started && !skip && app_queue_playlist_active_locked() && !app_state.view.jam.active &&
                       app_state.up_next_count && !strcmp(app_state.up_next[0].id, id);

    if (current && (handed || transferred)) {
        remove_at(find(id));
        app_queue_playlist_note_locked(id, false);
        app_state.handoff_id[0] = 0;
        changed();
    }

    unsigned remaining =
        playback->duration_ms > playback->position_ms ? playback->duration_ms - playback->position_ms : 0;
    bool due = current && !skip && playback->playing && playback->position_known && playback->duration_ms &&
               playback->repeat != REPEAT_TRACK && remaining <= HANDOFF_LEAD_MS && app_state.up_next_count;
    platform_unlock();

    app_queue_playlist_flush_pending();

    if (skip) {
        app_skip_command(spotify, playback, "next", session);
        return;
    }

    if (due && hand_off(spotify, playback, session)) {
        app_wake();
    }
}

void app_up_next_save_locked(yyjson_mut_doc *doc, yyjson_mut_val *root) {
    yyjson_mut_val *list = yyjson_mut_arr(doc);

    if (!list) {
        return;
    }

    for (unsigned i = 0; i < app_state.up_next_count; ++i) {
        const CatalogItem *item = &app_state.up_next[i];
        yyjson_mut_val *entry = yyjson_mut_obj(doc);

        if (!entry) {
            continue;
        }

        yyjson_mut_obj_add_strcpy(doc, entry, "id", item->id);
        yyjson_mut_obj_add_strcpy(doc, entry, "title", item->title);
        yyjson_mut_obj_add_strcpy(doc, entry, "detail", item->detail);
        yyjson_mut_obj_add_strcpy(doc, entry, "artwork", item->artwork);
        yyjson_mut_obj_add_strcpy(doc, entry, "album_id", item->album_id);
        yyjson_mut_obj_add_strcpy(doc, entry, "album_title", item->album_title);
        yyjson_mut_obj_add_strcpy(doc, entry, "artist_id", item->artist_id);
        yyjson_mut_obj_add_uint(doc, entry, "duration_ms", item->duration_ms);
        yyjson_mut_obj_add_bool(doc, entry, "explicit", item->explicit_content);
        yyjson_mut_arr_append(list, entry);
    }

    yyjson_mut_obj_add_val(doc, root, "up_next", list);
}

static const char *text_field(yyjson_val *entry, const char *key) {
    const char *value = yyjson_get_str(yyjson_obj_get(entry, key));
    return value ? value : "";
}

void app_up_next_restore_locked(yyjson_val *root) {
    yyjson_val *list = yyjson_obj_get(root, "up_next");
    app_state.up_next_count = 0;

    for (size_t i = 0; i < yyjson_arr_size(list) && app_state.up_next_count < UP_NEXT_LIMIT; ++i) {
        yyjson_val *entry = yyjson_arr_get(list, i);
        const char *id = text_field(entry, "id");

        if (!spotify_id_valid(id)) {
            continue;
        }

        CatalogItem *item = &app_state.up_next[app_state.up_next_count++];
        *item = (CatalogItem){.kind = ITEM_TRACK, .playable = true};
        copy_utf8(item->id, sizeof(item->id), id);
        copy_utf8(item->title, sizeof(item->title), text_field(entry, "title"));
        copy_utf8(item->detail, sizeof(item->detail), text_field(entry, "detail"));
        copy_utf8(item->album_title, sizeof(item->album_title), text_field(entry, "album_title"));

        if (artwork_url_valid(text_field(entry, "artwork"))) {
            copy_utf8(item->artwork, sizeof(item->artwork), text_field(entry, "artwork"));
        }

        if (spotify_id_valid(text_field(entry, "album_id"))) {
            copy_utf8(item->album_id, sizeof(item->album_id), text_field(entry, "album_id"));
        }

        if (spotify_id_valid(text_field(entry, "artist_id"))) {
            copy_utf8(item->artist_id, sizeof(item->artist_id), text_field(entry, "artist_id"));
        }

        yyjson_val *duration = yyjson_obj_get(entry, "duration_ms");
        item->duration_ms = yyjson_is_uint(duration) && yyjson_get_uint(duration) <= UINT32_MAX
                                ? (unsigned)yyjson_get_uint(duration)
                                : 0;
        item->duration_known = item->duration_ms > 0;
        item->explicit_content = yyjson_is_true(yyjson_obj_get(entry, "explicit"));
    }
}
