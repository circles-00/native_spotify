#ifndef NATIVE_APP_CONTENT_INTERNAL_H
#define NATIVE_APP_CONTENT_INTERNAL_H

#include "app_internal.h"

bool content_store_collection(const BrowseRequest *request, const BrowsePage *page, const CatalogItem *items,
                              bool append);
bool content_list_arranged(void);
bool content_store_library_playlists_locked(const BrowsePage *page, unsigned start, bool has_more);

bool content_fetch_page(Spotify *spotify, const BrowseRequest *request, BrowsePage *page, bool fresh,
                        unsigned session);
void content_keep_known_artwork_locked(CatalogItem *staged, unsigned count);
unsigned content_refresh_cached_playlist_covers(CatalogItem *items, unsigned count);
void content_handle_library(Spotify *spotify, const Job *job);

void content_publish_artist_likes(void);
void content_handle_likes(Spotify *spotify, const Job *job);
void content_handle_toggle_like(Spotify *spotify, const Job *job);

enum { LIKED_SYNC_START, LIKED_SYNC_FULL, LIKED_SYNC_DELTA, LIKED_SYNC_DONE };

// Steps of the Liked Songs sync (app_liked_sync.c). Each takes one page of the account's Liked Songs,
// newest first, and returns the next step; a finished sync stores the text to save in text.
void content_liked_begin_full_locked(void);
unsigned content_liked_absorb_full_locked(const TrackPage *page, char **text);
unsigned content_liked_absorb_delta_locked(const TrackPage *page, char **text);

bool content_cache_path(char path[PLATFORM_PATH_CAPACITY], const char *filename);
const char *content_json_str(yyjson_val *obj, const char *key);
bool content_load_home_suggestions_cache(CatalogItem *mixes, unsigned *mix_count, CatalogItem *discover,
                                         unsigned *discover_count, CatalogItem *playlists,
                                         unsigned *playlist_count, CatalogItem *tracks, unsigned *track_count,
                                         bool *legacy_mixes);
void content_save_home_suggestions_cache(const CatalogItem *mixes, unsigned mix_count,
                                         const CatalogItem *discover, unsigned discover_count,
                                         const CatalogItem *playlists, unsigned playlist_count,
                                         const CatalogItem *tracks, unsigned track_count);

void content_handle_home(Spotify *spotify, const Job *job);

bool content_show_cached_tracks(const BrowseRequest *request);
void content_handle_browse(Spotify *spotify, const Job *job);

void content_handle_rec_save_playlist(Spotify *spotify, const Job *job);
void content_handle_rec_build(Spotify *spotify, const Job *job);

void content_handle_rec_seed_search(Spotify *spotify, const Job *job);
void content_handle_rec_seed_open(Spotify *spotify, const Job *job);

void content_handle_playlist_create(Spotify *spotify, const Job *job);
void content_handle_playlist_update(Spotify *spotify, const Job *job);
void content_handle_playlist_remove(Spotify *spotify, const Job *job);
void content_handle_playlist_add_track(Spotify *spotify, const Job *job);
void content_handle_playlist_remove_track(Spotify *spotify, const Job *job);

#endif
