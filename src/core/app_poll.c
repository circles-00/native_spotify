#include "app_content_internal.h"
#include "app_session_internal.h"
#include "cache_ttl.h"

#include <stdio.h>
#include <string.h>

static void lyrics_visible(bool visible, bool mini) {
    platform_lock();

    if (mini) {
        app_state.mini_lyrics_visible = visible;
    } else {
        app_state.main_lyrics_visible = visible;
    }

    visible = app_state.main_lyrics_visible || app_state.mini_lyrics_visible;
    bool changed = app_state.lyrics_visible != visible;
    app_state.lyrics_visible = visible;

    if (changed && visible) {
        app_state.next_paint_ms = 0;

        if (app_state.view.lyrics.state == LYRICS_ERROR) {
            app_state.view.lyrics = (Lyrics){0};
        }
    }

    platform_unlock();

    if (changed) {
        app_wake();
    }
}

void app_lyrics_visible(bool visible) {
    lyrics_visible(visible, false);
}

void app_mini_lyrics_visible(bool visible) {
    lyrics_visible(visible, true);
}

void app_friends_visible(bool visible) {
    bool fetch_now = false;
    bool unsub_now = false;

    platform_lock();
    bool changed = app_state.friends_visible != visible;
    app_state.friends_visible = visible;

    if (visible && friends_available()) {
        if (app_state.view.friends.connected) {
            if (app_state.view.friends.count == 0) {
                app_state.view.friends.state = FRIENDS_LOADING;
                ++app_state.view.friends.revision;
            }

            app_state.next_friends_ms = platform_milliseconds() + 60000;
            fetch_now = true;
        }
    } else if (!visible && changed && friends_available() && app_state.view.friends.connected) {
        unsub_now = true;
    }

    platform_unlock();

    if (fetch_now) {
        app_submit((Job){.action = ACTION_FRIENDS_FETCH});
    } else if (unsub_now) {
        app_submit((Job){.action = ACTION_FRIENDS_UNSUBSCRIBE});
    }

    if (changed || fetch_now) {
        app_wake();
    }
}

static void friends_loading_locked(void) {
    app_state.view.friends.state = FRIENDS_LOADING;
    app_state.view.friends.error[0] = '\0';
    ++app_state.view.friends.revision;
}

void app_friends_login(void) {
    if (!friends_available()) {
        return;
    }

    platform_lock();
    friends_loading_locked();
    platform_unlock();

    app_submit((Job){.action = ACTION_FRIENDS_LOGIN});
    app_wake();
}

void app_friends_cancel_login(void) {
    if (!friends_available()) {
        return;
    }

    friends_cancel_login();

    platform_lock();

    if (app_state.view.friends.state == FRIENDS_LOADING && !app_state.view.friends.connected) {
        app_state.view.friends.state = FRIENDS_NEEDS_LOGIN;
        app_state.view.friends.error[0] = '\0';
        ++app_state.view.friends.revision;
    }

    platform_unlock();
    app_wake();
}

void app_friends_refresh(void) {
    if (!friends_available()) {
        return;
    }

    platform_lock();
    friends_loading_locked();
    app_state.next_friends_ms = platform_milliseconds() + 60000;
    platform_unlock();

    app_submit((Job){.action = ACTION_FRIENDS_FETCH});
    app_wake();
}

void app_friends_logout(void) {
    if (!friends_available()) {
        return;
    }

    app_submit((Job){.action = ACTION_FRIENDS_LOGOUT});
    app_wake();
}

bool app_friends_play(unsigned index) {
    CatalogItem item = {0};

    platform_lock();
    bool ok = index < app_state.view.friends.count &&
              friends_track_item(&app_state.view.friends.items[index], &item);
    platform_unlock();

    return ok && app_play_track(&item);
}

