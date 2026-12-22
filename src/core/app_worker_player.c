#include "app_workers_internal.h"

#include <stdio.h>
#include <string.h>

static EngineCommand local_command(Spotify *spotify, const Playback *target, const char *command,
                                   unsigned value, unsigned session) {
    platform_lock();
    bool local = engine_has_local_playback() && target->has_device &&
                 ((app_state.view.engine_device_id[0] &&
                   !strcmp(target->device_id, app_state.view.engine_device_id)) ||
                  !strcmp(target->device, engine_device_name()));
    bool ready = session == app_state.view.session_revision && worker_engine_ready();
    platform_unlock();

    if (!local) {
        return ENGINE_COMMAND_UNAVAILABLE;
    }

    EngineCommand result = ready ? engine_command(command, value) : ENGINE_COMMAND_UNAVAILABLE;

    if (result == ENGINE_COMMAND_UNCONFIRMED) {
        snprintf(spotify->message, sizeof(spotify->message),
                 engine_uses_web_fallback() ? "Playback engine did not confirm the command."
                                            : "Soloist did not confirm the command.");
    } else if (result == ENGINE_COMMAND_UNAVAILABLE) {
        if (engine_uses_web_fallback()) {
            return ENGINE_COMMAND_UNAVAILABLE;
        }

        snprintf(spotify->message, sizeof(spotify->message), "Soloist could not run this playback command.");
        return ENGINE_COMMAND_REJECTED;
    }

    return result;
}

bool app_skip_command(Spotify *spotify, const Playback *target, const char *command, unsigned session) {
    EngineCommand result = local_command(spotify, target, command, 0, session);
    return result == ENGINE_COMMAND_UNAVAILABLE ? spotify_command(spotify, target, command)
                                                : result == ENGINE_COMMAND_ACCEPTED;
}

bool app_enqueue_command(Spotify *spotify, const Playback *target, const CatalogItem *item,
                         unsigned session) {
    if (item->kind == ITEM_TRACK && spotify_id_valid(item->id)) {
        char command[64];
        snprintf(command, sizeof(command), "enqueue:spotify:track:%s", item->id);
        EngineCommand result = local_command(spotify, target, command, 0, session);

        if (result != ENGINE_COMMAND_UNAVAILABLE) {
            return result == ENGINE_COMMAND_ACCEPTED;
        }
    }

    return spotify_enqueue(spotify, target, item);
}

static Playback restored_target(const Playback *target, const Playback *restored, bool local,
                                const Device *engine) {
    Playback result = target->has_device ? *target : *restored;

    if (!result.has_device && local) {
        result.has_device = true;
        snprintf(result.device_id, sizeof(result.device_id), "%s", engine->id);
    }

    return result;
}

