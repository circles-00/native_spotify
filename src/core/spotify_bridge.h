#ifndef NATIVE_SPOTIFY_BRIDGE_H
#define NATIVE_SPOTIFY_BRIDGE_H

#include "browse.h"

#include <stdbool.h>
#include <stddef.h>

// NOTE: Optional librespot bridge (rust/spotify_bridge). Every function is safe to call in builds
// without it: bridge_built() is false and the rest report failure.

#define BRIDGE_CONTEXT_LIMIT 16
#define BRIDGE_TRACK_LIMIT 100
#define BRIDGE_TRACK_BATCH_LIMIT 50
// Both Home sections return up to 20 playlists each.
#define BRIDGE_PLAYLIST_LIMIT 40

typedef struct {
    char uri[96];
    char ids[BRIDGE_TRACK_LIMIT][23];
    unsigned count;
    bool ok;
} BridgeContext;

typedef struct {
    char id[23];
    char name[128];
    char description[256];
    char image[ARTWORK_URL_CAPACITY];
} BridgePlaylist;

bool bridge_built(void);
bool bridge_has_login(void);

// NOTE: Restores the stored session when needed. needs_login is set when the user must sign in.
bool bridge_connect(char *error, size_t error_capacity, bool *needs_login);
bool bridge_login(char *error, size_t error_capacity, bool *cancelled);
void bridge_cancel_login(void);
void bridge_logout(void);

// NOTE: Fetches station or playlist contexts concurrently. out[i] matches uris[i].
bool bridge_contexts(const char *const *uris, unsigned count, unsigned per_context, BridgeContext *out,
                     char *error, size_t error_capacity);
unsigned bridge_tracks(const char ids[][23], unsigned count, CatalogItem *out, char *error,
                       size_t error_capacity);
unsigned bridge_made_for_you(BridgePlaylist *out, unsigned limit, char *error, size_t error_capacity);

// One window of a playlist read through spclient. revision is empty when Spotify sent none.
typedef struct {
    char revision[96];
    char name[256];
    char owner_id[64];
    char artwork[ARTWORK_URL_CAPACITY];
    unsigned total;
    unsigned scanned;
    // Songs in the window; count is how many of them Spotify described.
    unsigned track_ids;
    unsigned count;
    CatalogItem items[TRACKS_PAGE_SIZE];
} BridgePlaylistPage;

// NOTE: The signed-in account's playlists in library order, folders flattened. Returns how many
// were stored, or 0 on failure with error set.
unsigned bridge_rootlist(CatalogItem *out, unsigned limit, unsigned timeout_ms, char *error,
                         size_t error_capacity);
// NOTE: Reads length (at most TRACKS_PAGE_SIZE) items of a playlist from offset from. Without
// resolve, only the header and revision are read.
bool bridge_playlist_page(const char *playlist_id, unsigned from, unsigned length, bool resolve,
                          unsigned timeout_ms, BridgePlaylistPage *out, char *error, size_t error_capacity);

// NOTE: Parsers are separate from the FFI so tests can cover them without the bridge.
unsigned bridge_parse_rootlist(const char *json, CatalogItem *out, unsigned limit);
bool bridge_parse_playlist_page(const char *json, BridgePlaylistPage *out);
bool bridge_parse_contexts(const char *json, const char *const *uris, unsigned count, BridgeContext *out);
unsigned bridge_parse_tracks(const char *json, CatalogItem *out, unsigned limit);
unsigned bridge_parse_made_for_you(const char *json, BridgePlaylist *out, unsigned limit);

#endif
