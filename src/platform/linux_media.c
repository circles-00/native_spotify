#define _POSIX_C_SOURCE 200809L
#include "linux_media_internal.h"
#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char mpris_xml[] = "<node>"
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

static void *media_thread_main(void *argument) {
    MediaShared *shared = linux_media_shared();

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

    pthread_mutex_lock(&shared->lock);
    media_context = ok ? context : NULL;
    media_loop = loop;
    shared->bus = ok ? bus : NULL;
    media_started = ok;
    init_done = true;
    pthread_cond_signal(&media_ready);
    pthread_mutex_unlock(&shared->lock);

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

    shared->bus = NULL;

    g_main_context_pop_thread_default(context);
    g_main_context_unref(context);
    return NULL;
}

bool linux_media_start(void) {
    MediaShared *shared = linux_media_shared();

    if (getenv("NATIVE_CONTROLLER_OFFLINE")) {
        return false;
    }

    pthread_mutex_lock(&shared->lock);

    if (thread_running) {
        bool started = media_started;
        pthread_mutex_unlock(&shared->lock);
        return started;
    }

    memset(&shared->current, 0, sizeof(shared->current));
    memset(&shared->published, 0, sizeof(shared->published));
    shared->current.volume_percent = -1;
    shared->published.volume_percent = -1;
    shared->raise_pending = false;
    init_done = false;
    media_started = false;

    if (pthread_create(&media_thread, NULL, media_thread_main, NULL) != 0) {
        pthread_mutex_unlock(&shared->lock);
        return false;
    }

    thread_running = true;

    while (!init_done) {
        pthread_cond_wait(&media_ready, &shared->lock);
    }

    bool started = media_started;
    pthread_mutex_unlock(&shared->lock);

    if (!started) {
        pthread_join(media_thread, NULL);
        pthread_mutex_lock(&shared->lock);
        thread_running = false;
        pthread_mutex_unlock(&shared->lock);
    }

    return started;
}

bool linux_media_active(void) {
    MediaShared *shared = linux_media_shared();

    pthread_mutex_lock(&shared->lock);
    bool active = media_started;
    pthread_mutex_unlock(&shared->lock);
    return active;
}

void linux_media_update(const View *view) {
    MediaShared *shared = linux_media_shared();

    if (!view) {
        return;
    }

    pthread_mutex_lock(&shared->lock);

    if (!media_started || !media_context) {
        pthread_mutex_unlock(&shared->lock);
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

    const MediaState *current = &shared->current;
    const bool changed = next.playing != current->playing || next.previous != current->previous ||
                         next.next != current->next || next.can_seek != current->can_seek ||
                         next.shuffle != current->shuffle || next.repeat != current->repeat ||
                         next.volume_percent != current->volume_percent ||
                         mpris_metadata_changed(&next, current);
    const bool position_jumped = mpris_position_jumped(&next, current);

    shared->current = next;
    GMainContext *context = (changed || position_jumped) ? g_main_context_ref(media_context) : NULL;
    pthread_mutex_unlock(&shared->lock);

    if (context) {
        g_main_context_invoke(context, mpris_emit_changes_on_thread, NULL);
        g_main_context_unref(context);
    }
}

bool linux_media_take_raise(void) {
    MediaShared *shared = linux_media_shared();

    pthread_mutex_lock(&shared->lock);
    bool pending = shared->raise_pending;
    shared->raise_pending = false;
    pthread_mutex_unlock(&shared->lock);
    return pending;
}

void linux_media_stop(void) {
    MediaShared *shared = linux_media_shared();

    pthread_mutex_lock(&shared->lock);

    if (!thread_running) {
        pthread_mutex_unlock(&shared->lock);
        return;
    }

    GMainLoop *loop = media_loop ? g_main_loop_ref(media_loop) : NULL;
    media_started = false;
    media_context = NULL;
    media_loop = NULL;
    pthread_mutex_unlock(&shared->lock);

    if (loop) {
        g_main_loop_quit(loop);
        g_main_loop_unref(loop);
    }

    pthread_join(media_thread, NULL);

    pthread_mutex_lock(&shared->lock);
    thread_running = false;
    pthread_mutex_unlock(&shared->lock);
}
