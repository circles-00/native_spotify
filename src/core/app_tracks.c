#include "app_content_internal.h"
#include "cache_ttl.h"
#include "playlist_track_cache.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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

static void track_cache_store(const char *id, const char *snapshot, int64_t saved_at) {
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
    *entry = (TrackCacheEntry){
        .items = items, .count = count, .used = ++app_state.track_cache_clock, .saved_at = saved_at};
    copy_utf8(entry->id, sizeof(entry->id), id);
    copy_utf8(entry->snapshot, sizeof(entry->snapshot), snapshot);
}

bool content_show_cached_tracks(const BrowseRequest *request) {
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
    bool stored = content_store_collection(request, meta, items, false);
    free(meta);
    return stored;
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

static bool browse_current_locked(const Job *job) {
    return job->session == app_state.view.session_revision && job->browse_seq == app_state.browse_seq;
}

static void finish_browse_locked(bool ok, const char *error) {
    app_state.view.list.loading = false;

    if (!ok) {
        snprintf(app_state.view.status, sizeof(app_state.view.status), "%s", error);
    }
}

// NOTE: Playlists opened from shares or friend activity arrive without a cover.
static void publish_playlist_artwork(const Job *job, const char *artwork) {
    platform_lock();

    ListView *list = &app_state.view.list;
    bool missing = browse_current_locked(job) && !list->request.artwork[0];

    if (missing) {
        copy_utf8(list->request.artwork, sizeof(list->request.artwork), artwork);
        ++list->revision;
    }

    platform_unlock();

    if (missing) {
        app_wake();
    }
}

// A copy of the shown songs, written to disk once the view lock is released.
typedef struct {
    CatalogItem *items;
    unsigned count;
} SongsCopy;

static SongsCopy copy_collection_locked(void) {
    SongsCopy copy = {0};
    unsigned count = app_state.collection_count;

    if (!count || count > PLAYLIST_TRACK_CACHE_ITEM_LIMIT) {
        return copy;
    }

    copy.items = malloc(count * sizeof(*copy.items));

    if (copy.items) {
        memcpy(copy.items, app_state.collection, count * sizeof(*copy.items));
        copy.count = count;
    }

    return copy;
}

static void save_songs(const char *account, const char *id, const char *snapshot, int64_t saved_at,
                       SongsCopy *copy) {
    if (copy->items) {
        playlist_track_cache_save(account, id, snapshot, saved_at, copy->items, copy->count);
    }

    free(copy->items);
    *copy = (SongsCopy){0};
}

// NOTE: A playlist not opened yet in this run may still be on disk from an earlier one.
static bool show_saved_songs(const Job *job, const BrowseRequest *request, const char *account,
                             char snapshot[128], int64_t *saved_at) {
    PlaylistTrackCache saved;

    if (!playlist_track_cache_load(account, request->id, &saved)) {
        return false;
    }

    BrowsePage *meta = calloc(1, sizeof(*meta));
    bool shown = false;

    platform_lock();

    if (meta && browse_current_locked(job)) {
        meta->count = saved.count;
        meta->limit = saved.count;
        meta->total = saved.count;
        shown = content_store_collection(request, meta, saved.items, false);
    }

    if (shown) {
        track_cache_store(request->id, saved.snapshot, saved.saved_at);
        copy_utf8(snapshot, 128, saved.snapshot);
        *saved_at = saved.saved_at;
    }

    platform_unlock();
    free(meta);
    free(saved.items);

    if (shown) {
        app_wake();
    }

    return shown;
}

static void finish_cached_locked(const Job *job) {
    if (browse_current_locked(job)) {
        app_state.view.list.loading = false;
    }
}

static void handle_tracks(Spotify *spotify, const Job *job) {
    platform_lock();

    if (!browse_current_locked(job)) {
        platform_unlock();
        return;
    }

    BrowseRequest request = job->browse;
    bool append = job->action == ACTION_MORE;
    bool validate = job->action == ACTION_BROWSE && job->value == 1;
    bool playlist = request.kind == BROWSE_PLAYLIST_TRACKS;
    bool opening = playlist && job->action == ACTION_BROWSE;
    request.offset = append ? job->browse.offset : 0;
    const TrackCacheEntry *entry = playlist && validate ? track_cache_find(request.id) : NULL;
    char cached_snapshot[128] = {0};
    int64_t cached_at = 0;

    if (entry) {
        copy_utf8(cached_snapshot, sizeof(cached_snapshot), entry->snapshot);
        cached_at = entry->saved_at;
    }

    char snapshot[128] = {0};

    if (playlist && append) {
        copy_utf8(snapshot, sizeof(snapshot), app_state.loading_snapshot);
    }

    char account[sizeof(app_state.view.profile.id)];
    copy_utf8(account, sizeof(account), app_state.view.profile.loaded ? app_state.view.profile.id : "");
    platform_unlock();

    if (opening && !entry && show_saved_songs(job, &request, account, cached_snapshot, &cached_at)) {
        validate = true;
    }

    int64_t now = (int64_t)time(NULL);

    // NOTE: Songs Spotify confirmed within the cache TTL are shown without asking it again.
    if (validate && playlist && content_cache_fresh(cached_at, now)) {
        platform_lock();
        finish_cached_locked(job);
        platform_unlock();
        app_wake();
        return;
    }

    char artwork[ARTWORK_URL_CAPACITY] = {0};
    bool wants_artwork = playlist && !append && !request.artwork[0];

    if (playlist && !append) {
        spotify_playlist_snapshot(spotify, request.id, snapshot, sizeof(snapshot),
                                  wants_artwork ? artwork : NULL);
    }

    if (artwork[0]) {
        copy_utf8(request.artwork, sizeof(request.artwork), artwork);
        publish_playlist_artwork(job, artwork);
    }

    // NOTE: An unchanged playlist counts as confirmed again, for another TTL.
    if (validate && playlist && snapshot[0] && !strcmp(snapshot, cached_snapshot)) {
        SongsCopy copy = {0};
        platform_lock();

        if (browse_current_locked(job)) {
            app_state.view.list.loading = false;

            TrackCacheEntry *found = track_cache_find(request.id);

            if (found) {
                found->saved_at = now;
            }

            copy = copy_collection_locked();
        }

        platform_unlock();
        save_songs(account, request.id, snapshot, now, &copy);
        app_wake();
        return;
    }

    TrackPage *page = malloc(sizeof(*page));
    bool ok = page && spotify_tracks_page(spotify, &request, page);
    bool consistent = false;

    if (ok && playlist && !page->has_next && snapshot[0]) {
        char final_snapshot[128];
        consistent =
            spotify_playlist_snapshot(spotify, request.id, final_snapshot, sizeof(final_snapshot), NULL) &&
            !strcmp(snapshot, final_snapshot);
    }

    SongsCopy saved = {0};
    platform_lock();
    bool current = browse_current_locked(job);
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
            stored = content_store_collection(&request, meta, page->items, append);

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
            track_cache_store(request.id, snapshot, now);
            saved = copy_collection_locked();
        }

        ok = stored;
        snprintf(spotify->message, sizeof(spotify->message), "%s",
                 stored ? "" : "Could not store playlist tracks.");
        app_state.view.status[0] = 0;
    }

    if (current) {
        finish_browse_locked(ok, page ? spotify->message : "Could not allocate playlist tracks.");
    }

    platform_unlock();
    free(page);
    save_songs(account, request.id, snapshot, now, &saved);

    if (more) {
        app_load_more();
    } else {
        platform_trim_memory();
    }

    app_wake();
}

