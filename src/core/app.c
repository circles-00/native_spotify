#include "app_session_internal.h"
#include "spotify_bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void warm_bridge_session(void *unused) {
    (void)unused;
    (void)bridge_connect(NULL, 0, NULL);
}

void app_initialize(void) {
    app_load_search_history();
    app_load_settings();
    app_load_playlist_usage();
    app_load_custom_home();
    app_workers_configure();
    snprintf(app_state.view.status, sizeof(app_state.view.status), SIGN_IN_PROMPT);
    app_state.view.playback.volume_percent = -1;
    app_state.view.playback_revision = 1;
    app_state.view.devices_revision = 1;
    app_state.view.list.selected = -1;
    app_state.view.credits.available = credits_available();
    devices_reset(&app_state.view.devices);

    if (friends_available()) {
        char data_dir[PLATFORM_PATH_CAPACITY] = {0};

        if (platform_data_dir(data_dir, sizeof(data_dir))) {
            char friends_dir[PLATFORM_PATH_CAPACITY] = {0};
            app_join_data_path(friends_dir, data_dir, "friends");
            friends_init(friends_dir, data_dir);
        }

        friends_set_notify(app_wake);
        bool has_session = friends_has_session();
        app_state.view.friends.connected = has_session;
        app_state.view.friends.state = has_session ? FRIENDS_IDLE : FRIENDS_NEEDS_LOGIN;
    } else {
        app_state.view.friends.state = FRIENDS_ERROR;
        snprintf(app_state.view.friends.error, sizeof(app_state.view.friends.error),
                 "Friend Activity bridge is not enabled in this build.");
    }

    platform_lock();
    app_load_saved_playback_locked();

    if (!getenv("NATIVE_CONTROLLER_OFFLINE") && client_id_valid(app_state.view.settings.client_id)) {
        char probe[sizeof(app_state.tokens.refresh)];

        if (platform_secret_load(app_state.view.settings.client_id, probe, sizeof(probe))) {
            app_state.view.authenticated = true;
            app_state.view.status[0] = 0;
            app_load_startup_cache_locked();
        }

        platform_wipe(probe, sizeof(probe));
    }

    platform_unlock();

    // NOTE: The bridge handshake and its auth tokens take seconds; do them now so the first
    // Listening Activity load or Spotify radio does not wait. The bridge login is the opt-in.
    bool warm_bridge = friends_available() && !getenv("NATIVE_CONTROLLER_OFFLINE");

    if (warm_bridge && bridge_has_login()) {
        (void)platform_start_thread(warm_bridge_session, NULL);
    }
}

void app_shutdown(void) {
    platform_lock();
    app_save_playback_locked(true);
    app_state.shutting_down = true;
    platform_unlock();
    friends_unsubscribe();
    engine_stop();
}

bool app_select_device(int index) {
    platform_lock();
    bool ok = devices_select(&app_state.view.devices, index);
    platform_unlock();

    if (ok) {
        app_wake();
    }

    return ok;
}

bool app_transfer(void) {
    platform_lock();
    const Device *device = devices_selected(&app_state.view.devices);
    bool ok = device_can_transfer(device);
    Job job = {.action = ACTION_TRANSFER, .target = app_state.view.playback};

    if (ok) {
        job.device = *device;
    }

    platform_unlock();
    return ok && app_submit(job);
}

bool app_transfer_here(void) {
    platform_lock();
    Job job = {.action = ACTION_TRANSFER, .target = app_state.view.playback};
    EngineState engine = app_state.view.engine;
    bool ready = engine == ENGINE_READY && app_state.view.engine_device_id[0];
    bool start = (engine == ENGINE_OFF || engine == ENGINE_FAILED) && app_state.view.authenticated;
    bool waiting = !ready && (start || engine == ENGINE_DOWNLOADING || engine == ENGINE_STARTING ||
                              engine == ENGINE_PAIRING);

    if (ready) {
        copy_utf8(job.device.id, sizeof(job.device.id), app_state.view.engine_device_id);
    }

    if (waiting) {
        app_state.deferred = job;
        app_state.has_deferred = true;
        app_state.view.playback_preparing = true;
    }

    if (!ready && !waiting) {
        ++app_state.view.setup_revision;
    }

    platform_unlock();

    if (ready) {
        return app_submit(job);
    }

    if (start) {
        engine_start();
    }

    app_wake();
    return waiting;
}

bool app_transfer_to(int index) {
    return app_select_device(index) && app_transfer();
}

static Playback current_playback(void) {
    platform_lock();
    Playback playback = app_state.view.playback;
    platform_unlock();

    return playback;
}

bool app_seek(unsigned fraction) {
    const Playback playback = current_playback();

    unsigned position;

    if (!player_seek_position(&playback, fraction, &position)) {
        return false;
    }

    return app_command((Job){.action = ACTION_SEEK, .target = playback, .value = position});
}

