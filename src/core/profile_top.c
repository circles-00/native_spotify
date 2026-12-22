#include "profile_top.h"
#include "app_content_internal.h"

#include "spotify_bridge.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROFILE_TOP_CACHE_TTL_MS (5u * 60u * 1000u)
#define PROFILE_TOP_RETRY_MS (2u * 1000u)
#define PROFILE_TOP_RETRY_LIMIT_MS (10u * 1000u)

static CatalogItem top_artist_items[PROFILE_TOP_LIMIT];
static CatalogItem top_track_items[PROFILE_TOP_LIMIT];
static unsigned top_seq;

#if defined(_MSC_VER)
#define PROFILE_TOP_THREAD_LOCAL __declspec(thread)
#else
#define PROFILE_TOP_THREAD_LOCAL _Thread_local
#endif

static PROFILE_TOP_THREAD_LOCAL CatalogItem top_artist_copy;
static PROFILE_TOP_THREAD_LOCAL CatalogItem top_track_copy;

static bool cache_fresh(uint64_t fetched_ms, uint64_t now) {
    return fetched_ms && now >= fetched_ms && now - fetched_ms < PROFILE_TOP_CACHE_TTL_MS;
}

static bool top_page(BrowseKind kind) {
    return kind == BROWSE_TOP_ARTISTS || kind == BROWSE_TOP_TRACKS;
}

static const char *friendly_error(const char *error, bool rate_limited) {
    if (rate_limited || (error && strstr(error, "429"))) {
        return "Spotify is rate limiting your top artists and tracks. Try again shortly.";
    }

    return error && error[0] ? error : "Could not load your top artists and tracks.";
}

static void set_top_list_locked(BrowseKind kind) {
    ProfileTopState *state = &app_state.view.profile_top;
    const CatalogItem *items = kind == BROWSE_TOP_ARTISTS ? top_artist_items : top_track_items;
    unsigned count =
        state->loaded ? (kind == BROWSE_TOP_ARTISTS ? state->artist_count : state->track_count) : 0;
    BrowsePage *page = calloc(1, sizeof(*page));

    if (!page) {
        return;
    }

    CatalogItem *resolved = NULL;

    if (kind == BROWSE_TOP_TRACKS && count) {
        resolved = malloc(count * sizeof(*resolved));

        if (!resolved) {
            free(page);
            return;
        }

        memcpy(resolved, items, count * sizeof(*resolved));

        for (unsigned i = 0; i < count; ++i) {
            app_resolve_song_like_locked(&resolved[i], false);
        }

        items = resolved;
    }

    page->count = count;
    page->limit = count;
    page->total = count;

    BrowseRequest request = {.kind = kind};
    copy_utf8(request.title, sizeof(request.title), browse_label(kind));
    content_store_collection(&request, page, items, false);
    app_state.view.list.loading = state->loading;
    app_state.view.list.loaded = state->loaded;
    app_state.view.list.more = false;
    ++app_state.browse_seq;
    free(resolved);
    free(page);
}

static void refresh_top_page_locked(void) {
    BrowseKind kind = app_state.view.list.request.kind;

    if (top_page(kind)) {
        set_top_list_locked(kind);
    }
}

void app_profile_top_clear_locked(void) {
    memset(&app_state.view.profile_top, 0, sizeof(app_state.view.profile_top));
    memset(top_artist_items, 0, sizeof(top_artist_items));
    memset(top_track_items, 0, sizeof(top_track_items));
    memset(&top_artist_copy, 0, sizeof(top_artist_copy));
    memset(&top_track_copy, 0, sizeof(top_track_copy));
    top_seq = 0;
    refresh_top_page_locked();
}

