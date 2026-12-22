#include "app_session_internal.h"

#include <stdio.h>
#include <string.h>

bool app_selected_item(CatalogItem *item) {
    platform_lock();
    bool ok = app_state.view.list.selected >= 0 &&
              (unsigned)app_state.view.list.selected < app_state.view.list.count;

    if (ok) {
        *item = *app_list_item((unsigned)app_state.view.list.selected);
    }

    platform_unlock();
    return ok;
}

static bool play_item_with(const CatalogItem *item, const BrowseRequest *browse, bool use_list);

// These lists have no Spotify context URI. Keep the displayed queue and playback IDs in sync.
static const CatalogItem *queue_ranked_locked(const CatalogItem *item, const BrowseRequest *browse, Job *job,
                                              unsigned *count) {
    const CollectionInfo *details = &app_state.view.details;
    const CatalogItem *tracks = NULL;
    unsigned length = 0;

    if (item->kind != ITEM_TRACK) {
        return NULL;
    }

    if (browse->kind == BROWSE_ARTIST_ALBUMS && details->item.kind == ITEM_ARTIST &&
        !strcmp(details->item.id, browse->id)) {
        tracks = details->popular;
        length = details->popular_count;
    } else if (browse->kind == BROWSE_TOP_TRACKS ||
               (browse->kind == BROWSE_PROFILE_PLAYLISTS && !browse->query[0])) {
        tracks = app_profile_top_tracks_locked(&length);
    }

    unsigned first = 0;

    while (first < length && strcmp(tracks[first].id, item->id)) {
        ++first;
    }

    for (unsigned i = first; i < length && job->track_count < SONG_RADIO_LIMIT; ++i) {
        if (item_can_play(&tracks[i])) {
            memcpy(job->track_ids[job->track_count++], tracks[i].id, sizeof(tracks[i].id));
        }

        ++*count;
    }

    return first < length ? tracks + first : NULL;
}

static bool play_item_in_context(const CatalogItem *item, bool use_list) {
    platform_lock();
    BrowseRequest browse = use_list ? app_state.view.list.request : (BrowseRequest){.kind = BROWSE_SEARCH};
    platform_unlock();
    return play_item_with(item, &browse, use_list);
}

bool app_play_upcoming(const CatalogItem *item) {
    platform_lock();
    BrowseRequest source = app_state.play_order_source;
    BrowseRequest queue = {.kind = BROWSE_QUEUE};
    bool shared = app_queue_playlist_active_locked() && !app_state.view.jam.active;
    bool in_queue = app_state.view.list.request.kind == BROWSE_QUEUE;
    bool context =
        app_state.play_order_context[0] && app_state.play_order_follow && app_state.play_order_count;
    platform_unlock();

    if (!item_can_play(item)) {
        return false;
    }

    if (shared) {
        return app_play_queued(item->id);
    }

    if (context) {
        return play_item_with(item, &source, false);
    }

    return in_queue ? play_item_with(item, &queue, false) : play_item_in_context(item, false);
}

