#include "app_content_internal.h"
#include "playlist_source.h"
#include "playlist_track_cache.h"

#include <stdlib.h>
#include <string.h>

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

    // NOTE: The saved songs are stale after an edit; the reopen below saves the new ones.
    if (playlist_id && playlist_id[0]) {
        playlist_track_cache_forget(playlist_id);
    }

    app_load_library(spotify, session);

    if (should_reopen) {
        Job refresh = {.action = ACTION_REFRESH, .browse = reopen};
        app_submit(refresh);
    }
}

void app_playlist_invalidate(const char *playlist_id) {
    if (!playlist_id || !playlist_id[0]) {
        return;
    }

    platform_lock();
    invalidate_playlist_caches_locked(playlist_id);
    platform_unlock();

    playlist_track_cache_forget(playlist_id);
}

bool app_playlist_create(const char *name, const char *track_id) {
    if (!name || !name[0]) {
        return false;
    }

    Job job = {.action = ACTION_PLAYLIST_CREATE};
    copy_utf8(job.browse.title, sizeof(job.browse.title), name);

    if (track_id && spotify_id_valid(track_id)) {
        copy_utf8(job.item.id, sizeof(job.item.id), track_id);
    }

    platform_lock();

    if (!app_state.view.authenticated) {
        platform_unlock();
        return false;
    }

    platform_unlock();
    return app_submit(job);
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

void content_handle_playlist_create(Spotify *spotify, const Job *job) {
    char user_id[128] = {0};

    platform_lock();
    copy_utf8(user_id, sizeof(user_id), app_state.view.profile.id);
    platform_unlock();

    char created_id[23] = {0};
    const char *track_id = job->item.id[0] ? job->item.id : NULL;
    bool ok = spotify_create_user_playlist(spotify, user_id, job->browse.title, track_id, created_id);

    platform_lock();

    if (job->session == app_state.view.session_revision) {
        if (ok) {
            copy_utf8(app_state.view.status, sizeof(app_state.view.status),
                      track_id ? "Created playlist and added song." : "Created playlist.");
        } else {
            copy_utf8(app_state.view.status, sizeof(app_state.view.status),
                      spotify->message[0] ? spotify->message : "Could not create playlist.");
        }
    }

    platform_unlock();
    app_wake();

    if (ok) {
        refresh_playlist_views(spotify, job->session, created_id);
    }
}

void content_handle_playlist_update(Spotify *spotify, const Job *job) {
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

void content_handle_playlist_remove(Spotify *spotify, const Job *job) {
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

void content_handle_playlist_add_track(Spotify *spotify, const Job *job) {
    bool ok = spotify_add_playlist_track(spotify, job->browse.id, job->item.id);
    const char *error = spotify->message[0] ? spotify->message : "Could not add song to playlist.";
    app_finish_playlist_add(job, ok ? NULL : error);

    if (ok) {
        refresh_playlist_views(spotify, job->session, job->browse.id);
    }
}

void content_handle_playlist_remove_track(Spotify *spotify, const Job *job) {
    bool ok = playlist_source_remove_track(spotify, job->browse.id, job->item.id);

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
