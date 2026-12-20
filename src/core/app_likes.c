#include "app_content_internal.h"
#include "catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// A server answer for a single song is checked again after this long.
#define LIKE_STATUS_TTL_MS (15u * 60u * 1000u)

static unsigned like_index(const char *id) {
    for (unsigned i = 0; i < app_state.likes_count; ++i) {
        if (!strcmp(app_state.likes[i].id, id)) {
            return i;
        }
    }

    return app_state.likes_count;
}

static LikeStatus *like_status(const char *id) {
    for (unsigned i = 0; i < LIKE_STATUS_CAPACITY; ++i) {
        if (app_state.like_status[i].id[0] && !strcmp(app_state.like_status[i].id, id)) {
            return &app_state.like_status[i];
        }
    }

    return NULL;
}

// The user's own like or unlike since the liked set was built wins. Then the liked set answers, by
// track ID or by another release of the same recording (ISRC). Until the set is complete, the artist
// likes scan and the per-song checks fill in.
bool app_song_liked(const char *id, const char *isrc) {
    const LikeStatus *status = like_status(id);

    if (status && status->local && status->at_ms >= app_state.liked_base_ms) {
        return status->liked;
    }

    if (liked_set_has_id(&app_state.liked, id) || liked_set_has_isrc(&app_state.liked, isrc)) {
        return true;
    }

    if (app_liked_ready_locked()) {
        return false;
    }

    if (like_index(id) < app_state.likes_count) {
        return true;
    }

    return status && status->known && status->liked;
}

// Whether app_song_liked has an answer, rather than defaulting to "not liked" for lack of one.
bool app_song_like_known(const char *id, const char *isrc) {
    if (app_liked_ready_locked()) {
        return true;
    }

    const LikeStatus *status = like_status(id);
    bool checked = status && (status->known || status->local);

    if (checked || like_index(id) < app_state.likes_count) {
        return true;
    }

    return liked_set_has_id(&app_state.liked, id) || liked_set_has_isrc(&app_state.liked, isrc);
}

static LikeStatus *remember_status(const char *id) {
    LikeStatus *status = like_status(id);

    if (status) {
        return status;
    }

    status = &app_state.like_status[app_state.like_status_next];
    app_state.like_status_next = (app_state.like_status_next + 1) % LIKE_STATUS_CAPACITY;
    *status = (LikeStatus){0};
    copy_utf8(status->id, sizeof(status->id), id);
    return status;
}

void app_remember_like_locked(const char *id, bool liked) {
    LikeStatus *status = remember_status(id);
    status->known = true;
    status->liked = liked;
    status->pending = false;
    status->local = true;
    status->at_ms = platform_milliseconds();
}

static bool like_status_current(const LikeStatus *status, uint64_t now) {
    if (status->pending || status->local) {
        return true;
    }

    return status->known && now - status->at_ms < LIKE_STATUS_TTL_MS;
}

static void request_like(Job *job, const CatalogItem *item, uint64_t now) {
    if (job->track_count >= LIKE_CHECK_LIMIT || item->kind != ITEM_TRACK || !spotify_id_valid(item->id)) {
        return;
    }

    bool in_set =
        liked_set_has_id(&app_state.liked, item->id) || liked_set_has_isrc(&app_state.liked, item->isrc);
    const LikeStatus *known = like_status(item->id);

    if (in_set || like_index(item->id) < app_state.likes_count ||
        (known && like_status_current(known, now))) {
        return;
    }

    memcpy(job->track_ids[job->track_count++], item->id, sizeof(item->id));

    // A stale answer stays shown until the new one arrives.
    LikeStatus *status = remember_status(item->id);
    status->pending = true;
}

void app_request_like_status(const View *view) {
    platform_lock();

    uint64_t now = platform_milliseconds();

    if (!app_state.view.authenticated || app_liked_ready_locked() || app_state.like_status_inflight ||
        now < app_state.like_status_retry_ms) {
        platform_unlock();
        return;
    }

    Job job = {.action = ACTION_LIKE_STATUS, .session = app_state.view.session_revision};

    if (!strncmp(view->playback.uri, "spotify:track:", 14)) {
        CatalogItem playing = {.kind = ITEM_TRACK};
        copy_utf8(playing.id, sizeof(playing.id), view->playback.uri + 14);
        copy_utf8(playing.isrc, sizeof(playing.isrc), view->playback.isrc);
        request_like(&job, &playing, now);
    }

    if (view->list.request.kind != BROWSE_SAVED_TRACKS) {
        unsigned visible =
            app_state.viewport_first > view->list.first ? app_state.viewport_first - view->list.first : 0;

        for (unsigned i = visible; i < view->list.rows_count; ++i) {
            request_like(&job, &view->list.rows[i], now);
        }
    }

    for (unsigned i = 0; i < view->queue.count; ++i) {
        request_like(&job, &view->queue.items[i], now);
    }

    for (unsigned i = 0; i < view->details.popular_count; ++i) {
        request_like(&job, &view->details.popular[i], now);
    }

    for (unsigned i = 0; i < view->search_history_count; ++i) {
        request_like(&job, &view->search_history[i], now);
    }

    app_state.like_status_inflight = job.track_count > 0;
    platform_unlock();

    if (job.track_count && !app_submit(job)) {
        app_finish_like_status(&job, NULL);
    }
}

