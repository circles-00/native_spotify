#include "app_workers_internal.h"
#include "cache_ttl.h"
#include "profile_social.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void run_job(Worker *worker, const Job *job);

static void work(void *argument) {
    Worker *worker = argument;

    for (;;) {
        platform_lock();

        if (!worker->count || app_state.shutting_down) {
            worker->running = false;
            platform_unlock();
            return;
        }

        Job job = worker->jobs[worker->head];
        worker->head = (worker->head + 1) % worker->capacity;
        --worker->count;
        worker->active = true;
        worker->action = job.action;
        platform_unlock();

        run_job(worker, &job);

        platform_lock();
        worker->active = false;
        platform_unlock();
        app_wake();
    }
}

bool app_submit(Job job) {
    Worker *worker = &app_state.workers[app_lane_for(job.action)];

    platform_lock();

    if (app_state.shutting_down || (job.session && job.session != app_state.view.session_revision) ||
        (job.action == ACTION_MORE && job.browse_seq != app_state.browse_seq) ||
        (job.local_seek && (!app_state.seek.pending || job.seq != app_state.seek.sequence))) {
        platform_unlock();
        return false;
    }

    job.session = app_state.view.session_revision;
    if (!job.local_seek) {
        job.seq = app_state.command_seq;
    }
    job.browse_seq = app_state.browse_seq;

    if (worker_transport(job.action) && worker->count) {
        Job *last = &worker->jobs[(worker->head + worker->count - 1) % worker->capacity];

        if (worker_same_transport(last, &job)) {
            *last = job;
            platform_unlock();
            return true;
        }
    }

    for (unsigned i = 0; i < worker->count; ++i) {
        Job *queued = &worker->jobs[(worker->head + i) % worker->capacity];

        if (worker_supersedes(queued->action, job.action)) {
            if (job.action == ACTION_HOME) {
                job.value |= queued->value;
            }

            *queued = job;
            platform_unlock();
            return true;
        }
    }

    if (worker->count == worker->capacity) {
        platform_unlock();
        return false;
    }

    worker->jobs[(worker->head + worker->count) % worker->capacity] = job;
    ++worker->count;
    bool start = !worker->running;
    worker->running = true;
    platform_unlock();

    if (start && !platform_start_thread(work, worker)) {
        platform_lock();
        worker->running = false;
        worker->count = 0;
        platform_unlock();
        return false;
    }

    return true;
}

static void session_started(Spotify *spotify, unsigned session) {
    app_replace_tokens(&spotify->tokens);

    bool shared = app_queue_playlist_available();
    bool resume_deferred = false;
    Job deferred_job = {0};

    platform_lock();
    bool current = session == app_state.view.session_revision;

    if (current) {
        app_queue_playlist_session_locked(shared);

        app_state.view.authenticated = true;
        app_state.view.connecting = false;
        app_state.view.loading_intro = false;
        app_state.startup_home_done = false;
        app_state.startup_library_done = false;
        app_state.view.status[0] = 0;

        if (app_state.has_deferred && app_state.view.engine == ENGINE_READY) {
            resume_deferred = true;
            deferred_job = app_state.deferred;
            deferred_job.session = session;
            app_state.has_deferred = false;
            app_state.view.playback_preparing = false;
        }
    }

    platform_unlock();
    app_wake();

    if (resume_deferred) {
        app_submit(deferred_job);
    }

    if (!current) {
        return;
    }

    if (shared) {
        app_submit((Job){.action = ACTION_QUEUE_PLAYLIST, .session = session});
    }

    app_submit((Job){.action = ACTION_SYNC});
    app_submit((Job){.action = ACTION_DEVICES});

    // NOTE: A sidebar and Home from the startup cache that Spotify confirmed within the cache TTL are
    // kept as they are; the content refresh in app_poll.c replaces them once the TTL runs out.
    int64_t now = (int64_t)time(NULL);
    platform_lock();
    bool fresh = session == app_state.view.session_revision && app_startup_cache_fresh_locked(now);

    if (fresh) {
        int64_t synced = app_state.library_synced_at < app_state.home_synced_at ? app_state.library_synced_at
                                                                                : app_state.home_synced_at;
        uint64_t remaining_ms = (uint64_t)(CONTENT_CACHE_TTL_SECONDS - (now - synced)) * 1000u;

        app_state.next_content_refresh_ms = platform_milliseconds() + remaining_ms;
        app_state.startup_home_done = true;
        app_state.startup_library_done = true;
        app_sync_startup_intro_locked();
    }

    platform_unlock();

    if (!fresh) {
        app_submit((Job){.action = ACTION_HOME});
    }

    if (!engine_starts_on_play()) {
        engine_start();
    }

    if (!fresh) {
        app_load_library(spotify, session);
    }

    app_wake();
}

