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

// NOTE: Parsers are separate from the FFI so tests can cover them without the bridge.
bool bridge_parse_contexts(const char *json, const char *const *uris, unsigned count, BridgeContext *out);
unsigned bridge_parse_tracks(const char *json, CatalogItem *out, unsigned limit);
unsigned bridge_parse_made_for_you(const char *json, BridgePlaylist *out, unsigned limit);

#endif
