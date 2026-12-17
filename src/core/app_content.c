#include "app_internal.h"
#include "catalog.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "track_order.h"

static bool store_collection(const BrowseRequest *request, const BrowsePage *page, const CatalogItem *items,
                             bool append) {
    unsigned start = append ? app_state.collection_count : 0;

    if (append && page->offset != app_state.view.list.next_offset) {
        return false;
    }

    unsigned needed = start + page->count;

    if (needed > LIST_LIMIT) {
        needed = LIST_LIMIT;
    }

    if (!append && needed == 0 && app_state.collection) {
        free(app_state.collection);
        app_state.collection = NULL;
        app_state.collection_capacity = 0;
    } else if (!append && app_state.collection_capacity > needed + 64 && app_state.collection_capacity > 128) {
        unsigned target = needed > 64 ? needed + 32 : 64;
        CatalogItem *shrunk = realloc(app_state.collection, target * sizeof(*shrunk));

        if (shrunk) {
            app_state.collection = shrunk;
            app_state.collection_capacity = target;
        }
    }

    if (needed > app_state.collection_capacity) {
        unsigned step = needed < 256 ? 64 : 128;
        unsigned capacity = needed + step;

        if (capacity > LIST_LIMIT) {
            capacity = LIST_LIMIT;
        }

        CatalogItem *grown = realloc(app_state.collection, capacity * sizeof(*grown));

        if (!grown) {
            return false;
        }

        app_state.collection = grown;
        app_state.collection_capacity = capacity;
    }

    if (needed > start) {
        memcpy(app_state.collection + start, items, (needed - start) * sizeof(*app_state.collection));
    }

    if (!append) {
        app_state.view.list.duration_ms = 0;
        app_state.view.list.duration_known = true;
        app_state.view.list.max_disc = 0;
        app_state.view.list.request = *request;
        app_state.view.list.request.offset = 0;
        app_state.view.list.selected = -1;
        ++app_state.view.list.revision;

        if (request->kind == BROWSE_SEARCH) {
            memcpy(app_state.view.search_artists, page->artists, sizeof(app_state.view.search_artists));
            memcpy(app_state.view.search_albums, page->albums, sizeof(app_state.view.search_albums));
            memcpy(app_state.view.search_playlists, page->playlists, sizeof(app_state.view.search_playlists));
            app_state.view.search_artist_count = page->artist_count;
            app_state.view.search_album_count = page->album_count;
            app_state.view.search_playlist_count = page->playlist_count;
        }
    }

    app_state.collection_count = needed;
    app_state.view.list.count = needed;

    if (request->kind == BROWSE_PLAYLISTS && app_state.collection && needed > 0) {
        app_sort_playlists_locked(app_state.collection, needed);
    }

    for (unsigned i = 0; i < needed - start; ++i) {
        app_state.view.list.duration_ms += items[i].duration_ms;
        app_state.view.list.duration_known = app_state.view.list.duration_known && items[i].duration_known;

        if (items[i].disc_number > app_state.view.list.max_disc) {
            app_state.view.list.max_disc = items[i].disc_number;
        }
    }

    app_state.view.list.total = page->total;
    app_state.view.list.next_offset = page->offset + page->limit;
    app_state.view.list.more = page->has_next && needed < LIST_LIMIT;
    snprintf(app_state.view.list.next_after, sizeof(app_state.view.list.next_after), "%s", page->next_after);

    if (request->kind == BROWSE_PROFILE_PLAYLISTS && !app_state.view.list.more) {
        app_state.view.list.total = app_state.view.list.count;
    }

    app_state.view.list.loaded = true;
    app_arrange_list_locked();
    app_follow_play_order_locked(append);
    return true;
}

bool app_list_arrangeable(BrowseKind kind) {
    return kind == BROWSE_PLAYLIST_TRACKS || kind == BROWSE_SAVED_TRACKS || kind == BROWSE_ARTIST_LIKES ||
           kind == BROWSE_SONG_RADIO;
}

static bool list_arranged(void) {
    return app_list_arrangeable(app_state.view.list.request.kind) &&
           (app_state.view.list.sort != LIST_SORT_NONE || app_state.view.list.filter[0]);
}

CatalogItem *app_list_item(unsigned index) {
    if (index >= app_state.view.list.count) {
        return NULL;
    }

    return &app_state.collection[list_arranged() ? app_state.order[index] : index];
}

static int compare_rows(const void *left, const void *right) {
    unsigned a = *(const unsigned *)left;
    unsigned b = *(const unsigned *)right;
    const CatalogItem *x = &app_state.collection[a];
    const CatalogItem *y = &app_state.collection[b];
    int result = 0;

    if (app_state.view.list.sort == LIST_SORT_TITLE) {
        result = track_compare_text(x->title, y->title);
    }

    if (app_state.view.list.sort == LIST_SORT_ALBUM) {
        result = track_compare_text(x->album_title, y->album_title);
    }

    if (app_state.view.list.sort == LIST_SORT_DURATION) {
        result = (x->duration_ms > y->duration_ms) - (x->duration_ms < y->duration_ms);
    }

    if (app_state.view.list.sort_descending) {
        result = -result;
    }

    return result ? result : (a > b) - (a < b);
}

void app_arrange_list_locked(void) {
    unsigned total = app_state.collection_count;

    if (!list_arranged()) {
        if (app_state.order) {
            free(app_state.order);
            app_state.order = NULL;
            app_state.order_capacity = 0;
        }

        app_state.view.list.count = total;
        return;
    }

    if (total == 0 && app_state.order) {
        free(app_state.order);
        app_state.order = NULL;
        app_state.order_capacity = 0;
        app_state.view.list.count = 0;
        return;
    }

    if (app_state.order_capacity > total + 128 && app_state.order_capacity > 256) {
        unsigned *shrunk = realloc(app_state.order, total * sizeof(*shrunk));

        if (shrunk) {
            app_state.order = shrunk;
            app_state.order_capacity = total;
        }
    }

    if (total > app_state.order_capacity) {
        unsigned *grown = realloc(app_state.order, total * sizeof(*grown));

        if (!grown) {
            app_state.view.list.sort = LIST_SORT_NONE;
            app_state.view.list.filter[0] = 0;
            app_state.view.list.count = total;
            return;
        }

        app_state.order = grown;
        app_state.order_capacity = total;
    }

    const char *filter = app_state.view.list.filter;
    unsigned count = 0;

    for (unsigned i = 0; i < total; ++i) {
        const CatalogItem *item = &app_state.collection[i];

        if (track_filter_matches(item->title, item->detail, item->album_title, filter)) {
            app_state.order[count++] = i;
        }
    }

    if (app_state.view.list.sort != LIST_SORT_NONE) {
        qsort(app_state.order, count, sizeof(*app_state.order), compare_rows);
    }

    app_state.view.list.count = count;
}

static bool rearrange(void) {
    app_state.view.list.selected = -1;
    ++app_state.view.list.revision;
    app_arrange_list_locked();
    bool load = list_arranged() && app_state.view.list.more;
    platform_unlock();

    if (load) {
        app_load_more();
    }

    app_wake();
    return true;
}

bool app_list_sort(ListSort sort, bool descending) {
    platform_lock();

    if (!app_list_arrangeable(app_state.view.list.request.kind) || !app_state.view.list.loaded) {
        platform_unlock();
        return false;
    }

    app_state.view.list.sort = sort;
    app_state.view.list.sort_descending = sort != LIST_SORT_NONE && descending;
    return rearrange();
}

bool app_list_filter(const char *text) {
    platform_lock();

    if (!app_list_arrangeable(app_state.view.list.request.kind) || !app_state.view.list.loaded) {
        platform_unlock();
        return false;
    }

    copy_utf8(app_state.view.list.filter, sizeof(app_state.view.list.filter), text ? text : "");
    return rearrange();
}

bool app_collection_store(const BrowseRequest *request, const BrowsePage *page, bool append) {
    return store_collection(request, page, page->items, append);
}

bool app_collection_store_radio(const BrowseRequest *request, const SongRadio *radio) {
    BrowsePage page = {.count = radio->count, .limit = radio->count, .total = radio->count};
    return store_collection(request, &page, radio->tracks, false);
}

void app_store_library(const BrowseRequest *request, const BrowsePage *page) {
    int library = request->kind == BROWSE_SAVED_TRACKS   ? 0
                  : request->kind == BROWSE_SAVED_ALBUMS ? 1
                  : request->kind == BROWSE_PLAYLISTS    ? 2
                                                         : -1;

    if (library >= 0 && request->offset == 0) {
        app_state.view.library[library] = *page;
        app_state.view.library_loaded[library] = true;
    }
}

static bool fetch_page(Spotify *spotify, const BrowseRequest *request, BrowsePage *page, bool fresh,
                       unsigned session) {
    platform_lock();
    bool current = session == app_state.view.session_revision;

    if (current && fresh) {
        browse_cache_invalidate(&app_state.browse_cache, request);
    }

    bool cached = current && !fresh &&
                  browse_cache_get(&app_state.browse_cache, request, platform_milliseconds(), page);
    platform_unlock();

    if (cached) {
        return true;
    }

    if (!current || !spotify_browse(spotify, request, page)) {
        return false;
    }

    platform_lock();

    if (session == app_state.view.session_revision) {
        browse_cache_store(&app_state.browse_cache, request, page, platform_milliseconds());
    }

    platform_unlock();
    return true;
}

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

bool app_song_liked(const char *id) {
    if (like_index(id) < app_state.likes_count) {
        return true;
    }

    if (app_state.likes_ready) {
        return false;
    }

    const LikeStatus *status = like_status(id);
    return status && status->known && status->liked;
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
}

static void request_like(Job *job, const CatalogItem *item) {
    if (job->track_count >= LIKE_CHECK_LIMIT || item->kind != ITEM_TRACK || !spotify_id_valid(item->id) ||
        like_index(item->id) < app_state.likes_count || like_status(item->id)) {
        return;
    }

    memcpy(job->track_ids[job->track_count++], item->id, sizeof(item->id));

    remember_status(item->id);
}