static void run_session(Worker *worker, const Job *job) {
    Spotify *spotify = worker->spotify;
    platform_wipe(&spotify->tokens, sizeof(spotify->tokens));

    platform_lock();
    snprintf(spotify->client_id, sizeof(spotify->client_id), "%s", app_state.view.settings.client_id);
    platform_unlock();

    if (job->action == ACTION_DISCONNECT) {
        engine_forget();
        spotify_disconnect(spotify);

        Tokens empty = {0};
        app_replace_tokens(&empty);
        app_set_status(job->session, spotify->message);
        return;
    }

    bool ok = job->action == ACTION_RESTORE ? spotify_restore(spotify) : spotify_login(spotify);

    if (ok) {
        session_started(spotify, job->session);
    }

    if (!ok) {
        platform_lock();

        if (job->session == app_state.view.session_revision) {
            app_state.view.authenticated = false;
            app_state.view.connecting = false;
            app_state.view.loading_intro = false;

            if (job->action == ACTION_CONNECT) {
                snprintf(app_state.view.status, sizeof(app_state.view.status), "%s", spotify->message);
            }
        }

        platform_unlock();
    }

    platform_wipe(&spotify->tokens, sizeof(spotify->tokens));
}

void worker_run_sync(Spotify *spotify, const Job *job) {
    Playback playback;
    char device[DEVICE_ID_CAPACITY] = {0};
    platform_lock();

    if (job->session != app_state.view.session_revision) {
        platform_unlock();
        return;
    }

    // A poll started during a command could finish after the player lane becomes idle.
    if (job->seq != app_state.command_seq || app_command_pending()) {
        app_state.sync.next_ms = platform_milliseconds() + 100;
        platform_unlock();
        return;
    }

    unsigned engine_revision = app_state.sync.engine_revision;

    if (engine_has_local_playback() && worker_engine_ready() && !app_state.view.remote_selected) {
        copy_utf8(device, sizeof(device), app_state.view.engine_device_id);
    }

    platform_unlock();
    bool from_engine = device[0] && engine_playback(device, &playback);

    if (job->action == ACTION_SYNC_WEB && from_engine) {
        return;
    }

    if (job->action == ACTION_SYNC && engine_has_local_playback() && !from_engine) {
        app_submit((Job){.action = ACTION_SYNC_WEB, .session = job->session});
        return;
    }

    bool ok = from_engine;

    if (!from_engine) {
        worker_lane_begin(spotify);
        ok = spotify_playback(spotify, &playback) && (!device[0] || strcmp(device, playback.device_id));
    }

    uint64_t now = platform_milliseconds();
    bool check_radio = false;
    bool radio_seed = false;
    bool fetch_upcoming = false;
    bool applied = false;

    platform_lock();
    char previous_uri[sizeof(app_state.view.playback.uri)];
    copy_utf8(previous_uri, sizeof(previous_uri), app_state.view.playback.uri);

    bool engine_changed = engine_revision != app_state.sync.engine_revision;
    bool fresh = job->session == app_state.view.session_revision && job->seq == app_state.command_seq &&
                 !app_command_pending() && (!device[0] || !engine_changed);
    bool live_track = ok && (playback.uri[0] != 0 || playback.playing);

    bool changing_track = app_state.view.changing_track;
    bool refresh_options = false;
    bool settling = false;

    if (ok && fresh) {
        settling = (from_engine && changing_track && live_track && !playback.position_known &&
                    now < app_state.sync.track_until_ms) ||
                   player_sync_waiting(&app_state.sync, &playback, now);

        if (!settling && !app_state.seek.pending && !changing_track) {
            settling = player_transition_waiting(&app_state.view.playback,
                                                 app_state.view.playback_received_ms, &playback, now);
        }
    }

    if (ok && fresh && !settling) {
        player_sync_reconcile_volume(&app_state.sync, &playback, now);
        refresh_options = player_sync_reconcile_options(&app_state.sync, &playback, now);
    }

    SeekResult local_seek = SEEK_READY;

    if (ok && fresh && !settling && app_state.seek.pending && app_state.seek.local) {
        local_seek = player_seek_reconcile_local(&app_state.seek, &app_state.view.playback, &playback, now);

        if (local_seek == SEEK_TIMED_OUT) {
            snprintf(app_state.view.status, sizeof(app_state.view.status),
                     "Soloist did not reach the seek position.");
        }
    }

    if (ok && fresh && !settling && !app_state.has_deferred) {
        app_state.view.changing_track = false;
    }

    if (ok && fresh && !settling && app_state.restored_pending && !live_track) {
        if (playback.has_device && playback.device_id[0]) {
            app_state.view.playback.has_device = true;
            snprintf(app_state.view.playback.device_id, sizeof(app_state.view.playback.device_id), "%s",
                     playback.device_id);
            copy_utf8(app_state.view.playback.device, sizeof(app_state.view.playback.device),
                      playback.device);
            app_state.view.playback.restricted = playback.restricted;
            app_state.view.playback.supports_volume = playback.supports_volume;
            ++app_state.view.playback_revision;
        }
    } else if (ok && fresh && !settling && local_seek != SEEK_WAITING &&
               (app_state.seek.local ||
                player_seek_reconcile(&app_state.seek, &app_state.view.playback,
                                      app_state.view.playback_received_ms, &playback, now))) {
        if (live_track) {
            app_state.restored_pending = false;
        }

        Playback prev = app_state.view.playback;

        if (!changing_track && prev.playing && prev.uri[0] && playback.uri[0] &&
            strcmp(prev.uri, playback.uri) && !strcmp(prev.device_id, playback.device_id) &&
            prev.position_known && prev.duration_ms &&
            player_position(&prev, now - app_state.view.playback_received_ms) >= prev.duration_ms) {
            player_sync_expect_track(&app_state.sync, &prev, playback.device_id, "", false, now);
        }

        if (!from_engine && !prev.playing && !playback.playing && prev.position_known &&
            playback.position_known && !strcmp(prev.uri, playback.uri) &&
            !strcmp(prev.device_id, playback.device_id) &&
            llabs((long long)prev.position_ms - playback.position_ms) < 1000) {
            playback.position_ms = prev.position_ms;
        }

        fetch_upcoming = app_queue_prefetch_locked(&playback);

        if (app_queue_playlist_mirror_locked()) {
            if (strcmp(prev.uri, playback.uri) || strcmp(prev.device_id, playback.device_id)) {
                app_state.shared_queue.sync_ms = 0;
            }

            fetch_upcoming = false;
        }

        if (fetch_upcoming && app_state.view.jam.active && app_queue_live_locked()) {
            app_state.queue_track_due_ms = now + 1200;
            fetch_upcoming = false;
        }

        app_state.view.playback = playback;
        app_state.view.playback_received_ms = now;
        ++app_state.view.playback_revision;
        applied = true;

        if (playback.uri[0]) {
            bool changed = strcmp(prev.uri, playback.uri) != 0 || prev.shuffle != playback.shuffle ||
                           prev.repeat != playback.repeat || prev.volume_percent != playback.volume_percent;
            app_save_playback_locked(changed);
        }

        if (playback.playing && !strncmp(playback.context_uri, "spotify:playlist:", 17) &&
            spotify_id_valid(playback.context_uri + 17)) {
            const char *pl_id = playback.context_uri + 17;

            if (strcmp(pl_id, app_state.last_played_playlist_id) != 0) {
                app_record_playlist_used_locked(pl_id);
            }
        } else if (strncmp(playback.context_uri, "spotify:playlist:", 17) != 0) {
            app_state.last_played_playlist_id[0] = 0;
        }

        if (!strncmp(playback.uri, "spotify:track:", 14) && app_state.search_radio_seed.id[0] &&
            strcmp(playback.uri + 14, app_state.search_radio_seed.id) != 0 &&
            now >= app_state.search_transition_until_ms) {
            app_state.search_radio_seed = (CatalogItem){0};
        }

        bool seed_match = spotify_id_valid(app_state.search_radio_seed.id) &&
                          !strncmp(playback.uri, "spotify:track:", 14) &&
                          !strcmp(playback.uri + 14, app_state.search_radio_seed.id);
        if (seed_match && app_state.radio_retry_ms && now >= app_state.radio_retry_ms) {
            app_state.radio_guarded_uri[0] = 0;
            app_state.radio_retry_ms = 0;
        }

        bool near_end = playback.duration_ms > 0 && playback.position_known &&
                        (playback.position_ms >= playback.duration_ms ||
                         playback.duration_ms - playback.position_ms < 20000);
        // A search pick always gets its radio, even when the shared queue has
        // songs. The end-of-context fallback only fills an empty queue.
        check_radio =
            app_state.view.settings.search_radio && playback.playing && playback.repeat == REPEAT_OFF &&
            !strncmp(playback.uri, "spotify:track:", 14) &&
            strcmp(playback.uri, app_state.radio_guarded_uri) != 0 &&
            (seed_match || (near_end && !app_state.up_next_count && worker_radio_fallback_locked(&playback)));
        radio_seed = seed_match;
    }

    if (job->session == app_state.view.session_revision) {
        uint64_t retry_at = from_engine ? 0 : spotify->retry_at * 1000;
        player_sync_received(&app_state.sync, now, ok, app_state.view.playback.playing, retry_at);

        // The local engine has its own timing. Remote Connect events wake us on
        // transport changes. Keep a safety check and the existing end-of-track work.
        if (applied && !from_engine && !app_state.sync.settling && app_queue_live_locked()) {
            app_state.sync.next_ms = now + 60000;

            if (playback.playing && playback.position_known && playback.duration_ms > playback.position_ms) {
                unsigned remaining = playback.duration_ms - playback.position_ms;

                if (remaining >= 20000 && remaining < 80000) {
                    app_state.sync.next_ms = now + remaining - 19999;
                } else if (remaining < 20000 && app_state.up_next_count) {
                    app_state.sync.next_ms = now + 5000;
                }
            }
        }

        if (!fresh || settling || refresh_options || ((ok || device[0]) && app_state.seek.pending)) {
            app_state.sync.next_ms = now + (from_engine ? 100 : 300);
        }

        if (applied) {
            player_sync_schedule_end(&app_state.sync, &playback, now);
        }

        if (engine_changed) {
            app_state.sync.next_ms = now;
        } else if (app_state.sync.next_ms < retry_at) {
            app_state.sync.next_ms = retry_at;
        }
    }

    platform_unlock();

    if (applied && strcmp(previous_uri, playback.uri)) {
        app_wake();
    }

    if (fetch_upcoming) {
        app_submit((Job){.action = ACTION_QUEUE_PANEL, .session = job->session});
    }

    if (applied) {
        unsigned flags = (strcmp(previous_uri, playback.uri) ? FOLLOW_TRACK_START : 0) |
                         (check_radio ? FOLLOW_RADIO : 0) | (check_radio && radio_seed ? FOLLOW_SEED : 0);

        if (from_engine) {
            app_submit((Job){.action = ACTION_PLAYBACK_FOLLOWUP,
                             .target = playback,
                             .value = flags,
                             .session = job->session});
        } else {
            worker_playback_followup(spotify, &playback, flags, job->session);
        }
    }

    if (!from_engine) {
        worker_lane_end(spotify);
    }
}

