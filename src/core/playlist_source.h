#ifndef NATIVE_PLAYLIST_SOURCE_H
#define NATIVE_PLAYLIST_SOURCE_H

#include "api.h"

// NOTE: Where the user's playlist list and a playlist's songs come from. The spclient source (the
// librespot bridge) answers while the bridge is signed in, so it does not spend the Web API rate
// limit; otherwise, or when it fails, the public Web API answers. Callers use the playlist_source_*
// functions and never pick a source themselves.

#define PLAYLIST_SOURCE_COUNT 2
#define PLAYLIST_SOURCE_LIBRARY_LIMIT 250

typedef struct {
    const char *name;
    bool (*available)(void);
    // One BROWSE_PLAYLISTS page of the user's playlists.
    bool (*library_page)(Spotify *spotify, const BrowseRequest *request, BrowsePage *page);
    // One page of a BROWSE_PLAYLIST_TRACKS request.
    bool (*tracks_page)(Spotify *spotify, const BrowseRequest *request, TrackPage *page);
    // A token that changes whenever the playlist changes; tokens from different sources never match.
    bool (*snapshot)(Spotify *spotify, const char *id, char *out, size_t capacity,
                     char artwork[ARTWORK_URL_CAPACITY]);
} PlaylistSource;

extern const PlaylistSource playlist_source_spclient;
extern const PlaylistSource playlist_source_webapi;

// The sources to try, in order: spclient first when it is available, the Web API always last.
unsigned playlist_source_order(const PlaylistSource *out[PLAYLIST_SOURCE_COUNT]);

bool playlist_source_library_page(Spotify *spotify, const BrowseRequest *request, BrowsePage *page);
bool playlist_source_tracks_page(Spotify *spotify, const BrowseRequest *request, TrackPage *page);
bool playlist_source_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity,
                              char artwork[ARTWORK_URL_CAPACITY]);

// NOTE: The same calls over an explicit list of sources, for tests.
bool playlist_sources_library_page(const PlaylistSource *const *sources, unsigned count, Spotify *spotify,
                                   const BrowseRequest *request, BrowsePage *page);
bool playlist_sources_tracks_page(const PlaylistSource *const *sources, unsigned count, Spotify *spotify,
                                  const BrowseRequest *request, TrackPage *page);
bool playlist_sources_snapshot(const PlaylistSource *const *sources, unsigned count, Spotify *spotify,
                               const char *id, char *out, size_t capacity,
                               char artwork[ARTWORK_URL_CAPACITY]);

#endif
