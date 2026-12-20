#include "app_content_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// The account's Liked Songs are kept as a set of track IDs and ISRCs (liked_set.h), saved to disk so
// hearts are right at startup. A sync first fetches only the newest likes, and falls back to a full
// scan when the counts disagree (a song was unliked elsewhere), when the newest likes span too many
// pages, or once a week. Syncs start from view updates, so nothing runs while the interface is at rest.

#define LIKED_FILE "liked_songs.json"
#define LIKED_FILE_LIMIT (64u + LIKED_SET_LIMIT * 48u)
#define LIKED_STALE_MS (15u * 60u * 1000u)
#define LIKED_RETRY_MS (60u * 1000u)
#define LIKED_FULL_SCAN_SECONDS (7 * 24 * 60 * 60)
#define LIKED_DELTA_PAGE_LIMIT 10u

bool app_liked_ready_locked(void) {
    const ProfileInfo *profile = &app_state.view.profile;

    return app_state.liked.full_at > 0 && profile->loaded && profile->id[0] &&
           !strcmp(app_state.liked.account, profile->id);
}

void app_liked_apply_locked(const char *id, const char *isrc, bool liked) {
    LikedSet *set = &app_state.liked;
    bool had = liked_set_has_id(set, id);

    if (liked) {
        bool added = liked_set_insert(set, id, isrc) && !had;

        if (added) {
            ++set->total;
        }

        return;
    }

    if (!had) {
        return;
    }

    liked_set_remove(set, id);

    if (set->total) {
        --set->total;
    }
}

// Puts the user's own likes and unlikes made since since_ms into a set that came from the server or the
// disk, which may predate them.
static void reapply_local_locked(LikedSet *set, uint64_t since_ms) {
    for (unsigned i = 0; i < LIKE_STATUS_CAPACITY; ++i) {
        const LikeStatus *status = &app_state.like_status[i];

        if (!status->id[0] || !status->local || status->at_ms < since_ms) {
            continue;
        }

        if (status->liked) {
            liked_set_insert(set, status->id, "");
            continue;
        }

        liked_set_remove(set, status->id);
    }
}

char *app_liked_text_locked(void) {
    if (!app_liked_ready_locked()) {
        return NULL;
    }

    return liked_set_write(&app_state.liked);
}

void app_liked_save(char *text) {
    if (!text) {
        return;
    }

    char path[PLATFORM_PATH_CAPACITY];

    if (content_cache_path(path, LIKED_FILE)) {
        platform_write_file(path, text);
    }

    free(text);
}

void app_liked_reset_locked(void) {
    liked_set_free(&app_state.liked);
    liked_set_free(&app_state.liked_build);
    app_state.liked_base_ms = 0;
    app_state.liked_build_ms = 0;
    app_state.liked_sync_ms = 0;
    app_state.liked_retry_ms = 0;
    app_state.liked_offset = 0;
    app_state.liked_delta_pages = 0;
    app_state.liked_delta_count = 0;
    app_state.liked_loaded = false;
    app_state.liked_syncing = false;
}

void app_request_liked_sync(void) {
    platform_lock();

    uint64_t now = platform_milliseconds();
    const ProfileInfo *profile = &app_state.view.profile;
    bool stale = !app_state.liked_sync_ms || now - app_state.liked_sync_ms >= LIKED_STALE_MS;
    bool due = app_state.view.authenticated && profile->loaded && profile->id[0] &&
               !app_state.liked_syncing && now >= app_state.liked_retry_ms && stale;

    if (!due) {
        platform_unlock();
        return;
    }

    app_state.liked_syncing = true;
    app_state.liked_sync_ms = now;

    Job job = {
        .action = ACTION_LIKED_SYNC, .session = app_state.view.session_revision, .value = LIKED_SYNC_START};
    platform_unlock();

    if (!app_submit(job)) {
        app_finish_liked_sync(&job, false);
    }
}

void app_finish_liked_sync(const Job *job, bool ok) {
    platform_lock();

    if (job->session != app_state.view.session_revision) {
        platform_unlock();
        return;
    }

    app_state.liked_syncing = false;

    if (!ok) {
        liked_set_free(&app_state.liked_build);
        app_state.liked_sync_ms = 0;
        app_state.liked_retry_ms = platform_milliseconds() + LIKED_RETRY_MS;
    }

    platform_unlock();
    app_wake();
}

static void submit_next(const Job *job, unsigned mode) {
    Job next = {.action = ACTION_LIKED_SYNC, .session = job->session, .value = mode};

    if (!app_submit(next)) {
        app_finish_liked_sync(job, false);
    }
}

static void load_saved(const Job *job, const char *account) {
    char path[PLATFORM_PATH_CAPACITY];
    LikedSet saved = {0};
    bool ok = content_cache_path(path, LIKED_FILE);
    char *text = ok ? malloc(LIKED_FILE_LIMIT) : NULL;

    ok = text && platform_read_file(path, text, LIKED_FILE_LIMIT);
    ok = ok && liked_set_read(&saved, text) && !strcmp(saved.account, account);
    free(text);

    platform_lock();

    if (job->session == app_state.view.session_revision && !app_state.liked_loaded) {
        app_state.liked_loaded = true;

        if (ok) {
            liked_set_move(&app_state.liked, &saved);
            reapply_local_locked(&app_state.liked, 0);
            app_state.liked_base_ms = 0;
        }
    }

    platform_unlock();
    liked_set_free(&saved);
}

