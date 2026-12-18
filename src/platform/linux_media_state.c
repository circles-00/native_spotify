#define _POSIX_C_SOURCE 200809L
#include "linux_media_internal.h"
#include "platform.h"

#include <stdio.h>
#include <string.h>

static MediaShared shared = {.lock = PTHREAD_MUTEX_INITIALIZER};

MediaShared *linux_media_shared(void) {
    return &shared;
}

void mpris_build_track_path(const char *uri, char out[160]) {
    if (!uri || !uri[0]) {
        snprintf(out, 160, "%s", MPRIS_NO_TRACK_PATH);
        return;
    }

    const char *prefix = "/org/mpris/MediaPlayer2/track/";
    size_t pos = strlen(prefix);
    memcpy(out, prefix, pos);

    for (size_t i = 0; uri[i] && pos + 1 < 160; ++i) {
        unsigned char c = (unsigned char)uri[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        out[pos++] = ok ? (char)c : '_';
    }

    if (pos == strlen(prefix)) {
        snprintf(out, 160, "/org/mpris/MediaPlayer2/track/current");
        return;
    }

    out[pos] = 0;
}

const char *mpris_playback_status_str(const MediaState *state) {
    if (!state->enabled) {
        return "Stopped";
    }

    return state->playing ? "Playing" : "Paused";
}

const char *mpris_loop_status_str(RepeatMode repeat) {
    if (repeat == REPEAT_TRACK) {
        return "Track";
    }

    if (repeat == REPEAT_CONTEXT) {
        return "Playlist";
    }

    return "None";
}

int64_t mpris_interpolated_position_us(const MediaState *state) {
    if (!state->enabled) {
        return 0;
    }

    uint64_t pos_ms = state->position_ms;

    if (state->playing && state->position_updated_ms > 0) {
        uint64_t now = platform_milliseconds();

        if (now > state->position_updated_ms) {
            pos_ms += now - state->position_updated_ms;
        }
    }

    if (state->duration_ms > 0 && pos_ms > state->duration_ms) {
        pos_ms = state->duration_ms;
    }

    return (int64_t)pos_ms * 1000;
}

GVariant *mpris_build_metadata(const MediaState *state) {
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("a{sv}"));

    if (!state->enabled) {
        g_variant_builder_add(&builder, "{sv}", "mpris:trackid",
                              g_variant_new_object_path(MPRIS_NO_TRACK_PATH));
        return g_variant_builder_end(&builder);
    }

    const char *path = state->track_path[0] ? state->track_path : "/org/mpris/MediaPlayer2/track/current";
    g_variant_builder_add(&builder, "{sv}", "mpris:trackid", g_variant_new_object_path(path));

    if (state->duration_ms > 0) {
        g_variant_builder_add(&builder, "{sv}", "mpris:length",
                              g_variant_new_int64((gint64)state->duration_ms * 1000));
    }

    if (state->artwork[0]) {
        g_variant_builder_add(&builder, "{sv}", "mpris:artUrl", g_variant_new_string(state->artwork));
    }

    if (state->title[0]) {
        g_variant_builder_add(&builder, "{sv}", "xesam:title", g_variant_new_string(state->title));
    }

    if (state->artist[0]) {
        GVariantBuilder artists;
        g_variant_builder_init(&artists, G_VARIANT_TYPE("as"));
        g_variant_builder_add(&artists, "s", state->artist);
        g_variant_builder_add(&builder, "{sv}", "xesam:artist", g_variant_builder_end(&artists));
    }

    if (state->album[0]) {
        g_variant_builder_add(&builder, "{sv}", "xesam:album", g_variant_new_string(state->album));
    }

    if (!strncmp(state->uri, "spotify:track:", 14) && spotify_id_valid(state->uri + 14)) {
        char url[96];
        snprintf(url, sizeof(url), "https://open.spotify.com/track/%s", state->uri + 14);
        g_variant_builder_add(&builder, "{sv}", "xesam:url", g_variant_new_string(url));
    }

    return g_variant_builder_end(&builder);
}

MediaState mpris_snapshot(void) {
    pthread_mutex_lock(&shared.lock);
    const MediaState snapshot = shared.current;
    pthread_mutex_unlock(&shared.lock);

    return snapshot;
}

