#define _POSIX_C_SOURCE 200809L
#include "linux_media_internal.h"
#include "app_name.h"
#include "platform.h"
#include "ui.h"

#include <gio/gio.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void handle_root_method(GDBusConnection *connection, const gchar *sender, const gchar *object_path,
                               const gchar *interface_name, const gchar *method_name, GVariant *parameters,
                               GDBusMethodInvocation *invocation, gpointer user_data) {
    (void)connection;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    (void)parameters;
    (void)user_data;

    if (!strcmp(method_name, "Raise")) {
        pthread_mutex_lock(&linux_media_shared()->lock);
        linux_media_shared()->raise_pending = true;
        pthread_mutex_unlock(&linux_media_shared()->lock);
        ui_wake();
    }

    g_dbus_method_invocation_return_value(invocation, NULL);
}

static GVariant *handle_root_get(GDBusConnection *connection, const gchar *sender, const gchar *object_path,
                                 const gchar *interface_name, const gchar *property_name, GError **error,
                                 gpointer user_data) {
    (void)connection;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    (void)error;
    (void)user_data;

    if (!strcmp(property_name, "CanQuit")) {
        return g_variant_new_boolean(FALSE);
    }

    if (!strcmp(property_name, "CanRaise")) {
        return g_variant_new_boolean(TRUE);
    }

    if (!strcmp(property_name, "HasTrackList")) {
        return g_variant_new_boolean(FALSE);
    }

    if (!strcmp(property_name, "Identity")) {
        return g_variant_new_string(NATIVE_APP_NAME);
    }

    if (!strcmp(property_name, "DesktopEntry")) {
        return g_variant_new_string("native_spotify");
    }

    if (!strcmp(property_name, "SupportedUriSchemes") || !strcmp(property_name, "SupportedMimeTypes")) {
        GVariantBuilder empty;
        g_variant_builder_init(&empty, G_VARIANT_TYPE("as"));
        return g_variant_builder_end(&empty);
    }

    return NULL;
}

static void handle_player_method(GDBusConnection *connection, const gchar *sender, const gchar *object_path,
                                 const gchar *interface_name, const gchar *method_name, GVariant *parameters,
                                 GDBusMethodInvocation *invocation, gpointer user_data) {
    (void)connection;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    (void)user_data;

    if (!strcmp(method_name, "Play")) {
        app_action(ACTION_PLAY);
    } else if (!strcmp(method_name, "Pause") || !strcmp(method_name, "Stop")) {
        app_action(ACTION_PAUSE);
    } else if (!strcmp(method_name, "PlayPause")) {
        app_action(ACTION_TOGGLE_PLAYBACK);
    } else if (!strcmp(method_name, "Next")) {
        app_action(ACTION_NEXT);
    } else if (!strcmp(method_name, "Previous")) {
        app_action(ACTION_PREVIOUS);
    } else if (!strcmp(method_name, "Seek")) {
        gint64 offset_us = 0;
        g_variant_get(parameters, "(x)", &offset_us);

        pthread_mutex_lock(&linux_media_shared()->lock);
        MediaState snapshot = linux_media_shared()->current;
        pthread_mutex_unlock(&linux_media_shared()->lock);

        if (snapshot.enabled && snapshot.can_seek && snapshot.duration_ms > 0) {
            int64_t target_us = mpris_interpolated_position_us(&snapshot) + offset_us;

            if (target_us < 0) {
                target_us = 0;
            }

            uint64_t target_ms = (uint64_t)(target_us / 1000);

            if (target_ms >= snapshot.duration_ms) {
                app_action(ACTION_NEXT);
            } else {
                app_seek_lyric(snapshot.uri, (unsigned)target_ms);
            }
        }
    } else if (!strcmp(method_name, "SetPosition")) {
        const gchar *track_id = NULL;
        gint64 position_us = 0;
        g_variant_get(parameters, "(&ox)", &track_id, &position_us);

        pthread_mutex_lock(&linux_media_shared()->lock);
        MediaState snapshot = linux_media_shared()->current;
        pthread_mutex_unlock(&linux_media_shared()->lock);

        if (snapshot.enabled && snapshot.can_seek && track_id && !strcmp(track_id, snapshot.track_path) &&
            position_us >= 0 && snapshot.duration_ms > 0) {
            uint64_t target_ms = (uint64_t)(position_us / 1000);

            if (target_ms < snapshot.duration_ms) {
                app_seek_lyric(snapshot.uri, (unsigned)target_ms);
            }
        }
    }

    g_dbus_method_invocation_return_value(invocation, NULL);
}