void app_profile_top_apply_locked(const CatalogItem *artists, unsigned artist_count,
                                  const CatalogItem *tracks, unsigned track_count, uint64_t now) {
    if (artist_count > PROFILE_TOP_LIMIT) {
        artist_count = PROFILE_TOP_LIMIT;
    }

    if (track_count > PROFILE_TOP_LIMIT) {
        track_count = PROFILE_TOP_LIMIT;
    }

    memset(top_artist_items, 0, sizeof(top_artist_items));
    memset(top_track_items, 0, sizeof(top_track_items));

    if (artists && artist_count) {
        memcpy(top_artist_items, artists, artist_count * sizeof(*artists));
    }

    if (tracks && track_count) {
        memcpy(top_track_items, tracks, track_count * sizeof(*tracks));
    }

    ProfileTopState *state = &app_state.view.profile_top;
    unsigned revision = state->revision + 1;
    *state = (ProfileTopState){.loaded = true,
                               .revision = revision,
                               .artist_count = artist_count,
                               .track_count = track_count,
                               .fetched_ms = now};
    refresh_top_page_locked();
}

void app_profile_top_failed_locked(const char *error, bool rate_limited, uint64_t now) {
    ProfileTopState *state = &app_state.view.profile_top;
    state->loading = false;
    ++state->revision;
    state->retry_ms = now + (rate_limited ? PROFILE_TOP_RETRY_LIMIT_MS : PROFILE_TOP_RETRY_MS);

    if (!state->loaded) {
        copy_utf8(state->error, sizeof(state->error), friendly_error(error, rate_limited));
    }

    refresh_top_page_locked();
}

void app_profile_top_abort(const Job *job, const char *error) {
    platform_lock();

    if (job->session == app_state.view.session_revision && job->value == top_seq) {
        app_profile_top_failed_locked(error, false, platform_milliseconds());
    }

    platform_unlock();
    app_wake();
}

void app_profile_top_request(void) {
    Job job = {.action = ACTION_PROFILE_TOP};
    platform_lock();

    if (!app_state.view.authenticated || app_state.view.connecting) {
        platform_unlock();
        return;
    }

    uint64_t now = platform_milliseconds();
    ProfileTopState *state = &app_state.view.profile_top;

    if (state->loading) {
        platform_unlock();
        return;
    }

    if (state->loaded && cache_fresh(state->fetched_ms, now)) {
        platform_unlock();
        return;
    }

    if (state->retry_ms && now < state->retry_ms) {
        platform_unlock();
        return;
    }

    state->loading = true;
    state->error[0] = 0;
    state->retry_ms = 0;
    ++state->revision;
    job.session = app_state.view.session_revision;
    job.value = ++top_seq;
    unsigned seq = job.value;
    platform_unlock();
    app_wake();

    if (app_submit(job)) {
        return;
    }

    platform_lock();

    if (job.session == app_state.view.session_revision && seq == top_seq) {
        ProfileTopState *current = &app_state.view.profile_top;
        current->loading = false;
        current->retry_ms = platform_milliseconds() + PROFILE_TOP_RETRY_MS;

        if (!current->loaded) {
            copy_utf8(current->error, sizeof(current->error), "Could not load your top artists and tracks.");
        }

        ++current->revision;
        refresh_top_page_locked();
    }

    platform_unlock();
    app_wake();
}

void app_profile_top_open(BrowseKind kind) {
    if (!top_page(kind)) {
        return;
    }

    platform_lock();
    set_top_list_locked(kind);
    platform_unlock();
    app_wake();
    app_profile_top_request();
}

const CatalogItem *app_profile_top_artist(unsigned i) {
    platform_lock();
    const ProfileTopState *state = &app_state.view.profile_top;

    if (!state->loaded || i >= state->artist_count || i >= PROFILE_TOP_LIMIT) {
        platform_unlock();
        return NULL;
    }

    top_artist_copy = top_artist_items[i];
    platform_unlock();
    return &top_artist_copy;
}

