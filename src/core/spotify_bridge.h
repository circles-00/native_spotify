#ifndef NATIVE_SPOTIFY_BRIDGE_H
#define NATIVE_SPOTIFY_BRIDGE_H

#include "browse.h"
#include "profile_social.h"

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
    // Every item in the window in list order (uri + added time in ms), so positions and
    // dates survive songs the metadata lookup could not describe.
    char item_uris[TRACKS_PAGE_SIZE][64];
    long long item_timestamps_ms[TRACKS_PAGE_SIZE];
    unsigned item_count;
} BridgePlaylistPage;

// NOTE: The signed-in account's playlists in library order, folders flattened. Returns how many
// were stored, or 0 on failure with error set.
unsigned bridge_rootlist(CatalogItem *out, unsigned limit, unsigned timeout_ms, char *error,
                         size_t error_capacity);
// NOTE: Same as bridge_rootlist, and also reports the signed-in account's username.
unsigned bridge_rootlist_account(CatalogItem *out, unsigned limit, char *account, size_t account_capacity,
                                 unsigned timeout_ms, char *error, size_t error_capacity);
// NOTE: Builds cover mosaics for playlists without pictures in the background.
unsigned bridge_playlist_covers_generation(void);
bool bridge_playlist_covers_pending(void);
// NOTE: Reads a cached background cover without network access.
bool bridge_playlist_cached_cover(const char *playlist_id, char artwork[ARTWORK_URL_CAPACITY]);
// NOTE: Fills a playlist's missing cover only, preserving artwork it already had.
bool bridge_apply_playlist_cover(CatalogItem *item, const char *image);
// NOTE: Applies cached covers to missing-artwork playlist rows in place; returns changed rows.
unsigned bridge_refresh_playlist_covers(CatalogItem *items, unsigned count);
// NOTE: Reads length (at most TRACKS_PAGE_SIZE) items of a playlist from offset from. Without
// resolve, only the header and revision are read.
bool bridge_playlist_page(const char *playlist_id, unsigned from, unsigned length, bool resolve,
                          unsigned timeout_ms, BridgePlaylistPage *out, char *error, size_t error_capacity);
// NOTE: Playlist edits through spclient, each based on the list's current revision and sent
// once. The Web API remains the fallback when these fail.
bool bridge_playlist_create(const char *name, const char *description, unsigned timeout_ms, char id_out[23],
                            char *error, size_t error_capacity);
bool bridge_playlist_add_first(const char *playlist_id, const char *track_uri, unsigned timeout_ms,
                               char *error, size_t error_capacity);
bool bridge_playlist_remove_at(const char *playlist_id, const char *track_uri, unsigned position,
                               unsigned timeout_ms, char *error, size_t error_capacity);
bool bridge_rootlist_add_first(const char *playlist_uri, unsigned timeout_ms, char *error,
                               size_t error_capacity);

typedef ProfileCounts BridgeProfileCounts;

// NOTE: Profile follower/following counts and people through the bridge's spclient session.
void bridge_profile_top(const char *user, CatalogItem *artists, unsigned *artist_count,
                        CatalogItem *tracks, unsigned *track_count, unsigned limit);

bool bridge_profile_counts(const char *user, BridgeProfileCounts *out, char *error, size_t error_capacity);

// NOTE: Search is spclient-first: bridge_search answers only while the bridge is
// connected, and the Web API runs when it returns false.
bool bridge_search_available(void);
bool bridge_search(const BrowseRequest *request, BrowsePage *page);
bool bridge_parse_search(const char *json, const BrowseRequest *request, BrowsePage *page);
bool bridge_profile_people(const char *user, ProfilePeopleKind kind, ProfilePerson *out, unsigned limit,
                           unsigned *count, char *error, size_t error_capacity);
bool bridge_profile_playlists(const char *user, CatalogItem *out, unsigned limit, unsigned *count,
                              char *error, size_t error_capacity);

// NOTE: Parsers are separate from the FFI so tests can cover them without the bridge.
unsigned bridge_parse_rootlist(const char *json, CatalogItem *out, unsigned limit);
unsigned bridge_parse_rootlist_account(const char *json, CatalogItem *out, unsigned limit, char *account,
                                       size_t account_capacity);
bool bridge_parse_profile_counts(const char *json, BridgeProfileCounts *out);
unsigned bridge_parse_profile_people(const char *json, ProfilePerson *out, unsigned limit);
bool bridge_parse_playlist_page(const char *json, BridgePlaylistPage *out);
bool bridge_parse_contexts(const char *json, const char *const *uris, unsigned count, BridgeContext *out);
bool bridge_parse_playlist_create(const char *json, char id_out[23]);
unsigned bridge_parse_tracks(const char *json, CatalogItem *out, unsigned limit);
unsigned bridge_parse_made_for_you(const char *json, BridgePlaylist *out, unsigned limit);

#endif