static GVariant *handle_player_get(GDBusConnection *connection, const gchar *sender, const gchar *object_path,
                                   const gchar *interface_name, const gchar *property_name, GError **error,
                                   gpointer user_data) {
    (void)connection;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    (void)error;
    (void)user_data;

    pthread_mutex_lock(&linux_media_shared()->lock);
    MediaState snapshot = linux_media_shared()->current;
    pthread_mutex_unlock(&linux_media_shared()->lock);

    if (!strcmp(property_name, "PlaybackStatus")) {
        return g_variant_new_string(mpris_playback_status_str(&snapshot));
    }

    if (!strcmp(property_name, "LoopStatus")) {
        return g_variant_new_string(mpris_loop_status_str(snapshot.repeat));
    }

    if (!strcmp(property_name, "Rate") || !strcmp(property_name, "MinimumRate") ||
        !strcmp(property_name, "MaximumRate")) {
        return g_variant_new_double(1.0);
    }

    if (!strcmp(property_name, "Shuffle")) {
        return g_variant_new_boolean(snapshot.shuffle);
    }

    if (!strcmp(property_name, "Metadata")) {
        return mpris_build_metadata(&snapshot);
    }

    if (!strcmp(property_name, "Volume")) {
        double vol = snapshot.volume_percent >= 0 ? (double)snapshot.volume_percent / 100.0 : 1.0;
        return g_variant_new_double(vol);
    }

    if (!strcmp(property_name, "Position")) {
        return g_variant_new_int64(mpris_interpolated_position_us(&snapshot));
    }

    if (!strcmp(property_name, "CanGoNext")) {
        return g_variant_new_boolean(snapshot.next);
    }

    if (!strcmp(property_name, "CanGoPrevious")) {
        return g_variant_new_boolean(snapshot.previous);
    }

    if (!strcmp(property_name, "CanPlay")) {
        return g_variant_new_boolean(snapshot.enabled);
    }

    if (!strcmp(property_name, "CanPause")) {
        return g_variant_new_boolean(snapshot.enabled);
    }

    if (!strcmp(property_name, "CanSeek")) {
        return g_variant_new_boolean(snapshot.can_seek);
    }

    if (!strcmp(property_name, "CanControl")) {
        return g_variant_new_boolean(TRUE);
    }

    return NULL;
}

static gboolean handle_player_set(GDBusConnection *connection, const gchar *sender, const gchar *object_path,
                                  const gchar *interface_name, const gchar *property_name, GVariant *value,
                                  GError **error, gpointer user_data) {
    (void)connection;
    (void)sender;
    (void)object_path;
    (void)interface_name;
    (void)error;
    (void)user_data;

    if (!strcmp(property_name, "Volume")) {
        double vol = g_variant_get_double(value);

        if (vol < 0.0) {
            vol = 0.0;
        }

        if (vol > 1.0) {
            vol = 1.0;
        }

        app_volume((unsigned)(vol * 100.0 + 0.5));
        return TRUE;
    }

    if (!strcmp(property_name, "Shuffle")) {
        bool desired = g_variant_get_boolean(value) != FALSE;

        pthread_mutex_lock(&linux_media_shared()->lock);
        bool current = linux_media_shared()->current.shuffle;
        pthread_mutex_unlock(&linux_media_shared()->lock);

        if (desired != current) {
            app_action(ACTION_SHUFFLE);
        }

        return TRUE;
    }

    if (!strcmp(property_name, "LoopStatus")) {
        const gchar *desired = g_variant_get_string(value, NULL);

        pthread_mutex_lock(&linux_media_shared()->lock);
        const char *current = mpris_loop_status_str(linux_media_shared()->current.repeat);
        pthread_mutex_unlock(&linux_media_shared()->lock);

        if (desired && strcmp(desired, current)) {
            app_action(ACTION_REPEAT);
        }

        return TRUE;
    }

    return TRUE;
}

static const GDBusInterfaceVTable root_vtable = {
    .method_call = handle_root_method,
    .get_property = handle_root_get,
    .set_property = NULL,
};

static const GDBusInterfaceVTable player_vtable = {
    .method_call = handle_player_method,
    .get_property = handle_player_get,
    .set_property = handle_player_set,
};


const GDBusInterfaceVTable *mpris_root_vtable(void) {
    return &root_vtable;
}

const GDBusInterfaceVTable *mpris_player_vtable(void) {
    return &player_vtable;
}
