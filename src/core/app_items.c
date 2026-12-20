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

// NOTE: Spotify plays a popular song inside the artist context, so the rest of the top tracks
// follow it. The Web API cannot start an artist context at a chosen track, so send the popular
// tracks from the chosen one onward as the play list instead. Needs the platform lock.
static unsigned queue_popular_locked(const CatalogItem *item, const BrowseRequest *browse, Job *job,
                                     CatalogItem *order) {
    const CollectionInfo *details = &app_state.view.details;

    bool artist_page = browse->kind == BROWSE_ARTIST_ALBUMS && item->kind == ITEM_TRACK &&
                       details->item.kind == ITEM_ARTIST && !strcmp(details->item.id, browse->id);

    if (!artist_page) {
        return 0;
    }

    unsigned start = details->popular_count;

    for (unsigned i = 0; i < details->popular_count; ++i) {
        if (!strcmp(details->popular[i].id, item->id)) {
            start = i;
            break;
        }
    }

    unsigned count = 0;

    for (unsigned i = start; i < details->popular_count && job->track_count < SONG_RADIO_LIMIT; ++i) {
        const CatalogItem *track = &details->popular[i];

        if (!item_can_play(track)) {
            continue;
        }

        memcpy(job->track_ids[job->track_count++], track->id, sizeof(track->id));
        order[count++] = *track;
    }

    return count;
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
    bool context =
        app_state.play_order_context[0] && app_state.play_order_follow && app_state.play_order_count;
    platform_unlock();

    if (!item_can_play(item)) {
        return false;
    }

    return context ? play_item_with(item, &source, false) : play_item_in_context(item, false);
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

    CatalogItem popular[sizeof(app_state.view.details.popular) / sizeof(app_state.view.details.popular[0])];
    unsigned popular_count = queue_popular_locked(item, browse, &job, popular);

    if (use_list && item->kind == ITEM_TRACK && !collection && !popular_count &&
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

    if (app_state.view.authenticated && (local || remote || preparing || job.target.has_device)) {
        app_replace_up_next_locked();
        app_explicit_play_locked(job.item.id);
        app_capture_play_order_locked(&job);

        if (popular_count) {
            app_capture_play_order_items_locked(popular, popular_count);
        }

        if (job.item.kind == ITEM_PLAYLIST && spotify_id_valid(job.item.id)) {
            app_record_playlist_used_locked(job.item.id);
        } else if (job.browse.kind == BROWSE_PLAYLIST_TRACKS && spotify_id_valid(job.browse.id)) {
            app_record_playlist_used_locked(job.browse.id);
        }

        if (job.browse.kind == BROWSE_SEARCH && job.item.kind == ITEM_TRACK && item_can_play(&job.item)) {
            app_state.search_radio_seed = job.item;
            app_state.radio_guarded_uri[0] = 0;
        } else {
            app_state.search_radio_seed = (CatalogItem){0};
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

    return app_command(job);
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
    const RecPreviewTrack *first = &app_state.rec_preview_tracks[start_index];
    job.item.kind = ITEM_TRACK;
    copy_utf8(job.item.id, sizeof(job.item.id), first->id);
    copy_utf8(job.item.title, sizeof(job.item.title), first->title);
    copy_utf8(job.item.detail, sizeof(job.item.detail), first->detail);
    copy_utf8(job.item.artwork, sizeof(job.item.artwork), first->artwork);
    job.item.duration_ms = first->duration_ms;
    job.item.playable = first->playable;
    job.item.explicit_content = first->explicit_content;
    job.item.liked = first->liked;
    job.target = app_state.view.playback;

    for (unsigned i = start_index; i < preview->count && job.track_count < SONG_RADIO_LIMIT; ++i) {
        if (app_state.rec_preview_tracks[i].playable &&
            spotify_id_valid(app_state.rec_preview_tracks[i].id)) {
            memcpy(job.track_ids[job.track_count++], app_state.rec_preview_tracks[i].id,
                   sizeof(app_state.rec_preview_tracks[i].id));
        }
    }

    if (!job.track_count) {
        platform_unlock();
        return false;
    }

    bool local = !app_state.view.remote_selected && app_state.view.engine == ENGINE_READY &&
                 app_state.view.engine_device_id[0];
    bool remote = app_state.view.remote_selected && app_state.view.playback.has_device;
    bool preparing = app_state.view.engine == ENGINE_DOWNLOADING ||
                     app_state.view.engine == ENGINE_STARTING || app_state.view.engine == ENGINE_PAIRING ||
                     (app_state.view.engine == ENGINE_OFF && app_state.view.authenticated);

    if (local || remote || preparing || job.target.has_device) {
        app_replace_up_next_locked();
        app_explicit_play_locked(job.item.id);
        app_capture_play_order_locked(&job);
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