static bool play_item_with(const CatalogItem *item, const BrowseRequest *browse, bool use_list) {
    platform_lock();

    if (!app_jam_allows_locked(ACTION_PLAY_ITEM)) {
        platform_unlock();
        app_wake();
        return false;
    }

    Job job = {
        .action = ACTION_PLAY_ITEM, .item = *item, .target = app_state.view.playback, .browse = *browse};

    BrowseKind kind = job.browse.kind;
    bool arranged = use_list && (app_state.view.list.sort != LIST_SORT_NONE || app_state.view.list.filter[0]);

    bool collection = kind == BROWSE_SAVED_TRACKS && !arranged && item->kind == ITEM_TRACK &&
                      app_state.view.profile.loaded && browse_user_id_valid(app_state.view.profile.id);

    if (collection) {
        copy_utf8(job.browse.owner_id, sizeof(job.browse.owner_id), app_state.view.profile.id);
    }

    unsigned ranked_count = 0;
    const CatalogItem *ranked = queue_ranked_locked(item, browse, &job, &ranked_count);

    if (use_list && item->kind == ITEM_TRACK && !collection && !ranked &&
        (kind == BROWSE_SONG_RADIO || kind == BROWSE_SAVED_TRACKS || kind == BROWSE_ARTIST_LIKES ||
         (kind == BROWSE_PLAYLIST_TRACKS && arranged))) {
        bool found = false;

        for (unsigned i = 0; i < app_state.view.list.count && job.track_count < SONG_RADIO_LIMIT; ++i) {
            const CatalogItem *track = app_list_item(i);
            found = found || !strcmp(track->id, item->id);

            if (found && item_can_play(track)) {
                memcpy(job.track_ids[job.track_count++], track->id, sizeof(track->id));
            }
        }
    }

    bool local = !app_state.view.remote_selected && app_state.view.engine == ENGINE_READY &&
                 app_state.view.engine_device_id[0];
    bool remote = app_state.view.remote_selected && app_state.view.playback.has_device;
    bool preparing = app_state.view.engine == ENGINE_DOWNLOADING ||
                     app_state.view.engine == ENGINE_STARTING || app_state.view.engine == ENGINE_PAIRING ||
                     (app_state.view.engine == ENGINE_OFF && app_state.view.authenticated);

    // A row clicked in the Queue picks what plays next; it is not a new context,
    // so the rest of the queue stays.
    bool from_queue = job.browse.kind == BROWSE_QUEUE;

    if (from_queue && app_queue_playlist_active_locked() && !app_state.view.jam.active) {
        platform_unlock();
        return app_play_queued(item->id);
    }

    if (app_state.view.authenticated && (local || remote || preparing || job.target.has_device)) {
        if (!from_queue) {
            app_replace_up_next_locked();
        }

        app_explicit_play_locked(job.item.id);

        if (!from_queue) {
            if (ranked) {
                app_capture_play_order_items_locked(ranked, ranked_count);
            } else {
                app_capture_play_order_locked(&job);
            }
        }

        if (job.item.kind == ITEM_PLAYLIST && spotify_id_valid(job.item.id)) {
            app_record_playlist_used_locked(job.item.id);
        } else if (job.browse.kind == BROWSE_PLAYLIST_TRACKS && spotify_id_valid(job.browse.id)) {
            app_record_playlist_used_locked(job.browse.id);
        }

        app_state.restored_radio_seed = false;

        if (job.browse.kind == BROWSE_SEARCH && job.item.kind == ITEM_TRACK && item_can_play(&job.item)) {
            app_state.search_radio_seed = job.item;
            app_state.radio_guarded_uri[0] = 0;
            app_state.radio_retry_ms = 0;

            if (app_state.view.settings.search_radio && app_state.view.playback.repeat == REPEAT_OFF) {
                // An SDK sample of the previous track can arrive during startup.
                app_state.search_transition_until_ms = platform_milliseconds() + 10000;
            }
        } else {
            app_state.search_radio_seed = (CatalogItem){0};
        }

        if (!from_queue) {
            app_queue_playlist_take_play_order_locked(&job);
        }
    }

    bool start_engine = app_state.view.engine == ENGINE_OFF && app_state.view.authenticated;

    if (!local && !remote && preparing) {
        app_state.deferred = job;
        app_state.has_deferred = true;
        app_state.view.playback_preparing = true;
        app_optimistic(&job);
        app_state.view.playback.playing = false;
    }

    platform_unlock();

    if (!local && !remote && preparing) {
        if (start_engine) {
            engine_start();
        }

        app_wake();
        return true;
    }

    if (!local && !remote && !job.target.has_device) {
        platform_lock();
        ++app_state.view.setup_revision;
        platform_unlock();
        app_wake();
        return false;
    }

    bool sent = app_command(job);
    app_queue_playlist_flush_pending();
    return sent;
}

static bool play_item(const CatalogItem *item) {
    return play_item_in_context(item, true);
}

bool app_play_search_history(const CatalogItem *item) {
    return item_can_play(item) && play_item_in_context(item, false);
}

bool app_play_track(const CatalogItem *item) {
    return item_can_play(item) && play_item_in_context(item, false);
}

bool app_open_item(const CatalogItem *item) {
    Job job = {.action = ACTION_BROWSE, .item = *item};

    if (item_browse_request(item, &job.browse)) {
        return app_begin_browse(job);
    }

    return item_can_play(item) && play_item(item);
}