bool app_credits_open(const CatalogItem *track) {
    if (!track || track->kind != ITEM_TRACK || !spotify_id_valid(track->id)) {
        return false;
    }

    bool cached = false;

    platform_lock();

    if (app_state.view.credits.state == CREDITS_READY &&
        !strcmp(app_state.view.credits.track_id, track->id)) {
        cached = true;
    } else {
        unsigned next_rev = app_state.view.credits.revision + 1;
        app_state.view.credits = (TrackCredits){
            .state = credits_available() ? CREDITS_LOADING : CREDITS_ERROR,
            .revision = next_rev,
            .available = credits_available(),
        };
        copy_utf8(app_state.view.credits.track_id, sizeof(app_state.view.credits.track_id), track->id);
        copy_utf8(app_state.view.credits.track_title, sizeof(app_state.view.credits.track_title),
                  track->title);
        copy_utf8(app_state.view.credits.track_artist, sizeof(app_state.view.credits.track_artist),
                  track->detail);
        copy_utf8(app_state.view.credits.track_artwork, sizeof(app_state.view.credits.track_artwork),
                  track->artwork);

        if (!credits_available()) {
            snprintf(app_state.view.credits.error, sizeof(app_state.view.credits.error),
                     "Song credits require the Spotify bridge, which is not enabled in this build.");
        }
    }

    platform_unlock();

    if (!cached && credits_available()) {
        app_submit((Job){.action = ACTION_CREDITS_FETCH, .item = *track});
    }

    app_wake();
    return true;
}

void app_credits_retry(void) {
    CatalogItem track = {.kind = ITEM_TRACK};

    platform_lock();

    if (!credits_available() || !spotify_id_valid(app_state.view.credits.track_id)) {
        platform_unlock();
        return;
    }

    copy_utf8(track.id, sizeof(track.id), app_state.view.credits.track_id);
    copy_utf8(track.title, sizeof(track.title), app_state.view.credits.track_title);
    copy_utf8(track.detail, sizeof(track.detail), app_state.view.credits.track_artist);
    copy_utf8(track.artwork, sizeof(track.artwork), app_state.view.credits.track_artwork);
    app_state.view.credits.state = CREDITS_LOADING;
    app_state.view.credits.signing_in = false;
    app_state.view.credits.error[0] = '\0';
    ++app_state.view.credits.revision;
    platform_unlock();

    app_submit((Job){.action = ACTION_CREDITS_FETCH, .item = track});
    app_wake();
}

void app_credits_login(void) {
    CatalogItem track = {.kind = ITEM_TRACK};

    platform_lock();

    if (!credits_available() || !spotify_id_valid(app_state.view.credits.track_id)) {
        platform_unlock();
        return;
    }

    copy_utf8(track.id, sizeof(track.id), app_state.view.credits.track_id);
    copy_utf8(track.title, sizeof(track.title), app_state.view.credits.track_title);
    copy_utf8(track.detail, sizeof(track.detail), app_state.view.credits.track_artist);
    copy_utf8(track.artwork, sizeof(track.artwork), app_state.view.credits.track_artwork);
    app_state.view.credits.state = CREDITS_LOADING;
    app_state.view.credits.signing_in = true;
    app_state.view.credits.error[0] = '\0';
    ++app_state.view.credits.revision;
    platform_unlock();

    app_submit((Job){.action = ACTION_CREDITS_LOGIN, .item = track});
    app_wake();
}

void app_credits_cancel_login(void) {
    if (!credits_available()) {
        return;
    }

    friends_cancel_login();

    platform_lock();

    if (app_state.view.credits.state == CREDITS_LOADING && app_state.view.credits.signing_in) {
        app_state.view.credits.state = CREDITS_NEEDS_LOGIN;
        app_state.view.credits.signing_in = false;
        app_state.view.credits.error[0] = '\0';
        ++app_state.view.credits.revision;
    }

    platform_unlock();
    app_wake();
}

