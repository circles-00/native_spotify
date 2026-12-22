#include "app_content_internal.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(__GNUC__) || defined(__clang__)
__attribute__((weak))
#endif
unsigned content_refresh_cached_playlist_covers(CatalogItem *items, unsigned count) {
    return bridge_refresh_playlist_covers(items, count);
}

bool content_fetch_page(Spotify *spotify, const BrowseRequest *request, BrowsePage *page, bool fresh,
                        unsigned session) {
    platform_lock();
    bool current = session == app_state.view.session_revision;

    if (current && fresh) {
        browse_cache_invalidate(&app_state.browse_cache, request);
    }

    bool cached = current && !fresh &&
                  browse_cache_get(&app_state.browse_cache, request, platform_milliseconds(), page);

    if (cached && (request->kind == BROWSE_PLAYLISTS || request->kind == BROWSE_PROFILE_PLAYLISTS)) {
        content_keep_known_artwork_locked(page->items, page->count);
    }

    platform_unlock();

    if (cached) {
        return true;
    }

    if (!current || !spotify_browse(spotify, request, page)) {
        return false;
    }

    platform_lock();

    if (session == app_state.view.session_revision) {
        app_queue_playlist_hide_page_locked(page, request->kind);
        browse_cache_store(&app_state.browse_cache, request, page, platform_milliseconds());
    }

    platform_unlock();
    return true;
}

// NOTE: spclient can answer before a playlist's built cover is ready; the cover shown so far stays.
void content_keep_known_artwork_locked(CatalogItem *staged, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        if (staged[i].artwork[0]) {
            continue;
        }

        bool found = false;

        for (unsigned j = 0; app_state.playlists && j < app_state.view.playlists.count; ++j) {
            const CatalogItem *known = &app_state.playlists[j];

            if (!known->artwork[0] || strcmp(known->id, staged[i].id)) {
                continue;
            }

            copy_utf8(staged[i].artwork, sizeof(staged[i].artwork), known->artwork);
            found = true;
            break;
        }

        for (unsigned j = 0; app_state.collection && !found && j < app_state.collection_count; ++j) {
            const CatalogItem *known = &app_state.collection[j];

            if (known->kind != ITEM_PLAYLIST || !known->artwork[0]) {
                continue;
            }

            if (!strcmp(known->id, staged[i].id)) {
                copy_utf8(staged[i].artwork, sizeof(staged[i].artwork), known->artwork);
                break;
            }
        }

        for (unsigned j = 0; !found && j < app_state.view.library[2].count; ++j) {
            const CatalogItem *known = &app_state.view.library[2].items[j];

            if (known->kind != ITEM_PLAYLIST || !known->artwork[0]) {
                continue;
            }

            if (!strcmp(known->id, staged[i].id)) {
                copy_utf8(staged[i].artwork, sizeof(staged[i].artwork), known->artwork);
                break;
            }
        }
    }

    content_refresh_cached_playlist_covers(staged, count);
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

        if (!content_fetch_page(spotify, &req, &page, force, session)) {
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
            content_keep_known_artwork_locked(staged, staged_count);
            app_sort_playlists_locked(staged, staged_count);
        }

        changed = app_state.view.playlists.count != staged_count || app_state.view.playlists.total != total ||
                  !app_state.view.playlists.loaded || app_state.view.playlists.more ||
                  app_state.view.playlists.loading ||
                  (staged_count > 0 && (!app_state.playlists || memcmp(app_state.playlists, staged,
                                                                       staged_count * sizeof(*staged)) != 0));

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
        app_state.library_synced_at = (int64_t)time(NULL);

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
        bool loaded = content_fetch_page(spotify, &request, &page, false, session);

        platform_lock();

        if (loaded && session == app_state.view.session_revision) {
            app_store_library(&request, &page);

            if (i == 0 && !app_state.view.list.loaded && !app_state.view.list.loading) {
                app_collection_store(&request, &page, false);
            }

            if (i == 2) {
                playlist_loaded = true;
                playlist_page = page;
                content_store_library_playlists_locked(&page, 0, page.has_next);

                if (!page.has_next) {
                    app_state.library_synced_at = (int64_t)time(NULL);
                }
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

void content_handle_library(Spotify *spotify, const Job *job) {
    platform_lock();
    bool seamless_refresh = job->session == app_state.view.session_revision && job->browse.offset == 0 &&
                            app_state.view.playlists.loaded && app_state.view.playlists.count > 0;
    platform_unlock();

    if (seamless_refresh) {
        refresh_library_playlists_atomic(spotify, job->session, job->value != 0);
        return;
    }

    BrowsePage page;
    bool ok = content_fetch_page(spotify, &job->browse, &page, job->value != 0, job->session);
    platform_lock();
    bool current = job->session == app_state.view.session_revision;
    unsigned start = job->browse.offset ? app_state.view.playlists.count : 0;

    if (current && ok) {
        ok = content_store_library_playlists_locked(&page, start, page.has_next);
    }

    bool more = current && ok && app_state.view.playlists.more;
    bool complete = current && ok && !more;
    BrowseRequest next = {.kind = BROWSE_PLAYLISTS, .offset = app_state.view.playlists.next_offset};
    app_state.view.playlists.loading = more;

    if (complete) {
        app_state.library_synced_at = (int64_t)time(NULL);
    }

    platform_unlock();

    if (current && ok) {
        app_wake();
    }

    // NOTE: Only a complete list is saved, so the next start can show the whole sidebar at once.
    if (complete) {
        app_save_startup_cache();
    }

    if (more) {
        app_submit((Job){.action = ACTION_LIBRARY, .browse = next, .value = job->value});
    }
}