bool app_toggle_song_like(const CatalogItem *item) {
    if (!item || item->kind != ITEM_TRACK || !spotify_id_valid(item->id)) {
        return false;
    }

    platform_lock();

    if (!app_state.view.authenticated) {
        platform_unlock();
        return false;
    }

    Job job = {.action = ACTION_TOGGLE_LIKE, .item = *item, .session = app_state.view.session_revision};
    job.value = !app_visible_song_like(item->id, item->liked || app_song_liked(item->id, item->isrc));

    for (unsigned i = 0; i < LANE_CAPACITY + 1; ++i) {
        PendingLike *pending = &app_state.pending_likes[i];

        if (!pending->ticket) {
            job.like_ticket = ++app_state.like_ticket;
            *pending = (PendingLike){.ticket = job.like_ticket, .liked = job.value != 0};
            copy_utf8(pending->id, sizeof(pending->id), item->id);
            break;
        }
    }

    platform_unlock();

    if (job.like_ticket && app_submit(job)) {
        app_wake();
        return true;
    }

    app_finish_song_like(&job, "Could not schedule the like change. Please try again.");
    app_wake();
    return false;
}

bool app_play_collection(void) {
    platform_lock();
    CatalogItem item = app_state.view.details.item;
    BrowseKind kind = app_state.view.list.request.kind;
    bool valid = (kind == BROWSE_ALBUM_TRACKS || kind == BROWSE_ARTIST_ALBUMS) && spotify_id_valid(item.id);

    if (!valid && kind == BROWSE_PLAYLIST_TRACKS && spotify_id_valid(app_state.view.list.request.id)) {
        item = (CatalogItem){.kind = ITEM_PLAYLIST};
        snprintf(item.id, sizeof(item.id), "%s", app_state.view.list.request.id);
        copy_utf8(item.title, sizeof(item.title), app_state.view.list.request.title);
        copy_utf8(item.artwork, sizeof(item.artwork), app_state.view.list.request.artwork);
        valid = true;
    }

    platform_unlock();
    return valid && play_item(&item);
}

bool app_play_popular(unsigned index) {
    platform_lock();
    bool valid = index < app_state.view.details.popular_count;
    CatalogItem item = valid ? app_state.view.details.popular[index] : (CatalogItem){0};
    platform_unlock();
    return valid && item_can_play(&item) && play_item(&item);
}

bool app_toggle_collection_saved(void) {
    platform_lock();
    bool valid =
        app_state.view.authenticated && app_state.view.details.loaded && !app_state.view.details.saving;
    bool authorize = valid && app_state.view.details.permission_required;
    Job job = {.action = ACTION_SAVE_COLLECTION,
               .item = app_state.view.details.item,
               .value = !app_state.view.details.saved};

    if (valid && !authorize) {
        app_state.view.details.saving = true;
        app_state.view.details.saved = job.value != 0;
    }

    platform_unlock();

    if (authorize) {
        return app_connect();
    }

    if (!valid) {
        return false;
    }

    if (app_submit(job)) {
        app_wake();
        return true;
    }

    platform_lock();
    app_state.view.details.saving = false;
    app_state.view.details.saved = job.value == 0;
    platform_unlock();
    return false;
}

bool app_open_link(void) {
    CatalogItem item;
    return app_selected_item(&item) && app_submit((Job){.action = ACTION_OPEN_LINK, .item = item});
}

bool app_open_item_link(const CatalogItem *item) {
    return item && spotify_id_valid(item->id) && app_submit((Job){.action = ACTION_OPEN_LINK, .item = *item});
}

