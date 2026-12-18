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

static const char mpris_xml[] =
    "<node>"
    "  <interface name='org.mpris.MediaPlayer2'>"
    "    <method name='Raise'/>"
    "    <method name='Quit'/>"
    "    <property name='CanQuit' type='b' access='read'/>"
    "    <property name='CanRaise' type='b' access='read'/>"
    "    <property name='HasTrackList' type='b' access='read'/>"
    "    <property name='Identity' type='s' access='read'/>"
    "    <property name='DesktopEntry' type='s' access='read'/>"
    "    <property name='SupportedUriSchemes' type='as' access='read'/>"
    "    <property name='SupportedMimeTypes' type='as' access='read'/>"
    "  </interface>"
    "  <interface name='org.mpris.MediaPlayer2.Player'>"
    "    <method name='Next'/>"
    "    <method name='Previous'/>"
    "    <method name='Pause'/>"
    "    <method name='PlayPause'/>"
    "    <method name='Stop'/>"
    "    <method name='Play'/>"
    "    <method name='Seek'>"
    "      <arg direction='in' name='Offset' type='x'/>"
    "    </method>"
    "    <method name='SetPosition'>"
    "      <arg direction='in' name='TrackId' type='o'/>"
    "      <arg direction='in' name='Position' type='x'/>"
    "    </method>"
    "    <method name='OpenUri'>"
    "      <arg direction='in' name='Uri' type='s'/>"
    "    </method>"
    "    <signal name='Seeked'>"
    "      <arg name='Position' type='x'/>"
    "    </signal>"
    "    <property name='PlaybackStatus' type='s' access='read'/>"
    "    <property name='LoopStatus' type='s' access='readwrite'/>"
    "    <property name='Rate' type='d' access='readwrite'/>"
    "    <property name='Shuffle' type='b' access='readwrite'/>"
    "    <property name='Metadata' type='a{sv}' access='read'/>"
    "    <property name='Volume' type='d' access='readwrite'/>"
    "    <property name='Position' type='x' access='read'/>"
    "    <property name='MinimumRate' type='d' access='read'/>"
    "    <property name='MaximumRate' type='d' access='read'/>"
    "    <property name='CanGoNext' type='b' access='read'/>"
    "    <property name='CanGoPrevious' type='b' access='read'/>"
    "    <property name='CanPlay' type='b' access='read'/>"
    "    <property name='CanPause' type='b' access='read'/>"
    "    <property name='CanSeek' type='b' access='read'/>"
    "    <property name='CanControl' type='b' access='read'/>"
    "  </interface>"
    "</node>";

static pthread_cond_t media_ready = PTHREAD_COND_INITIALIZER;
static pthread_t media_thread;
static bool thread_running;
static bool init_done;
static bool media_started;

static GMainContext *media_context;
static GMainLoop *media_loop;
static GDBusNodeInfo *media_introspection;
static guint root_reg_id;
static guint player_reg_id;
static guint bus_name_id;