void app_finish_like_status(const Job *job, const bool *liked) {
    platform_lock();

    if (job->session != app_state.view.session_revision) {
        platform_unlock();
        return;
    }

    app_state.like_status_inflight = false;

    uint64_t now = platform_milliseconds();

    for (unsigned i = 0; i < job->track_count; ++i) {
        LikeStatus *status = like_status(job->track_ids[i]);

        // The user's own like or unlike, recorded meanwhile, already cleared pending and wins.
        if (!status || !status->pending) {
            continue;
        }

        status->pending = false;

        if (liked) {
            status->known = true;
            status->liked = liked[i];
            status->local = false;
            status->at_ms = now;
            continue;
        }

        if (!status->known) {
            *status = (LikeStatus){0};
        }

        app_state.like_status_retry_ms = now + 15000;
    }

    platform_unlock();
    app_wake();
}

static bool reserve_likes(unsigned needed) {
    if (needed > LIKES_LIMIT) {
        return false;
    }

    if (needed <= app_state.likes_capacity) {
        return true;
    }

    unsigned capacity = needed + 128;

    if (capacity > LIKES_LIMIT) {
        capacity = LIKES_LIMIT;
    }

    CatalogItem *grown = realloc(app_state.likes, capacity * sizeof(*grown));

    if (!grown) {
        return false;
    }

    app_state.likes = grown;
    app_state.likes_capacity = capacity;
    return true;
}

void content_publish_artist_likes(void) {
    BrowseRequest request = app_state.view.list.request;
    bool playlist = request.kind == BROWSE_ARTIST_LIKES;
    unsigned total = 0;
    app_state.view.artist_likes_ready = app_state.likes_ready || app_state.likes_count >= LIKES_LIMIT;

    if (request.kind != BROWSE_ARTIST_ALBUMS && !playlist) {
        app_state.view.artist_liked_count = 0;
        return;
    }

    BrowsePage page = {0};

    if (playlist) {
        app_collection_store(&request, &page, false);
    }

    for (unsigned i = 0; i < app_state.likes_count; ++i) {
        if (!catalog_track_has_artist(&app_state.likes[i], request.id)) {
            continue;
        }

        ++total;

        if (playlist && total <= LIST_LIMIT) {
            page.items[page.count++] = app_state.likes[i];

            if (page.count == BROWSE_PAGE_SIZE) {
                page.limit = page.count;
                app_collection_store(&request, &page, true);
                page.offset += page.count;
                page.count = 0;
            }
        }
    }

    app_state.view.artist_liked_count = total;

    if (playlist) {
        if (page.count) {
            page.limit = page.count;
            app_collection_store(&request, &page, true);
        }

        app_state.view.list.total = total;
        app_state.view.list.loading = app_state.likes_scanning && !total;
    }
}

static void stop_likes_scan(unsigned session, const char *error) {
    platform_lock();

    if (session == app_state.view.session_revision) {
        app_state.likes_scanning = false;
        app_state.view.artist_likes_failed = true;

        if (app_state.view.list.request.kind == BROWSE_ARTIST_LIKES) {
            app_state.view.list.loading = false;
            snprintf(app_state.view.status, sizeof(app_state.view.status), "%s", error);
        }
    }

    platform_unlock();
    app_wake();
}

void app_scan_likes(void) {
    platform_lock();

    if (!app_state.view.authenticated || app_state.likes_ready || app_state.likes_scanning) {
        platform_unlock();
        return;
    }

    unsigned session = app_state.view.session_revision;
    app_state.likes_scanning = true;
    app_state.view.artist_likes_failed = false;

    if (app_state.view.list.request.kind == BROWSE_ARTIST_LIKES) {
        app_state.view.list.loading = !app_state.view.list.count;
        app_state.view.status[0] = 0;
    }

    platform_unlock();

    if (!app_submit((Job){.action = ACTION_LIKES, .session = session})) {
        stop_likes_scan(session, "Could not load liked songs. Refresh to try again.");
    }
}