const CatalogItem *app_profile_top_tracks_locked(unsigned *count) {
    const ProfileTopState *state = &app_state.view.profile_top;
    *count = state->loaded ? state->track_count : 0;
    return top_track_items;
}

const CatalogItem *app_profile_top_track(unsigned i) {
    platform_lock();
    const ProfileTopState *state = &app_state.view.profile_top;

    if (!state->loaded || i >= state->track_count || i >= PROFILE_TOP_LIMIT) {
        platform_unlock();
        return NULL;
    }

    top_track_copy = top_track_items[i];
    app_resolve_song_like_locked(&top_track_copy, false);
    platform_unlock();
    return &top_track_copy;
}

void app_run_profile_top(Spotify *spotify, const Job *job) {
    char user[64];
    uint64_t checked = platform_milliseconds();
    platform_lock();
    bool current = job->session == app_state.view.session_revision && job->value == top_seq;

    if (!current) {
        platform_unlock();
        return;
    }

    if (app_state.view.profile_top.loaded && cache_fresh(app_state.view.profile_top.fetched_ms, checked)) {
        app_state.view.profile_top.loading = false;
        ++app_state.view.profile_top.revision;
        refresh_top_page_locked();
        platform_unlock();
        app_wake();
        return;
    }

    copy_utf8(user, sizeof(user), app_state.view.profile.id);
    platform_unlock();

    CatalogItem *artists = calloc(PROFILE_TOP_LIMIT, sizeof(*artists));
    CatalogItem *tracks = calloc(PROFILE_TOP_LIMIT, sizeof(*tracks));
    unsigned artist_count = 0;
    unsigned track_count = 0;
    char error[160] = {0};
    bool rate_limited = false;
    bool have_artists = false;
    bool have_tracks = false;
    bool denied = false;

    if (artists && tracks) {
        bridge_profile_top(user, artists, &artist_count, tracks, &track_count, PROFILE_TOP_LIMIT);
        have_artists = artist_count != UINT_MAX;
        have_tracks = track_count != UINT_MAX;

        if (!have_artists) {
            artist_count = 0;
            have_artists = spotify_top_artists(spotify, artists, PROFILE_TOP_LIMIT, &artist_count);
            rate_limited = !have_artists && spotify->last_status == 429;
            denied = !have_artists && spotify->last_status == 403;
        }

        if (!have_tracks) {
            track_count = 0;

            if (!rate_limited && !denied) {
                have_tracks = spotify_top_tracks(spotify, tracks, PROFILE_TOP_LIMIT, &track_count);
                rate_limited = !have_tracks && spotify->last_status == 429;
                denied = !have_tracks && spotify->last_status == 403;
            }
        }

        if (!have_artists && !have_tracks) {
            copy_utf8(error, sizeof(error), denied ? "Reconnect Spotify to allow access to monthly listening."
                                                   : "Monthly listening is unavailable right now.");
        }
    } else {
        copy_utf8(error, sizeof(error), "Out of memory loading your top artists and tracks.");
    }

    uint64_t now = platform_milliseconds();
    platform_lock();

    if (job->session == app_state.view.session_revision && job->value == top_seq) {
        if (have_artists || have_tracks) {
            const ProfileTopState *previous = &app_state.view.profile_top;

            if (previous->loaded && !have_artists) {
                artist_count = previous->artist_count;
                memcpy(artists, top_artist_items, artist_count * sizeof(*artists));
            }

            if (previous->loaded && !have_tracks) {
                track_count = previous->track_count;
                memcpy(tracks, top_track_items, track_count * sizeof(*tracks));
            }

            app_profile_top_apply_locked(artists, artist_count, tracks, track_count, now);
        } else {
            app_profile_top_failed_locked(error, rate_limited, now);

            if (denied) {
                app_state.view.profile_top.retry_ms = now + PROFILE_TOP_CACHE_TTL_MS;
            }
        }
    }

    platform_unlock();
    free(artists);
    free(tracks);
    app_wake();
}
