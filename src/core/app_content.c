#include "app_content_internal.h"

#include <stdio.h>
#include <string.h>

static void publish_details(const Job *job, const CollectionInfo *info) {
    platform_lock();

    if (job->session == app_state.view.session_revision && job->browse_seq == app_state.browse_seq) {
        app_state.view.details = *info;
        unsigned slot = 0;

        for (unsigned i = 0; i < DETAIL_CACHE_LIMIT; ++i) {
            if (app_state.detail_cache[i].info.item.kind == info->item.kind &&
                !strcmp(app_state.detail_cache[i].info.item.id, info->item.id)) {
                slot = i;
                break;
            }

            if (app_state.detail_cache[i].fetched_ms < app_state.detail_cache[slot].fetched_ms) {
                slot = i;
            }
        }

        app_state.detail_cache[slot].info = *info;
        app_state.detail_cache[slot].fetched_ms = platform_milliseconds();
    }

    platform_unlock();
    app_wake();
}

// NOTE: A refetch publishes in stages. Until a stage brings its own answer, keep what the page
// already shows for the same item, so Popular and Follow do not blank out and come back.
static void keep_shown_details(CollectionInfo *info) {
    platform_lock();
    const CollectionInfo *shown = &app_state.view.details;

    bool same =
        shown->loaded && shown->item.kind == info->item.kind && !strcmp(shown->item.id, info->item.id);

    if (same) {
        memcpy(info->popular, shown->popular, sizeof(info->popular));
        info->popular_count = shown->popular_count;
        info->popular_loaded = shown->popular_loaded;
        info->saved = shown->saved;
        info->saved_known = shown->saved_known;
        info->permission_required = shown->permission_required;
    }

    platform_unlock();
}

static void handle_details(Spotify *spotify, const Job *job) {
    CollectionInfo info;
    ItemKind kind = job->browse.kind == BROWSE_ARTIST_ALBUMS ? ITEM_ARTIST : ITEM_ALBUM;

    if (!spotify_collection(spotify, kind, job->browse.id, &info)) {
        return;
    }

    keep_shown_details(&info);
    publish_details(job, &info);

    if (kind == ITEM_ARTIST) {
        spotify_popular(spotify, job->browse.id, &info);
        info.popular_loaded = true;
        publish_details(job, &info);
    }

    bool saved = info.saved;
    bool saved_known = spotify_collection_saved(spotify, &info.item, &saved);

    if (saved_known) {
        info.saved = saved;
        info.saved_known = true;
        info.permission_required = false;
    } else if (spotify->last_status == 403) {
        info.saved_known = false;
        info.permission_required = true;
    }

    publish_details(job, &info);
}

static void handle_save_collection(Spotify *spotify, const Job *job) {
    bool ok = spotify_save_collection(spotify, &job->item, job->value != 0);
    platform_lock();
    bool current = job->session == app_state.view.session_revision && job->browse_seq == app_state.browse_seq;

    if (ok && job->session == app_state.view.session_revision) {
        BrowseRequest changed = {.kind = job->item.kind == ITEM_ARTIST ? BROWSE_FOLLOWED_ARTISTS
                                                                       : BROWSE_SAVED_ALBUMS};
        browse_cache_invalidate(&app_state.browse_cache, &changed);

        for (unsigned i = 0; i < DETAIL_CACHE_LIMIT; ++i) {
            CollectionInfo *info = &app_state.detail_cache[i].info;

            if (info->item.kind == job->item.kind && !strcmp(info->item.id, job->item.id)) {
                info->loaded = false;
            }
        }
    }

    if (current) {
        app_state.view.details.saved = ok ? job->value != 0 : job->value == 0;
        app_state.view.details.saved_known = ok;
        app_state.view.details.saving = false;
        app_state.view.details.permission_required = !ok && spotify->last_status == 403;

        if (ok && job->item.kind == ITEM_ARTIST && app_state.view.details.followers_known) {
            if (job->value != 0) {
                ++app_state.view.details.followers;
            } else if (app_state.view.details.followers > 0) {
                --app_state.view.details.followers;
            }
        }

        if (!ok && !app_state.view.details.permission_required) {
            snprintf(app_state.view.status, sizeof(app_state.view.status), "%s", spotify->message);
        }
    }

    CollectionInfo info = app_state.view.details;
    platform_unlock();

    if (current) {
        publish_details(job, &info);
    }
}

