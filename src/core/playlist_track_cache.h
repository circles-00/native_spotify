#ifndef NATIVE_PLAYLIST_TRACK_CACHE_H
#define NATIVE_PLAYLIST_TRACK_CACHE_H

#include "browse.h"

#include <stdint.h>

// NOTE: Songs of recently opened playlists, kept on disk so reopening one (also after a restart)
// shows it without asking Spotify. Files live in playlist_tracks/ under the data directory, one per
// slot; a playlist whose slot another one took is simply not cached anymore.

#define PLAYLIST_TRACK_CACHE_SLOTS 32
#define PLAYLIST_TRACK_CACHE_ITEM_LIMIT 1500

typedef struct {
    char snapshot[128];
    int64_t saved_at;
    CatalogItem *items;
    unsigned count;
} PlaylistTrackCache;

// Writes the songs atomically. account keeps one account's cache from showing for another.
bool playlist_track_cache_save(const char *account, const char *id, const char *snapshot, int64_t saved_at,
                               const CatalogItem *items, unsigned count);
// On success out->items is allocated and the caller frees it.
bool playlist_track_cache_load(const char *account, const char *id, PlaylistTrackCache *out);
// Drops the cached songs of one playlist, after it was edited.
void playlist_track_cache_forget(const char *id);
// Drops every cached playlist, on sign-out.
void playlist_track_cache_clear(void);

#endif