bool app_browse_artist_likes(const CatalogItem *artist) {
    if (artist->kind != ITEM_ARTIST || !spotify_id_valid(artist->id)) {
        return false;
    }

    BrowseRequest request = {.kind = BROWSE_ARTIST_LIKES};
    copy_utf8(request.id, sizeof(request.id), artist->id);
    copy_utf8(request.artwork, sizeof(request.artwork), artist->artwork);
    static const char prefix[] = "Liked from ";
    memcpy(request.title, prefix, sizeof(prefix));
    copy_utf8(request.title + sizeof(prefix) - 1, sizeof(request.title) - sizeof(prefix) + 1, artist->title);
    platform_lock();

    if (!app_state.view.authenticated) {
        platform_unlock();
        return false;
    }

    ++app_state.browse_seq;
    unsigned revision = app_state.view.list.revision;
    app_state.view.list = (ListView){.request = request, .revision = revision, .selected = -1};
    app_state.viewport_first = 0;
    app_state.view.status[0] = 0;
    content_publish_artist_likes();
    platform_unlock();
    app_scan_likes();
    app_wake();
    return true;
}

void content_handle_likes(Spotify *spotify, const Job *job) {
    platform_lock();
    unsigned offset = app_state.likes_offset;
    platform_unlock();

    TrackPage *page = malloc(sizeof(*page));
    BrowseRequest request = {.kind = BROWSE_SAVED_TRACKS, .offset = offset};
    bool ok = page && spotify_tracks_page(spotify, &request, page);
    bool has_next = ok && page->has_next;

    platform_lock();
    bool current = job->session == app_state.view.session_revision;
    bool more = false;
    unsigned room = app_state.likes_count < LIKES_LIMIT ? LIKES_LIMIT - app_state.likes_count : 0;
    unsigned target = app_state.likes_count + (page->count < room ? page->count : room);
    bool stored = current && ok && (!room || reserve_likes(target));

    if (stored) {
        for (unsigned i = 0; i < page->count && app_state.likes_count < LIKES_LIMIT; ++i) {
            if (like_index(page->items[i].id) == app_state.likes_count) {
                app_state.likes[app_state.likes_count++] = page->items[i];
            }
        }

        app_state.likes_offset = offset + page->scanned;
        bool capped = app_state.likes_count >= LIKES_LIMIT;
        more = has_next && !capped;
        app_state.likes_ready = !has_next;
        app_state.likes_scanning = more;
        content_publish_artist_likes();
    }

    platform_unlock();
    free(page);

    if (!more) {
        platform_trim_memory();
    }

    app_wake();

    if (current && (!stored || (has_next && !more && app_state.likes_count < LIKES_LIMIT))) {
        stop_likes_scan(job->session, ok ? "Could not finish loading liked songs. Refresh to try again."
                                         : spotify->message);
        return;
    }

    if (more && !app_submit((Job){.action = ACTION_LIKES, .session = job->session})) {
        stop_likes_scan(job->session, "Could not load the next page of liked songs. Refresh to try again.");
    }
}

static void finish_song_like_locked(const Job *job, const char *error) {
    if (job->session != app_state.view.session_revision) {
        return;
    }

    for (unsigned i = 0; job->like_ticket && i < LANE_CAPACITY + 1; ++i) {
        if (app_state.pending_likes[i].ticket == job->like_ticket) {
            app_state.pending_likes[i] = (PendingLike){0};
            break;
        }
    }

    snprintf(app_state.view.status, sizeof(app_state.view.status), "%s", error ? error : "");
}

void app_finish_song_like(const Job *job, const char *error) {
    platform_lock();
    finish_song_like_locked(job, error);
    platform_unlock();
}

#define LIKE_RELEASE_LIMIT 8

// Unliking a song also unlikes the other releases of its recording that made its heart show as liked.
static bool unlike_releases(Spotify *spotify, const char *id, char releases[][23], unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        if (!strcmp(releases[i], id)) {
            continue;
        }

        if (!spotify_save_song(spotify, releases[i], false)) {
            return false;
        }
    }

    return true;
}