bool app_start_radio(const CatalogItem *item) {
    if (!item || (!spotify_id_valid(item->id) && !item->title[0] && !item->detail[0])) {
        return false;
    }

    platform_lock();

    if (!app_jam_allows_locked(ACTION_RADIO)) {
        platform_unlock();
        app_wake();
        return false;
    }

    Job job = {.action = ACTION_RADIO, .item = *item, .target = app_state.view.playback};
    bool local = !app_state.view.remote_selected && app_state.view.engine == ENGINE_READY &&
                 app_state.view.engine_device_id[0];
    bool remote = app_state.view.remote_selected && app_state.view.playback.has_device;
    platform_unlock();

    if (!local && !remote && !job.target.has_device) {
        platform_lock();
        ++app_state.view.setup_revision;
        platform_unlock();
        app_wake();
        return false;
    }

    platform_lock();
    app_replace_up_next_locked();
    app_state.search_radio_seed = (CatalogItem){0};
    platform_unlock();
    return app_command(job);
}

bool app_play_song_radio(void) {
    platform_lock();
    bool radio = app_state.view.list.request.kind == BROWSE_SONG_RADIO;
    platform_unlock();
    return radio && app_play_list();
}

bool app_rec_play_preview(unsigned start_index) {
    Job job = {.action = ACTION_PLAY_ITEM};

    platform_lock();

    if (!app_state.view.authenticated || !app_state.view.rec_preview.ready || !app_state.rec_preview_tracks ||
        start_index >= app_state.view.rec_preview.count) {
        platform_unlock();
        return false;
    }

    if (!app_jam_allows_locked(ACTION_PLAY_ITEM)) {
        platform_unlock();
        app_wake();
        return false;
    }

    const RecPreview *preview = &app_state.view.rec_preview;
    CatalogItem tracks[SONG_RADIO_LIMIT];
    job.target = app_state.view.playback;

    for (unsigned i = start_index; i < preview->count && job.track_count < SONG_RADIO_LIMIT; ++i) {
        const RecPreviewTrack *row = &app_state.rec_preview_tracks[i];

        if (!row->playable || !spotify_id_valid(row->id)) {
            continue;
        }

        CatalogItem *item = &tracks[job.track_count];
        *item = (CatalogItem){.kind = ITEM_TRACK, .playable = true};
        copy_utf8(item->id, sizeof(item->id), row->id);
        copy_utf8(item->title, sizeof(item->title), row->title);
        copy_utf8(item->detail, sizeof(item->detail), row->detail);
        copy_utf8(item->artwork, sizeof(item->artwork), row->artwork);
        item->duration_ms = row->duration_ms;
        item->liked = row->liked;
        item->explicit_content = row->explicit_content;
        memcpy(job.track_ids[job.track_count++], row->id, sizeof(row->id));
    }

    if (!job.track_count) {
        platform_unlock();
        return false;
    }

    job.item = tracks[0];
    bool local = !app_state.view.remote_selected && app_state.view.engine == ENGINE_READY &&
                 app_state.view.engine_device_id[0];
    bool remote = app_state.view.remote_selected && app_state.view.playback.has_device;
    bool preparing = app_state.view.engine == ENGINE_DOWNLOADING ||
                     app_state.view.engine == ENGINE_STARTING || app_state.view.engine == ENGINE_PAIRING ||
                     (app_state.view.engine == ENGINE_OFF && app_state.view.authenticated);

    if (local || remote || preparing || job.target.has_device) {
        app_replace_up_next_locked();
        app_explicit_play_locked(job.item.id);
        app_state.search_radio_seed = (CatalogItem){0};

        if (app_queue_playlist_mirror_locked()) {
            app_capture_play_order_items_locked(tracks, job.track_count);
            app_queue_playlist_take_play_order_locked(&job);
        } else {
            app_capture_play_order_locked(&job);
        }
    }

    platform_unlock();
    return app_command(job);
}

bool app_play_list(void) {
    CatalogItem item = {0};
    platform_lock();

    if (app_list_arrangeable(app_state.view.list.request.kind)) {
        for (unsigned i = 0; i < app_state.view.list.count; ++i) {
            const CatalogItem *row = app_list_item(i);

            if (item_can_play(row)) {
                item = *row;
                break;
            }
        }
    }

    platform_unlock();
    return item_can_play(&item) && play_item(&item);
}

bool app_open_collection_link(void) {
    platform_lock();
    CatalogItem item = app_state.view.details.item;
    bool valid = spotify_id_valid(item.id);
    platform_unlock();
    return valid && app_submit((Job){.action = ACTION_OPEN_LINK, .item = item});
}