void app_credits_close(void) {
    bool cancel_login = false;

    platform_lock();

    if (app_state.view.credits.state == CREDITS_LOADING && app_state.view.credits.signing_in) {
        cancel_login = true;
        app_state.view.credits.state = CREDITS_NEEDS_LOGIN;
        app_state.view.credits.signing_in = false;
        ++app_state.view.credits.revision;
    }

    platform_unlock();

    if (cancel_login) {
        friends_cancel_login();
        app_wake();
    }
}

int app_tick(bool visible) {
    return app_tick_with_progress(visible, true);
}

void app_engine_playback_changed(void) {
    platform_lock();
    bool ready = app_state.view.authenticated && app_state.view.engine == ENGINE_READY;
    if (ready) {
        ++app_state.sync.engine_revision;
        app_state.sync.next_ms = platform_milliseconds();
    }

    platform_unlock();

    if (ready) {
        app_wake();
    }
}

bool app_queue_poll_locked(uint64_t now, bool playback_due, bool live, bool changed) {
    if (changed) {
        app_state.next_queue_check_ms = now + 5000;
        return true;
    }

    // A command or engine event can wake playback many times per second.
    // Only the disconnected ordinary queue needs a playback-based fallback.
    if (!playback_due || live || app_state.view.jam.active || now < app_state.next_queue_check_ms) {
        return false;
    }

    app_state.next_queue_check_ms = now + 5000;
    return true;
}

bool app_apply_playlist_covers_locked(unsigned covers_generation) {
    if (covers_generation == app_state.playlist_covers_generation) {
        return false;
    }

    app_state.playlist_covers_generation = covers_generation;
    bool changed = false;

    if (app_state.view.library_loaded[2] && app_state.view.library[2].count) {
        changed = content_refresh_cached_playlist_covers(app_state.view.library[2].items,
                                                         app_state.view.library[2].count) > 0;
    }

    BrowseKind kind = app_state.view.list.request.kind;

    if (app_state.view.list.loaded &&
        (kind == BROWSE_PLAYLISTS || kind == BROWSE_PROFILE_PLAYLISTS) &&
        app_state.collection && app_state.collection_count) {
        unsigned updated =
            content_refresh_cached_playlist_covers(app_state.collection, app_state.collection_count);

        if (updated) {
            ++app_state.view.list.revision;
            changed = true;
        }
    }

    if (app_state.view.playlists.loaded && app_state.playlists && app_state.view.playlists.count) {
        unsigned updated =
            content_refresh_cached_playlist_covers(app_state.playlists, app_state.view.playlists.count);

        if (updated) {
            ++app_state.view.playlists.revision;
            changed = true;
        }
    }

    return changed;
}