void content_liked_begin_full_locked(void) {
    liked_set_free(&app_state.liked_build);
    copy_utf8(app_state.liked_build.account, sizeof(app_state.liked_build.account),
              app_state.view.profile.id);
    app_state.liked_build_ms = platform_milliseconds();
    app_state.liked_offset = 0;
}

static void start_sync(const Job *job) {
    platform_lock();

    bool load = job->session == app_state.view.session_revision && !app_state.liked_loaded;
    char account[sizeof(app_state.view.profile.id)];
    copy_utf8(account, sizeof(account), app_state.view.profile.id);
    platform_unlock();

    if (load) {
        load_saved(job, account);
    }

    platform_lock();

    if (job->session != app_state.view.session_revision) {
        platform_unlock();
        return;
    }

    int64_t now = (int64_t)time(NULL);
    int64_t age = now - app_state.liked.full_at;
    bool full = !app_liked_ready_locked() || age < 0 || age >= LIKED_FULL_SCAN_SECONDS;

    app_state.liked_offset = 0;
    app_state.liked_delta_pages = 0;
    app_state.liked_delta_count = app_state.liked.count;

    if (full) {
        content_liked_begin_full_locked();
    }

    platform_unlock();

    // The copy from disk can already fill in hearts while the sync runs.
    app_wake();
    submit_next(job, full ? LIKED_SYNC_FULL : LIKED_SYNC_DELTA);
}

unsigned content_liked_absorb_full_locked(const TrackPage *page, char **text) {
    LikedSet *build = &app_state.liked_build;
    bool room = true;

    for (unsigned i = 0; i < page->count && room; ++i) {
        const CatalogItem *item = &page->items[i];

        if (item->kind != ITEM_TRACK || !spotify_id_valid(item->id)) {
            continue;
        }

        room = liked_set_append(build, item->id, item->isrc);
    }

    app_state.liked_offset += page->scanned;

    if (page->has_next && page->scanned && room) {
        return LIKED_SYNC_FULL;
    }

    liked_set_finish(build);
    build->total = page->total;
    build->full_at = (int64_t)time(NULL);
    reapply_local_locked(build, app_state.liked_build_ms);

    liked_set_move(&app_state.liked, build);
    app_state.liked_base_ms = app_state.liked_build_ms;
    *text = liked_set_write(&app_state.liked);
    return LIKED_SYNC_DONE;
}

unsigned content_liked_absorb_delta_locked(const TrackPage *page, char **text) {
    LikedSet *set = &app_state.liked;
    bool reached_known = false;

    for (unsigned i = 0; i < page->count; ++i) {
        const CatalogItem *item = &page->items[i];

        if (item->kind != ITEM_TRACK || !spotify_id_valid(item->id)) {
            continue;
        }

        if (liked_set_has_id(set, item->id)) {
            reached_known = true;
            break;
        }

        liked_set_insert(set, item->id, item->isrc);
    }

    app_state.liked_offset += page->scanned;
    ++app_state.liked_delta_pages;

    if (!reached_known && page->has_next && page->scanned) {
        if (app_state.liked_delta_pages < LIKED_DELTA_PAGE_LIMIT) {
            return LIKED_SYNC_DELTA;
        }

        content_liked_begin_full_locked();
        return LIKED_SYNC_FULL;
    }

    // Songs the server lists but this set skips (such as local files) keep both counts apart by the same
    // amount, so compare how much each grew rather than the counts themselves.
    long long grown = (long long)set->count - app_state.liked_delta_count;
    long long server_grown = (long long)page->total - set->total;

    if (grown != server_grown) {
        content_liked_begin_full_locked();
        return LIKED_SYNC_FULL;
    }

    set->total = page->total;
    *text = liked_set_write(set);
    return LIKED_SYNC_DONE;
}

void app_run_liked_sync(Spotify *spotify, const Job *job) {
    if (job->value == LIKED_SYNC_START) {
        start_sync(job);
        return;
    }

    platform_lock();
    BrowseRequest request = {.kind = BROWSE_SAVED_TRACKS, .offset = app_state.liked_offset};
    platform_unlock();

    TrackPage *page = malloc(sizeof(*page));
    bool ok = page && spotify_tracks_page(spotify, &request, page);

    if (!ok) {
        free(page);
        app_finish_liked_sync(job, false);
        return;
    }

    platform_lock();

    if (job->session != app_state.view.session_revision) {
        platform_unlock();
        free(page);
        return;
    }

    char *text = NULL;
    unsigned next = job->value == LIKED_SYNC_FULL ? content_liked_absorb_full_locked(page, &text)
                                                  : content_liked_absorb_delta_locked(page, &text);
    platform_unlock();
    free(page);

    if (next != LIKED_SYNC_DONE) {
        submit_next(job, next);
        return;
    }

    app_liked_save(text);
    app_finish_liked_sync(job, true);
}