static void *media_thread_main(void *argument) {
    (void)argument;

    GMainContext *context = g_main_context_new();
    g_main_context_push_thread_default(context);

    GError *error = NULL;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &error);

    if (error) {
        g_error_free(error);
        error = NULL;
    }

    GDBusNodeInfo *introspection = bus ? g_dbus_node_info_new_for_xml(mpris_xml, &error) : NULL;

    if (error) {
        g_error_free(error);
        error = NULL;
    }

    guint root_id = 0;
    guint player_id = 0;
    guint name_id = 0;

    if (bus && introspection) {
        root_id = g_dbus_connection_register_object(bus, MPRIS_OBJECT_PATH, introspection->interfaces[0],
                                                    mpris_root_vtable(), NULL, NULL, NULL);
        player_id = g_dbus_connection_register_object(bus, MPRIS_OBJECT_PATH, introspection->interfaces[1],
                                                      mpris_player_vtable(), NULL, NULL, NULL);

        if (root_id && player_id) {
            name_id = g_bus_own_name_on_connection(bus, MPRIS_BUS_NAME, G_BUS_NAME_OWNER_FLAGS_NONE, NULL,
                                                   NULL, NULL, NULL);
        }
    }

    bool ok = bus && introspection && root_id && player_id && name_id;
    GMainLoop *loop = ok ? g_main_loop_new(context, FALSE) : NULL;

    pthread_mutex_lock(&linux_media_shared()->lock);
    media_context = ok ? context : NULL;
    media_loop = loop;
    linux_media_shared()->bus = ok ? bus : NULL;
    media_introspection = ok ? introspection : NULL;
    root_reg_id = root_id;
    player_reg_id = player_id;
    bus_name_id = name_id;
    media_started = ok;
    init_done = true;
    pthread_cond_signal(&media_ready);
    pthread_mutex_unlock(&linux_media_shared()->lock);

    if (ok && loop) {
        g_main_loop_run(loop);
    }

    if (name_id) {
        g_bus_unown_name(name_id);
    }

    if (bus && player_id) {
        g_dbus_connection_unregister_object(bus, player_id);
    }

    if (bus && root_id) {
        g_dbus_connection_unregister_object(bus, root_id);
    }

    if (bus) {
        g_dbus_connection_flush_sync(bus, NULL, NULL);
        g_object_unref(bus);
    }

    if (introspection) {
        g_dbus_node_info_unref(introspection);
    }

    if (loop) {
        g_main_loop_unref(loop);
    }

    linux_media_shared()->bus = NULL;
    media_introspection = NULL;
    root_reg_id = 0;
    player_reg_id = 0;
    bus_name_id = 0;

    g_main_context_pop_thread_default(context);
    g_main_context_unref(context);
    return NULL;
}

bool linux_media_start(void) {
    if (getenv("NATIVE_CONTROLLER_OFFLINE")) {
        return false;
    }

    pthread_mutex_lock(&linux_media_shared()->lock);

    if (thread_running) {
        bool started = media_started;
        pthread_mutex_unlock(&linux_media_shared()->lock);
        return started;
    }

    memset(&linux_media_shared()->current, 0, sizeof(linux_media_shared()->current));
    memset(&linux_media_shared()->published, 0, sizeof(linux_media_shared()->published));
    linux_media_shared()->current.volume_percent = -1;
    linux_media_shared()->published.volume_percent = -1;
    linux_media_shared()->raise_pending = false;
    init_done = false;
    media_started = false;

    if (pthread_create(&media_thread, NULL, media_thread_main, NULL) != 0) {
        pthread_mutex_unlock(&linux_media_shared()->lock);
        return false;
    }

    thread_running = true;

    while (!init_done) {
        pthread_cond_wait(&media_ready, &linux_media_shared()->lock);
    }

    bool started = media_started;
    pthread_mutex_unlock(&linux_media_shared()->lock);

    if (!started) {
        pthread_join(media_thread, NULL);
        pthread_mutex_lock(&linux_media_shared()->lock);
        thread_running = false;
        pthread_mutex_unlock(&linux_media_shared()->lock);
    }

    return started;
}

bool linux_media_active(void) {
    pthread_mutex_lock(&linux_media_shared()->lock);
    bool active = media_started;
    pthread_mutex_unlock(&linux_media_shared()->lock);
    return active;
}

