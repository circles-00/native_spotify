#ifndef NATIVE_APP_CONTENT_INTERNAL_H
#define NATIVE_APP_CONTENT_INTERNAL_H

#include "app_internal.h"

bool store_collection(const BrowseRequest *request, const BrowsePage *page, const CatalogItem *items,
                      bool append);
bool list_arranged(void);
bool store_library_playlists_locked(const BrowsePage *page, unsigned start, bool has_more);

bool fetch_page(Spotify *spotify, const BrowseRequest *request, BrowsePage *page, bool fresh,
                unsigned session);
void handle_library(Spotify *spotify, const Job *job);

void publish_artist_likes(void);
void handle_likes(Spotify *spotify, const Job *job);
void handle_toggle_like(Spotify *spotify, const Job *job);

const char *json_str(yyjson_val *obj, const char *key);
bool load_home_suggestions_cache(CatalogItem *mixes, unsigned *mix_count, CatalogItem *discover,
                                 unsigned *discover_count, CatalogItem *playlists, unsigned *playlist_count,
                                 CatalogItem *tracks, unsigned *track_count);
void save_home_suggestions_cache(const CatalogItem *mixes, unsigned mix_count, const CatalogItem *discover,
                                 unsigned discover_count, const CatalogItem *playlists,
                                 unsigned playlist_count, const CatalogItem *tracks, unsigned track_count);

void handle_home(Spotify *spotify, const Job *job);

bool show_cached_tracks(const BrowseRequest *request);
void handle_browse(Spotify *spotify, const Job *job);

void handle_rec_save_playlist(Spotify *spotify, const Job *job);
void handle_rec_build(Spotify *spotify, const Job *job);

void handle_rec_seed_search(Spotify *spotify, const Job *job);
void handle_rec_seed_open(Spotify *spotify, const Job *job);

void handle_playlist_update(Spotify *spotify, const Job *job);
void handle_playlist_remove(Spotify *spotify, const Job *job);
void handle_playlist_add_track(Spotify *spotify, const Job *job);
void handle_playlist_remove_track(Spotify *spotify, const Job *job);

#endif