void app_run_player(Spotify *spotify, const Job *job) {
    if (job->action == ACTION_SEARCH_RADIO) {
        platform_lock();
        bool current = app_queue_playlist_mirror_locked() && app_state.view.settings.search_radio &&
                       app_state.view.playback.repeat == REPEAT_OFF &&
                       job->value == app_state.up_next_generation &&
                       !strcmp(job->item.id, app_state.search_radio_seed.id) &&
                       !strcmp(job->target.uri, app_state.view.playback.uri) &&
                       worker_claim_radio_locked(job->target.uri, job->session, false);
        platform_unlock();

        if (current) {
            worker_queue_search_radio(spotify, &job->item, job->session, job->value);
        }

        return;
    }

    if (job->action == ACTION_PLAYBACK_FOLLOWUP) {
        platform_lock();
        bool current = job->session == app_state.view.session_revision && !app_state.view.changing_track &&
                       !strcmp(job->target.uri, app_state.view.playback.uri);
        platform_unlock();

        if (current) {
            worker_playback_followup(spotify, &job->target, job->value, job->session);
        }
        return;
    }

    if (job->action == ACTION_DEVICES) {
        worker_run_devices(spotify, job);
        return;
    }

    if (job->action == ACTION_LIKED_SYNC) {
        app_run_liked_sync(spotify, job);
        return;
    }

    if (job->action == ACTION_LIKE_STATUS) {
        bool liked[LIKE_CHECK_LIMIT];
        bool ok = spotify_songs_liked(spotify, (const char (*)[23])job->track_ids, job->track_count, liked);
        app_finish_like_status(job, ok ? liked : NULL);
        return;
    }

    platform_lock();
    Playback target = job->target;

    if (job->local_seek) {
        if (!app_state.seek.pending || job->seq != app_state.seek.sequence || app_state.view.changing_track ||
            app_state.view.remote_selected || strcmp(target.uri, app_state.view.playback.uri) ||
            strcmp(target.device_id, app_state.view.playback.device_id)) {
            if (job->seq == app_state.seek.sequence) {
                app_state.seek.pending = false;
            }
            platform_unlock();
            return;
        }

        app_state.seek_sent_ms = platform_milliseconds();
        app_state.seek.dispatched_ms = app_state.seek_sent_ms;
    }

    bool local = !app_state.view.remote_selected && worker_engine_ready();
    bool soloist = local && engine_has_local_playback();
    bool local_pause = job->action == ACTION_PAUSE && !target.has_device && local;
    bool restored_now = app_state.restored_pending && job->session == app_state.view.session_revision;
    Playback restored_copy = app_state.view.playback;
    bool shared = app_queue_playlist_mirror_locked();
    unsigned queue_generation = app_state.up_next_generation;
    Queue restored_queue = app_state.view.queue;

    if (shared) {
        restored_copy.context_uri[0] = 0;
        restored_queue = (Queue){0};

        if (job->action == ACTION_NEXT) {
            app_queue_target_locked(target.device_id);

            if (restored_now && app_state.up_next_count) {
                restored_queue.items[0] = app_state.up_next[0];
                restored_queue.count = 1;
            }
        }
    }

    if (local_pause || (soloist && !target.has_device && job->action == ACTION_PLAY) ||
        ((job->action == ACTION_PLAY_ITEM || job->action == ACTION_RADIO ||
          (job->action == ACTION_PLAY && restored_now)) &&
         local)) {
        target = worker_engine_target();
    }

    Device engine = {.supports_volume = true};
    snprintf(engine.id, sizeof(engine.id), "%s", app_state.view.engine_device_id);
    platform_unlock();

    bool accepted = false;

    switch (job->action) {
    case ACTION_PREVIOUS:
        accepted = app_skip_command(spotify, &target, "previous", job->session);
        break;
    case ACTION_PLAY:
        if (restored_now && restored_copy.uri[0] && (target.has_device || local)) {
            Playback play_target = restored_target(&target, &restored_copy, local, &engine);

            accepted = spotify_play_restored(spotify, &play_target, &restored_copy, &restored_queue);

            if (accepted) {
                worker_apply_restored_controls(spotify, &restored_copy);
                platform_lock();

                if (job->session == app_state.view.session_revision) {
                    app_state.restored_pending = false;
                }

                platform_unlock();
            }
        } else {
            accepted = target.has_device ? app_skip_command(spotify, &target, "play", job->session)
                       : local           ? spotify_transfer(spotify, &engine, true)
                                         : false;
        }

        if (!target.has_device && !local) {
            snprintf(spotify->message, sizeof(spotify->message), "Choose a track to start playing.");
        }
        break;
    case ACTION_PAUSE:
        if (!target.has_device) {
            accepted = true;
            break;
        }

        if (local_pause && !soloist) {
            Playback current;

            if (spotify_playback(spotify, &current)) {
                accepted = !current.has_device || !current.playing;
            }
        }

        accepted = accepted || app_skip_command(spotify, &target, "pause", job->session);
        break;
    case ACTION_NEXT:
        if (restored_now && restored_queue.count > 0 && (target.has_device || local)) {
            Playback next_pb = restored_copy;
            next_pb.context_uri[0] = 0;
            next_pb.position_ms = 0;
            snprintf(next_pb.uri, sizeof(next_pb.uri), "spotify:%s:%s",
                     restored_queue.items[0].kind == ITEM_EPISODE ? "episode" : "track",
                     restored_queue.items[0].id);
            Queue shifted = restored_queue;

            if (shifted.count > 1) {
                memmove(shifted.items, shifted.items + 1, (shifted.count - 1) * sizeof(shifted.items[0]));
            }

            --shifted.count;
            Playback play_target = restored_target(&target, &restored_copy, local, &engine);

            accepted = spotify_play_restored(spotify, &play_target, &next_pb, &shifted);

            if (accepted) {
                worker_apply_restored_controls(spotify, &restored_copy);
                platform_lock();

                if (job->session == app_state.view.session_revision) {
                    app_state.restored_pending = false;
                    if (shared && queue_generation == app_state.up_next_generation &&
                        app_state.up_next_count &&
                        !strcmp(app_state.up_next[0].id, restored_queue.items[0].id)) {
                        copy_utf8(app_state.handoff_id, sizeof(app_state.handoff_id),
                                  restored_queue.items[0].id);
                    } else if (!shared) {
                        app_state.view.queue = shifted;
                    }
                }

                platform_unlock();
            }
        } else {
            accepted = app_up_next_skip(spotify, &target, job->session);
        }
        break;
    case ACTION_PLAY_ITEM: {
        if (job->track_count) {
            accepted = spotify_play_tracks(spotify, &target, job->track_ids, job->track_count);
        } else {
            EngineCommand result = ENGINE_COMMAND_UNAVAILABLE;
            const char *type = job->item.kind == ITEM_TRACK      ? "track"
                               : job->item.kind == ITEM_EPISODE  ? "episode"
                               : job->item.kind == ITEM_ALBUM    ? "album"
                               : job->item.kind == ITEM_PLAYLIST ? "playlist"
                                                                 : NULL;
            bool offset =
                (job->item.kind == ITEM_TRACK || job->item.kind == ITEM_EPISODE) &&
                (job->browse.kind == BROWSE_ALBUM_TRACKS || job->browse.kind == BROWSE_PLAYLIST_TRACKS ||
                 (job->browse.kind == BROWSE_SAVED_TRACKS && job->browse.owner_id[0]));

            if (!offset && type && spotify_id_valid(job->item.id)) {
                char command[64];
                snprintf(command, sizeof(command), "play:spotify:%s:%s", type, job->item.id);
                result = local_command(spotify, &target, command, 0, job->session);
            }

            accepted = result == ENGINE_COMMAND_UNAVAILABLE
                           ? spotify_play_item(spotify, &target, &job->item, &job->browse)
                           : result == ENGINE_COMMAND_ACCEPTED;
        }

        if (!accepted && job->browse.kind == BROWSE_SAVED_TRACKS && job->browse.owner_id[0] &&
            (spotify->last_status == 400 || spotify->last_status == 404)) {
            accepted =
                spotify_play_item(spotify, &target, &job->item, &(BrowseRequest){.kind = BROWSE_SEARCH});
        }

        if (accepted) {
            platform_lock();

            if (job->session == app_state.view.session_revision) {
                app_queue_target_locked(target.device_id);
                app_state.restored_pending = false;
                app_save_playback_locked(true);
            }

            bool search = shared && job->session == app_state.view.session_revision &&
                          job->item.kind == ITEM_TRACK && app_state.view.settings.search_radio &&
                          !strcmp(job->item.id, app_state.search_radio_seed.id);
            Playback playing = app_state.view.playback;
            platform_unlock();

            if (search) {
                // Start station lookup as soon as playback is accepted. A later
                // playback event shares the same per-track claim.
                app_submit((Job){.action = ACTION_SEARCH_RADIO,
                                 .session = job->session,
                                 .target = playing,
                                 .item = job->item,
                                 .value = queue_generation});
            }
        }

        break;
    }
    case ACTION_TRANSFER:
        accepted = spotify_transfer(spotify, &job->device, job->target.playing);

        if (accepted) {
            platform_lock();
            if (job->session == app_state.view.session_revision) {
                app_queue_target_locked(job->device.id);
                app_state.shared_queue.sync_ms = 0;
                app_state.view.remote_selected = strcmp(job->device.id, app_state.view.engine_device_id) != 0;
            }
            app_state.next_devices_ms = 0;
            platform_unlock();
        }
        break;
    case ACTION_SEEK: {
        if (restored_now) {
            accepted = true;
        } else {
            char command[sizeof(target.uri) + sizeof("seek:")];
            snprintf(command, sizeof(command), "seek:%s", target.uri);
            EngineCommand result = local_command(spotify, &target, command, job->value, job->session);
            if (result == ENGINE_COMMAND_UNAVAILABLE && job->local_seek) {
                snprintf(spotify->message, sizeof(spotify->message), "Soloist is not available for seeking.");
            }
            accepted = result == ENGINE_COMMAND_ACCEPTED ||
                       (result == ENGINE_COMMAND_UNAVAILABLE && !job->local_seek &&
                        spotify_seek(spotify, &target, job->value));
        }
        break;
    }
    case ACTION_VOLUME: {
        EngineCommand result = playback_can_volume(&target)
                                   ? local_command(spotify, &target, "volume", job->value, job->session)
                                   : ENGINE_COMMAND_UNAVAILABLE;
        accepted = result == ENGINE_COMMAND_UNAVAILABLE ? spotify_volume(spotify, &target, job->value)
                                                        : result == ENGINE_COMMAND_ACCEPTED;

        if (!accepted && restored_now) {
            accepted = true;
        }
        break;
    }
    case ACTION_SHUFFLE:
    case ACTION_REPEAT: {
        bool shuffle = job->action == ACTION_SHUFFLE;
        EngineCommand result = ENGINE_COMMAND_UNAVAILABLE;
        if (shuffle) {
            result = local_command(spotify, &target, "shuffle", job->value, job->session);
        } else {
            bool track = job->value == REPEAT_TRACK;
            result =
                local_command(spotify, &target, track ? "repeat_context" : "repeat_track", 0, job->session);
            if (result == ENGINE_COMMAND_ACCEPTED) {
                result = local_command(spotify, &target, track ? "repeat_track" : "repeat_context",
                                       job->value != REPEAT_OFF, job->session);
            }
        }

        accepted = result == ENGINE_COMMAND_UNAVAILABLE
                       ? spotify_options(spotify, &target, shuffle, job->value)
                       : result == ENGINE_COMMAND_ACCEPTED;

        if (!accepted && restored_now) {
            accepted = true;
        }

        if (job->action == ACTION_REPEAT && accepted && job->value == REPEAT_OFF) {
            platform_lock();
            bool should_queue = app_state.view.settings.search_radio &&
                                spotify_id_valid(app_state.search_radio_seed.id) &&
                                !strncmp(app_state.view.playback.uri, "spotify:track:", 14) &&
                                !strcmp(app_state.view.playback.uri + 14, app_state.search_radio_seed.id) &&
                                worker_claim_radio_locked(app_state.view.playback.uri, job->session, false);
            CatalogItem seed = app_state.search_radio_seed;
            unsigned generation = app_state.up_next_generation;
            platform_unlock();

            if (should_queue) {
                worker_queue_search_radio(spotify, &seed, job->session, generation);
            }
        }
        break;
    }
    case ACTION_ENQUEUE:
        if (restored_now && spotify_id_valid(job->item.id)) {
            platform_lock();

            if (job->session == app_state.view.session_revision && app_state.view.queue.count < QUEUE_LIMIT) {
                app_state.view.queue.items[app_state.view.queue.count++] = job->item;
                app_state.view.queue.received = app_state.view.queue.count;
                app_save_playback_locked(true);
            }

            platform_unlock();
            accepted = true;
            break;
        }

        accepted = app_enqueue_command(spotify, &target, &job->item, job->session);

        platform_lock();

        bool refresh = job->session == app_state.view.session_revision && !app_state.view.jam.active;

        if (accepted && job->session == app_state.view.session_revision && app_state.view.jam.active) {
            app_queue_expect_push_locked();
        }

        platform_unlock();

        if (refresh) {
            app_submit((Job){.action = ACTION_QUEUE_PANEL, .session = job->session});
        }
        break;
    case ACTION_RADIO:
        if (shared) {
            CatalogItem tracks[SONG_RADIO_LIMIT];
            unsigned count = spotify_radio_tracks(spotify, &job->item, tracks, SONG_RADIO_LIMIT);

            if (count) {
                char first[1][23];
                copy_utf8(first[0], sizeof(first[0]), tracks[0].id);
                accepted = spotify_play_tracks(spotify, &target, (const char (*)[23])first, 1);

                platform_lock();

                if (accepted && job->session == app_state.view.session_revision &&
                    queue_generation == app_state.up_next_generation && app_queue_playlist_mirror_locked()) {
                    app_queue_target_locked(target.device_id);
                    app_append_up_next_locked(tracks + 1, count - 1);
                }

                platform_unlock();
                app_queue_playlist_flush_pending();
            } else {
                snprintf(spotify->message, sizeof(spotify->message),
                         "Could not find radio tracks for this selection.");
            }
        } else {
            accepted = spotify_play_radio(spotify, &target, &job->item, true);
        }

        if (accepted) {
            platform_lock();

            if (job->session == app_state.view.session_revision) {
                app_state.restored_pending = false;
            }

            platform_unlock();
        }
        break;
    default:
        break;
    }

    if (!accepted && !job->retried_engine && local && engine_uses_web_fallback() &&
        spotify->last_status == 404 &&
        (job->action == ACTION_PLAY || job->action == ACTION_PLAY_ITEM || job->action == ACTION_RADIO)) {
        Job retry = *job;
        retry.retried_engine = true;

        platform_lock();

        if (job->session == app_state.view.session_revision) {
            app_state.deferred = retry;
            app_state.has_deferred = true;
            app_state.view.playback_preparing = true;
            app_state.view.engine_device_id[0] = 0;
            app_state.view.status[0] = 0;
        }

        platform_unlock();
        spotify->message[0] = 0;
        engine_restart();
        app_wake();
        return;
    }

    if (!accepted && worker_transport(job->action) && target.has_device && spotify->last_status == 403) {
        char message[sizeof(spotify->message)];
        copy_utf8(message, sizeof(message), spotify->message);
        Playback current;
        accepted = spotify_playback(spotify, &current) && current.has_device &&
                   !strcmp(current.device_id, target.device_id) &&
                   current.playing == (job->action == ACTION_PLAY);

        if (!accepted) {
            copy_utf8(spotify->message, sizeof(spotify->message), message);
        }
    }

    platform_lock();

    if (job->action == ACTION_SEEK) {
        player_seek_completed(&app_state.seek, job->seq, platform_milliseconds(), accepted);
    }

    const Worker *worker = &app_state.workers[LANE_PLAYER];
    bool volume_superseded = job->action == ACTION_VOLUME &&
                             (app_state.volume_due_ms != 0 || worker_queued_action(worker, ACTION_VOLUME));
    bool superseded =
        volume_superseded || (worker->count && worker_same_transport(job, &worker->jobs[worker->head]));

    if (job->session == app_state.view.session_revision && !superseded) {
        uint64_t now = platform_milliseconds();

        if (job->action != ACTION_VOLUME || !accepted) {
            player_sync_requested(&app_state.sync, now);
        }

        if (job->action == ACTION_PLAY_ITEM || job->action == ACTION_NEXT || job->action == ACTION_PREVIOUS ||
            job->action == ACTION_TRANSFER || job->action == ACTION_RADIO) {
            app_state.sync.track_until_ms = 0;

            if (accepted && target.has_device && job->action != ACTION_TRANSFER &&
                job->action != ACTION_RADIO) {
                const char *expected = "";
                const char *uri = app_state.view.playback.uri;

                if (job->action == ACTION_PLAY_ITEM && job->seq == app_state.command_seq &&
                    (job->item.kind == ITEM_TRACK || job->item.kind == ITEM_EPISODE) &&
                    strcmp(uri, job->target.uri)) {
                    expected = uri;
                }

                player_sync_expect_track(&app_state.sync, &job->target, target.device_id, expected,
                                         job->action != ACTION_NEXT, now);
            }
        }

        // The player lane is ordered. Only a later command for the same control replaces its expectation.
        if (worker_transport(job->action)) {
            app_state.sync.transport_until_ms = 0;

            if (accepted && target.has_device) {
                player_sync_expect_playing(&app_state.sync, target.device_id, job->action == ACTION_PLAY,
                                           now);
            }
        }

        if (job->action == ACTION_SHUFFLE || job->action == ACTION_REPEAT) {
            bool shuffle = job->action == ACTION_SHUFFLE;

            if (accepted && target.has_device) {
                player_sync_expect_option(&app_state.sync, target.device_id, shuffle, job->value, now);

                // Persist the reconciled settings on the next playback sync.
                app_state.playback_saved_ms = 0;
            } else if (shuffle) {
                app_state.sync.shuffle_until_ms = 0;
            } else {
                app_state.sync.repeat_until_ms = 0;
            }
        }

        if (accepted && target.has_device && job->action == ACTION_VOLUME &&
            app_state.view.playback.has_device &&
            !strcmp(target.device_id, app_state.view.playback.device_id) &&
            app_state.view.playback.volume_percent == (int)job->value) {
            player_sync_expect_volume(&app_state.sync, target.device_id, (int)job->value, now);
            app_save_playback_locked(true);
        }

        if (!accepted && job->action == ACTION_VOLUME && app_state.sync.volume_until_ms &&
            !strcmp(target.device_id, app_state.sync.volume_device) &&
            app_state.sync.volume_percent == (int)job->value) {
            app_state.sync.volume_until_ms = 0;
        }

        if (!job->local_seek || job->seq == app_state.seek.sequence) {
            snprintf(app_state.view.status, sizeof(app_state.view.status), "%s",
                     accepted ? "" : spotify->message);
        }
    }

    platform_unlock();
}