void content_handle_browse(Spotify *spotify, const Job *job) {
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
                              browse_current_locked(job) && app_state.view.playlists.loaded &&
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
        bool known = false;

        if (!other_user) {
            platform_lock();
            known = app_state.view.profile.loaded && app_state.view.profile.id[0];

            if (known) {
                profile = app_state.view.profile;
            }

            platform_unlock();
        } else {
            known = app_profile_social_profile(request.query, &profile);
        }

        if (other_user && !known && friends_available() && bridge_built() && bridge_has_login() &&
            !app_profile_social_backed_off(request.query)) {
            BridgeProfileCounts bridge = {0};
            char bridge_error[160] = {0};

            if (bridge_profile_counts(request.query, &bridge, bridge_error, sizeof(bridge_error))) {
                profile = (ProfileInfo){.loaded = true};
                copy_utf8(profile.id, sizeof(profile.id), bridge.id[0] ? bridge.id : request.query);
                copy_utf8(profile.name, sizeof(profile.name), bridge.name[0] ? bridge.name : profile.id);
                copy_utf8(profile.artwork, sizeof(profile.artwork), bridge.image);
                known = true;
                app_profile_social_seed_for_session(request.query, &profile, &bridge, job->session);
            }
        }

        bool header_known = false;

        if (known) {
            header_known = true;
        } else if (spotify_user_profile(spotify, other_user ? request.query : NULL, &profile)) {
            header_known = true;
        }

        // NOTE: The profile header is cosmetic; a failed Web API lookup must not block bridge playlists.
        if (!header_known && other_user) {
            copy_utf8(request.owner_id, sizeof(request.owner_id), request.query);
        }

        if (header_known) {
            copy_utf8(request.owner_id, sizeof(request.owner_id), profile.id);

            platform_lock();

            if (browse_current_locked(job)) {
                if (other_user) {
                    copy_utf8(app_state.view.viewed_profile.id, sizeof(app_state.view.viewed_profile.id),
                              request.query);
                    copy_utf8(app_state.view.viewed_profile.name, sizeof(app_state.view.viewed_profile.name),
                              profile.name);
                    copy_utf8(app_state.view.viewed_profile.artwork,
                              sizeof(app_state.view.viewed_profile.artwork), profile.artwork);
                } else if (!known) {
                    app_state.view.profile = profile;
                }
            }

            platform_unlock();

            if (!known || other_user) {
                app_wake();
            }
        }

        app_profile_social_request_for_session(other_user ? request.query : profile.id, job->session);
    }

    BrowsePage page;
    bool is_radio = request.kind == BROWSE_SONG_RADIO;
    SongRadio *radio = is_radio ? malloc(sizeof(*radio)) : NULL;
    bool ok = is_radio
                  ? radio && spotify_song_radio(spotify, &job->item, radio)
                  : content_fetch_page(spotify, &request, &page, job->action == ACTION_REFRESH, job->session);

    platform_lock();

    bool current = browse_current_locked(job);

    if (ok && current) {
        if (is_radio) {
            if (!app_collection_store_radio(&request, radio)) {
                snprintf(spotify->message, sizeof(spotify->message), "Could not load the radio playlist.");
                ok = false;
            }
        } else {
            if (request.kind == BROWSE_PROFILE_PLAYLISTS) {
                content_keep_known_artwork_locked(page.items, page.count);
            }

            app_collection_store(&request, &page, append);
            app_store_library(&request, &page);
        }

        if (ok) {
            snprintf(app_state.view.status, sizeof(app_state.view.status), "%s",
                     is_radio && radio->count == 1 ? spotify->message : "");
        }
    }

    if (current) {
        finish_browse_locked(ok,
                             is_radio && !radio ? "Could not load the radio playlist." : spotify->message);
    }

    bool load_rest = ok && current && content_list_arranged() && app_state.view.list.more;
    platform_unlock();
    free(radio);

    if (load_rest) {
        app_load_more();
    }
}
