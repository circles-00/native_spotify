#include "app_session_internal.h"
#include "playlist_track_cache.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void app_optimistic(const Job *job) {
    uint64_t now = platform_milliseconds();
    Playback *playback = &app_state.view.playback;

    if (!app_state.view.changing_track && (!app_state.seek.pending || !app_state.seek.local)) {
        playback->position_ms = player_position(playback, now - app_state.view.playback_received_ms);
    }

    switch (job->action) {
    case ACTION_PLAY:
        if (!playback->playing) {
            playback->pausing_disallowed = false;

            if (app_state.view.authenticated && !strncmp(playback->context_uri, "spotify:playlist:", 17) &&
                spotify_id_valid(playback->context_uri + 17)) {
                app_record_playlist_used_locked(playback->context_uri + 17);
            }
        }

        playback->playing = true;
        break;
    case ACTION_PAUSE:
        if (playback->playing) {
            playback->resuming_disallowed = false;
        }

        playback->playing = false;
        break;
    case ACTION_SEEK:
        app_state.sync.track_until_ms = 0;
        playback->position_ms = job->value;
        break;
    case ACTION_VOLUME:
        playback->volume_percent = (int)job->value;

        if (playback->has_device && playback->device_id[0]) {
            player_sync_expect_volume(&app_state.sync, playback->device_id, (int)job->value, now);
        }

        break;
    case ACTION_SHUFFLE:
        playback->shuffle = job->value != 0;
        break;
    case ACTION_REPEAT:
        playback->repeat = (RepeatMode)job->value;
        break;
    case ACTION_NEXT: {
        const CatalogItem *next =
            !app_state.restored_pending && !app_command_pending() && playback->has_device
                ? app_queue_next_locked()
                : NULL;

        if (next && (next->kind == ITEM_TRACK || next->kind == ITEM_EPISODE) && spotify_id_valid(next->id)) {
            snprintf(playback->uri, sizeof(playback->uri), "spotify:%s:%s",
                     next->kind == ITEM_EPISODE ? "episode" : "track", next->id);
            copy_utf8(playback->title, sizeof(playback->title), next->title);
            copy_utf8(playback->artist, sizeof(playback->artist), next->detail);
            copy_utf8(playback->artist_id, sizeof(playback->artist_id), next->artist_id);
            copy_utf8(playback->album, sizeof(playback->album), next->album_title);
            copy_utf8(playback->album_id, sizeof(playback->album_id), next->album_id);
            snprintf(playback->artwork, sizeof(playback->artwork), "%s", next->artwork);
            playback->duration_ms = next->duration_known ? next->duration_ms : 0;
            playback->position_known = next->duration_known;
            playback->position_ms = 0;
        }

        break;
    }
    case ACTION_PREVIOUS:
        break;
    case ACTION_PLAY_ITEM:
        // Optimistic playback can replace the context before the next sync sees it.
        app_state.sync.queue_invalidated = true;
        copy_utf8(playback->title, sizeof(playback->title), job->item.title);
        copy_utf8(playback->artist, sizeof(playback->artist), job->item.detail);
        snprintf(playback->artwork, sizeof(playback->artwork), "%s", job->item.artwork);

        if ((job->item.kind == ITEM_TRACK || job->item.kind == ITEM_EPISODE) &&
            spotify_id_valid(job->item.id)) {
            snprintf(playback->uri, sizeof(playback->uri), "spotify:%s:%s",
                     job->item.kind == ITEM_EPISODE ? "episode" : "track", job->item.id);
            copy_utf8(playback->artist_id, sizeof(playback->artist_id), job->item.artist_id);
            copy_utf8(playback->album, sizeof(playback->album), job->item.album_title);
            copy_utf8(playback->album_id, sizeof(playback->album_id), job->item.album_id);
        }

        if (job->item.kind == ITEM_PLAYLIST && spotify_id_valid(job->item.id)) {
            snprintf(playback->context_uri, sizeof(playback->context_uri), "spotify:playlist:%s",
                     job->item.id);
        } else if (job->browse.kind == BROWSE_PLAYLIST_TRACKS && spotify_id_valid(job->browse.id)) {
            snprintf(playback->context_uri, sizeof(playback->context_uri), "spotify:playlist:%s",
                     job->browse.id);
        } else if (job->browse.kind == BROWSE_ALBUM_TRACKS && spotify_id_valid(job->browse.id)) {
            snprintf(playback->context_uri, sizeof(playback->context_uri), "spotify:album:%s",
                     job->browse.id);
        } else {
            playback->context_uri[0] = 0;
        }

        playback->playing = true;
        playback->position_ms = 0;
        playback->duration_ms = job->item.duration_known ? job->item.duration_ms : 0;
        playback->position_known = playback->duration_ms > 0;
        break;
    default:
        return;
    }

    app_state.view.playback_received_ms = now;
    ++app_state.view.playback_revision;
    ++app_state.command_seq;

    if (job->action == ACTION_SEEK) {
        player_seek_requested(&app_state.seek, app_state.command_seq, now);
        app_state.seek.local = engine_has_local_playback() && !app_state.view.remote_selected &&
                               !app_state.restored_pending && app_state.view.engine_device_id[0] &&
                               !strcmp(playback->device_id, app_state.view.engine_device_id);
        app_state.seek.target_ms = job->value;
        app_state.seek.previous_anchor_ms = playback->anchor_timestamp_ms;
    }

    if (job->action == ACTION_NEXT || job->action == ACTION_PREVIOUS || job->action == ACTION_PLAY_ITEM) {
        app_state.seek.pending = false;
        app_state.seek_due_ms = 0;
        app_state.seek_sent_ms = 0;
        app_state.view.changing_track = true;
        playback->position_ms = 0;

        if (job->action == ACTION_PLAY_ITEM && engine_has_local_playback() &&
            !app_state.view.remote_selected) {
            playback->playing = false;
        }
    }

    if (job->action == ACTION_VOLUME || (job->action == ACTION_SEEK && !app_state.seek.local) ||
        (job->action == ACTION_PLAY_ITEM && !app_queue_playlist_mirror_locked())) {
        app_save_playback_locked(job->action != ACTION_SEEK && job->action != ACTION_VOLUME);
    }
}