bool mpris_metadata_changed(const MediaState *next, const MediaState *previous) {
    return next->enabled != previous->enabled || next->duration_ms != previous->duration_ms ||
           strcmp(next->uri, previous->uri) != 0 || strcmp(next->title, previous->title) != 0 ||
           strcmp(next->artist, previous->artist) != 0 || strcmp(next->album, previous->album) != 0 ||
           strcmp(next->artwork, previous->artwork) != 0;
}

bool mpris_position_jumped(const MediaState *next, const MediaState *previous) {
    if (!next->enabled || !previous->enabled || strcmp(next->uri, previous->uri)) {
        return false;
    }

    const int64_t expected_us = mpris_interpolated_position_us(previous);
    const int64_t actual_us = (int64_t)next->position_ms * 1000;
    const int64_t diff_us = actual_us > expected_us ? actual_us - expected_us : expected_us - actual_us;

    return diff_us > 2000000;
}

gboolean mpris_emit_changes_on_thread(gpointer user_data) {
    (void)user_data;

    if (!shared.bus) {
        return G_SOURCE_REMOVE;
    }

    const MediaState next = mpris_snapshot();

    bool status_changed =
        next.enabled != shared.published.enabled || next.playing != shared.published.playing;
    bool prev_changed = next.previous != shared.published.previous;
    bool next_changed = next.next != shared.published.next;
    bool seek_cap_changed = next.can_seek != shared.published.can_seek;
    bool play_cap_changed = next.enabled != shared.published.enabled;
    bool shuffle_changed = next.shuffle != shared.published.shuffle;
    bool loop_changed = next.repeat != shared.published.repeat;
    bool volume_changed = next.volume_percent != shared.published.volume_percent;
    const bool metadata_changed = mpris_metadata_changed(&next, &shared.published);

    bool any_changed = status_changed || prev_changed || next_changed || seek_cap_changed ||
                       play_cap_changed || shuffle_changed || loop_changed || volume_changed ||
                       metadata_changed;

    if (any_changed) {
        GVariantBuilder changed;
        GVariantBuilder invalidated;
        g_variant_builder_init(&changed, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_init(&invalidated, G_VARIANT_TYPE("as"));

        if (status_changed) {
            g_variant_builder_add(&changed, "{sv}", "PlaybackStatus",
                                  g_variant_new_string(mpris_playback_status_str(&next)));
        }

        if (metadata_changed) {
            g_variant_builder_add(&changed, "{sv}", "Metadata", mpris_build_metadata(&next));
        }

        if (play_cap_changed) {
            g_variant_builder_add(&changed, "{sv}", "CanPlay", g_variant_new_boolean(next.enabled));
            g_variant_builder_add(&changed, "{sv}", "CanPause", g_variant_new_boolean(next.enabled));
        }

        if (prev_changed) {
            g_variant_builder_add(&changed, "{sv}", "CanGoPrevious", g_variant_new_boolean(next.previous));
        }

        if (next_changed) {
            g_variant_builder_add(&changed, "{sv}", "CanGoNext", g_variant_new_boolean(next.next));
        }

        if (seek_cap_changed) {
            g_variant_builder_add(&changed, "{sv}", "CanSeek", g_variant_new_boolean(next.can_seek));
        }

        if (shuffle_changed) {
            g_variant_builder_add(&changed, "{sv}", "Shuffle", g_variant_new_boolean(next.shuffle));
        }

        if (loop_changed) {
            g_variant_builder_add(&changed, "{sv}", "LoopStatus",
                                  g_variant_new_string(mpris_loop_status_str(next.repeat)));
        }

        if (volume_changed && next.volume_percent >= 0) {
            g_variant_builder_add(&changed, "{sv}", "Volume",
                                  g_variant_new_double((double)next.volume_percent / 100.0));
        }

        g_dbus_connection_emit_signal(
            shared.bus, NULL, MPRIS_OBJECT_PATH, "org.freedesktop.DBus.Properties", "PropertiesChanged",
            g_variant_new("(sa{sv}as)", MPRIS_PLAYER_IFACE, &changed, &invalidated), NULL);
    }

    if (mpris_position_jumped(&next, &shared.published)) {
        const int64_t actual_us = (int64_t)next.position_ms * 1000;
        g_dbus_connection_emit_signal(shared.bus, NULL, MPRIS_OBJECT_PATH, MPRIS_PLAYER_IFACE, "Seeked",
                                      g_variant_new("(x)", actual_us), NULL);
    }

    shared.published = next;
    return G_SOURCE_REMOVE;
}