static void handle_queue(Spotify *spotify, const Job *job) {
    platform_lock();
    bool playlist = app_queue_playlist_active_locked() && !app_state.view.jam.active;
    platform_unlock();

    Queue queue = {0};
    bool ok = playlist || app_fetch_queue(spotify, &queue, job);

    platform_lock();

    if (ok && job->session == app_state.view.session_revision && job->browse_seq == app_state.browse_seq) {
        BrowseRequest request = {.kind = BROWSE_QUEUE};
        bool keep_restored =
            playlist || (app_state.restored_pending && queue.count == 0 && app_state.view.queue.count > 0) ||
            app_queue_keep_stale_locked(&queue, platform_milliseconds());
        const Queue *source = keep_restored ? &app_state.view.queue : &queue;

        if (!keep_restored) {
            app_state.view.queue = queue;
            app_save_playback_locked(false);
        }

        unsigned total = app_queue_total_locked(source);
        BrowsePage page = {.total = total};
        app_collection_store(&request, &page, false);

        for (unsigned offset = 0; offset < total && offset < LIST_LIMIT; offset += BROWSE_PAGE_SIZE) {
            page = (BrowsePage){.offset = offset, .limit = BROWSE_PAGE_SIZE, .total = total};

            for (unsigned i = offset; i < total && page.count < BROWSE_PAGE_SIZE; ++i) {
                const CatalogItem *item = app_queue_at_locked(source, i);

                if (item) {
                    page.items[page.count++] = *item;
                }
            }

            app_collection_store(&request, &page, offset > 0);
        }
    }

    if (job->session == app_state.view.session_revision && job->browse_seq == app_state.browse_seq) {
        app_state.view.list.loading = false;

        if (!ok) {
            snprintf(app_state.view.status, sizeof(app_state.view.status), "%s", spotify->message);
        }
    }

    platform_unlock();
}

void app_run_content(Spotify *spotify, const Job *job) {
    if (job->action == ACTION_PROFILE_TOP) {
        app_run_profile_top(spotify, job);
        return;
    }

    if (job->action == ACTION_LIKES) {
        content_handle_likes(spotify, job);
        return;
    }

    if (job->action == ACTION_TOGGLE_LIKE) {
        content_handle_toggle_like(spotify, job);
        return;
    }

    if (job->action == ACTION_REFRESH && job->browse.kind == BROWSE_ARTIST_LIKES) {
        return;
    }

    if (job->action == ACTION_DETAILS) {
        handle_details(spotify, job);
        return;
    }

    if (job->action == ACTION_SAVE_COLLECTION) {
        handle_save_collection(spotify, job);
        return;
    }

    if (job->action == ACTION_HOME) {
        content_handle_home(spotify, job);
        return;
    }

    if (job->action == ACTION_REC_BUILD) {
        content_handle_rec_build(spotify, job);
        return;
    }

    if (job->action == ACTION_REC_SEED_SEARCH) {
        content_handle_rec_seed_search(spotify, job);
        return;
    }

    if (job->action == ACTION_REC_SEED_OPEN) {
        content_handle_rec_seed_open(spotify, job);
        return;
    }

    if (job->action == ACTION_REC_SAVE_PLAYLIST) {
        content_handle_rec_save_playlist(spotify, job);
        return;
    }

    if (job->action == ACTION_PLAYLIST_CREATE) {
        content_handle_playlist_create(spotify, job);
        return;
    }

    if (job->action == ACTION_PLAYLIST_UPDATE) {
        content_handle_playlist_update(spotify, job);
        return;
    }

    if (job->action == ACTION_PLAYLIST_REMOVE) {
        content_handle_playlist_remove(spotify, job);
        return;
    }

    if (job->action == ACTION_PLAYLIST_ADD_TRACK) {
        content_handle_playlist_add_track(spotify, job);
        return;
    }

    if (job->action == ACTION_PLAYLIST_REMOVE_TRACK) {
        content_handle_playlist_remove_track(spotify, job);
        return;
    }

    if (job->action == ACTION_QUEUE_PANEL) {
        platform_lock();
        bool playlist = app_queue_playlist_active_locked() && !app_state.view.jam.active;
        platform_unlock();

        if (playlist) {
            return;
        }

        Queue queue;
        bool ok = app_fetch_queue(spotify, &queue, job);

        platform_lock();

        if (ok && job->session == app_state.view.session_revision &&
            !(app_state.restored_pending && queue.count == 0 && app_state.view.queue.count > 0) &&
            !app_queue_keep_stale_locked(&queue, platform_milliseconds())) {
            app_state.view.queue = queue;
            app_save_playback_locked(false);
        }

        platform_unlock();
        return;
    }

    if (job->action == ACTION_LIBRARY) {
        content_handle_library(spotify, job);
        return;
    }

    if (job->action == ACTION_OPEN_LINK) {
        char url[128];

        if (!item_link(&job->item, url, sizeof(url)) || !platform_open_url(url)) {
            app_set_status(job->session, "Could not open the Spotify link.");
        }

        return;
    }

    if (job->action == ACTION_QUEUE) {
        handle_queue(spotify, job);
        return;
    }

    if (job->action == ACTION_BROWSE || job->action == ACTION_MORE || job->action == ACTION_REFRESH) {
        content_handle_browse(spotify, job);
    }
}
