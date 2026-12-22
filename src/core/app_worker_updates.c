#include "app_messages.h"
#include "app_workers_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Playback worker_engine_target(void) {
    Playback target;
    playback_reset(&target);
    target.has_device = true;
    snprintf(target.device_id, sizeof(target.device_id), "%s", app_state.view.engine_device_id);
    return target;
}

bool worker_engine_ready(void) {
    return app_state.view.engine == ENGINE_READY && app_state.view.engine_device_id[0];
}

bool worker_claim_radio_locked(const char *uri, unsigned session, bool need_empty) {
    bool claim = session == app_state.view.session_revision && !strncmp(uri, "spotify:track:", 14) &&
                 strcmp(uri, app_state.radio_guarded_uri) != 0 && (!need_empty || !app_state.up_next_count);

    if (claim) {
        app_state.radio_retry_ms = 0;
        copy_utf8(app_state.radio_guarded_uri, sizeof(app_state.radio_guarded_uri), uri);
    }

    return claim;
}

bool worker_finish_radio_locked(const CatalogItem *seed, const CatalogItem *tracks, unsigned count,
                                unsigned session, unsigned generation) {
    bool current = session == app_state.view.session_revision && generation == app_state.up_next_generation;

    if (!current) {
        return false;
    }

    if (count) {
        app_state.search_transition_until_ms = 0;
        app_append_up_next_locked(tracks, count);
    } else if (app_queue_playlist_mirror_locked() && !strcmp(seed->id, app_state.search_radio_seed.id)) {
        // A transient station lookup failure should not silence this search forever.
        app_state.radio_retry_ms = platform_milliseconds() + 15000;

        if (app_state.sync.next_ms > app_state.radio_retry_ms) {
            app_state.sync.next_ms = app_state.radio_retry_ms;
        }
    }

    snprintf(app_state.radio_guarded_uri, sizeof(app_state.radio_guarded_uri), "spotify:track:%s", seed->id);
    return count > 0;
}

bool worker_queue_search_radio(Spotify *spotify, const CatalogItem *seed, unsigned session,
                               unsigned generation) {
    CatalogItem *tracks = malloc(SONG_RADIO_LIMIT * sizeof(*tracks));
    unsigned count = tracks ? spotify_radio_tracks(spotify, seed, tracks, SONG_RADIO_LIMIT) : 0;

    platform_lock();
    const Playback *current = &app_state.view.playback;
    bool same_song = !strncmp(current->uri, "spotify:track:", 14) && !strcmp(current->uri + 14, seed->id);
    bool search = !strcmp(seed->id, app_state.search_radio_seed.id);
    if (search && !same_song && session == app_state.view.session_revision &&
        generation == app_state.up_next_generation && app_state.search_transition_until_ms) {
        // Release the claim so the matching playback event can retry.
        app_state.radio_guarded_uri[0] = 0;
    }

    bool queued = same_song && (search || worker_radio_fallback_locked(current)) &&
                  worker_finish_radio_locked(seed, tracks, count, session, generation);
    platform_unlock();

    free(tracks);

    if (queued) {
        app_queue_playlist_flush_pending();
    }

    app_wake();
    return queued;
}

void worker_apply_restored_controls(Spotify *spotify, const Playback *target) {
    if (!target || !target->has_device || !target->device_id[0]) {
        return;
    }

    if (target->volume_percent >= 0 && target->supports_volume) {
        spotify_volume(spotify, target, (unsigned)target->volume_percent);
    }

    spotify_options(spotify, target, true, target->shuffle ? 1u : 0u);
    spotify_options(spotify, target, false, (unsigned)target->repeat);
}

// A temporarily empty Web API queue cannot establish that a playlist has
// ended. The SDK can also omit the context while the app still knows the order.
bool worker_radio_fallback_locked(const Playback *playback) {
    if (!app_queue_controls_locked(playback) || playback->context_uri[0] || app_state.play_order_count ||
        app_state.view.jam.active) {
        return false;
    }

    const Queue *shown = &app_state.view.queue;
    bool known = shown->has_current && shown->count && !strncmp(playback->uri, "spotify:track:", 14) &&
                 !strcmp(playback->uri + 14, shown->current.id);
    return !known;
}

void worker_playback_followup(Spotify *spotify, const Playback *playback, unsigned flags, unsigned session) {
    app_up_next_sync(spotify, playback, flags & FOLLOW_TRACK_START ? "" : playback->uri, session);

    if (!(flags & FOLLOW_RADIO)) {
        return;
    }

    bool search = (flags & FOLLOW_SEED) != 0;

    if (!search) {
        Queue upcoming = {0};

        if (!spotify_queue(spotify, &upcoming) || upcoming.received || !upcoming.has_current ||
            strncmp(playback->uri, "spotify:track:", 14) || strcmp(playback->uri + 14, upcoming.current.id)) {
            return;
        }
    }

    platform_lock();
    const Playback *current = &app_state.view.playback;
    unsigned generation = app_state.up_next_generation;
    bool eligible = search ? !strncmp(current->uri, "spotify:track:", 14) &&
                                 !strcmp(current->uri + 14, app_state.search_radio_seed.id)
                           : worker_radio_fallback_locked(current);
    bool claimed = eligible && !strcmp(current->uri, playback->uri) &&
                   worker_claim_radio_locked(playback->uri, session, !search);
    platform_unlock();

    if (!claimed) {
        return;
    }

    CatalogItem seed = {.kind = ITEM_TRACK, .playable = true};
    copy_utf8(seed.id, sizeof(seed.id), playback->uri + 14);
    copy_utf8(seed.title, sizeof(seed.title), playback->title);
    copy_utf8(seed.detail, sizeof(seed.detail), playback->artist);

    if (worker_queue_search_radio(spotify, &seed, session, generation)) {
        app_up_next_sync(spotify, playback, playback->uri, session);
    }
}