int app_tick_with_progress(bool visible, bool publish_progress) {
    platform_lock();

    if (!visible || !app_state.view.authenticated) {
        platform_unlock();
        return -1;
    }

    uint64_t now = platform_milliseconds();
    Job seek_job;
    bool send_seek = app_state.seek_due_ms && now >= app_state.seek_due_ms;

    if (send_seek) {
        seek_job = app_state.delayed_seek;
        app_state.seek_due_ms = 0;
    }

    Job volume_job;
    bool send_volume = false;

    if (app_state.volume_due_ms && now >= app_state.volume_due_ms) {
        volume_job = app_state.delayed_volume;
        app_state.volume_due_ms = 0;

        if (volume_job.session == app_state.view.session_revision && app_state.view.playback.has_device &&
            !strcmp(volume_job.target.device_id, app_state.view.playback.device_id)) {
            app_state.volume_sent_ms = now;
            send_volume = true;
        }
    }

    bool live = app_queue_live_locked();
    bool playback_changed = app_playback_changed_locked();
    bool disconnected = app_state.connect_live && !live;
    app_state.connect_live = live;
    bool poll = playback_changed || disconnected || now >= app_state.sync.next_ms;

    const Playback *track = &app_state.view.playback;
    Lyrics *lyrics = &app_state.view.lyrics;
    Job lyric_job = {.action = ACTION_LYRICS};
    bool need_lyrics = app_state.lyrics_visible && lyrics_track(track) && !lyrics_match(lyrics, track);
    bool load_lyrics = need_lyrics && now >= app_state.lyrics_next_request_ms;

    if (load_lyrics) {
        lyric_job.session = app_state.view.session_revision;
        lyric_job.target = *track;
        *lyrics = (Lyrics){.state = LYRICS_LOADING};
        copy_utf8(lyrics->uri, sizeof(lyrics->uri), track->uri);
    }

    bool animate = publish_progress && track->playing;
    bool paint = animate && now >= app_state.next_paint_ms;
    bool waiting = app_state.view.engine == ENGINE_STARTING || app_state.view.engine == ENGINE_PAIRING;
    bool watch_devices = waiting || app_state.devices_visible;
    bool devices = watch_devices && now >= app_state.next_devices_ms;

    if (poll) {
        app_state.sync.next_ms = now + 30000;
    }

    if (paint) {
        app_state.next_paint_ms = now + 1000;
    }

    if (animate && app_state.lyrics_visible && track->has_device && track->position_known &&
        lyrics->state == LYRICS_SYNCED && lyrics_match(lyrics, track)) {
        unsigned position = player_position(track, now - app_state.view.playback_received_ms);
        unsigned next = (unsigned)(lyrics_active_line(lyrics, position) + 1);

        if (next < lyrics->count) {
            uint64_t line_deadline = now + lyrics->lines[next].time_ms - position;

            if (line_deadline < app_state.next_paint_ms) {
                app_state.next_paint_ms = line_deadline;
            }
        }
    }

    if (devices) {
        app_state.next_devices_ms = now + (waiting ? 3000 : 5000);
    }

    bool watch_friends = app_state.friends_visible && friends_available() &&
                         app_state.view.friends.connected && app_state.view.friends.state != FRIENDS_LOADING;
    bool fetch_friends = watch_friends && (friends_has_update() || now >= app_state.next_friends_ms);

    if (fetch_friends) {
        app_state.next_friends_ms = now + 60000;
    }

    bool content_refresh = visible && app_state.view.authenticated && !app_state.view.connecting &&
                           app_state.next_content_refresh_ms && now >= app_state.next_content_refresh_ms;

    if (visible && app_state.view.authenticated && !app_state.view.connecting &&
        (!app_state.next_content_refresh_ms || content_refresh)) {
        app_state.next_content_refresh_ms = now + CONTENT_CACHE_TTL_SECONDS * 1000ull;
    }

    // Visible queues refresh more often than background playback.
    bool shared_ready = bridge_built() && app_state.view.authenticated && !app_state.view.connecting &&
                        !app_state.view.jam.active;
    bool shared_sync = shared_ready && now >= app_state.shared_queue.sync_ms;
    bool shared_pending = app_state.shared_queue.pending_count > 0 || app_state.shared_queue.replace_pending;
    unsigned session = app_state.view.session_revision;
    bool queue_shown = app_state.queue_visible ||
                       (app_state.view.list.loaded && app_state.view.list.request.kind == BROWSE_QUEUE);

    if (shared_sync) {
        // The queue is polled closely while it is on screen and slowly otherwise.
        app_state.shared_queue.sync_ms =
            now + (queue_shown ? QUEUE_PLAYLIST_VISIBLE_MS : QUEUE_PLAYLIST_BACKGROUND_MS);
    }

    uint64_t deadline = app_state.sync.next_ms;

    if (shared_ready && app_state.shared_queue.sync_ms < deadline) {
        deadline = app_state.shared_queue.sync_ms;
    }

    if (shared_ready && shared_pending && app_state.shared_queue.retry_ms > now &&
        app_state.shared_queue.retry_ms < deadline) {
        deadline = app_state.shared_queue.retry_ms;
    }

    if (app_state.seek_due_ms && app_state.seek_due_ms < deadline) {
        deadline = app_state.seek_due_ms;
    }

    if (app_state.volume_due_ms && app_state.volume_due_ms < deadline) {
        deadline = app_state.volume_due_ms;
    }

    if (need_lyrics && !load_lyrics && app_state.lyrics_next_request_ms < deadline) {
        deadline = app_state.lyrics_next_request_ms;
    }

    if (animate && app_state.next_paint_ms < deadline) {
        deadline = app_state.next_paint_ms;
    }

    if (watch_devices && app_state.next_devices_ms < deadline) {
        deadline = app_state.next_devices_ms;
    }

    if (watch_friends && app_state.next_friends_ms && app_state.next_friends_ms < deadline) {
        deadline = app_state.next_friends_ms;
    }

    bool poll_jam = app_jam_due_locked(now, &deadline, &paint);

    // A Jam listens even with its panel closed. The full list also updates the panel.
    bool pushed = false;
    bool changed = app_shared_queue_due_locked(now, &deadline, &pushed);
    bool jam = app_state.view.jam.active;
    bool refresh_queue = app_queue_poll_locked(now, poll, live, changed);
    bool queue = refresh_queue && app_state.view.list.loaded &&
                 app_state.view.list.request.kind == BROWSE_QUEUE && !app_state.view.list.loading;
    bool panel_queue = !queue && refresh_queue && (app_state.queue_visible || jam);

    if (app_apply_playlist_covers_locked(bridge_playlist_covers_generation())) {
        paint = true;
    }

    bool refresh_announcements = app_poll_announcements_locked(now, &deadline, &paint);

    Job chat_job;
    bool fetch_chat = app_chat_poll_locked(now, &deadline, &chat_job);

    char retry_social_user[64] = {0};
    bool retry_social = app_profile_social_retry_locked(now, &deadline, retry_social_user);
    char retry_people_user[64] = {0};
    int retry_people_kind = 0;
    bool retry_people = app_profile_people_retry_locked(now, &deadline, &retry_people_kind, retry_people_user);

    platform_unlock();

    if (shared_pending && !shared_sync) {
        app_queue_playlist_flush_pending();
    }

    if (shared_sync) {
        app_submit((Job){.action = ACTION_QUEUE_PLAYLIST, .value = QUEUE_PLAYLIST_SYNC, .session = session});
    }

    if (retry_social) {
        app_profile_social_request(retry_social_user);
    }

    if (retry_people) {
        app_profile_people_open((ProfilePeopleKind)retry_people_kind, retry_people_user);
    }

    if (send_seek) {
        app_submit_command(seek_job);
    }

    if (send_volume) {
        app_submit_command(volume_job);
    }

    if (poll) {
        app_submit((Job){.action = ACTION_SYNC});
    }

    if (devices) {
        app_submit((Job){.action = ACTION_DEVICES});
    }

    if (fetch_friends) {
        app_submit((Job){.action = ACTION_FRIENDS_FETCH});
    }

    if (refresh_announcements && !app_submit((Job){.action = ACTION_ANNOUNCEMENTS})) {
        platform_lock();
        app_state.announcements.refresh_ms = now + 60000;
        platform_unlock();
    }

    if (poll_jam) {
        app_jam(JAM_POLL);
    }

    if (fetch_chat) {
        app_submit(chat_job);
    }

    if (content_refresh) {
        app_submit((Job){.action = ACTION_HOME});
        app_submit((Job){.action = ACTION_LIBRARY, .browse = {.kind = BROWSE_PLAYLISTS}, .value = 1});
    }

    if (queue) {
        app_submit((Job){.action = ACTION_QUEUE, .value = pushed});
    }

    if (panel_queue) {
        app_submit((Job){.action = ACTION_QUEUE_PANEL, .value = pushed});
    }

    if (load_lyrics && !app_submit(lyric_job)) {
        platform_lock();

        if (lyric_job.session == app_state.view.session_revision && lyrics_match(lyrics, &lyric_job.target)) {
            lyrics->state = LYRICS_ERROR;
        }

        platform_unlock();
        paint = true;
    }

    if (paint) {
        app_wake();
    }

    return deadline > now ? (int)(deadline - now) : 1;
}
