#include "app_content_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool app_rec_save_playlist(const char *name) {
    Job job = {.action = ACTION_REC_SAVE_PLAYLIST};

    platform_lock();

    if (!app_state.view.authenticated || !app_state.view.rec_preview.ready || !app_state.rec_preview_tracks ||
        app_state.view.rec_preview.count == 0 || app_state.view.rec_preview.saving_playlist) {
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

void content_handle_rec_save_playlist(Spotify *spotify, const Job *job) {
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

    // Hearts follow the current like state, including the user's likes since the preview was built.
    for (unsigned i = 0; i < count; ++i) {
        CatalogItem song = {.kind = ITEM_TRACK};
        copy_utf8(song.id, sizeof(song.id), out[i].id);
        app_resolve_song_like_locked(&song, false);

        out[i].liked = song.liked;
        out[i].like_unknown = song.like_unknown;
    }

    platform_unlock();
    return count;
}

void content_handle_rec_build(Spotify *spotify, const Job *job) {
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
                app_state.rec_preview_tracks =
                    calloc(REC_RESULT_LIMIT, sizeof(*app_state.rec_preview_tracks));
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
                    dst->liked = src->liked || app_song_liked(src->id, src->isrc);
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