static void run_job(Worker *worker, const Job *job) {
    if (job->action == ACTION_ANNOUNCEMENTS || job->action == ACTION_SAVE_DISMISSALS) {
        app_run_announcements(job->action);
        return;
    }

    if (job->action == ACTION_LYRICS) {
        worker_run_lyrics(job);
        return;
    }

    if (job->action == ACTION_FRIENDS_LOGIN || job->action == ACTION_FRIENDS_FETCH ||
        job->action == ACTION_FRIENDS_UNSUBSCRIBE || job->action == ACTION_FRIENDS_LOGOUT) {
        worker_run_friends(job);
        return;
    }

    if (job->action == ACTION_MESSAGES) {
        worker_run_messages(job);
        return;
    }

    if (job->action == ACTION_JAM) {
        app_run_jam(job);
        return;
    }

    if (job->action == ACTION_QUEUE_CLEAR_SHARED) {
        app_run_clear_shared_queue(job);
        return;
    }

    if (job->action == ACTION_CHAT) {
        worker_run_chat(job);
        return;
    }

    if (job->action == ACTION_CREDITS_FETCH || job->action == ACTION_CREDITS_LOGIN) {
        worker_run_credits(job);
        return;
    }

    if (job->action == ACTION_PROFILE_SOCIAL || job->action == ACTION_PROFILE_PEOPLE) {
        worker_run_profile(job);
        return;
    }

    Spotify *spotify = worker->spotify;
    spotify->last_status = 0;

    if (job->action == ACTION_RESTORE || job->action == ACTION_CONNECT || job->action == ACTION_DISCONNECT) {
        run_session(worker, job);
        return;
    }

    platform_lock();
    bool current = job->session == app_state.view.session_revision &&
                   ((job->action != ACTION_DETAILS && job->action != ACTION_SAVE_COLLECTION) ||
                    job->browse_seq == app_state.browse_seq);
    bool authenticated = app_state.view.authenticated;
    platform_unlock();

    // The playlist uses the bridge session exclusively. It must not queue behind
    // Web API token refresh, album metadata, or playback commands.
    if (job->action == ACTION_QUEUE_PLAYLIST) {
        if (current && authenticated) {
            app_run_queue_playlist(job);
        }

        return;
    }

    if (job->action == ACTION_SYNC || job->action == ACTION_SYNC_WEB) {
        if (current && authenticated) {
            worker_run_sync(spotify, job);
        }
        return;
    }

    if (!current || !app_signed_in()) {
        static const char connect_message[] = "Connect your Spotify account first.";

        if (job->action == ACTION_LIKE_STATUS) {
            app_finish_like_status(job, NULL);
            return;
        }

        if (job->action == ACTION_LIKED_SYNC) {
            app_finish_liked_sync(job, false);
            return;
        }

        if (job->action == ACTION_PLAYLIST_ADD_TRACK) {
            app_finish_playlist_add(job, connect_message);
            return;
        }

        if (job->action == ACTION_TOGGLE_LIKE) {
            app_finish_song_like(job, connect_message);
            return;
        }

        if (job->action == ACTION_PROFILE_TOP) {
            app_profile_top_abort(job, connect_message);
            return;
        }

        platform_lock();

        if (current && app_lane_for(job->action) == LANE_CONTENT) {
            app_state.view.list.loading = false;

            if (job->action == ACTION_HOME) {
                app_state.view.home_refresh_mask &= ~(job->value & HOME_CACHE_ALL);
            }

            snprintf(app_state.view.status, sizeof(app_state.view.status), "%s", connect_message);
        }

        platform_unlock();
        return;
    }

    worker_lane_begin(spotify);

    if (app_lane_for(job->action) != LANE_CONTENT) {
        app_run_player(spotify, job);
    }

    if (app_lane_for(job->action) == LANE_CONTENT) {
        app_run_content(spotify, job);
    }

    worker_lane_end(spotify);
}