void app_request_like_status(const View *view) {
    platform_lock();

    if (!app_state.view.authenticated || app_state.likes_ready || app_state.like_status_inflight ||
        platform_milliseconds() < app_state.like_status_retry_ms) {
        platform_unlock();
        return;
    }

    Job job = {.action = ACTION_LIKE_STATUS, .session = app_state.view.session_revision};

    if (!strncmp(view->playback.uri, "spotify:track:", 14)) {
        CatalogItem playing = {.kind = ITEM_TRACK};
        copy_utf8(playing.id, sizeof(playing.id), view->playback.uri + 14);
        request_like(&job, &playing);
    }

    if (view->list.request.kind != BROWSE_SAVED_TRACKS) {
        unsigned visible = app_state.viewport_first > view->list.first ? app_state.viewport_first - view->list.first
                                                                        : 0;

        for (unsigned i = visible; i < view->list.rows_count; ++i) {
            request_like(&job, &view->list.rows[i]);
        }
    }

    for (unsigned i = 0; i < view->queue.count; ++i) {
        request_like(&job, &view->queue.items[i]);
    }

    for (unsigned i = 0; i < view->details.popular_count; ++i) {
        request_like(&job, &view->details.popular[i]);
    }

    for (unsigned i = 0; i < view->search_history_count; ++i) {
        request_like(&job, &view->search_history[i]);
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

    for (unsigned i = 0; i < job->track_count; ++i) {
        LikeStatus *status = like_status(job->track_ids[i]);

        if (!status || status->known) {
            continue;
        }

        if (liked) {
            status->known = true;
            status->liked = liked[i];
            continue;
        }

        *status = (LikeStatus){0};
        app_state.like_status_retry_ms = platform_milliseconds() + 15000;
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

static void publish_artist_likes(void) {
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
    publish_artist_likes();
    platform_unlock();
    app_scan_likes();
    app_wake();
    return true;
}

static void handle_likes(Spotify *spotify, const Job *job) {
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
        publish_artist_likes();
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

static void handle_toggle_like(Spotify *spotify, const Job *job) {
    const char *id = job->item.id;
    bool desired = job->value != 0;
    platform_lock();
    bool liked = app_song_liked(id);
    bool known = liked || app_state.likes_ready;
    platform_unlock();

    if (!known) {
        spotify_song_liked(spotify, id, &liked);
    }

    if (!spotify_save_song(spotify, id, desired)) {
        app_finish_song_like(job, spotify->message[0] ? spotify->message : "Could not update this song's like.");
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

    publish_artist_likes();
    finish_song_like_locked(job, metadata ? NULL : "Song liked, but Spotify could not load its details.");
    platform_unlock();
}

static TrackCacheEntry *track_cache_find(const char *id) {
    for (unsigned i = 0; i < TRACK_CACHE_SLOTS; ++i) {
        TrackCacheEntry *entry = &app_state.track_cache[i];

        if (entry->items && !strcmp(entry->id, id)) {
            return entry;
        }
    }

    return NULL;
}

static unsigned track_cache_total_items(const TrackCacheEntry *exclude) {
    unsigned total = 0;

    for (unsigned i = 0; i < TRACK_CACHE_SLOTS; ++i) {
        const TrackCacheEntry *slot = &app_state.track_cache[i];

        if (slot != exclude && slot->items) {
            total += slot->count;
        }
    }

    return total;
}

static void track_cache_store(const char *id, const char *snapshot) {
    TrackCacheEntry *existing = track_cache_find(id);

    if (!app_state.collection_count || app_state.collection_count > TRACK_CACHE_ITEM_LIMIT) {
        if (existing) {
            free(existing->items);
            *existing = (TrackCacheEntry){0};
        }

        return;
    }

    unsigned count = app_state.collection_count;

    while (track_cache_total_items(existing) + count > TRACK_CACHE_ITEM_LIMIT) {
        TrackCacheEntry *oldest = NULL;

        for (unsigned i = 0; i < TRACK_CACHE_SLOTS; ++i) {
            TrackCacheEntry *slot = &app_state.track_cache[i];

            if (slot != existing && slot->items && (!oldest || slot->used < oldest->used)) {
                oldest = slot;
            }
        }

        if (!oldest) {
            break;
        }

        free(oldest->items);
        *oldest = (TrackCacheEntry){0};
    }

    TrackCacheEntry *entry = existing;

    if (!entry) {
        entry = &app_state.track_cache[0];

        for (unsigned i = 1; entry->items && i < TRACK_CACHE_SLOTS; ++i) {
            TrackCacheEntry *slot = &app_state.track_cache[i];

            if (!slot->items || slot->used < entry->used) {
                entry = slot;
            }
        }
    }

    CatalogItem *items = malloc(count * sizeof(*items));

    if (!items) {
        return;
    }

    memcpy(items, app_state.collection, count * sizeof(*items));
    free(entry->items);
    *entry = (TrackCacheEntry){.items = items, .count = count, .used = ++app_state.track_cache_clock};
    copy_utf8(entry->id, sizeof(entry->id), id);
    copy_utf8(entry->snapshot, sizeof(entry->snapshot), snapshot);
}

static bool show_cached_tracks(const BrowseRequest *request) {
    const CatalogItem *items = NULL;
    unsigned count = 0;

    if (request->kind == BROWSE_SAVED_TRACKS && app_state.likes_ready &&
        app_state.likes_count < LIKES_LIMIT) {
        items = app_state.likes;
        count = app_state.likes_count;
    }

    TrackCacheEntry *entry = request->kind == BROWSE_PLAYLIST_TRACKS ? track_cache_find(request->id) : NULL;

    if (entry) {
        entry->used = ++app_state.track_cache_clock;
        items = entry->items;
        count = entry->count;
    }

    if (!items) {
        return false;
    }

    BrowsePage *meta = calloc(1, sizeof(*meta));

    if (!meta) {
        return false;
    }

    meta->count = count;
    meta->limit = count;
    meta->total = count;
    bool stored = store_collection(request, meta, items, false);
    free(meta);
    return stored;
}

bool app_begin_browse(Job job) {
    BrowsePage page;
    platform_lock();

    if (job.browse.kind == BROWSE_PROFILE_PLAYLISTS) {
        memset(&app_state.view.viewed_profile, 0, sizeof(app_state.view.viewed_profile));

        if (!job.browse.query[0] && app_state.view.profile.loaded) {
            copy_utf8(job.browse.owner_id, sizeof(job.browse.owner_id), app_state.view.profile.id);
        }
    }

    if (job.browse.kind != BROWSE_ARTIST_ALBUMS && job.browse.kind != BROWSE_ARTIST_LIKES &&
        !app_state.likes_scanning && app_state.likes) {
        free(app_state.likes);
        app_state.likes = NULL;
        app_state.likes_capacity = 0;
        app_state.likes_count = 0;
        app_state.likes_offset = 0;
        app_state.likes_ready = false;
        app_state.view.artist_liked_count = 0;
        app_state.view.artist_likes_ready = false;
    }

    unsigned expected = ++app_state.browse_seq;
    unsigned revision = app_state.view.list.revision + 1;
    app_state.view.list =
        (ListView){.request = job.browse, .selected = -1, .revision = revision, .loading = true};

    if (job.browse.kind == BROWSE_PLAYLIST_TRACKS && app_state.playlists) {
        for (unsigned i = 0; i < app_state.view.playlists.count; ++i) {
            if (!strcmp(app_state.playlists[i].id, job.browse.id)) {
                app_state.view.list.playlist_public = app_state.playlists[i].public_playlist;
                break;
            }
        }
    }

    if (job.browse.kind == BROWSE_SONG_RADIO) {
        app_state.radio_seed = job.item;
    }

    app_state.viewport_first = 0;
    app_state.view.search_artist_count = 0;
    app_state.view.search_album_count = 0;
    app_state.view.search_playlist_count = 0;
    app_state.view.status[0] = 0;
    app_state.view.details = (CollectionInfo){0};
    publish_artist_likes();
    bool details = job.browse.kind == BROWSE_ALBUM_TRACKS || job.browse.kind == BROWSE_ARTIST_ALBUMS;
    app_state.view.details.item.kind = job.browse.kind == BROWSE_ARTIST_ALBUMS ? ITEM_ARTIST : ITEM_ALBUM;
    snprintf(app_state.view.details.item.id, sizeof(app_state.view.details.item.id), "%s", job.browse.id);
    copy_utf8(app_state.view.details.item.title, sizeof(app_state.view.details.item.title), job.browse.title);
    copy_utf8(app_state.view.details.item.artwork, sizeof(app_state.view.details.item.artwork),
              job.browse.artwork);

    for (unsigned i = 0; details && i < DETAIL_CACHE_LIMIT; ++i) {
        if (app_state.detail_cache[i].info.loaded &&
            app_state.detail_cache[i].info.item.kind == app_state.view.details.item.kind &&
            !strcmp(app_state.detail_cache[i].info.item.id, job.browse.id) &&
            platform_milliseconds() - app_state.detail_cache[i].fetched_ms < 300000) {
            app_state.view.details = app_state.detail_cache[i].info;
            details = false;
        }
    }

    bool full_list = job.browse.kind == BROWSE_PLAYLIST_TRACKS || job.browse.kind == BROWSE_SAVED_TRACKS;

    if (full_list && app_state.view.authenticated && show_cached_tracks(&job.browse)) {
        job.value = 1;
    }

    bool cached = app_state.view.authenticated && !full_list &&
                  job.browse.kind != BROWSE_SONG_RADIO &&
                  (job.browse.kind != BROWSE_PROFILE_PLAYLISTS ||
                   (!job.browse.query[0] && app_state.view.profile.loaded)) &&
                  browse_cache_get(&app_state.browse_cache, &job.browse, platform_milliseconds(), &page);

    if (cached) {
        cached = app_collection_store(&job.browse, &page, false);
        app_state.view.list.loading = !cached;
    }

    platform_unlock();

    if (cached) {
        if (details) {
            app_submit((Job){.action = ACTION_DETAILS, .browse = job.browse});
        }

        app_wake();
        return true;
    }

    if (app_submit(job)) {
        if (details) {
            app_submit((Job){.action = ACTION_DETAILS, .browse = job.browse});
        }

        app_wake();
        return true;
    }

    platform_lock();

    if (expected == app_state.browse_seq) {
        app_state.view.list.loading = false;
        snprintf(app_state.view.status, sizeof(app_state.view.status),
                 "Could not schedule this collection. Please try again.");
    }

    platform_unlock();
    app_wake();
    return false;
}

static bool browse(BrowseKind kind, const char *query, SearchFilter filter) {
    Job job = {.action = ACTION_BROWSE, .browse = {.kind = kind, .filter = filter}};
    char url[1200];

    bool valid = (!query || search_append(job.browse.query, query, strlen(query))) &&
                 browse_url(&job.browse, url, sizeof(url));

    if (!valid) {
        platform_lock();
        snprintf(app_state.view.status, sizeof(app_state.view.status),
                 "Enter a search of at most 255 characters.");
        platform_unlock();
        app_wake();
        return false;
    }

    return app_begin_browse(job);
}

bool app_browse(BrowseKind kind, const char *query) {
    return browse(kind, query, SEARCH_ALL);
}

bool app_browse_song_radio(const CatalogItem *item) {
    if (!item || item->kind != ITEM_TRACK || !spotify_id_valid(item->id)) {
        return false;
    }

    Job job = {.action = ACTION_BROWSE, .browse = {.kind = BROWSE_SONG_RADIO}, .item = *item};
    memcpy(job.browse.id, item->id, sizeof(job.browse.id));

    if (!strncmp(item->title, "Daily Mix ", 10)) {
        copy_utf8(job.browse.title, sizeof(job.browse.title), item->title);
    } else {
        copy_utf8(job.browse.title, sizeof(job.browse.title) - sizeof(" Radio") + 1,
                  item->title[0] ? item->title : "Song");
        strcat(job.browse.title, " Radio");
    }

    copy_utf8(job.browse.artwork, sizeof(job.browse.artwork), item->artwork);
    return app_begin_browse(job);
}

bool app_search(const char *query, SearchFilter filter) {
    return browse(BROWSE_SEARCH, query, filter);
}

bool app_load_more(void) {
    platform_lock();
    Job job = {.action = ACTION_MORE, .browse = app_state.view.list.request,
               .session = app_state.view.session_revision, .browse_seq = app_state.browse_seq};
    job.browse.offset = app_state.view.list.next_offset;
    snprintf(job.browse.after, sizeof(job.browse.after), "%s", app_state.view.list.next_after);
    bool ok = app_state.view.authenticated && app_state.view.list.loaded && app_state.view.list.more &&
              !app_state.view.list.loading && app_state.view.list.request.kind != BROWSE_QUEUE;

    if (ok) {
        app_state.view.list.loading = true;
    }

    platform_unlock();

    if (ok && !app_submit(job)) {
        platform_lock();
        if (job.session == app_state.view.session_revision && job.browse_seq == app_state.browse_seq) {
            app_state.view.list.loading = false;
        }
        platform_unlock();
        return false;
    }

    if (ok) {
        app_wake();
    }

    return ok;
}

void app_viewport(unsigned first) {
    platform_lock();
    app_state.viewport_first = first;
    platform_unlock();
}

void app_library_viewport(unsigned first) {
    platform_lock();
    app_state.library_first = first;
    platform_unlock();
}

void app_devices_visible(bool visible) {
    platform_lock();
    bool opened = visible && !app_state.devices_visible;
    app_state.devices_visible = visible;

    if (opened) {
        app_state.next_devices_ms = 0;
    }

    platform_unlock();

    if (opened) {
        app_wake();
    }
}

void app_queue_visible(bool visible) {
    platform_lock();
    app_state.queue_visible = visible;
    platform_unlock();
}

bool app_select(int index) {
    platform_lock();
    bool ok = index >= -1 && (index < 0 || (unsigned)index < app_state.view.list.count);

    if (ok) {
        app_state.view.list.selected = index;

        if (index >= 0 && ((unsigned)index < app_state.viewport_first ||
                           (unsigned)index >= app_state.viewport_first + 24)) {
            app_state.viewport_first = (unsigned)index;
        }
    }

    platform_unlock();

    if (ok) {
        app_wake();
    }

    return ok;
}

bool app_activate(void) {
    CatalogItem item;
    return app_selected_item(&item) && app_open_item(&item);
}

bool app_filter_discography(const char *group) {
    platform_lock();
    Job job = {.action = ACTION_BROWSE, .browse = app_state.view.list.request};
    bool valid = job.browse.kind == BROWSE_ARTIST_ALBUMS && spotify_id_valid(job.browse.id);
    platform_unlock();

    if (!valid) {
        return false;
    }

    job.browse.offset = 0;
    job.browse.query[0] = 0;

    if (group && group[0] && !search_append(job.browse.query, group, strlen(group))) {
        return false;
    }

    return app_begin_browse(job);
}

static bool store_library_playlists_locked(const BrowsePage *page, unsigned start, bool has_more) {
    unsigned needed = start + page->count;

    if (needed > PLAYLISTS_LIMIT) {
        needed = PLAYLISTS_LIMIT;
    }

    if (needed > app_state.playlist_capacity) {
        unsigned capacity = needed + 32 < PLAYLISTS_LIMIT ? needed + 32 : PLAYLISTS_LIMIT;
        CatalogItem *grown = realloc(app_state.playlists, capacity * sizeof(*app_state.playlists));

        if (!grown) {
            return false;
        }

        app_state.playlists = grown;
        app_state.playlist_capacity = capacity;
    }

    unsigned copy_count = needed > start ? needed - start : 0;

    if (copy_count) {
        memcpy(app_state.playlists + start, page->items, copy_count * sizeof(*app_state.playlists));
    }

    app_sort_playlists_locked(app_state.playlists, needed);
    app_state.view.playlists.count = needed;
    app_state.view.playlists.total = page->total;
    app_state.view.playlists.loaded = true;
    app_state.view.playlists.more = has_more && needed < PLAYLISTS_LIMIT;
    app_state.view.playlists.next_offset = page->offset + page->limit;
    ++app_state.view.playlists.revision;
    return true;
}

static bool refresh_library_playlists_atomic(Spotify *spotify, unsigned session, bool force) {
    CatalogItem *staged = NULL;
    unsigned staged_count = 0;
    unsigned staged_cap = 0;
    BrowsePage first_page = {0};
    bool has_first = false;
    unsigned total = 0;
    unsigned next_offset = 0;
    unsigned offset = 0;

    while (staged_count < PLAYLISTS_LIMIT) {
        platform_lock();
        bool current = session == app_state.view.session_revision;
        platform_unlock();

        if (!current) {
            free(staged);
            return false;
        }

        BrowseRequest req = {.kind = BROWSE_PLAYLISTS, .offset = offset};
        BrowsePage page = {0};

        if (!fetch_page(spotify, &req, &page, force, session)) {
            free(staged);
            return false;
        }

        if (!has_first) {
            first_page = page;
            has_first = true;
        }

        total = page.total;
        next_offset = page.offset + page.limit;
        unsigned add = page.count;

        if (staged_count + add > PLAYLISTS_LIMIT) {
            add = PLAYLISTS_LIMIT - staged_count;
        }

        if (staged_count + add > staged_cap) {
            unsigned cap = staged_count + add + 32;

            if (cap > PLAYLISTS_LIMIT) {
                cap = PLAYLISTS_LIMIT;
            }

            CatalogItem *grown = realloc(staged, cap * sizeof(*staged));

            if (!grown) {
                free(staged);
                return false;
            }

            staged = grown;
            staged_cap = cap;
        }

        if (add > 0) {
            memcpy(staged + staged_count, page.items, add * sizeof(*staged));
            staged_count += add;
        }

        if (!page.has_next || page.limit == 0 || next_offset <= offset) {
            break;
        }

        offset = next_offset;
    }

    bool changed = false;
    platform_lock();

    if (session == app_state.view.session_revision) {
        if (has_first) {
            BrowseRequest first_req = {.kind = BROWSE_PLAYLISTS};
            app_store_library(&first_req, &first_page);
        }

        if (staged_count > 0) {
            app_sort_playlists_locked(staged, staged_count);
        }

        changed = app_state.view.playlists.count != staged_count ||
                  app_state.view.playlists.total != total ||
                  !app_state.view.playlists.loaded ||
                  app_state.view.playlists.more ||
                  app_state.view.playlists.loading ||
                  (staged_count > 0 &&
                   (!app_state.playlists ||
                    memcmp(app_state.playlists, staged, staged_count * sizeof(*staged)) != 0));

        if (staged) {
            free(app_state.playlists);
            app_state.playlists = staged;
            app_state.playlist_capacity = staged_cap;
            staged = NULL;
        } else {
            app_state.view.playlists.count = 0;
        }

        app_state.view.playlists.count = staged_count;
        app_state.view.playlists.total = total;
        app_state.view.playlists.loaded = true;
        app_state.view.playlists.more = false;
        app_state.view.playlists.loading = false;
        app_state.view.playlists.next_offset = next_offset;

        if (changed) {
            ++app_state.view.playlists.revision;
        }
    }

    platform_unlock();
    free(staged);

    if (changed) {
        app_wake();
    }

    return true;
}

void app_load_library(Spotify *spotify, unsigned session) {
    static const BrowseKind kinds[] = {BROWSE_SAVED_TRACKS, BROWSE_SAVED_ALBUMS, BROWSE_PLAYLISTS};
    bool playlist_loaded = false;
    bool playlists_already_populated = false;
    BrowsePage playlist_page = {0};

    platform_lock();
    if (session == app_state.view.session_revision) {
        playlists_already_populated = app_state.view.playlists.loaded && app_state.view.playlists.count > 0;
    }
    platform_unlock();

    for (unsigned i = 0; i < 3; ++i) {
        if (i == 2 && playlists_already_populated) {
            playlist_loaded = refresh_library_playlists_atomic(spotify, session, true);
            continue;
        }

        BrowseRequest request = {.kind = kinds[i]};
        BrowsePage page;
        bool loaded = fetch_page(spotify, &request, &page, false, session);

        platform_lock();

        if (loaded && session == app_state.view.session_revision) {
            app_store_library(&request, &page);

            if (i == 0 && !app_state.view.list.loaded && !app_state.view.list.loading) {
                app_collection_store(&request, &page, false);
            }

            if (i == 2) {
                playlist_loaded = true;
                playlist_page = page;
                store_library_playlists_locked(&page, 0, page.has_next);
            }
        }

        platform_unlock();
        app_wake();
    }

    platform_lock();

    if (session == app_state.view.session_revision) {
        app_state.startup_library_done = true;
        app_sync_startup_intro_locked();
    }

    platform_unlock();
    app_wake();
    app_save_startup_cache();

    if (!playlists_already_populated && (!playlist_loaded || playlist_page.has_next)) {
        unsigned next_offset = playlist_loaded ? playlist_page.offset + playlist_page.limit : 0;
        app_submit(
            (Job){.action = ACTION_LIBRARY, .browse = {.kind = BROWSE_PLAYLISTS, .offset = next_offset}});
    }
}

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

static void handle_details(Spotify *spotify, const Job *job) {
    CollectionInfo info;
    ItemKind kind = job->browse.kind == BROWSE_ARTIST_ALBUMS ? ITEM_ARTIST : ITEM_ALBUM;

    if (!spotify_collection(spotify, kind, job->browse.id, &info)) {
        return;
    }

    publish_details(job, &info);

    if (kind == ITEM_ARTIST) {
        spotify_popular(spotify, job->browse.id, &info);
        info.popular_loaded = true;
        publish_details(job, &info);
    }

    info.saved_known = spotify_collection_saved(spotify, &info.item, &info.saved);
    info.permission_required = !info.saved_known && spotify->last_status == 403;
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

#define HOME_SUGGESTIONS_TTL_SECONDS (24u * 60u * 60u)
#define HOME_SUGGESTIONS_FILE_LIMIT 32768u
#define STARTUP_CACHE_FILE_LIMIT (256u * 1024u)

static bool startup_cache_path(char path[PLATFORM_PATH_CAPACITY]) {
    char dir[PLATFORM_PATH_CAPACITY];

    if (!platform_data_dir(dir, sizeof(dir))) {
        return false;
    }

    int length = snprintf(path, PLATFORM_PATH_CAPACITY, "%s/startup_cache.json", dir);
    return length > 0 && length < PLATFORM_PATH_CAPACITY;
}

static bool suggestions_cache_path(char path[PLATFORM_PATH_CAPACITY]) {
    char dir[PLATFORM_PATH_CAPACITY];

    if (!platform_data_dir(dir, sizeof(dir))) {
        return false;
    }

    int length = snprintf(path, PLATFORM_PATH_CAPACITY, "%s/home_suggestions.json", dir);
    return length > 0 && length < PLATFORM_PATH_CAPACITY;
}

static const char *json_str(yyjson_val *obj, const char *key) {
    const char *value = yyjson_get_str(yyjson_obj_get(obj, key));
    return value ? value : "";
}

static void parse_cached_items_limit(yyjson_val *array, ItemKind default_kind, CatalogItem *out, unsigned *count,
                                     unsigned limit) {
    *count = 0;

    for (size_t i = 0; i < yyjson_arr_size(array) && *count < limit; ++i) {
        yyjson_val *entry = yyjson_arr_get(array, i);
        const char *id = json_str(entry, "id");
        const char *title = json_str(entry, "title");

        if (!spotify_id_valid(id) || !title[0]) {
            continue;
        }

        yyjson_val *kind_val = yyjson_obj_get(entry, "kind");
        ItemKind kind = default_kind;

        if (yyjson_is_uint(kind_val) && yyjson_get_uint(kind_val) <= ITEM_EPISODE) {
            kind = (ItemKind)yyjson_get_uint(kind_val);
        }

        CatalogItem *item = &out[(*count)++];
        *item = (CatalogItem){.kind = kind, .playable = true};
        snprintf(item->id, sizeof(item->id), "%s", id);
        copy_utf8(item->title, sizeof(item->title), title);
        copy_utf8(item->detail, sizeof(item->detail), json_str(entry, "detail"));
        copy_utf8(item->owner_id, sizeof(item->owner_id), json_str(entry, "owner_id"));
        copy_utf8(item->album_title, sizeof(item->album_title), json_str(entry, "album_title"));

        const char *artwork = json_str(entry, "artwork");

        if (artwork_url_valid(artwork)) {
            copy_utf8(item->artwork, sizeof(item->artwork), artwork);
        }

        const char *artist_id = json_str(entry, "artist_id");

        if (spotify_id_valid(artist_id)) {
            snprintf(item->artist_id, sizeof(item->artist_id), "%s", artist_id);
        }

        const char *album_id = json_str(entry, "album_id");

        if (spotify_id_valid(album_id)) {
            snprintf(item->album_id, sizeof(item->album_id), "%s", album_id);
        }

        yyjson_val *dur = yyjson_obj_get(entry, "duration_ms");

        if (yyjson_is_uint(dur) && yyjson_get_uint(dur) <= UINT32_MAX) {
            item->duration_ms = (unsigned)yyjson_get_uint(dur);
            item->duration_known = item->duration_ms > 0;
        }

        item->explicit_content = yyjson_is_true(yyjson_obj_get(entry, "explicit"));
        item->public_playlist = yyjson_is_true(yyjson_obj_get(entry, "public"));
    }
}

static void parse_cached_items(yyjson_val *array, ItemKind kind, CatalogItem *out, unsigned *count) {
    parse_cached_items_limit(array, kind, out, count, HOME_SUGGESTION_LIMIT);
}

static unsigned mix_random_index(unsigned bound) {
    unsigned char bytes[4] = {0};

    if (bound <= 1 || !platform_random(bytes, sizeof(bytes))) {
        return 0;
    }

    uint32_t value = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
                     ((uint32_t)bytes[3] << 24);
    return value % bound;
}

static void build_daily_mixes(const CatalogItem *recent, unsigned recent_count, CatalogItem *mixes,
                              unsigned *mix_count) {
    *mix_count = 0;
    unsigned candidates[BROWSE_PAGE_SIZE];
    unsigned candidate_count = 0;

    for (unsigned i = 0; i < recent_count && candidate_count < BROWSE_PAGE_SIZE; ++i) {
        const CatalogItem *song = &recent[i];

        if (song->kind != ITEM_TRACK || !spotify_id_valid(song->id) || !song->detail[0]) {
            continue;
        }

        bool seen_artist = false;

        for (unsigned j = 0; j < candidate_count; ++j) {
            if (!strcmp(recent[candidates[j]].detail, song->detail)) {
                seen_artist = true;
                break;
            }
        }

        if (!seen_artist) {
            candidates[candidate_count++] = i;
        }
    }

    for (unsigned i = candidate_count; i > 1; --i) {
        unsigned j = mix_random_index(i);
        unsigned swap = candidates[i - 1];
        candidates[i - 1] = candidates[j];
        candidates[j] = swap;
    }

    for (unsigned i = 0; i < candidate_count && *mix_count < HOME_SUGGESTION_LIMIT; ++i) {
        CatalogItem mix = recent[candidates[i]];
        snprintf(mix.title, sizeof(mix.title), "Daily Mix %u", *mix_count + 1);
        mixes[(*mix_count)++] = mix;
    }
}

static void build_discover_mixes(const CatalogItem *recent, unsigned recent_count,
                                 const CatalogItem *daily_mixes, unsigned daily_count,
                                 CatalogItem *discover, unsigned *discover_count) {
    static const char *const prefixes[HOME_SUGGESTION_LIMIT] = {
        "Discover · ", "Fresh Finds · ", "Deep Cuts · ", "Hidden Gems · ", "Beyond · ",
    };
    *discover_count = 0;

    unsigned fresh_artists[BROWSE_PAGE_SIZE];
    unsigned fresh_count = 0;
    unsigned fallback_artists[BROWSE_PAGE_SIZE];
    unsigned fallback_count = 0;

    for (unsigned i = 0; i < recent_count; ++i) {
        const CatalogItem *song = &recent[i];

        if (song->kind != ITEM_TRACK || !spotify_id_valid(song->id) || !song->detail[0]) {
            continue;
        }

        bool seen = false;

        for (unsigned j = 0; j < fresh_count; ++j) {
            if (!strcmp(recent[fresh_artists[j]].detail, song->detail)) {
                seen = true;
                break;
            }
        }

        for (unsigned j = 0; !seen && j < fallback_count; ++j) {
            if (!strcmp(recent[fallback_artists[j]].detail, song->detail)) {
                seen = true;
                break;
            }
        }

        if (seen) {
            continue;
        }

        bool in_daily = false;

        for (unsigned d = 0; d < daily_count; ++d) {
            if (!strcmp(daily_mixes[d].detail, song->detail)) {
                in_daily = true;
                break;
            }
        }

        if (!in_daily && fresh_count < BROWSE_PAGE_SIZE) {
            fresh_artists[fresh_count++] = i;
        } else if (fallback_count < BROWSE_PAGE_SIZE) {
            fallback_artists[fallback_count++] = i;
        }
    }

    for (unsigned i = fresh_count; i > 1; --i) {
        unsigned j = mix_random_index(i);
        unsigned swap = fresh_artists[i - 1];
        fresh_artists[i - 1] = fresh_artists[j];
        fresh_artists[j] = swap;
    }

    for (unsigned i = fallback_count; i > 1; --i) {
        unsigned j = mix_random_index(i);
        unsigned swap = fallback_artists[i - 1];
        fallback_artists[i - 1] = fallback_artists[j];
        fallback_artists[j] = swap;
    }

    unsigned ordered[BROWSE_PAGE_SIZE];
    unsigned total = 0;

    for (unsigned i = 0; i < fresh_count && total < BROWSE_PAGE_SIZE; ++i) {
        ordered[total++] = fresh_artists[i];
    }

    for (unsigned i = 0; i < fallback_count && total < BROWSE_PAGE_SIZE; ++i) {
        ordered[total++] = fallback_artists[i];
    }

    for (unsigned i = 0; i < total && *discover_count < HOME_SUGGESTION_LIMIT; ++i) {
        CatalogItem mix = recent[ordered[i]];
        char artist[96];
        copy_utf8(artist, sizeof(artist), mix.detail);
        snprintf(mix.title, sizeof(mix.title), "%s%.72s", prefixes[*discover_count], artist);
        discover[(*discover_count)++] = mix;
    }
}

static bool load_home_suggestions_cache(CatalogItem *mixes, unsigned *mix_count, CatalogItem *discover,
                                        unsigned *discover_count, CatalogItem *playlists,
                                        unsigned *playlist_count, CatalogItem *tracks, unsigned *track_count) {
    *mix_count = 0;
    *discover_count = 0;
    *playlist_count = 0;
    *track_count = 0;

    char path[PLATFORM_PATH_CAPACITY];

    if (!suggestions_cache_path(path)) {
        return false;
    }

    char *text = malloc(HOME_SUGGESTIONS_FILE_LIMIT);

    if (!text) {
        return false;
    }

    bool ok = false;

    if (platform_read_file(path, text, HOME_SUGGESTIONS_FILE_LIMIT)) {
        yyjson_doc *doc = yyjson_read(text, strlen(text), 0);
        yyjson_val *root = yyjson_doc_get_root(doc);
        yyjson_val *saved = yyjson_obj_get(root, "saved_at");
        time_t now = time(NULL);

        if (yyjson_is_uint(saved) && now > 0) {
            uint64_t saved_at = yyjson_get_uint(saved);
            uint64_t now_s = (uint64_t)now;

            if (now_s >= saved_at && now_s - saved_at < HOME_SUGGESTIONS_TTL_SECONDS) {
                parse_cached_items(yyjson_obj_get(root, "mixes"), ITEM_TRACK, mixes, mix_count);
                parse_cached_items(yyjson_obj_get(root, "discover"), ITEM_TRACK, discover, discover_count);
                parse_cached_items(yyjson_obj_get(root, "playlists"), ITEM_PLAYLIST, playlists,
                                   playlist_count);
                parse_cached_items(yyjson_obj_get(root, "tracks"), ITEM_TRACK, tracks, track_count);
                ok = *playlist_count > 0 || *track_count > 0;
            }
        }

        yyjson_doc_free(doc);
    }

    free(text);
    return ok;
}

static void append_cached_items(yyjson_mut_doc *doc, yyjson_mut_val *root, const char *key,
                                const CatalogItem *items, unsigned count) {
    yyjson_mut_val *arr = yyjson_mut_arr(doc);

    if (!arr) {
        return;
    }

    for (unsigned i = 0; i < count; ++i) {
        const CatalogItem *item = &items[i];
        yyjson_mut_val *entry = yyjson_mut_obj(doc);

        if (!entry) {
            continue;
        }

        yyjson_mut_obj_add_uint(doc, entry, "kind", (unsigned)item->kind);
        yyjson_mut_obj_add_strcpy(doc, entry, "id", item->id);
        yyjson_mut_obj_add_strcpy(doc, entry, "title", item->title);
        yyjson_mut_obj_add_strcpy(doc, entry, "detail", item->detail);
        yyjson_mut_obj_add_strcpy(doc, entry, "artwork", item->artwork);
        yyjson_mut_obj_add_strcpy(doc, entry, "owner_id", item->owner_id);
        yyjson_mut_obj_add_strcpy(doc, entry, "album_id", item->album_id);
        yyjson_mut_obj_add_strcpy(doc, entry, "album_title", item->album_title);
        yyjson_mut_obj_add_strcpy(doc, entry, "artist_id", item->artist_id);
        yyjson_mut_obj_add_uint(doc, entry, "duration_ms", item->duration_ms);
        yyjson_mut_obj_add_bool(doc, entry, "explicit", item->explicit_content);
        yyjson_mut_obj_add_bool(doc, entry, "public", item->public_playlist);
        yyjson_mut_arr_append(arr, entry);
    }

    yyjson_mut_obj_add_val(doc, root, key, arr);
}

static void save_home_suggestions_cache(const CatalogItem *mixes, unsigned mix_count,
                                        const CatalogItem *discover, unsigned discover_count,
                                        const CatalogItem *playlists, unsigned playlist_count,
                                        const CatalogItem *tracks, unsigned track_count) {
    char path[PLATFORM_PATH_CAPACITY];
    time_t now = time(NULL);

    if ((!mix_count && !discover_count && !playlist_count && !track_count) || now <= 0 ||
        !suggestions_cache_path(path)) {
        return;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    if (root) {
        yyjson_mut_obj_add_uint(doc, root, "saved_at", (uint64_t)now);
        append_cached_items(doc, root, "mixes", mixes, mix_count);
        append_cached_items(doc, root, "discover", discover, discover_count);
        append_cached_items(doc, root, "playlists", playlists, playlist_count);
        append_cached_items(doc, root, "tracks", tracks, track_count);
    }

    char *text = yyjson_mut_write(doc, 0, NULL);

    if (text) {
        platform_write_file(path, text);
    }

    free(text);
    yyjson_mut_doc_free(doc);
}

typedef struct {
    ProfileInfo profile;
    unsigned saved_tracks_total;
    BrowsePage playlists;
    BrowsePage albums;
    CatalogItem recent[BROWSE_PAGE_SIZE];
    unsigned recent_count;
} StartupSnapshot;

void app_save_startup_cache(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (!startup_cache_path(path)) {
        return;
    }

    StartupSnapshot *snap = calloc(1, sizeof(*snap));

    if (!snap) {
        return;
    }

    platform_lock();
    bool authed = app_state.view.authenticated;

    if (authed) {
        snap->profile = app_state.view.profile;
        snap->saved_tracks_total = app_state.view.library[0].total;
        snap->playlists = app_state.view.library[2];
        snap->albums = app_state.view.library[1];
        snap->recent_count = app_state.view.recent_count;

        if (snap->recent_count > BROWSE_PAGE_SIZE) {
            snap->recent_count = BROWSE_PAGE_SIZE;
        }

        if (snap->recent_count) {
            memcpy(snap->recent, app_state.view.recent, snap->recent_count * sizeof(*snap->recent));
        }
    }

    platform_unlock();

    if (!authed || (!snap->playlists.count && !snap->albums.count && !snap->recent_count && !snap->profile.loaded)) {
        free(snap);
        return;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    if (root) {
        if (snap->profile.loaded) {
            yyjson_mut_val *prof = yyjson_mut_obj(doc);
            yyjson_mut_obj_add_strcpy(doc, prof, "id", snap->profile.id);
            yyjson_mut_obj_add_strcpy(doc, prof, "name", snap->profile.name);
            yyjson_mut_obj_add_strcpy(doc, prof, "artwork", snap->profile.artwork);
            yyjson_mut_obj_add_val(doc, root, "profile", prof);
        }

        yyjson_mut_obj_add_uint(doc, root, "saved_tracks_total", snap->saved_tracks_total);
        yyjson_mut_obj_add_uint(doc, root, "playlists_total", snap->playlists.total);
        yyjson_mut_obj_add_uint(doc, root, "albums_total", snap->albums.total);
        append_cached_items(doc, root, "playlists", snap->playlists.items, snap->playlists.count);
        append_cached_items(doc, root, "albums", snap->albums.items, snap->albums.count);
        append_cached_items(doc, root, "recent", snap->recent, snap->recent_count);
    }

    char *text = yyjson_mut_write(doc, 0, NULL);

    if (text) {
        platform_write_file(path, text);
    }

    free(text);
    yyjson_mut_doc_free(doc);
    free(snap);
}

/* Call with view lock held. Hydrates profile, library, recent, and home suggestions from disk on frame 0. */
void app_load_startup_cache_locked(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (startup_cache_path(path)) {
        char *text = malloc(STARTUP_CACHE_FILE_LIMIT);

        if (text && platform_read_file(path, text, STARTUP_CACHE_FILE_LIMIT)) {
            yyjson_doc *doc = yyjson_read(text, strlen(text), 0);
            yyjson_val *root = yyjson_doc_get_root(doc);

            if (yyjson_is_obj(root)) {
                yyjson_val *prof = yyjson_obj_get(root, "profile");

                if (yyjson_is_obj(prof)) {
                    const char *name = json_str(prof, "name");
                    const char *id = json_str(prof, "id");

                    if (name[0] || id[0]) {
                        app_state.view.profile.loaded = true;
                        copy_utf8(app_state.view.profile.id, sizeof(app_state.view.profile.id), id);
                        copy_utf8(app_state.view.profile.name, sizeof(app_state.view.profile.name), name);
                        const char *art = json_str(prof, "artwork");

                        if (artwork_url_valid(art)) {
                            copy_utf8(app_state.view.profile.artwork, sizeof(app_state.view.profile.artwork), art);
                        }
                    }
                }

                yyjson_val *saved_total = yyjson_obj_get(root, "saved_tracks_total");

                if (yyjson_is_uint(saved_total) && yyjson_get_uint(saved_total) <= UINT32_MAX) {
                    app_state.view.library[0].total = (unsigned)yyjson_get_uint(saved_total);
                }

                BrowsePage *playlists = calloc(1, sizeof(*playlists));

                if (playlists) {
                    parse_cached_items_limit(yyjson_obj_get(root, "playlists"), ITEM_PLAYLIST, playlists->items,
                                             &playlists->count, BROWSE_PAGE_SIZE);
                    yyjson_val *ptotal = yyjson_obj_get(root, "playlists_total");
                    playlists->total =
                        yyjson_is_uint(ptotal) && yyjson_get_uint(ptotal) >= playlists->count
                            ? (unsigned)yyjson_get_uint(ptotal)
                            : playlists->count;
                    playlists->limit = playlists->count;

                    if (playlists->count > 0) {
                        BrowseRequest req = {.kind = BROWSE_PLAYLISTS};
                        app_store_library(&req, playlists);
                        store_library_playlists_locked(playlists, 0, false);
                    }

                    free(playlists);
                }

                BrowsePage *albums = calloc(1, sizeof(*albums));

                if (albums) {
                    parse_cached_items_limit(yyjson_obj_get(root, "albums"), ITEM_ALBUM, albums->items,
                                             &albums->count, BROWSE_PAGE_SIZE);
                    yyjson_val *atotal = yyjson_obj_get(root, "albums_total");
                    albums->total = yyjson_is_uint(atotal) && yyjson_get_uint(atotal) >= albums->count
                                        ? (unsigned)yyjson_get_uint(atotal)
                                        : albums->count;
                    albums->limit = albums->count;

                    if (albums->count > 0) {
                        BrowseRequest req = {.kind = BROWSE_SAVED_ALBUMS};
                        app_store_library(&req, albums);
                    }

                    free(albums);
                }

                unsigned recent_count = 0;
                parse_cached_items_limit(yyjson_obj_get(root, "recent"), ITEM_TRACK, app_state.view.recent,
                                         &recent_count, BROWSE_PAGE_SIZE);

                if (recent_count > 0) {
                    app_state.view.recent_count = recent_count;
                    app_state.view.recent_loaded = true;
                }
            }

            yyjson_doc_free(doc);
        }

        free(text);
    }

    CatalogItem cached_mixes[HOME_SUGGESTION_LIMIT];
    CatalogItem cached_discover[HOME_SUGGESTION_LIMIT];
    CatalogItem cached_playlists[HOME_SUGGESTION_LIMIT];
    CatalogItem cached_tracks[HOME_SUGGESTION_LIMIT];
    unsigned cm = 0, cd = 0, cp = 0, ct = 0;

    if (load_home_suggestions_cache(cached_mixes, &cm, cached_discover, &cd, cached_playlists, &cp, cached_tracks,
                                    &ct)) {
        if (cm) {
            app_state.view.daily_mix_count = cm;
            memcpy(app_state.view.daily_mixes, cached_mixes, cm * sizeof(*cached_mixes));
        }

        if (cd) {
            app_state.view.discover_mix_count = cd;
            memcpy(app_state.view.discover_mixes, cached_discover, cd * sizeof(*cached_discover));
        }

        if (cp) {
            app_state.view.suggested_playlist_count = cp;
            memcpy(app_state.view.suggested_playlists, cached_playlists, cp * sizeof(*cached_playlists));
        }

        if (ct) {
            app_state.view.recommended_track_count = ct;
            memcpy(app_state.view.recommended_tracks, cached_tracks, ct * sizeof(*cached_tracks));
        }
    }
}

static void populate_home_suggestions(Spotify *spotify, const Job *job, const CatalogItem *recent,
                                      unsigned recent_count, unsigned mask) {
    if (!recent_count || !mask) {
        return;
    }

    char skip_buf[BROWSE_PAGE_SIZE][23];
    const char *skip_playlists[BROWSE_PAGE_SIZE];
    unsigned skip_count = 0;
    CatalogItem mixes[HOME_SUGGESTION_LIMIT];
    CatalogItem discover[HOME_SUGGESTION_LIMIT];
    CatalogItem playlists[HOME_SUGGESTION_LIMIT];
    CatalogItem tracks[HOME_SUGGESTION_LIMIT];
    unsigned mix_count = 0;
    unsigned discover_count = 0;
    unsigned playlist_count = 0;
    unsigned track_count = 0;

    platform_lock();
    bool current = job->session == app_state.view.session_revision;

    if (current) {
        const BrowsePage *mine = &app_state.view.library[2];

        for (unsigned i = 0; i < mine->count && skip_count < BROWSE_PAGE_SIZE; ++i) {
            if (spotify_id_valid(mine->items[i].id)) {
                snprintf(skip_buf[skip_count], 23, "%s", mine->items[i].id);
                skip_playlists[skip_count] = skip_buf[skip_count];
                ++skip_count;
            }
        }

        if (!(mask & HOME_CACHE_MIXES)) {
            mix_count = app_state.view.daily_mix_count;
            memcpy(mixes, app_state.view.daily_mixes, mix_count * sizeof(*mixes));
            discover_count = app_state.view.discover_mix_count;
            memcpy(discover, app_state.view.discover_mixes, discover_count * sizeof(*discover));
        }

        if (!(mask & HOME_CACHE_PLAYLISTS)) {
            playlist_count = app_state.view.suggested_playlist_count;
            memcpy(playlists, app_state.view.suggested_playlists, playlist_count * sizeof(*playlists));
        }

        if (!(mask & HOME_CACHE_TRACKS)) {
            track_count = app_state.view.recommended_track_count;
            memcpy(tracks, app_state.view.recommended_tracks, track_count * sizeof(*tracks));
        }
    }

    platform_unlock();

    if (!current) {
        return;
    }

    if (mask & HOME_CACHE_MIXES) {
        build_daily_mixes(recent, recent_count, mixes, &mix_count);
        build_discover_mixes(recent, recent_count, mixes, mix_count, discover, &discover_count);
    }

    if (mask & (HOME_CACHE_PLAYLISTS | HOME_CACHE_TRACKS)) {
        CatalogItem fresh_playlists[HOME_SUGGESTION_LIMIT];
        CatalogItem fresh_tracks[HOME_SUGGESTION_LIMIT];
        unsigned fresh_playlist_count = 0;
        unsigned fresh_track_count = 0;

        spotify_home_suggestions(spotify, recent, recent_count, skip_playlists, skip_count, mask,
                                 fresh_playlists, &fresh_playlist_count, fresh_tracks, &fresh_track_count,
                                 HOME_SUGGESTION_LIMIT);

        if (mask & HOME_CACHE_PLAYLISTS) {
            playlist_count = fresh_playlist_count;
            memcpy(playlists, fresh_playlists, playlist_count * sizeof(*playlists));
        }

        if (mask & HOME_CACHE_TRACKS) {
            track_count = fresh_track_count;
            memcpy(tracks, fresh_tracks, track_count * sizeof(*tracks));
        }
    }

    save_home_suggestions_cache(mixes, mix_count, discover, discover_count, playlists, playlist_count,
                                tracks, track_count);

    platform_lock();

    if (job->session == app_state.view.session_revision) {
        if (mix_count > 0) {
            app_state.view.daily_mix_count = mix_count;
            memcpy(app_state.view.daily_mixes, mixes, mix_count * sizeof(*mixes));
        }

        if (discover_count > 0) {
            app_state.view.discover_mix_count = discover_count;
            memcpy(app_state.view.discover_mixes, discover, discover_count * sizeof(*discover));
        }

        if (playlist_count > 0) {
            app_state.view.suggested_playlist_count = playlist_count;
            memcpy(app_state.view.suggested_playlists, playlists, playlist_count * sizeof(*playlists));
        }

        if (track_count > 0) {
            app_state.view.recommended_track_count = track_count;
            memcpy(app_state.view.recommended_tracks, tracks, track_count * sizeof(*tracks));
        }

        if (!strcmp(app_state.view.status, "Regenerating Home suggestions…")) {
            app_state.view.status[0] = 0;
        }
    }

    platform_unlock();
    app_wake();
}

static void handle_home(Spotify *spotify, const Job *job) {
    unsigned force_mask = job->value & HOME_CACHE_ALL;
    CatalogItem cached_mixes[HOME_SUGGESTION_LIMIT];
    CatalogItem cached_discover[HOME_SUGGESTION_LIMIT];
    CatalogItem cached_playlists[HOME_SUGGESTION_LIMIT];
    CatalogItem cached_tracks[HOME_SUGGESTION_LIMIT];
    unsigned cached_mix_count = 0;
    unsigned cached_discover_count = 0;
    unsigned cached_playlist_count = 0;
    unsigned cached_track_count = 0;
    bool cache_hit =
        !force_mask && load_home_suggestions_cache(cached_mixes, &cached_mix_count, cached_discover,
                                                   &cached_discover_count, cached_playlists,
                                                   &cached_playlist_count, cached_tracks, &cached_track_count);

    BrowsePage page;
    bool ok = spotify_recent_albums(spotify, &page);

    if (cache_hit && (!cached_mix_count || !cached_discover_count) && ok && page.count > 0) {
        if (!cached_mix_count) {
            build_daily_mixes(page.items, page.count, cached_mixes, &cached_mix_count);
        }

        if (!cached_discover_count) {
            build_discover_mixes(page.items, page.count, cached_mixes, cached_mix_count, cached_discover,
                                 &cached_discover_count);
        }

        save_home_suggestions_cache(cached_mixes, cached_mix_count, cached_discover, cached_discover_count,
                                    cached_playlists, cached_playlist_count, cached_tracks,
                                    cached_track_count);
    }

    platform_lock();
    bool need_profile = !app_state.view.profile.loaded;

    if (job->session == app_state.view.session_revision) {
        app_state.view.recent_loaded = true;
        app_state.view.recent_permission_required = !ok && spotify->last_status == 403;

        if (ok) {
            unsigned visible_recent = page.count < 8 ? page.count : 8;
            app_state.view.recent_count = visible_recent;
            memcpy(app_state.view.recent, page.items, visible_recent * sizeof(*app_state.view.recent));
        }

        if (cache_hit) {
            app_state.view.daily_mix_count = cached_mix_count;
            memcpy(app_state.view.daily_mixes, cached_mixes, cached_mix_count * sizeof(*cached_mixes));
            app_state.view.discover_mix_count = cached_discover_count;
            memcpy(app_state.view.discover_mixes, cached_discover,
                   cached_discover_count * sizeof(*cached_discover));
            app_state.view.suggested_playlist_count = cached_playlist_count;
            memcpy(app_state.view.suggested_playlists, cached_playlists,
                   cached_playlist_count * sizeof(*cached_playlists));
            app_state.view.recommended_track_count = cached_track_count;
            memcpy(app_state.view.recommended_tracks, cached_tracks,
                   cached_track_count * sizeof(*cached_tracks));
        }
    }

    platform_unlock();

    unsigned regen_mask = force_mask ? force_mask : (!cache_hit ? HOME_CACHE_ALL : 0);

    if (!need_profile) {
        platform_lock();

        if (job->session == app_state.view.session_revision) {
            app_state.startup_home_done = true;
            app_sync_startup_intro_locked();
        }

        platform_unlock();
        app_wake();
        app_save_startup_cache();

        if (regen_mask && ok && page.count > 0) {
            populate_home_suggestions(spotify, job, page.items, page.count, regen_mask);
        }

        return;
    }

    ProfileInfo profile = {0};

    if (!spotify_profile(spotify, &profile)) {
        platform_lock();

        if (job->session == app_state.view.session_revision) {
            app_state.startup_home_done = true;
            app_sync_startup_intro_locked();
        }

        platform_unlock();
        app_wake();
        app_save_startup_cache();

        if (regen_mask && ok && page.count > 0) {
            populate_home_suggestions(spotify, job, page.items, page.count, regen_mask);
        }

        return;
    }

    platform_lock();

    if (job->session == app_state.view.session_revision && !app_state.view.profile.loaded) {
        app_state.view.profile = profile;
    }

    if (job->session == app_state.view.session_revision) {
        app_state.startup_home_done = true;
        app_sync_startup_intro_locked();
    }

    platform_unlock();
    app_wake();
    app_save_startup_cache();

    if (regen_mask && ok && page.count > 0) {
        populate_home_suggestions(spotify, job, page.items, page.count, regen_mask);
    }
}

static void handle_library(Spotify *spotify, const Job *job) {
    platform_lock();
    bool seamless_refresh = job->session == app_state.view.session_revision && job->browse.offset == 0 &&
                            app_state.view.playlists.loaded && app_state.view.playlists.count > 0;
    platform_unlock();

    if (seamless_refresh) {
        refresh_library_playlists_atomic(spotify, job->session, job->value != 0);
        return;
    }

    BrowsePage page;
    bool ok = fetch_page(spotify, &job->browse, &page, job->value != 0, job->session);
    platform_lock();
    bool current = job->session == app_state.view.session_revision;
    unsigned start = job->browse.offset ? app_state.view.playlists.count : 0;

    if (current && ok) {
        ok = store_library_playlists_locked(&page, start, page.has_next);
    }

    bool more = current && ok && app_state.view.playlists.more;
    BrowseRequest next = {.kind = BROWSE_PLAYLISTS, .offset = app_state.view.playlists.next_offset};
    app_state.view.playlists.loading = more;
    platform_unlock();

    if (current && ok) {
        app_wake();
    }

    if (more) {
        app_submit((Job){.action = ACTION_LIBRARY, .browse = next, .value = job->value});
    }
}

static void handle_queue(Spotify *spotify, const Job *job) {
    Queue queue;
    bool ok = spotify_queue(spotify, &queue);
    platform_lock();

    if (ok && job->session == app_state.view.session_revision && job->browse_seq == app_state.browse_seq) {
        BrowseRequest request = {.kind = BROWSE_QUEUE};
        bool keep_restored = app_state.restored_pending && queue.count == 0 && app_state.view.queue.count > 0;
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

static bool tracks_unchanged(const TrackPage *page) {
    if (page->total != app_state.collection_count || page->count > app_state.collection_count) {
        return false;
    }

    for (unsigned i = 0; i < page->count; ++i) {
        if (strcmp(page->items[i].id, app_state.collection[i].id) != 0) {
            return false;
        }
    }

    return true;
}

static void handle_tracks(Spotify *spotify, const Job *job) {
    platform_lock();

    if (job->session != app_state.view.session_revision || job->browse_seq != app_state.browse_seq) {
        platform_unlock();
        return;
    }

    BrowseRequest request = job->browse;
    bool append = job->action == ACTION_MORE;
    bool validate = job->action == ACTION_BROWSE && job->value == 1;
    bool playlist = request.kind == BROWSE_PLAYLIST_TRACKS;
    request.offset = append ? job->browse.offset : 0;
    TrackCacheEntry *entry = playlist && validate ? track_cache_find(request.id) : NULL;
    char cached_snapshot[128] = {0};

    if (entry) {
        copy_utf8(cached_snapshot, sizeof(cached_snapshot), entry->snapshot);
    }

    char snapshot[128] = {0};

    if (playlist && append) {
        copy_utf8(snapshot, sizeof(snapshot), app_state.loading_snapshot);
    }

    platform_unlock();

    if (playlist && !append) {
        spotify_playlist_snapshot(spotify, request.id, snapshot, sizeof(snapshot));
    }

    if (validate && playlist && snapshot[0] && !strcmp(snapshot, cached_snapshot)) {
        platform_lock();

        if (job->session == app_state.view.session_revision && job->browse_seq == app_state.browse_seq) {
            app_state.view.list.loading = false;
        }

        platform_unlock();
        return;
    }

    TrackPage *page = malloc(sizeof(*page));
    bool ok = page && spotify_tracks_page(spotify, &request, page);
    bool consistent = false;

    if (ok && playlist && !page->has_next && snapshot[0]) {
        char final_snapshot[128];
        consistent = spotify_playlist_snapshot(spotify, request.id, final_snapshot, sizeof(final_snapshot)) &&
                     !strcmp(snapshot, final_snapshot);
    }

    platform_lock();
    bool current = job->session == app_state.view.session_revision && job->browse_seq == app_state.browse_seq;
    bool more = false;

    if (ok && current && validate && !playlist && tracks_unchanged(page)) {
        app_state.view.list.loading = false;
        platform_unlock();
        free(page);
        return;
    }

    if (ok && current) {
        BrowsePage *meta = calloc(1, sizeof(*meta));
        bool stored = false;

        if (meta) {
            meta->count = page->count;
            meta->offset = request.offset;
            meta->limit = page->scanned;
            meta->total = page->total;
            meta->has_next = page->has_next;
            stored = store_collection(&request, meta, page->items, append);

            if (stored && !append && !playlist) {
                meta->count = page->count < BROWSE_PAGE_SIZE ? page->count : BROWSE_PAGE_SIZE;
                app_store_library(&request, meta);
            }

            free(meta);
        }

        if (stored && !append && playlist) {
            copy_utf8(app_state.loading_snapshot, sizeof(app_state.loading_snapshot), snapshot);
        }

        more = stored && app_state.view.list.more;

        if (stored && consistent) {
            track_cache_store(request.id, snapshot);
        }

        ok = stored;
        snprintf(spotify->message, sizeof(spotify->message), "%s", stored ? "" : "Could not store playlist tracks.");
        app_state.view.status[0] = 0;
    }

    if (current) {
        app_state.view.list.loading = false;
    }

    if (!ok && current) {
        snprintf(app_state.view.status, sizeof(app_state.view.status), "%s",
                 page ? spotify->message : "Could not allocate playlist tracks.");
    }

    platform_unlock();
    free(page);

    if (more) {
        app_load_more();
    } else {
        platform_trim_memory();
    }

    app_wake();
}

static void handle_browse(Spotify *spotify, const Job *job) {
    if (job->browse.kind == BROWSE_PLAYLIST_TRACKS || job->browse.kind == BROWSE_SAVED_TRACKS) {
        handle_tracks(spotify, job);
        return;
    }

    platform_lock();
    BrowseRequest request = job->browse;
    bool append = job->action == ACTION_MORE;

    if (request.kind == BROWSE_PROFILE_PLAYLISTS && job->action == ACTION_REFRESH) {
        request.owner_id[0] = 0;
    }

    bool use_sorted_library = !append && job->action != ACTION_REFRESH && request.kind == BROWSE_PLAYLISTS &&
                              job->session == app_state.view.session_revision &&
                              job->browse_seq == app_state.browse_seq && app_state.view.playlists.loaded &&
                              !app_state.view.playlists.more && app_state.playlists &&
                              app_state.view.playlists.count > 0;

    if (use_sorted_library) {
        unsigned count = app_state.view.playlists.count;

        if (count > LIST_LIMIT) {
            count = LIST_LIMIT;
        }

        if (count <= 128 && app_state.collection_capacity > 256) {
            CatalogItem *shrunk = realloc(app_state.collection, 128 * sizeof(*shrunk));

            if (shrunk) {
                app_state.collection = shrunk;
                app_state.collection_capacity = 128;
            }
        }

        if (count > app_state.collection_capacity) {
            unsigned cap = count < 128 ? 128 : count;
            CatalogItem *grown = realloc(app_state.collection, cap * sizeof(*grown));

            if (grown) {
                app_state.collection = grown;
                app_state.collection_capacity = cap;
            }
        }

        if (app_state.collection && app_state.collection_capacity >= count) {
            memcpy(app_state.collection, app_state.playlists, count * sizeof(*app_state.collection));
            app_sort_playlists_locked(app_state.collection, count);
            app_state.view.list.duration_ms = 0;
            app_state.view.list.duration_known = true;
            app_state.view.list.max_disc = 0;
            app_state.view.list.request = request;
            app_state.view.list.request.offset = 0;
            app_state.view.list.selected = -1;
            app_state.view.list.count = count;
            app_state.view.list.total = count;
            app_state.view.list.next_offset = count;
            app_state.view.list.more = false;
            app_state.view.list.loaded = true;
            app_state.view.list.loading = false;
            app_state.view.list.next_after[0] = 0;
            ++app_state.view.list.revision;
            app_state.view.status[0] = 0;
            platform_unlock();
            app_wake();
            return;
        }
    }

    platform_unlock();

    if (request.kind == BROWSE_PROFILE_PLAYLISTS && !append) {
        ProfileInfo profile = {0};
        bool other_user = request.query[0] != 0;

        if (!spotify_user_profile(spotify, other_user ? request.query : NULL, &profile)) {
            platform_lock();

            if (job->session == app_state.view.session_revision && job->browse_seq == app_state.browse_seq) {
                app_state.view.list.loading = false;
                snprintf(app_state.view.status, sizeof(app_state.view.status), "%s", spotify->message);
            }

            platform_unlock();
            return;
        }

        copy_utf8(request.owner_id, sizeof(request.owner_id), profile.id);

        platform_lock();

        if (job->session == app_state.view.session_revision && job->browse_seq == app_state.browse_seq) {
            if (other_user) {
                copy_utf8(app_state.view.viewed_profile.name, sizeof(app_state.view.viewed_profile.name),
                          profile.name);
                copy_utf8(app_state.view.viewed_profile.artwork,
                          sizeof(app_state.view.viewed_profile.artwork), profile.artwork);
            } else {
                app_state.view.profile = profile;
            }
        }

        platform_unlock();
        app_wake();
    }

    BrowsePage page;
    bool is_radio = request.kind == BROWSE_SONG_RADIO;
    SongRadio *radio = is_radio ? malloc(sizeof(*radio)) : NULL;
    bool ok = is_radio ? radio && spotify_song_radio(spotify, &job->item, radio)
                       : fetch_page(spotify, &request, &page, job->action == ACTION_REFRESH, job->session);

    platform_lock();

    bool current = job->session == app_state.view.session_revision && job->browse_seq == app_state.browse_seq;

    if (ok && current) {
        if (is_radio) {
            if (!app_collection_store_radio(&request, radio)) {
                snprintf(spotify->message, sizeof(spotify->message), "Could not load the radio playlist.");
                ok = false;
            }
        } else {
            app_collection_store(&request, &page, append);
            app_store_library(&request, &page);
        }

        if (ok) {
            snprintf(app_state.view.status, sizeof(app_state.view.status), "%s",
                     is_radio && radio->count == 1 ? spotify->message : "");
        }
    }

    if (current) {
        app_state.view.list.loading = false;
    }

    if (!ok && current) {
        snprintf(app_state.view.status, sizeof(app_state.view.status), "%s",
                 is_radio && !radio ? "Could not load the radio playlist." : spotify->message);
    }

    bool load_rest = ok && current && list_arranged() && app_state.view.list.more;
    platform_unlock();
    free(radio);

    if (load_rest) {
        app_load_more();
    }
}

static bool custom_home_path(char path[PLATFORM_PATH_CAPACITY]) {
    char dir[PLATFORM_PATH_CAPACITY];

    if (!platform_data_dir(dir, sizeof(dir))) {
        return false;
    }

    int length = snprintf(path, PLATFORM_PATH_CAPACITY, "%s/custom_home_mix.json", dir);
    return length > 0 && length < PLATFORM_PATH_CAPACITY;
}

static void save_custom_home_locked(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (!custom_home_path(path)) {
        return;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc) {
        return;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_val *mixes = yyjson_mut_arr(doc);

    for (unsigned i = 0; i < app_state.view.custom_home_count && i < HOME_SUGGESTION_LIMIT; ++i) {
        const CatalogItem *card = &app_state.view.custom_home[i];
        yyjson_mut_val *entry = yyjson_mut_obj(doc);

        if (!entry) {
            continue;
        }

        yyjson_mut_obj_add_strcpy(doc, entry, "title", card->title);
        yyjson_mut_obj_add_strcpy(doc, entry, "detail", card->detail);
        yyjson_mut_obj_add_strcpy(doc, entry, "artwork", card->artwork);

        yyjson_mut_val *tracks = yyjson_mut_arr(doc);

        if (app_state.custom_home_mixes) {
            const CustomHomeMix *mix = &app_state.custom_home_mixes[i];

            for (unsigned t = 0; t < mix->count && t < REC_RESULT_LIMIT; ++t) {
                const RecPreviewTrack *tr = &mix->tracks[t];
                yyjson_mut_val *tobj = yyjson_mut_obj(doc);

                if (!tobj) {
                    continue;
                }

                yyjson_mut_obj_add_strcpy(doc, tobj, "id", tr->id);
                yyjson_mut_obj_add_strcpy(doc, tobj, "title", tr->title);
                yyjson_mut_obj_add_strcpy(doc, tobj, "detail", tr->detail);
                yyjson_mut_obj_add_strcpy(doc, tobj, "artwork", tr->artwork);
                yyjson_mut_obj_add_uint(doc, tobj, "duration_ms", tr->duration_ms);
                yyjson_mut_obj_add_bool(doc, tobj, "playable", tr->playable);
                yyjson_mut_obj_add_bool(doc, tobj, "explicit", tr->explicit_content);
                yyjson_mut_arr_append(tracks, tobj);
            }
        }

        yyjson_mut_obj_add_val(doc, entry, "tracks", tracks);
        yyjson_mut_arr_append(mixes, entry);
    }

    yyjson_mut_obj_add_val(doc, root, "mixes", mixes);

    char *text = yyjson_mut_write(doc, 0, NULL);

    if (text) {
        platform_write_file(path, text);
        free(text);
    }

    yyjson_mut_doc_free(doc);
}

void app_load_custom_home(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (!custom_home_path(path)) {
        return;
    }

    size_t buf_limit = 131072u;
    char *text = malloc(buf_limit);

    if (!text) {
        return;
    }

    if (platform_read_file(path, text, buf_limit)) {
        yyjson_doc *doc = yyjson_read(text, strlen(text), 0);
        yyjson_val *root = yyjson_doc_get_root(doc);
        yyjson_val *mixes = yyjson_obj_get(root, "mixes");

        if (yyjson_is_arr(mixes)) {
            CatalogItem cards[HOME_SUGGESTION_LIMIT];
            CustomHomeMix *loaded_mixes = calloc(HOME_SUGGESTION_LIMIT, sizeof(*loaded_mixes));
            unsigned count = 0;

            if (loaded_mixes) {
                for (size_t i = 0; i < yyjson_arr_size(mixes) && count < HOME_SUGGESTION_LIMIT; ++i) {
                    yyjson_val *entry = yyjson_arr_get(mixes, i);
                    yyjson_val *tracks = yyjson_obj_get(entry, "tracks");

                    if (!yyjson_is_obj(entry) || !yyjson_is_arr(tracks) || yyjson_arr_size(tracks) == 0) {
                        continue;
                    }

                    CustomHomeMix *dst_mix = &loaded_mixes[count];

                    for (size_t t = 0; t < yyjson_arr_size(tracks) && dst_mix->count < REC_RESULT_LIMIT; ++t) {
                        yyjson_val *tobj = yyjson_arr_get(tracks, t);
                        const char *tid = json_str(tobj, "id");

                        if (!spotify_id_valid(tid)) {
                            continue;
                        }

                        RecPreviewTrack *tr = &dst_mix->tracks[dst_mix->count++];
                        memset(tr, 0, sizeof(*tr));
                        copy_utf8(tr->id, sizeof(tr->id), tid);
                        copy_utf8(tr->title, sizeof(tr->title), json_str(tobj, "title"));
                        copy_utf8(tr->detail, sizeof(tr->detail), json_str(tobj, "detail"));
                        copy_utf8(tr->artwork, sizeof(tr->artwork), json_str(tobj, "artwork"));
                        tr->duration_ms = (unsigned)yyjson_get_uint(yyjson_obj_get(tobj, "duration_ms"));
                        yyjson_val *pl = yyjson_obj_get(tobj, "playable");
                        tr->playable = yyjson_is_bool(pl) ? yyjson_get_bool(pl) : true;
                        tr->explicit_content = yyjson_get_bool(yyjson_obj_get(tobj, "explicit"));
                    }

                    if (dst_mix->count == 0) {
                        continue;
                    }

                    CatalogItem *card = &cards[count];
                    memset(card, 0, sizeof(*card));
                    card->kind = ITEM_PLAYLIST;
                    snprintf(card->id, sizeof(card->id), "soundlabmix00000000%02u", (count + 1) % 100u);
                    copy_utf8(card->owner_id, sizeof(card->owner_id), "soundlab");
                    copy_utf8(card->title, sizeof(card->title), json_str(entry, "title"));
                    copy_utf8(card->detail, sizeof(card->detail), json_str(entry, "detail"));
                    copy_utf8(card->artwork, sizeof(card->artwork), json_str(entry, "artwork"));

                    if (!card->title[0]) {
                        snprintf(card->title, sizeof(card->title), "Mixtape %u", count + 1);
                    }

                    ++count;
                }

                if (count > 0) {
                    platform_lock();
                    free(app_state.custom_home_mixes);
                    app_state.custom_home_mixes = loaded_mixes;
                    app_state.view.custom_home_count = count;
                    memcpy(app_state.view.custom_home, cards, count * sizeof(*cards));
                    platform_unlock();
                    loaded_mixes = NULL;
                }

                free(loaded_mixes);
            }
        }

        yyjson_doc_free(doc);
    }

    free(text);
}

static void build_mix_subtitle(const RecPreviewTrack *tracks, unsigned count, char *out, size_t capacity) {
    char artists[160] = {0};
    unsigned listed = 0;

    for (unsigned i = 0; i < count && listed < 3; ++i) {
        if (!tracks[i].detail[0]) {
            continue;
        }

        if (strstr(artists, tracks[i].detail) != NULL) {
            continue;
        }

        size_t cur = strlen(artists);

        if (listed > 0 && cur + 2 < sizeof(artists)) {
            strcat(artists, ", ");
        }

        strncat(artists, tracks[i].detail, sizeof(artists) - strlen(artists) - 1);
        ++listed;
    }

    if (artists[0]) {
        snprintf(out, capacity, "%u tracks · %s", count, artists);
    } else {
        snprintf(out, capacity, "%u tracks · Mixtape", count);
    }
}

bool app_rec_pin_home(const char *title) {
    platform_lock();

    if (!app_state.view.rec_preview.ready || !app_state.rec_preview_tracks ||
        app_state.view.rec_preview.count == 0) {
        platform_unlock();
        return false;
    }

    if (!app_state.custom_home_mixes) {
        app_state.custom_home_mixes = calloc(HOME_SUGGESTION_LIMIT, sizeof(*app_state.custom_home_mixes));

        if (!app_state.custom_home_mixes) {
            platform_unlock();
            return false;
        }
    }

    const char *mix_title = title && title[0] ? title : "Mixtape";
    unsigned track_count = app_state.view.rec_preview.count;

    if (track_count > REC_RESULT_LIMIT) {
        track_count = REC_RESULT_LIMIT;
    }

    CatalogItem card = {0};
    card.kind = ITEM_PLAYLIST;
    copy_utf8(card.owner_id, sizeof(card.owner_id), "soundlab");
    copy_utf8(card.title, sizeof(card.title), mix_title);
    build_mix_subtitle(app_state.rec_preview_tracks, track_count, card.detail, sizeof(card.detail));

    for (unsigned i = 0; i < track_count; ++i) {
        if (app_state.rec_preview_tracks[i].artwork[0]) {
            copy_utf8(card.artwork, sizeof(card.artwork), app_state.rec_preview_tracks[i].artwork);
            break;
        }
    }

    int existing = -1;

    for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
        if (!strcmp(app_state.view.custom_home[i].title, card.title)) {
            existing = (int)i;
            break;
        }
    }

    unsigned target = 0;

    if (existing >= 0) {
        target = (unsigned)existing;
    } else {
        unsigned new_count = app_state.view.custom_home_count < HOME_SUGGESTION_LIMIT
                                 ? app_state.view.custom_home_count + 1
                                 : HOME_SUGGESTION_LIMIT;

        for (unsigned i = new_count - 1; i > 0; --i) {
            app_state.view.custom_home[i] = app_state.view.custom_home[i - 1];
            app_state.custom_home_mixes[i] = app_state.custom_home_mixes[i - 1];
        }

        app_state.view.custom_home_count = new_count;
        target = 0;
    }

    app_state.view.custom_home[target] = card;
    app_state.custom_home_mixes[target].count = track_count;
    memcpy(app_state.custom_home_mixes[target].tracks, app_state.rec_preview_tracks,
           track_count * sizeof(*app_state.rec_preview_tracks));

    for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
        snprintf(app_state.view.custom_home[i].id, sizeof(app_state.view.custom_home[i].id),
                 "soundlabmix00000000%02u", (i + 1) % 100u);
    }

    app_state.view.rec_preview.pinned_home = true;
    copy_utf8(app_state.view.rec_preview.save_notice, sizeof(app_state.view.rec_preview.save_notice),
              "Pinned to Home!");
    save_custom_home_locked();
    platform_unlock();
    app_wake();
    return true;
}

bool app_open_custom_mix(unsigned index) {
    SongRadio *radio = calloc(1, sizeof(*radio));

    if (!radio) {
        return false;
    }

    platform_lock();

    if (!app_state.custom_home_mixes || index >= app_state.view.custom_home_count ||
        app_state.custom_home_mixes[index].count == 0) {
        platform_unlock();
        free(radio);
        return false;
    }

    const CatalogItem *card = &app_state.view.custom_home[index];
    const CustomHomeMix *mix = &app_state.custom_home_mixes[index];
    BrowseRequest req = {.kind = BROWSE_SONG_RADIO};
    copy_utf8(req.id, sizeof(req.id), card->id);
    copy_utf8(req.title, sizeof(req.title), card->title);
    copy_utf8(req.artwork, sizeof(req.artwork), card->artwork);

    radio->count = mix->count < SONG_RADIO_LIMIT ? mix->count : SONG_RADIO_LIMIT;

    for (unsigned i = 0; i < radio->count; ++i) {
        const RecPreviewTrack *src = &mix->tracks[i];
        CatalogItem *dst = &radio->tracks[i];
        memset(dst, 0, sizeof(*dst));
        dst->kind = ITEM_TRACK;
        copy_utf8(dst->id, sizeof(dst->id), src->id);
        copy_utf8(dst->title, sizeof(dst->title), src->title);
        copy_utf8(dst->detail, sizeof(dst->detail), src->detail);
        copy_utf8(dst->artwork, sizeof(dst->artwork), src->artwork);
        dst->duration_ms = src->duration_ms;
        dst->duration_known = src->duration_ms > 0;
        dst->playable = src->playable;
        dst->explicit_content = src->explicit_content;
        dst->liked = src->liked || app_song_liked(src->id);
    }

    ++app_state.browse_seq;
    bool stored = app_collection_store_radio(&req, radio);
    app_state.view.list.loading = false;
    app_state.view.status[0] = 0;
    platform_unlock();

    free(radio);
    app_wake();
    return stored;
}

static bool remove_custom_mix_locked(unsigned index) {
    if (index >= app_state.view.custom_home_count) {
        return false;
    }

    for (unsigned i = index + 1; i < app_state.view.custom_home_count; ++i) {
        app_state.view.custom_home[i - 1] = app_state.view.custom_home[i];

        if (app_state.custom_home_mixes) {
            app_state.custom_home_mixes[i - 1] = app_state.custom_home_mixes[i];
        }
    }

    --app_state.view.custom_home_count;
    memset(&app_state.view.custom_home[app_state.view.custom_home_count], 0,
           sizeof(app_state.view.custom_home[0]));

    if (app_state.custom_home_mixes) {
        memset(&app_state.custom_home_mixes[app_state.view.custom_home_count], 0,
               sizeof(app_state.custom_home_mixes[0]));
    }

    for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
        snprintf(app_state.view.custom_home[i].id, sizeof(app_state.view.custom_home[i].id),
                 "soundlabmix00000000%02u", (i + 1) % 100u);
    }

    app_state.view.rec_preview.pinned_home = false;
    save_custom_home_locked();
    return true;
}

bool app_remove_custom_mix(unsigned index) {
    platform_lock();
    bool removed = remove_custom_mix_locked(index);
    platform_unlock();

    if (removed) {
        app_wake();
    }

    return removed;
}

bool app_remove_custom_mix_by_id(const char *id, const char *title) {
    platform_lock();
    int found = -1;

    if (id && id[0]) {
        for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
            if (!strcmp(app_state.view.custom_home[i].id, id)) {
                found = (int)i;
                break;
            }
        }
    }

    if (found < 0 && title && title[0]) {
        for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
            if (!strcmp(app_state.view.custom_home[i].title, title)) {
                found = (int)i;
                break;
            }
        }
    }

    bool removed = found >= 0 && remove_custom_mix_locked((unsigned)found);
    platform_unlock();

    if (removed) {
        app_wake();
    }

    return removed;
}

bool app_custom_mix_remove_track(const char *mix_id, const char *mix_title, const char *track_id) {
    if (!track_id || !track_id[0]) {
        return false;
    }

    platform_lock();
    int found = -1;

    if (mix_id && mix_id[0]) {
        for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
            if (!strcmp(app_state.view.custom_home[i].id, mix_id)) {
                found = (int)i;
                break;
            }
        }
    }

    if (found < 0 && mix_title && mix_title[0]) {
        for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
            if (!strcmp(app_state.view.custom_home[i].title, mix_title)) {
                found = (int)i;
                break;
            }
        }
    }

    if (found < 0 || !app_state.custom_home_mixes) {
        platform_unlock();
        return false;
    }

    CustomHomeMix *mix = &app_state.custom_home_mixes[found];
    bool removed = false;

    for (unsigned i = 0; i < mix->count; ++i) {
        if (!strcmp(mix->tracks[i].id, track_id)) {
            for (unsigned j = i + 1; j < mix->count; ++j) {
                mix->tracks[j - 1] = mix->tracks[j];
            }

            --mix->count;
            removed = true;
            break;
        }
    }

    if (removed) {
        CatalogItem *card = &app_state.view.custom_home[found];
        build_mix_subtitle(mix->tracks, mix->count, card->detail, sizeof(card->detail));
        card->artwork[0] = 0;

        for (unsigned i = 0; i < mix->count; ++i) {
            if (mix->tracks[i].artwork[0]) {
                copy_utf8(card->artwork, sizeof(card->artwork), mix->tracks[i].artwork);
                break;
            }
        }

        save_custom_home_locked();

        if (app_state.view.list.request.kind == BROWSE_SONG_RADIO &&
            !strncmp(app_state.view.list.request.id, "soundlabmix", 11) && app_state.collection) {
            for (unsigned i = 0; i < app_state.collection_count; ++i) {
                if (!strcmp(app_state.collection[i].id, track_id)) {
                    for (unsigned j = i + 1; j < app_state.collection_count; ++j) {
                        app_state.collection[j - 1] = app_state.collection[j];
                    }

                    --app_state.collection_count;
                    app_state.view.list.total = app_state.collection_count;
                    app_state.view.list.selected = -1;
                    ++app_state.view.list.revision;
                    app_arrange_list_locked();
                    break;
                }
            }
        }
    }

    platform_unlock();

    if (removed) {
        app_wake();
    }

    return removed;
}

bool app_rec_save_playlist(const char *name) {
    Job job = {.action = ACTION_REC_SAVE_PLAYLIST};

    platform_lock();

    if (!app_state.view.authenticated || !app_state.view.rec_preview.ready ||
        !app_state.rec_preview_tracks || app_state.view.rec_preview.count == 0 ||
        app_state.view.rec_preview.saving_playlist) {
        platform_unlock();
        return false;
    }

    for (unsigned i = 0; i < app_state.view.rec_preview.count && job.track_count < SONG_RADIO_LIMIT; ++i) {
        if (spotify_id_valid(app_state.rec_preview_tracks[i].id)) {
            memcpy(job.track_ids[job.track_count++], app_state.rec_preview_tracks[i].id,
                   sizeof(app_state.rec_preview_tracks[i].id));
        }
    }

    if (!job.track_count) {
        platform_unlock();
        return false;
    }

    copy_utf8(job.browse.title, sizeof(job.browse.title), name && name[0] ? name : "Mixtape");
    copy_utf8(job.browse.owner_id, sizeof(job.browse.owner_id), app_state.view.profile.id);
    app_state.view.rec_preview.saving_playlist = true;
    app_state.view.rec_preview.save_notice[0] = 0;
    app_state.view.rec_preview.error[0] = 0;
    platform_unlock();
    app_wake();
    return app_submit(job);
}

static void handle_rec_save_playlist(Spotify *spotify, const Job *job) {
    char user_id[64] = {0};
    copy_utf8(user_id, sizeof(user_id), job->browse.owner_id);

    if (!browse_user_id_valid(user_id)) {
        ProfileInfo profile = {0};

        if (spotify_profile(spotify, &profile) && browse_user_id_valid(profile.id)) {
            copy_utf8(user_id, sizeof(user_id), profile.id);
        }
    }

    char created_id[23] = {0};
    bool ok = spotify_create_playlist(spotify, user_id, job->browse.title, job->track_ids, job->track_count,
                                      created_id);

    platform_lock();

    if (job->session == app_state.view.session_revision) {
        app_state.view.rec_preview.saving_playlist = false;

        if (ok) {
            app_state.view.rec_preview.playlist_permission_required = false;

            if (spotify_id_valid(created_id)) {
                app_record_playlist_used_locked(created_id);

                CatalogItem created_item = {.kind = ITEM_PLAYLIST};
                copy_utf8(created_item.id, sizeof(created_item.id), created_id);
                copy_utf8(created_item.title, sizeof(created_item.title), job->browse.title);
                copy_utf8(created_item.owner_id, sizeof(created_item.owner_id), user_id);
                snprintf(created_item.detail, sizeof(created_item.detail), "%u songs", job->track_count);
                created_item.public_playlist = false;

                bool exists = false;

                for (unsigned i = 0; i < app_state.view.playlists.count; ++i) {
                    if (!strcmp(app_state.playlists[i].id, created_id)) {
                        exists = true;
                        break;
                    }
                }

                if (!exists && app_state.view.playlists.count < PLAYLISTS_LIMIT) {
                    unsigned needed = app_state.view.playlists.count + 1;

                    if (needed > app_state.playlist_capacity) {
                        unsigned cap = needed + 16 < PLAYLISTS_LIMIT ? needed + 16 : PLAYLISTS_LIMIT;
                        CatalogItem *grown = realloc(app_state.playlists, cap * sizeof(*app_state.playlists));

                        if (grown) {
                            app_state.playlists = grown;
                            app_state.playlist_capacity = cap;
                        }
                    }

                    if (app_state.playlists && needed <= app_state.playlist_capacity) {
                        app_state.playlists[app_state.view.playlists.count] = created_item;
                        app_state.view.playlists.count = needed;
                        ++app_state.view.playlists.total;
                        app_sort_playlists_locked(app_state.playlists, needed);
                        ++app_state.view.playlists.revision;
                    }
                }
            }

            copy_utf8(app_state.view.rec_preview.saved_playlist_id,
                      sizeof(app_state.view.rec_preview.saved_playlist_id), created_id);
            copy_utf8(app_state.view.rec_preview.saved_playlist_name,
                      sizeof(app_state.view.rec_preview.saved_playlist_name), job->browse.title);
            copy_utf8(app_state.view.rec_preview.save_notice, sizeof(app_state.view.rec_preview.save_notice),
                      "Saved!");
            copy_utf8(app_state.view.status, sizeof(app_state.view.status),
                      "Saved Mixtape to your Spotify playlists.");
            app_state.view.rec_preview.error[0] = 0;
        } else {
            bool need_scope = spotify->last_status == 403;
            app_state.view.rec_preview.playlist_permission_required = need_scope;
            const char *err = spotify->message[0] ? spotify->message : "Could not save playlist.";
            copy_utf8(app_state.view.rec_preview.error, sizeof(app_state.view.rec_preview.error),
                      need_scope ? "" : err);
            copy_utf8(app_state.view.status, sizeof(app_state.view.status), need_scope ? "" : err);
        }
    }

    platform_unlock();
    app_wake();

    if (ok) {
        app_load_library(spotify, job->session);
    }
}

bool app_rec_generate(const RecEngine *engine) {
    if (!engine) {
        return false;
    }

    RecEngine copy = *engine;
    rec_engine_normalize(&copy);

    platform_lock();

    if (!app_state.view.authenticated) {
        platform_unlock();
        return false;
    }

    unsigned seq = ++app_state.rec_build_seq;
    app_state.view.rec_preview.active = copy;
    app_state.view.rec_preview.loading = true;
    app_state.view.rec_preview.pinned_home = false;
    app_state.view.rec_preview.saved_playlist_id[0] = 0;
    app_state.view.rec_preview.saved_playlist_name[0] = 0;
    app_state.view.rec_preview.save_notice[0] = 0;
    app_state.view.rec_preview.error[0] = 0;
    platform_unlock();
    app_wake();

    Job job = {.action = ACTION_REC_BUILD, .value = seq};
    return app_submit(job);
}

bool app_rec_remove_preview_track(unsigned index) {
    platform_lock();

    if (!app_state.rec_preview_tracks || !app_state.view.rec_preview.ready ||
        index >= app_state.view.rec_preview.count) {
        platform_unlock();
        return false;
    }

    for (unsigned i = index + 1; i < app_state.view.rec_preview.count; ++i) {
        app_state.rec_preview_tracks[i - 1] = app_state.rec_preview_tracks[i];
    }

    --app_state.view.rec_preview.count;
    app_state.view.rec_preview.saved_playlist_id[0] = 0;
    app_state.view.rec_preview.pinned_home = false;
    ++app_state.view.rec_preview.revision;
    platform_unlock();
    app_wake();
    return true;
}

unsigned app_rec_preview_tracks(RecPreviewTrack *out, unsigned limit) {
    if (!out || !limit) {
        return 0;
    }

    platform_lock();
    unsigned count = app_state.rec_preview_tracks ? app_state.view.rec_preview.count : 0;

    if (count > limit) {
        count = limit;
    }

    if (count > 0) {
        memcpy(out, app_state.rec_preview_tracks, count * sizeof(*out));
    }

    platform_unlock();
    return count;
}

static void handle_rec_build(Spotify *spotify, const Job *job) {
    RecEngine engine;
    CatalogItem recent[8];
    unsigned recent_count = 0;
    CatalogItem liked[BROWSE_PAGE_SIZE];
    unsigned liked_count = 0;
    CatalogItem albums[BROWSE_PAGE_SIZE];
    unsigned album_count = 0;
    CatalogItem playlists[BROWSE_PAGE_SIZE];
    unsigned playlist_count = 0;

    platform_lock();
    bool current = job->session == app_state.view.session_revision && job->value == app_state.rec_build_seq;
    engine = app_state.view.rec_preview.active;

    if (current) {
        recent_count = app_state.view.recent_count < 8 ? app_state.view.recent_count : 8;
        memcpy(recent, app_state.view.recent, recent_count * sizeof(*recent));

        liked_count = app_state.view.library[0].count;
        memcpy(liked, app_state.view.library[0].items, liked_count * sizeof(*liked));

        album_count = app_state.view.library[1].count;
        memcpy(albums, app_state.view.library[1].items, album_count * sizeof(*albums));

        playlist_count = app_state.view.library[2].count;
        memcpy(playlists, app_state.view.library[2].items, playlist_count * sizeof(*playlists));
    }

    platform_unlock();

    if (!current) {
        return;
    }

    RecResult *result = calloc(1, sizeof(*result));

    if (!result) {
        platform_lock();

        if (job->session == app_state.view.session_revision && job->value == app_state.rec_build_seq) {
            app_state.view.rec_preview.loading = false;
            snprintf(app_state.view.rec_preview.error, sizeof(app_state.view.rec_preview.error),
                     "Out of memory while building mix.");
        }

        platform_unlock();
        app_wake();
        return;
    }

    bool ok = spotify_build_recommendations(spotify, &engine, recent, recent_count, liked, liked_count,
                                            playlists, playlist_count, albums, album_count, result);

    platform_lock();

    if (job->session == app_state.view.session_revision && job->value == app_state.rec_build_seq) {
        app_state.view.rec_preview.loading = false;
        app_state.view.rec_preview.active = engine;
        ++app_state.view.rec_preview.revision;

        if (ok) {
            RecPreview *preview = &app_state.view.rec_preview;
            unsigned count = result->count < REC_RESULT_LIMIT ? result->count : REC_RESULT_LIMIT;

            if (!app_state.rec_preview_tracks) {
                app_state.rec_preview_tracks = calloc(REC_RESULT_LIMIT, sizeof(*app_state.rec_preview_tracks));
            }

            if (app_state.rec_preview_tracks) {
                preview->count = count;
                preview->candidates_evaluated = result->candidates_evaluated;
                preview->unique_artists = result->unique_artists;
                preview->average_popularity = result->average_popularity;
                preview->ready = true;
                preview->error[0] = 0;

                for (unsigned i = 0; i < count; ++i) {
                    const CatalogItem *src = &result->tracks[i];
                    RecPreviewTrack *dst = &app_state.rec_preview_tracks[i];
                    memset(dst, 0, sizeof(*dst));
                    copy_utf8(dst->id, sizeof(dst->id), src->id);
                    copy_utf8(dst->title, sizeof(dst->title), src->title);
                    copy_utf8(dst->detail, sizeof(dst->detail), src->detail);
                    copy_utf8(dst->artwork, sizeof(dst->artwork), src->artwork);
                    dst->duration_ms = src->duration_ms;
                    dst->playable = src->playable;
                    dst->explicit_content = src->explicit_content;
                    dst->liked = src->liked || app_song_liked(src->id);
                }
            } else {
                preview->ready = false;
                preview->count = 0;
                copy_utf8(preview->error, sizeof(preview->error), "Out of memory while storing mix.");
            }
        } else {
            app_state.view.rec_preview.ready = false;
            app_state.view.rec_preview.count = 0;
            copy_utf8(app_state.view.rec_preview.error, sizeof(app_state.view.rec_preview.error),
                      spotify->message[0] ? spotify->message : "Could not generate mix.");
        }
    }

    platform_unlock();
    free(result);
    app_wake();
}

unsigned app_rec_seed_items(RecSeedItem *out, unsigned limit) {
    if (!out || !limit) {
        return 0;
    }

    platform_lock();
    unsigned count = app_state.rec_seed_items ? app_state.view.rec_seed_browser.count : 0;

    if (count > limit) {
        count = limit;
    }

    if (count > 0) {
        memcpy(out, app_state.rec_seed_items, count * sizeof(*out));
    }

    platform_unlock();
    return count;
}

static bool submit_seed_request(Job job) {
    if (app_submit(job)) {
        return true;
    }

    platform_lock();

    if (job.session == app_state.view.session_revision && job.value == app_state.rec_seed_seq) {
        RecSeedBrowser *browser = &app_state.view.rec_seed_browser;
        browser->loading = false;
        browser->count = 0;
        ++browser->revision;
        copy_utf8(browser->error, sizeof(browser->error), "Couldn’t load songs. Try again.");
    }

    platform_unlock();
    app_wake();
    return false;
}

bool app_rec_seed_search(const char *query, SearchFilter filter) {
    Job job = {.action = ACTION_REC_SEED_SEARCH, .browse = {.kind = BROWSE_SEARCH, .filter = filter}};

    if (!query || !query[0]) {
        platform_lock();
        ++app_state.rec_seed_seq;
        app_state.view.rec_seed_browser.loading = false;
        app_state.view.rec_seed_browser.drilled = false;
        app_state.view.rec_seed_browser.filter = filter;
        app_state.view.rec_seed_browser.count = 0;
        app_state.view.rec_seed_browser.container_title[0] = 0;
        app_state.view.rec_seed_browser.container_id[0] = 0;
        app_state.view.rec_seed_browser.error[0] = 0;
        ++app_state.view.rec_seed_browser.revision;
        platform_unlock();
        app_wake();
        return true;
    }

    copy_utf8(job.browse.query, sizeof(job.browse.query), query);

    platform_lock();

    if (!app_state.view.authenticated) {
        platform_unlock();
        return false;
    }

    job.session = app_state.view.session_revision;
    job.value = ++app_state.rec_seed_seq;
    app_state.view.rec_seed_browser.loading = true;
    app_state.view.rec_seed_browser.drilled = false;
    app_state.view.rec_seed_browser.filter = filter;
    app_state.view.rec_seed_browser.error[0] = 0;
    platform_unlock();
    app_wake();
    return submit_seed_request(job);
}

bool app_rec_seed_open(const RecSeedItem *container) {
    if (!container || !spotify_id_valid(container->id) ||
        (container->kind != ITEM_PLAYLIST && container->kind != ITEM_ALBUM)) {
        return false;
    }

    Job job = {.action = ACTION_REC_SEED_OPEN};
    job.browse.kind = container->kind == ITEM_PLAYLIST ? BROWSE_PLAYLIST_TRACKS : BROWSE_ALBUM_TRACKS;
    copy_utf8(job.browse.id, sizeof(job.browse.id), container->id);
    copy_utf8(job.browse.title, sizeof(job.browse.title), container->title);
    copy_utf8(job.browse.artwork, sizeof(job.browse.artwork), container->artwork);

    platform_lock();

    if (!app_state.view.authenticated) {
        platform_unlock();
        return false;
    }

    job.session = app_state.view.session_revision;
    job.value = ++app_state.rec_seed_seq;
    app_state.view.rec_seed_browser.loading = true;
    app_state.view.rec_seed_browser.drilled = true;
    copy_utf8(app_state.view.rec_seed_browser.container_title,
              sizeof(app_state.view.rec_seed_browser.container_title), container->title);
    copy_utf8(app_state.view.rec_seed_browser.container_id,
              sizeof(app_state.view.rec_seed_browser.container_id), container->id);
    app_state.view.rec_seed_browser.error[0] = 0;
    platform_unlock();
    app_wake();
    return submit_seed_request(job);
}

static void store_rec_seed_item(RecSeedItem *dst, const CatalogItem *src, const char *fallback_art) {
    memset(dst, 0, sizeof(*dst));
    dst->kind = src->kind;
    copy_utf8(dst->id, sizeof(dst->id), src->id);
    copy_utf8(dst->title, sizeof(dst->title), src->title);
    copy_utf8(dst->detail, sizeof(dst->detail), src->detail);
    copy_utf8(dst->artwork, sizeof(dst->artwork), src->artwork[0] ? src->artwork : fallback_art);
    copy_utf8(dst->release_date, sizeof(dst->release_date), src->release_date);
    dst->duration_ms = src->duration_ms;
    dst->playable = src->playable;
}

static void handle_rec_seed_search(Spotify *spotify, const Job *job) {
    BrowsePage page;
    bool ok = spotify_browse(spotify, &job->browse, &page);

    platform_lock();

    if (job->session == app_state.view.session_revision && job->value == app_state.rec_seed_seq) {
        RecSeedBrowser *browser = &app_state.view.rec_seed_browser;
        browser->loading = false;
        browser->drilled = false;
        ++browser->revision;

        if (ok) {
            if (!app_state.rec_seed_items) {
                app_state.rec_seed_items = calloc(REC_SEED_RESULTS_LIMIT, sizeof(*app_state.rec_seed_items));
            }

            unsigned count = 0;

            if (app_state.rec_seed_items) {
                for (unsigned i = 0; i < page.count && count < REC_SEED_RESULTS_LIMIT; ++i) {
                    if (spotify_id_valid(page.items[i].id)) {
                        store_rec_seed_item(&app_state.rec_seed_items[count++], &page.items[i], "");
                    }
                }
            }

            browser->count = count;
            browser->error[0] = 0;
        } else {
            browser->count = 0;
            copy_utf8(browser->error, sizeof(browser->error),
                      spotify->message[0] ? spotify->message : "Search failed.");
        }
    }

    platform_unlock();
    app_wake();
}

static void handle_rec_seed_open(Spotify *spotify, const Job *job) {
    CatalogItem *items = calloc(REC_SEED_RESULTS_LIMIT, sizeof(*items));
    unsigned fetched = 0;
    bool ok = false;

    if (items) {
        if (job->browse.kind == BROWSE_PLAYLIST_TRACKS) {
            TrackPage *tpage = calloc(1, sizeof(*tpage));

            if (tpage && spotify_tracks_page(spotify, &job->browse, tpage)) {
                ok = true;

                for (unsigned i = 0; i < tpage->count && fetched < REC_SEED_RESULTS_LIMIT; ++i) {
                    if (spotify_id_valid(tpage->items[i].id)) {
                        items[fetched++] = tpage->items[i];
                    }
                }
            }

            free(tpage);
        } else {
            BrowseRequest req = job->browse;

            for (unsigned p = 0; p < 3 && fetched < REC_SEED_RESULTS_LIMIT; ++p) {
                BrowsePage page;

                if (!spotify_browse(spotify, &req, &page)) {
                    break;
                }

                ok = true;

                for (unsigned i = 0; i < page.count && fetched < REC_SEED_RESULTS_LIMIT; ++i) {
                    if (spotify_id_valid(page.items[i].id)) {
                        items[fetched++] = page.items[i];
                    }
                }

                if (!page.has_next || !page.limit) {
                    break;
                }

                req.offset = page.offset + page.limit;
            }
        }
    }

    platform_lock();

    if (job->session == app_state.view.session_revision && job->value == app_state.rec_seed_seq) {
        RecSeedBrowser *browser = &app_state.view.rec_seed_browser;
        browser->loading = false;
        browser->drilled = true;
        ++browser->revision;

        if (ok) {
            if (!app_state.rec_seed_items) {
                app_state.rec_seed_items = calloc(REC_SEED_RESULTS_LIMIT, sizeof(*app_state.rec_seed_items));
            }

            unsigned count = 0;

            if (app_state.rec_seed_items) {
                for (unsigned i = 0; i < fetched && count < REC_SEED_RESULTS_LIMIT; ++i) {
                    store_rec_seed_item(&app_state.rec_seed_items[count++], &items[i], job->browse.artwork);
                }
            }

            browser->count = count;
            browser->error[0] = 0;
        } else {
            browser->count = 0;
            copy_utf8(browser->error, sizeof(browser->error),
                      spotify->message[0] ? spotify->message : "Could not load tracks.");
        }
    }

    platform_unlock();
    free(items);
    app_wake();
}

static void invalidate_playlist_caches_locked(const char *playlist_id) {
    BrowseRequest pls = {.kind = BROWSE_PLAYLISTS};
    BrowseRequest prof = {.kind = BROWSE_PROFILE_PLAYLISTS};
    browse_cache_invalidate(&app_state.browse_cache, &pls);
    browse_cache_invalidate(&app_state.browse_cache, &prof);

    if (playlist_id && playlist_id[0]) {
        BrowseRequest pl_tracks = {.kind = BROWSE_PLAYLIST_TRACKS};
        copy_utf8(pl_tracks.id, sizeof(pl_tracks.id), playlist_id);
        browse_cache_invalidate(&app_state.browse_cache, &pl_tracks);

        for (unsigned i = 0; i < TRACK_CACHE_SLOTS; ++i) {
            if (!strcmp(app_state.track_cache[i].id, playlist_id)) {
                free(app_state.track_cache[i].items);
                memset(&app_state.track_cache[i], 0, sizeof(app_state.track_cache[i]));
            }
        }
    }
}

static void refresh_playlist_views(Spotify *spotify, unsigned session, const char *playlist_id) {
    BrowseRequest reopen = {0};
    bool should_reopen = false;

    platform_lock();

    if (session == app_state.view.session_revision) {
        invalidate_playlist_caches_locked(playlist_id);
        BrowseKind kind = app_state.view.list.request.kind;

        if (kind == BROWSE_PLAYLISTS || kind == BROWSE_PROFILE_PLAYLISTS ||
            (kind == BROWSE_PLAYLIST_TRACKS && playlist_id &&
             !strcmp(app_state.view.list.request.id, playlist_id))) {
            reopen = app_state.view.list.request;
            reopen.offset = 0;
            should_reopen = true;
        }
    }

    platform_unlock();

    app_load_library(spotify, session);

    if (should_reopen) {
        Job refresh = {.action = ACTION_REFRESH, .browse = reopen};
        app_submit(refresh);
    }
}

bool app_playlist_update(const char *playlist_id, const char *name, int make_public) {
    if (!spotify_id_valid(playlist_id) || ((!name || !name[0]) && make_public < 0)) {
        return false;
    }

    Job job = {.action = ACTION_PLAYLIST_UPDATE};
    copy_utf8(job.browse.id, sizeof(job.browse.id), playlist_id);

    if (name && name[0]) {
        copy_utf8(job.browse.title, sizeof(job.browse.title), name);
    }

    job.value = make_public < 0 ? 2u : (make_public ? 1u : 0u);

    platform_lock();

    if (!app_state.view.authenticated) {
        platform_unlock();
        return false;
    }

    if (app_state.view.list.request.kind == BROWSE_PLAYLIST_TRACKS &&
        !strcmp(app_state.view.list.request.id, playlist_id)) {
        if (name && name[0]) {
            copy_utf8(app_state.view.list.request.title, sizeof(app_state.view.list.request.title), name);
        }

        if (make_public >= 0) {
            app_state.view.list.playlist_public = make_public != 0;
        }
    }

    if (app_state.playlists) {
        for (unsigned i = 0; i < app_state.view.playlists.count; ++i) {
            if (!strcmp(app_state.playlists[i].id, playlist_id)) {
                if (name && name[0]) {
                    copy_utf8(app_state.playlists[i].title, sizeof(app_state.playlists[i].title), name);
                }

                if (make_public >= 0) {
                    app_state.playlists[i].public_playlist = make_public != 0;
                }

                ++app_state.view.playlists.revision;
                break;
            }
        }
    }

    BrowsePage *lib_pl = &app_state.view.library[2];

    for (unsigned i = 0; i < lib_pl->count; ++i) {
        if (!strcmp(lib_pl->items[i].id, playlist_id)) {
            if (name && name[0]) {
                copy_utf8(lib_pl->items[i].title, sizeof(lib_pl->items[i].title), name);
            }

            if (make_public >= 0) {
                lib_pl->items[i].public_playlist = make_public != 0;
            }

            break;
        }
    }

    invalidate_playlist_caches_locked(playlist_id);
    platform_unlock();
    app_wake();
    return app_submit(job);
}

bool app_playlist_remove(const char *playlist_id) {
    if (!spotify_id_valid(playlist_id)) {
        return false;
    }

    Job job = {.action = ACTION_PLAYLIST_REMOVE};
    copy_utf8(job.browse.id, sizeof(job.browse.id), playlist_id);

    platform_lock();

    if (!app_state.view.authenticated) {
        platform_unlock();
        return false;
    }

    if (app_state.playlists) {
        for (unsigned i = 0; i < app_state.view.playlists.count; ++i) {
            if (!strcmp(app_state.playlists[i].id, playlist_id)) {
                for (unsigned j = i + 1; j < app_state.view.playlists.count; ++j) {
                    app_state.playlists[j - 1] = app_state.playlists[j];
                }

                --app_state.view.playlists.count;
                ++app_state.view.playlists.revision;
                break;
            }
        }
    }

    BrowsePage *lib_pl = &app_state.view.library[2];

    for (unsigned i = 0; i < lib_pl->count; ++i) {
        if (!strcmp(lib_pl->items[i].id, playlist_id)) {
            for (unsigned j = i + 1; j < lib_pl->count; ++j) {
                lib_pl->items[j - 1] = lib_pl->items[j];
            }

            --lib_pl->count;
            break;
        }
    }

    invalidate_playlist_caches_locked(playlist_id);
    platform_unlock();
    app_wake();
    return app_submit(job);
}

void app_finish_playlist_add(const Job *job, const char *error) {
    platform_lock();
    View *view = &app_state.view;
    PlaylistAddition *addition = &view->additions[job->value % PLAYLIST_ADD_HISTORY];

    if (job->session == view->session_revision && addition->revision == job->value &&
        addition->state == SONG_ADD_PENDING) {
        addition->state = error ? SONG_ADD_FAILED : SONG_ADD_DONE;
        copy_utf8(view->status, sizeof(view->status), error ? error : "Added song to playlist.");
    }

    platform_unlock();
    app_wake();
}

bool app_playlist_add_track(const char *playlist_id, const char *track_id) {
    if (!spotify_id_valid(playlist_id) || !spotify_id_valid(track_id)) {
        return false;
    }

    Job job = {.action = ACTION_PLAYLIST_ADD_TRACK};
    copy_utf8(job.browse.id, sizeof(job.browse.id), playlist_id);
    copy_utf8(job.item.id, sizeof(job.item.id), track_id);

    platform_lock();
    View *view = &app_state.view;

    if (!view->authenticated) {
        platform_unlock();
        return false;
    }

    for (unsigned i = 0; i < PLAYLIST_ADD_HISTORY; ++i) {
        const PlaylistAddition *previous = &view->additions[i];

        if (previous->state == SONG_ADD_PENDING && !strcmp(previous->playlist_id, playlist_id) &&
            !strcmp(previous->track_id, track_id)) {
            platform_unlock();
            return false;
        }
    }

    job.session = view->session_revision;
    PlaylistAddition *addition = &view->additions[(view->addition_revision + 1) % PLAYLIST_ADD_HISTORY];

    if (addition->state == SONG_ADD_PENDING) {
        platform_unlock();
        return false;
    }

    job.value = ++view->addition_revision;
    addition->revision = job.value;
    addition->state = SONG_ADD_PENDING;
    copy_utf8(addition->playlist_id, sizeof(addition->playlist_id), playlist_id);
    copy_utf8(addition->track_id, sizeof(addition->track_id), track_id);
    platform_unlock();

    if (!app_submit(job)) {
        app_finish_playlist_add(&job, "Couldn’t add the song. Try again.");
        return false;
    }

    app_wake();
    return true;
}

bool app_playlist_remove_track(const char *playlist_id, const char *track_id) {
    if (!spotify_id_valid(playlist_id) || !spotify_id_valid(track_id)) {
        return false;
    }

    Job job = {.action = ACTION_PLAYLIST_REMOVE_TRACK};
    copy_utf8(job.browse.id, sizeof(job.browse.id), playlist_id);
    copy_utf8(job.item.id, sizeof(job.item.id), track_id);

    platform_lock();

    if (!app_state.view.authenticated) {
        platform_unlock();
        return false;
    }

    platform_unlock();
    return app_submit(job);
}

static void handle_playlist_update(Spotify *spotify, const Job *job) {
    int make_public = job->value == 2u ? -1 : (int)job->value;
    bool ok = spotify_update_playlist(spotify, job->browse.id, job->browse.title, make_public);

    platform_lock();

    if (job->session == app_state.view.session_revision) {
        if (ok) {
            if (make_public == 0) {
                copy_utf8(app_state.view.status, sizeof(app_state.view.status),
                          "Playlist set to private (hidden from profile).");
            } else if (make_public == 1) {
                copy_utf8(app_state.view.status, sizeof(app_state.view.status), "Playlist set to public.");
            } else {
                copy_utf8(app_state.view.status, sizeof(app_state.view.status), "Playlist updated.");
            }
        } else {
            copy_utf8(app_state.view.status, sizeof(app_state.view.status),
                      spotify->message[0] ? spotify->message : "Could not update playlist.");
        }
    }

    platform_unlock();
    app_wake();

    if (ok) {
        refresh_playlist_views(spotify, job->session, job->browse.id);
    }
}

static void handle_playlist_remove(Spotify *spotify, const Job *job) {
    bool ok = spotify_unfollow_playlist(spotify, job->browse.id);

    platform_lock();

    if (job->session == app_state.view.session_revision) {
        if (ok) {
            copy_utf8(app_state.view.status, sizeof(app_state.view.status), "Removed playlist from library.");
        } else {
            copy_utf8(app_state.view.status, sizeof(app_state.view.status),
                      spotify->message[0] ? spotify->message : "Could not remove playlist.");
        }
    }

    platform_unlock();
    app_wake();

    if (ok) {
        refresh_playlist_views(spotify, job->session, job->browse.id);
    }
}

static void handle_playlist_add_track(Spotify *spotify, const Job *job) {
    bool ok = spotify_add_playlist_track(spotify, job->browse.id, job->item.id);
    const char *error = spotify->message[0] ? spotify->message : "Could not add song to playlist.";
    app_finish_playlist_add(job, ok ? NULL : error);

    if (ok) {
        refresh_playlist_views(spotify, job->session, job->browse.id);
    }
}

static void handle_playlist_remove_track(Spotify *spotify, const Job *job) {
    bool ok = spotify_remove_playlist_track(spotify, job->browse.id, job->item.id);

    platform_lock();

    if (job->session == app_state.view.session_revision) {
        if (ok) {
            if (app_state.view.list.request.kind == BROWSE_PLAYLIST_TRACKS &&
                !strcmp(app_state.view.list.request.id, job->browse.id) && app_state.collection) {
                for (unsigned i = 0; i < app_state.collection_count; ++i) {
                    if (!strcmp(app_state.collection[i].id, job->item.id)) {
                        for (unsigned j = i + 1; j < app_state.collection_count; ++j) {
                            app_state.collection[j - 1] = app_state.collection[j];
                        }

                        --app_state.collection_count;

                        if (app_state.view.list.total > 0) {
                            --app_state.view.list.total;
                        }

                        app_arrange_list_locked();
                        break;
                    }
                }
            }

            copy_utf8(app_state.view.status, sizeof(app_state.view.status), "Removed song from playlist.");
        } else {
            copy_utf8(app_state.view.status, sizeof(app_state.view.status),
                      spotify->message[0] ? spotify->message : "Could not remove song from playlist.");
        }
    }

    platform_unlock();
    app_wake();

    if (ok) {
        refresh_playlist_views(spotify, job->session, job->browse.id);
    }
}

void app_run_content(Spotify *spotify, const Job *job) {
    if (job->action == ACTION_LIKES) {
        handle_likes(spotify, job);
        return;
    }

    if (job->action == ACTION_TOGGLE_LIKE) {
        handle_toggle_like(spotify, job);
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
        handle_home(spotify, job);
        return;
    }

    if (job->action == ACTION_REC_BUILD) {
        handle_rec_build(spotify, job);
        return;
    }

    if (job->action == ACTION_REC_SEED_SEARCH) {
        handle_rec_seed_search(spotify, job);
        return;
    }

    if (job->action == ACTION_REC_SEED_OPEN) {
        handle_rec_seed_open(spotify, job);
        return;
    }

    if (job->action == ACTION_REC_SAVE_PLAYLIST) {
        handle_rec_save_playlist(spotify, job);
        return;
    }

    if (job->action == ACTION_PLAYLIST_UPDATE) {
        handle_playlist_update(spotify, job);
        return;
    }

    if (job->action == ACTION_PLAYLIST_REMOVE) {
        handle_playlist_remove(spotify, job);
        return;
    }

    if (job->action == ACTION_PLAYLIST_ADD_TRACK) {
        handle_playlist_add_track(spotify, job);
        return;
    }

    if (job->action == ACTION_PLAYLIST_REMOVE_TRACK) {
        handle_playlist_remove_track(spotify, job);
        return;
    }

    if (job->action == ACTION_QUEUE_PANEL) {
        Queue queue;
        bool ok = spotify_queue(spotify, &queue);
        platform_lock();

        if (ok && job->session == app_state.view.session_revision &&
            !(app_state.restored_pending && queue.count == 0 && app_state.view.queue.count > 0)) {
            app_state.view.queue = queue;
            app_save_playback_locked(false);
        }

        platform_unlock();
        return;
    }

    if (job->action == ACTION_LIBRARY) {
        handle_library(spotify, job);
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
        handle_browse(spotify, job);
    }
}
