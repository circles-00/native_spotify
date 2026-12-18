#ifndef NATIVE_LINUX_MEDIA_INTERNAL_H
#define NATIVE_LINUX_MEDIA_INTERNAL_H

#include "linux_media.h"

#include <gio/gio.h>
#include <pthread.h>

#define MPRIS_BUS_NAME "org.mpris.MediaPlayer2.native_spotify"
#define MPRIS_OBJECT_PATH "/org/mpris/MediaPlayer2"
#define MPRIS_PLAYER_IFACE "org.mpris.MediaPlayer2.Player"
#define MPRIS_NO_TRACK_PATH "/org/mpris/MediaPlayer2/TrackList/NoTrack"

typedef struct {
    bool enabled;
    bool playing;
    bool previous;
    bool next;
    bool can_seek;
    bool shuffle;
    RepeatMode repeat;
    int volume_percent;
    unsigned position_ms;
    unsigned duration_ms;
    uint64_t position_updated_ms;
    char uri[256];
    char track_path[160];
    char title[512];
    char artist[512];
    char album[512];
    char artwork[ARTWORK_URL_CAPACITY];
} MediaState;

typedef struct {
    pthread_mutex_t lock;
    MediaState current;
    MediaState published;
    GDBusConnection *bus;
    bool raise_pending;
} MediaShared;

MediaShared *linux_media_shared(void);
MediaState mpris_snapshot(void);
bool mpris_metadata_changed(const MediaState *next, const MediaState *previous);
bool mpris_position_jumped(const MediaState *next, const MediaState *previous);
const GDBusInterfaceVTable *mpris_root_vtable(void);
const GDBusInterfaceVTable *mpris_player_vtable(void);

gboolean mpris_emit_changes_on_thread(gpointer user_data);
void mpris_build_track_path(const char *uri, char out[160]);
const char *mpris_playback_status_str(const MediaState *state);
const char *mpris_loop_status_str(RepeatMode repeat);
int64_t mpris_interpolated_position_us(const MediaState *state);
GVariant *mpris_build_metadata(const MediaState *state);

#endif