static void engine_changed(EngineState state, const char *message) {
    platform_lock();
    app_state.view.engine = state;
    snprintf(app_state.view.engine_message, sizeof(app_state.view.engine_message), "%s", message);

    if (state == ENGINE_STARTING || state == ENGINE_PAIRING) {
        app_state.next_devices_ms = 0;
    }

    bool resume = state == ENGINE_READY && app_state.has_deferred && !app_state.view.connecting;
    Job job = app_state.deferred;

    if (resume) {
        app_state.has_deferred = false;
        app_state.view.playback_preparing = false;
        app_state.view.status[0] = 0;
        job.session = app_state.view.session_revision;

        if (job.action == ACTION_PLAY) {
            job.target = app_state.view.playback;
        }

        if (job.action == ACTION_TRANSFER) {
            copy_utf8(job.device.id, sizeof(job.device.id), app_state.view.engine_device_id);
        }
    }

    if ((state == ENGINE_FAILED || state == ENGINE_NEEDS_KEY) && app_state.has_deferred) {
        app_state.has_deferred = false;
        app_state.view.playback_preparing = false;
        app_state.view.status[0] = 0;
        ++app_state.view.setup_revision;
    }

    platform_unlock();

    if (resume) {
        app_submit(job);
    }

    app_wake();
}

void app_workers_configure(void) {
    worker_configure_lanes();
    engine_configure(engine_changed);
}