bool app_jam_allows_locked(Action action) {
    if (jam_can_control(&app_state.view.jam, action)) {
        return true;
    }

    snprintf(app_state.view.status, sizeof(app_state.view.status), "%s",
             action == ACTION_VOLUME ? "The Jam host controls the volume."
                                     : "The Jam host only lets guests add songs.");
    return false;
}

bool app_submit_command(Job job) {
    if (app_submit(job)) {
        app_wake();
        return true;
    }

    platform_lock();
    if (job.action != ACTION_SEEK || (app_state.seek.pending && job.seq == app_state.seek.sequence)) {
        if (job.action == ACTION_SEEK) {
            app_state.seek.pending = false;
        }

        if (job.action == ACTION_VOLUME && app_state.sync.volume_until_ms &&
            app_state.sync.volume_percent == (int)job.value &&
            !strcmp(app_state.sync.volume_device, job.target.device_id)) {
            app_state.sync.volume_until_ms = 0;
        }

        player_sync_requested(&app_state.sync, platform_milliseconds());
        snprintf(app_state.view.status, sizeof(app_state.view.status),
                 "Could not schedule playback control. Please try again.");
    }

    platform_unlock();
    app_wake();
    return false;
}

bool app_command(Job job) {
    platform_lock();
    bool ready = app_state.view.authenticated;

    if (job.action == ACTION_SEEK &&
        (app_state.view.changing_track || strcmp(job.target.uri, app_state.view.playback.uri) ||
         strcmp(job.target.device_id, app_state.view.playback.device_id))) {
        platform_unlock();
        return false;
    }

    if (ready && !app_jam_allows_locked(job.action)) {
        platform_unlock();
        app_wake();
        return false;
    }

    if (ready) {
        job.session = app_state.view.session_revision;

        if (job.action == ACTION_PREVIOUS) {
            job.target = app_state.view.playback;

            if (!app_state.view.changing_track && !app_state.seek.pending) {
                uint64_t elapsed = platform_milliseconds() - app_state.view.playback_received_ms;
                job.target.position_ms = player_position(&job.target, elapsed);
            }
        }

        app_optimistic(&job);

        if (job.action == ACTION_VOLUME) {
            uint64_t now = platform_milliseconds();
            uint64_t due = player_volume_due(app_state.volume_sent_ms, now);

            if (due > now) {
                app_state.delayed_volume = job;
                app_state.volume_due_ms = due;
                platform_unlock();
                app_wake();
                return true;
            }

            app_state.volume_due_ms = 0;
            app_state.volume_sent_ms = now;
        }

        if (job.action == ACTION_SEEK) {
            job.seq = app_state.seek.sequence;
            job.local_seek = app_state.seek.local;

            if (job.local_seek) {
                uint64_t now = platform_milliseconds();
                uint64_t due = player_local_seek_due(app_state.seek_sent_ms, app_state.seek_due_ms != 0, now);

                if (due > now) {
                    app_state.delayed_seek = job;
                    app_state.seek_due_ms = due;
                    platform_unlock();
                    app_wake();
                    return true;
                }
            }

            app_state.seek_due_ms = 0;
        }
    }

    platform_unlock();

    if (!ready) {
        platform_lock();
        snprintf(app_state.view.status, sizeof(app_state.view.status), "Connect your Spotify account first.");
        platform_unlock();
        app_wake();
        return false;
    }

    return app_submit_command(job);
}