void worker_run_devices(Spotify *spotify, const Job *job) {
    Devices devices;
    devices_reset(&devices);

    platform_lock();
    Devices previous = app_state.view.devices;
    platform_unlock();

    devices.selected = previous.selected;
    bool ok = spotify_devices(spotify, &devices);
    int engine = ok ? engine_find_device(&devices) : -1;
    bool sync_restored = false;
    Playback restored_target = {0};

    platform_lock();

    if (ok && job->session == app_state.view.session_revision) {
        app_state.view.devices = devices;
        ++app_state.view.devices_revision;
        snprintf(app_state.view.engine_device_id, sizeof(app_state.view.engine_device_id), "%s",
                 engine >= 0 ? devices.items[engine].id : "");

        if (app_state.restored_pending && engine >= 0) {
            const Device *dev = &devices.items[engine];

            if (!app_state.view.playback.has_device || !app_state.view.playback.device_id[0]) {
                app_state.view.playback.has_device = true;
                snprintf(app_state.view.playback.device_id, sizeof(app_state.view.playback.device_id), "%s",
                         dev->id);
                copy_utf8(app_state.view.playback.device, sizeof(app_state.view.playback.device), dev->name);
                app_state.view.playback.supports_volume = dev->supports_volume;
                app_state.view.playback.restricted = dev->restricted;
                ++app_state.view.playback_revision;
            }

            if (!app_state.restored_controls_synced) {
                app_state.restored_controls_synced = true;
                sync_restored = true;
                restored_target = app_state.view.playback;
            }
        }
    }

    platform_unlock();

    if (ok) {
        engine_device_seen(engine >= 0);
    }

    if (sync_restored) {
        worker_apply_restored_controls(spotify, &restored_target);
        app_wake();
    }
}

void worker_run_lyrics(const Job *job) {
    platform_lock();
    bool current = job->session == app_state.view.session_revision && app_state.lyrics_visible &&
                   lyrics_match(&app_state.view.lyrics, &job->target) &&
                   !strcmp(app_state.view.playback.uri, job->target.uri);
    uint64_t next = app_state.lyrics_next_request_ms;
    bool backed_off = next > platform_milliseconds() + 250;

    if ((!current || backed_off) && job->session == app_state.view.session_revision &&
        lyrics_match(&app_state.view.lyrics, &job->target)) {
        app_state.view.lyrics = (Lyrics){0};
    }

    platform_unlock();

    if (!current || backed_off) {
        return;
    }

    Lyrics lyrics;
    lyrics_fetch(&job->target, &lyrics, &next);
    platform_lock();
    app_state.lyrics_next_request_ms = next;

    if (job->session == app_state.view.session_revision &&
        lyrics_match(&app_state.view.lyrics, &job->target)) {
        app_state.view.lyrics = lyrics;
    }

    platform_unlock();
}