bool app_seek_lyric(const char *uri, unsigned position_ms) {
    const Playback playback = current_playback();

    if (strcmp(uri, playback.uri) || !playback_can_seek(&playback) || position_ms >= playback.duration_ms) {
        return false;
    }

    return app_command((Job){.action = ACTION_SEEK, .target = playback, .value = position_ms});
}

bool app_volume(unsigned percent) {
    const Playback playback = current_playback();

    if (percent > 100 || !playback_can_volume(&playback)) {
        return false;
    }

    return app_command((Job){.action = ACTION_VOLUME, .target = playback, .value = percent});
}

bool app_engine_key(const char *text, size_t size) {
    char key[ENGINE_KEY_CAPACITY];
    bool valid = engine_key_normalize(text, size, key, sizeof(key));

    if (!valid) {
        platform_wipe(key, sizeof(key));
        platform_lock();
        snprintf(app_state.view.engine_message, sizeof(app_state.view.engine_message),
                 "The clipboard does not contain a Soloist key. Copy the key, then press Paste key again.");
        platform_unlock();
        app_wake();
        return false;
    }

    bool started = app_workers_save_key(key, strlen(key));
    platform_wipe(key, sizeof(key));
    return started;
}

void app_engine_dashboard(void) {
    platform_open_url(ENGINE_DASHBOARD_URL);
}

void app_open_developer_dashboard(void) {
    platform_open_url("https://developer.spotify.com/dashboard");
}

void app_open_setup_guide(void) {
    platform_open_url("https://developer.spotify.com/documentation/web-api/concepts/apps");
}

bool app_regenerate_home_suggestions(unsigned mask) {
    mask &= HOME_CACHE_ALL;

    if (!mask) {
        return false;
    }

    if (mask == HOME_CACHE_ALL) {
        char cache_path[PLATFORM_PATH_CAPACITY];

        if (app_data_file_path("home_suggestions.json", cache_path)) {
            platform_write_file(cache_path, "{}");
        }
    }

    platform_lock();
    bool authed = app_state.view.authenticated;
    unsigned session = app_state.view.session_revision;

    if (authed) {
        app_state.view.home_refresh_mask |= mask;
        snprintf(app_state.view.status, sizeof(app_state.view.status), "Regenerating Home suggestions…");
    }

    platform_unlock();

    if (!authed) {
        return false;
    }

    app_wake();

    if (!app_submit((Job){.action = ACTION_HOME, .session = session, .value = mask})) {
        platform_lock();

        if (session == app_state.view.session_revision) {
            app_state.view.home_refresh_mask &= ~mask;

            if (!app_state.view.home_refresh_mask &&
                !strcmp(app_state.view.status, "Regenerating Home suggestions…")) {
                app_state.view.status[0] = 0;
            }
        }

        platform_unlock();
        app_wake();
        return false;
    }

    return true;
}

bool app_set_client_id(const char *client_id) {
    char trimmed[33] = {0};

    if (client_id) {
        while (*client_id == ' ' || *client_id == '\t' || *client_id == '\r' || *client_id == '\n') {
            ++client_id;
        }

        size_t len = strlen(client_id);

        while (len > 0 && (client_id[len - 1] == ' ' || client_id[len - 1] == '\t' ||
                           client_id[len - 1] == '\r' || client_id[len - 1] == '\n')) {
            --len;
        }

        if (len < sizeof(trimmed)) {
            memcpy(trimmed, client_id, len);
            trimmed[len] = 0;
        }
    }

    if (!client_id_valid(trimmed)) {
        platform_lock();
        snprintf(app_state.view.status, sizeof(app_state.view.status),
                 "Enter a valid 32-character Spotify Client ID from the Developer Dashboard.");
        platform_unlock();
        app_wake();
        return false;
    }

    platform_lock();
    snprintf(app_state.view.settings.client_id, sizeof(app_state.view.settings.client_id), "%s", trimmed);

    for (unsigned i = 0; i < LANE_COUNT; ++i) {
        Spotify *client = app_state.workers[i].spotify;

        if (client) {
            snprintf(client->client_id, sizeof(client->client_id), "%s", trimmed);
        }
    }

    app_state.view.status[0] = 0;
    app_save_settings_locked();
    platform_unlock();
    app_wake();
    return true;
}

void app_engine_stop(void) {
    engine_stop();

    platform_lock();
    app_state.view.engine = ENGINE_OFF;
    app_state.view.engine_message[0] = 0;
    app_state.view.engine_device_id[0] = 0;
    app_state.view.changing_track = false;
    app_state.has_deferred = false;
    app_state.view.playback_preparing = false;
    platform_unlock();

    app_wake();
}

void app_engine_restart(void) {
    platform_lock();
    bool signed_in = app_state.view.authenticated;
    app_state.view.engine_device_id[0] = 0;
    platform_unlock();

    if (!signed_in) {
        return;
    }

    engine_restart();
    app_wake();
}

void app_engine_forget(void) {
    app_workers_forget_key();
}