void app_action(Action action) {
    if (action == ACTION_RESTORE && getenv("NATIVE_CONTROLLER_OFFLINE")) {
        return;
    }

    if (action == ACTION_RESTORE || action == ACTION_CONNECT || action == ACTION_DISCONNECT) {
        if (action == ACTION_RESTORE || action == ACTION_CONNECT) {
            platform_lock();
            bool has_id = client_id_valid(app_state.view.settings.client_id);

            if (!has_id && action == ACTION_CONNECT) {
                snprintf(app_state.view.status, sizeof(app_state.view.status),
                         "Enter your 32-character Spotify Client ID first.");
            }

            platform_unlock();

            if (!has_id) {
                app_wake();
                return;
            }
        }

        if (action == ACTION_DISCONNECT) {
            app_clear_saved_playback();
            char cache_path[PLATFORM_PATH_CAPACITY];

            if (app_data_file_path("home_suggestions.json", cache_path)) {
                platform_write_file(cache_path, "{}");
            }

            if (app_data_file_path("startup_cache.json", cache_path)) {
                platform_write_file(cache_path, "{}");
            }

            playlist_track_cache_clear();
        }

        bool has_saved_session = false;

        if (action == ACTION_RESTORE && app_state.view.settings.client_id[0]) {
            char probe[sizeof(app_state.tokens.refresh)];
            has_saved_session = platform_secret_load(app_state.view.settings.client_id, probe, sizeof(probe));
            platform_wipe(probe, sizeof(probe));
        }

        app_reset_session();
        platform_lock();
        app_state.view.connecting = action != ACTION_DISCONNECT;
        app_state.view.loading_intro = false;
        app_state.view.authenticated = has_saved_session;

        if (action == ACTION_RESTORE) {
            app_load_saved_playback_locked();

            if (has_saved_session) {
                app_load_startup_cache_locked();
            }
        }

        snprintf(app_state.view.status, sizeof(app_state.view.status), "%s",
                 action == ACTION_CONNECT ? "Finish login in your browser. Waiting up to 120 seconds…" : "");
        platform_unlock();
        app_wake();
        app_submit((Job){.action = action});
        return;
    }

    platform_lock();

    if (action == ACTION_TOGGLE_PLAYBACK) {
        action = app_state.view.playback.playing ? ACTION_PAUSE : ACTION_PLAY;
    }

    Job job = {.action = action, .target = app_state.view.playback, .browse = app_state.view.list.request};

    if (action == ACTION_REFRESH && job.browse.kind == BROWSE_SONG_RADIO) {
        job.item = app_state.radio_seed;
    }

    job.value = action == ACTION_SHUFFLE  ? !app_state.view.playback.shuffle
                : action == ACTION_REPEAT ? ((unsigned)app_state.view.playback.repeat + 1) % 3
                                          : 0;
    bool listed = app_state.view.list.loaded && app_state.view.list.request.kind == BROWSE_QUEUE;
    bool loaded = app_state.view.list.loaded;
    bool needs_setup = action == ACTION_PLAY && !job.target.has_device &&
                       (app_state.view.engine == ENGINE_NEEDS_KEY || app_state.view.engine == ENGINE_FAILED);

    bool engine_preparing = app_state.view.engine == ENGINE_DOWNLOADING ||
                            app_state.view.engine == ENGINE_STARTING ||
                            app_state.view.engine == ENGINE_PAIRING;
    bool start_engine = action == ACTION_PLAY && !job.target.has_device && !needs_setup &&
                        app_state.view.engine == ENGINE_OFF && app_state.view.authenticated &&
                        !app_state.view.connecting;
    bool wait_playback = action == ACTION_PLAY && !job.target.has_device && !needs_setup &&
                         app_state.view.authenticated &&
                         (start_engine || engine_preparing || app_state.view.connecting);

    if (needs_setup) {
        ++app_state.view.setup_revision;
    }

    if (wait_playback) {
        job.session = app_state.view.session_revision;
        app_state.deferred = job;
        app_state.has_deferred = true;
        app_state.view.playback_preparing = true;
    }

    platform_unlock();

    if (needs_setup) {
        app_wake();
        return;
    }

    if (wait_playback) {
        if (start_engine) {
            engine_start();
        }

        app_wake();
        return;
    }

    if (app_player_command(action)) {
        app_command(job);
        return;
    }

    if (action == ACTION_QUEUE_PANEL) {
        platform_lock();
        bool shared = app_queue_playlist_mirror_locked();
        platform_unlock();

        if (shared) {
            app_submit((Job){.action = ACTION_QUEUE_PLAYLIST});
            return;
        }
    }

    if (action == ACTION_QUEUE) {
        platform_lock();
        ++app_state.browse_seq;
        app_state.view.list = (ListView){.request = {.kind = BROWSE_QUEUE}, .selected = -1};
        app_state.viewport_first = 0;
        app_state.view.list.loading = true;
        app_state.shared_queue.sync_ms = platform_milliseconds() + QUEUE_PLAYLIST_VISIBLE_MS;
        platform_unlock();
        // Read the shared queue first so the queue shows songs another device added.
        app_submit((Job){.action = ACTION_QUEUE_PLAYLIST, .value = QUEUE_PLAYLIST_SYNC});
    }

    if (action == ACTION_REFRESH) {
        app_submit((Job){.action = ACTION_SYNC});
        app_submit((Job){.action = ACTION_DEVICES});
        app_submit((Job){.action = ACTION_LIBRARY, .browse = {.kind = BROWSE_PLAYLISTS}, .value = 1});

        if (job.browse.kind == BROWSE_ARTIST_LIKES) {
            app_scan_likes();
        }

        if (job.browse.kind == BROWSE_ALBUM_TRACKS || job.browse.kind == BROWSE_ARTIST_ALBUMS) {
            app_submit((Job){.action = ACTION_DETAILS, .browse = job.browse});
        }

        if (listed) {
            app_submit((Job){.action = ACTION_QUEUE_PLAYLIST});
            app_submit((Job){.action = ACTION_QUEUE});
            return;
        }

        if (!loaded) {
            return;
        }
    }

    app_submit(job);
}

bool app_connect(void) {
    app_action(ACTION_CONNECT);
    return true;
}