void worker_run_friends(const Job *job) {
    if (job->action == ACTION_FRIENDS_UNSUBSCRIBE) {
        friends_unsubscribe();
        return;
    }

    if (job->action == ACTION_FRIENDS_LOGOUT) {
        friends_logout();

        platform_lock();
        app_state.shared_queue.available = false;
        app_state.shared_queue.active = false;
        app_state.shared_queue.sync_ms = 0;
        app_messages_clear_locked();
        app_chat_clear_locked();
        app_jam_clear_locked();
        app_profile_social_clear_locked();
        app_state.view.friends = (Friends){
            .state = friends_available() ? FRIENDS_NEEDS_LOGIN : FRIENDS_ERROR,
            .revision = app_state.view.friends.revision + 1,
        };
        app_state.view.credits = (TrackCredits){
            .available = credits_available(),
            .revision = app_state.view.credits.revision + 1,
        };
        app_state.next_friends_ms = 0;
        platform_unlock();
        return;
    }

    if (job->action == ACTION_FRIENDS_LOGIN) {
        char error[160] = {0};
        bool cancelled = false;

        if (!friends_login(error, sizeof(error), &cancelled)) {
            platform_lock();
            app_jam_clear_locked();
            app_state.view.friends.connected = false;

            if (cancelled) {
                app_state.view.friends.state = FRIENDS_NEEDS_LOGIN;
                app_state.view.friends.error[0] = '\0';
            } else {
                app_state.view.friends.state = FRIENDS_ERROR;
                copy_utf8(app_state.view.friends.error, sizeof(app_state.view.friends.error),
                          error[0] ? error : "Could not connect Listening Activity.");
            }

            ++app_state.view.friends.revision;
            platform_unlock();
            return;
        }
    }

    Friends *fetched = calloc(1, sizeof(*fetched));

    if (!fetched) {
        platform_lock();
        app_state.view.friends.state = FRIENDS_ERROR;
        snprintf(app_state.view.friends.error, sizeof(app_state.view.friends.error),
                 "Out of memory loading Friend Activity.");
        ++app_state.view.friends.revision;
        platform_unlock();
        return;
    }

    platform_lock();
    fetched->revision = app_state.view.friends.revision;
    platform_unlock();

    bool needs_login = false;
    bool ok = friends_fetch(fetched, &needs_login);

    platform_lock();

    if (ok) {
        if (!app_state.shared_queue.available) {
            app_state.shared_queue.sync_ms = 0;
        }

        app_state.view.friends = *fetched;
        app_state.next_friends_ms = platform_milliseconds() + 60000;
    } else if (needs_login) {
        app_state.view.friends.state = FRIENDS_NEEDS_LOGIN;
        app_jam_clear_locked();
        app_state.view.friends.connected = false;
        app_state.view.friends.count = 0;
        copy_utf8(app_state.view.friends.error, sizeof(app_state.view.friends.error), fetched->error);
        ++app_state.view.friends.revision;
        app_state.next_friends_ms = 0;
    } else {
        app_state.view.friends.state = FRIENDS_ERROR;
        copy_utf8(app_state.view.friends.error, sizeof(app_state.view.friends.error), fetched->error);
        ++app_state.view.friends.revision;
        app_state.next_friends_ms = platform_milliseconds() + 60000;
    }

    platform_unlock();
    free(fetched);
}

void worker_run_credits(const Job *job) {
    if (!spotify_id_valid(job->item.id)) {
        return;
    }

    if (job->action == ACTION_CREDITS_LOGIN) {
        char error[160] = {0};
        bool cancelled = false;

        if (!friends_login(error, sizeof(error), &cancelled)) {
            platform_lock();

            if (!strcmp(app_state.view.credits.track_id, job->item.id)) {
                app_state.view.credits.signing_in = false;

                if (cancelled) {
                    app_state.view.credits.state = CREDITS_NEEDS_LOGIN;
                    app_state.view.credits.error[0] = '\0';
                } else {
                    app_state.view.credits.state = CREDITS_ERROR;
                    copy_utf8(app_state.view.credits.error, sizeof(app_state.view.credits.error),
                              error[0] ? error : "Could not connect to Spotify.");
                }

                ++app_state.view.credits.revision;
            }

            platform_unlock();
            return;
        }

        platform_lock();
        app_state.view.friends.connected = true;

        if (app_state.view.friends.state == FRIENDS_NEEDS_LOGIN) {
            app_state.view.friends.state = FRIENDS_IDLE;
            ++app_state.view.friends.revision;
        }

        if (!strcmp(app_state.view.credits.track_id, job->item.id)) {
            app_state.view.credits.signing_in = false;
            ++app_state.view.credits.revision;
        }

        platform_unlock();
        app_wake();
    }

    TrackCredits *fetched = calloc(1, sizeof(*fetched));

    if (!fetched) {
        platform_lock();

        if (!strcmp(app_state.view.credits.track_id, job->item.id)) {
            app_state.view.credits.state = CREDITS_ERROR;
            app_state.view.credits.signing_in = false;
            snprintf(app_state.view.credits.error, sizeof(app_state.view.credits.error),
                     "Out of memory loading song credits.");
            ++app_state.view.credits.revision;
        }

        platform_unlock();
        return;
    }

    platform_lock();

    if (strcmp(app_state.view.credits.track_id, job->item.id) != 0) {
        platform_unlock();
        free(fetched);
        return;
    }

    *fetched = app_state.view.credits;
    platform_unlock();

    bool needs_login = false;
    bool ok = credits_fetch(job->item.id, fetched, &needs_login);

    platform_lock();

    if (strcmp(app_state.view.credits.track_id, job->item.id) == 0) {
        if (ok) {
            app_state.view.credits = *fetched;
            app_state.view.friends.connected = true;
        } else if (needs_login) {
            app_state.view.credits.state = CREDITS_NEEDS_LOGIN;
            app_state.view.credits.signing_in = false;
            app_state.view.credits.role_count = 0;
            app_state.view.credits.source_count = 0;
            copy_utf8(app_state.view.credits.error, sizeof(app_state.view.credits.error), fetched->error);
            ++app_state.view.credits.revision;
        } else {
            app_state.view.credits.state = CREDITS_ERROR;
            app_state.view.credits.signing_in = false;
            copy_utf8(app_state.view.credits.error, sizeof(app_state.view.credits.error), fetched->error);
            ++app_state.view.credits.revision;
        }
    }

    platform_unlock();
    free(fetched);
}
