#include "app_content_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool app_begin_browse(Job job) {
    BrowsePage page;
    char profile_social_user[64] = {0};
    platform_lock();

    if (job.browse.kind == BROWSE_PROFILE_PLAYLISTS) {
        bool keep_header = job.browse.query[0] && !strcmp(app_state.view.viewed_profile.id, job.browse.query);

        if (!keep_header) {
            memset(&app_state.view.viewed_profile, 0, sizeof(app_state.view.viewed_profile));
        }

        if (!job.browse.query[0] && app_state.view.profile.loaded) {
            copy_utf8(job.browse.owner_id, sizeof(job.browse.owner_id), app_state.view.profile.id);
        } else if (job.browse.query[0]) {
            ProfileInfo cached = {0};

            if (app_profile_social_profile_locked(job.browse.query, &cached) ||
                app_profile_person_profile_locked(job.browse.query, &cached)) {
                copy_utf8(app_state.view.viewed_profile.id, sizeof(app_state.view.viewed_profile.id),
                          job.browse.query);
                copy_utf8(app_state.view.viewed_profile.name, sizeof(app_state.view.viewed_profile.name),
                          cached.name);
                copy_utf8(app_state.view.viewed_profile.artwork,
                          sizeof(app_state.view.viewed_profile.artwork), cached.artwork);
                copy_utf8(job.browse.owner_id, sizeof(job.browse.owner_id), cached.id);
            } else if (keep_header && app_state.view.viewed_profile.id[0]) {
                copy_utf8(job.browse.owner_id, sizeof(job.browse.owner_id), app_state.view.viewed_profile.id);
            }
        }

        const char *social = job.browse.query[0] ? job.browse.query : job.browse.owner_id;

        if (browse_user_id_valid(social)) {
            copy_utf8(profile_social_user, sizeof(profile_social_user), social);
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
    app_state.view.list_owner[0] = 0;

    const CatalogItem *source =
        job.item.kind == ITEM_PLAYLIST && !strcmp(job.item.id, job.browse.id) ? &job.item : NULL;

    if (job.browse.kind == BROWSE_PLAYLIST_TRACKS && app_state.playlists) {
        for (unsigned i = 0; i < app_state.view.playlists.count; ++i) {
            if (!strcmp(app_state.playlists[i].id, job.browse.id)) {
                app_state.view.list.playlist_public = app_state.playlists[i].public_playlist;

                if (!job.browse.artwork[0]) {
                    copy_utf8(job.browse.artwork, sizeof(job.browse.artwork), app_state.playlists[i].artwork);
                }

                if (!source || !source->owner_id[0]) {
                    source = &app_state.playlists[i];
                }

                break;
            }
        }
    }

    if (job.browse.kind == BROWSE_PLAYLIST_TRACKS && source) {
        const ProfileInfo *me = &app_state.view.profile;
        browse_playlist_owner(source->owner_id, source->detail, me->loaded ? me->id : "", me->name,
                              app_state.view.list_owner, sizeof(app_state.view.list_owner));
    }

    app_state.view.list.request = job.browse;

    if (job.browse.kind == BROWSE_SONG_RADIO) {
        app_state.radio_seed = job.item;
    }

    app_state.viewport_first = 0;
    app_state.view.search_artist_count = 0;
    app_state.view.search_top_loaded = false;
    app_state.view.search_album_count = 0;
    app_state.view.search_playlist_count = 0;
    app_state.view.status[0] = 0;
    bool details = job.browse.kind == BROWSE_ALBUM_TRACKS || job.browse.kind == BROWSE_ARTIST_ALBUMS;
    ItemKind detail_kind = job.browse.kind == BROWSE_ARTIST_ALBUMS ? ITEM_ARTIST : ITEM_ALBUM;
    const CollectionInfo *shown = &app_state.view.details;

    // NOTE: Reopening the page already shown (a discography filter, going back) keeps its header,
    // so the avatar and its numbers do not blank out while the details load again.
    bool same_item =
        details && shown->loaded && shown->item.kind == detail_kind && !strcmp(shown->item.id, job.browse.id);

    if (!same_item) {
        app_state.view.details = (CollectionInfo){0};
        app_state.view.details.item.kind = detail_kind;
        snprintf(app_state.view.details.item.id, sizeof(app_state.view.details.item.id), "%s", job.browse.id);
        copy_utf8(app_state.view.details.item.title, sizeof(app_state.view.details.item.title),
                  job.browse.title);
        copy_utf8(app_state.view.details.item.artwork, sizeof(app_state.view.details.item.artwork),
                  job.browse.artwork);
    }

    content_publish_artist_likes();

    // NOTE: Show a cached header right away even when it is old; only a fresh one skips the refetch.
    for (unsigned i = 0; details && i < DETAIL_CACHE_LIMIT; ++i) {
        const DetailCacheEntry *entry = &app_state.detail_cache[i];

        bool match = entry->info.loaded && entry->info.item.kind == detail_kind &&
                     !strcmp(entry->info.item.id, job.browse.id);

        if (!match) {
            continue;
        }

        if (!same_item) {
            app_state.view.details = entry->info;
        }

        if (platform_milliseconds() - entry->fetched_ms < 300000) {
            details = false;
        }

        break;
    }

    bool full_list = job.browse.kind == BROWSE_PLAYLIST_TRACKS || job.browse.kind == BROWSE_SAVED_TRACKS;

    if (full_list && app_state.view.authenticated && content_show_cached_tracks(&job.browse)) {
        job.value = 1;
    }

    bool profile_cache =
        job.browse.kind != BROWSE_PROFILE_PLAYLISTS || job.browse.query[0] || app_state.view.profile.loaded;
    bool cached = app_state.view.authenticated && !full_list && job.browse.kind != BROWSE_SONG_RADIO &&
                  profile_cache &&
                  browse_cache_get(&app_state.browse_cache, &job.browse, platform_milliseconds(), &page);

    if (cached) {
        if (job.browse.kind == BROWSE_PLAYLISTS || job.browse.kind == BROWSE_PROFILE_PLAYLISTS) {
            content_keep_known_artwork_locked(page.items, page.count);
        }

        cached = app_collection_store(&job.browse, &page, false);
        app_state.view.list.loading = !cached;
    }

    bool request_social = profile_social_user[0] != 0;

    platform_unlock();

    if (cached || app_submit(job)) {
        if (details) {
            app_submit((Job){.action = ACTION_DETAILS, .browse = job.browse});
        }

        if (request_social) {
            app_profile_social_request(profile_social_user);
        }

        if (job.browse.kind == BROWSE_PROFILE_PLAYLISTS && !job.browse.query[0]) {
            app_profile_top_request();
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
    if (kind == BROWSE_PROFILE_FOLLOWERS || kind == BROWSE_PROFILE_FOLLOWING) {
        ProfilePeopleKind people =
            kind == BROWSE_PROFILE_FOLLOWERS ? PROFILE_PEOPLE_FOLLOWERS : PROFILE_PEOPLE_FOLLOWING;
        return app_profile_people_open(people, query);
    }

    if (kind == BROWSE_TOP_ARTISTS || kind == BROWSE_TOP_TRACKS) {
        app_profile_top_open(kind);
        return true;
    }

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
    bool opened = visible && !app_state.queue_visible;
    app_state.queue_visible = visible;

    if (opened) {
        // Read the shared queue now instead of waiting for the next poll.
        app_state.shared_queue.sync_ms = 0;
    }

    platform_unlock();

    if (opened) {
        app_wake();
    }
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