void linux_media_update(const View *view) {
    if (!view) {
        return;
    }

    pthread_mutex_lock(&linux_media_shared()->lock);

    if (!media_started || !media_context) {
        pthread_mutex_unlock(&linux_media_shared()->lock);
        return;
    }

    const Playback *playback = &view->playback;
    MediaState next;
    memset(&next, 0, sizeof(next));
    next.volume_percent = -1;

    next.enabled = view->authenticated && playback->title[0];
    next.playing = next.enabled && playback->playing;
    next.previous = next.enabled && playback_can_command(playback, "previous");
    next.next = next.enabled && playback_can_command(playback, "next");
    next.can_seek = next.enabled && playback_can_seek(playback);
    next.shuffle = next.enabled && playback->shuffle;
    next.repeat = next.enabled ? playback->repeat : REPEAT_OFF;
    next.volume_percent = next.enabled ? playback->volume_percent : -1;
    next.position_ms = next.enabled ? playback->position_ms : 0;
    next.duration_ms = next.enabled ? playback->duration_ms : 0;
    next.position_updated_ms = next.enabled ? platform_milliseconds() : 0;

    if (next.enabled) {
        snprintf(next.uri, sizeof(next.uri), "%s", playback->uri);
        mpris_build_track_path(playback->uri, next.track_path);
        snprintf(next.title, sizeof(next.title), "%s", playback->title);
        snprintf(next.artist, sizeof(next.artist), "%s", playback->artist);
        snprintf(next.album, sizeof(next.album), "%s", playback->album);
        snprintf(next.artwork, sizeof(next.artwork), "%s", playback->artwork);
    } else {
        snprintf(next.track_path, sizeof(next.track_path), "%s", MPRIS_NO_TRACK_PATH);
    }

    bool changed = next.enabled != linux_media_shared()->current.enabled || next.playing != linux_media_shared()->current.playing ||
                   next.previous != linux_media_shared()->current.previous || next.next != linux_media_shared()->current.next ||
                   next.can_seek != linux_media_shared()->current.can_seek || next.shuffle != linux_media_shared()->current.shuffle ||
                   next.repeat != linux_media_shared()->current.repeat ||
                   next.volume_percent != linux_media_shared()->current.volume_percent ||
                   next.duration_ms != linux_media_shared()->current.duration_ms ||
                   strcmp(next.uri, linux_media_shared()->current.uri) != 0 ||
                   strcmp(next.title, linux_media_shared()->current.title) != 0 ||
                   strcmp(next.artist, linux_media_shared()->current.artist) != 0 ||
                   strcmp(next.album, linux_media_shared()->current.album) != 0 ||
                   strcmp(next.artwork, linux_media_shared()->current.artwork) != 0;

    bool position_jumped = false;

    if (next.enabled && linux_media_shared()->current.enabled && !strcmp(next.uri, linux_media_shared()->current.uri)) {
        int64_t expected_us = mpris_interpolated_position_us(&linux_media_shared()->current);
        int64_t actual_us = (int64_t)next.position_ms * 1000;
        int64_t diff_us = actual_us > expected_us ? actual_us - expected_us : expected_us - actual_us;
        position_jumped = diff_us > 2000000;
    }

    linux_media_shared()->current = next;
    GMainContext *context = (changed || position_jumped) ? g_main_context_ref(media_context) : NULL;
    pthread_mutex_unlock(&linux_media_shared()->lock);

    if (context) {
        g_main_context_invoke(context, mpris_emit_changes_on_thread, NULL);
        g_main_context_unref(context);
    }
}

bool linux_media_take_raise(void) {
    pthread_mutex_lock(&linux_media_shared()->lock);
    bool pending = linux_media_shared()->raise_pending;
    linux_media_shared()->raise_pending = false;
    pthread_mutex_unlock(&linux_media_shared()->lock);
    return pending;
}

void linux_media_stop(void) {
    pthread_mutex_lock(&linux_media_shared()->lock);

    if (!thread_running) {
        pthread_mutex_unlock(&linux_media_shared()->lock);
        return;
    }

    GMainLoop *loop = media_loop ? g_main_loop_ref(media_loop) : NULL;
    media_started = false;
    media_context = NULL;
    media_loop = NULL;
    pthread_mutex_unlock(&linux_media_shared()->lock);

    if (loop) {
        g_main_loop_quit(loop);
        g_main_loop_unref(loop);
    }

    pthread_join(media_thread, NULL);

    pthread_mutex_lock(&linux_media_shared()->lock);
    thread_running = false;
    pthread_mutex_unlock(&linux_media_shared()->lock);
}