void content_handle_toggle_like(Spotify *spotify, const Job *job) {
    const char *id = job->item.id;
    bool desired = job->value != 0;
    char isrc[sizeof(job->item.isrc)];
    char releases[LIKE_RELEASE_LIMIT][23];
    unsigned release_count = 0;

    platform_lock();
    copy_utf8(isrc, sizeof(isrc), job->item.isrc);

    // The player bar's heart carries only the track ID; the playback state has its ISRC.
    const char *playing = app_state.view.playback.uri;

    if (!isrc[0] && !strncmp(playing, "spotify:track:", 14) && !strcmp(playing + 14, id)) {
        copy_utf8(isrc, sizeof(isrc), app_state.view.playback.isrc);
    }

    bool liked = app_song_liked(id, isrc);
    bool known = liked || app_liked_ready_locked();

    if (!desired) {
        release_count = liked_set_ids_for_isrc(&app_state.liked, isrc, releases, LIKE_RELEASE_LIMIT);
    }

    platform_unlock();

    if (!known) {
        spotify_song_liked(spotify, id, &liked);
    }

    bool updated =
        spotify_save_song(spotify, id, desired) && unlike_releases(spotify, id, releases, release_count);

    if (!updated) {
        app_finish_song_like(job,
                             spotify->message[0] ? spotify->message : "Could not update this song's like.");
        return;
    }

    CatalogItem song = job->item;
    bool metadata = !desired || song.artist_id[0] || spotify_song(spotify, id, &song);
    copy_utf8(song.id, sizeof(song.id), id);

    platform_lock();

    if (job->session != app_state.view.session_revision) {
        platform_unlock();
        return;
    }

    app_remember_like_locked(id, desired);
    app_liked_apply_locked(id, isrc, desired);

    for (unsigned i = 0; i < release_count; ++i) {
        app_remember_like_locked(releases[i], false);
        app_liked_apply_locked(releases[i], isrc, false);
    }

    char *liked_text = app_liked_text_locked();
    unsigned index = like_index(id);

    if (!desired && index < app_state.likes_count) {
        --app_state.likes_count;
        memmove(app_state.likes + index, app_state.likes + index + 1,
                (app_state.likes_count - index) * sizeof(*app_state.likes));

        if (app_state.likes_offset) {
            --app_state.likes_offset;
        }
    }

    if (desired && index == app_state.likes_count && reserve_likes(index + 1)) {
        memmove(app_state.likes + 1, app_state.likes, index * sizeof(*app_state.likes));
        app_state.likes[0] = song;
        ++app_state.likes_count;

        if (!liked && app_state.likes_offset) {
            ++app_state.likes_offset;
        }
    }

    BrowseRequest saved = {.kind = BROWSE_SAVED_TRACKS};
    browse_cache_invalidate(&app_state.browse_cache, &saved);

    if (liked != desired && app_state.view.library_loaded[0]) {
        unsigned *total = &app_state.view.library[0].total;
        *total = liked ? (*total ? *total - 1 : 0) : *total + 1;
    }

    if (app_state.view.list.request.kind == BROWSE_SAVED_TRACKS && !app_state.view.list.loading) {
        ListView *list = &app_state.view.list;

        bool present = false;

        for (unsigned i = 0; i < app_state.collection_count; ++i) {
            if (!strcmp(app_state.collection[i].id, id)) {
                present = true;

                if (desired) {
                    break;
                }

                --app_state.collection_count;
                memmove(app_state.collection + i, app_state.collection + i + 1,
                        (app_state.collection_count - i) * sizeof(*app_state.collection));
                list->next_offset -= list->next_offset > 0;
                list->selected = -1;
                break;
            }
        }

        if (desired && !present && app_state.collection_count < LIST_LIMIT) {
            if (app_state.collection_count == app_state.collection_capacity) {
                unsigned capacity = app_state.collection_count + 1;
                CatalogItem *grown = realloc(app_state.collection, capacity * sizeof(*grown));

                if (grown) {
                    app_state.collection = grown;
                    app_state.collection_capacity = capacity;
                }
            }

            if (app_state.collection_count < app_state.collection_capacity) {
                memmove(app_state.collection + 1, app_state.collection,
                        app_state.collection_count * sizeof(*app_state.collection));
                app_state.collection[0] = song;
                ++app_state.collection_count;
                ++list->next_offset;
                list->selected = -1;
            }
        }

        if (liked != desired) {
            list->total = liked ? (list->total ? list->total - 1 : 0) : list->total + 1;
            list->duration_known = false;
        }

        app_arrange_list_locked();
    }

    content_publish_artist_likes();
    finish_song_like_locked(job, metadata ? NULL : "Song liked, but Spotify could not load its details.");
    platform_unlock();

    app_liked_save(liked_text);
}
