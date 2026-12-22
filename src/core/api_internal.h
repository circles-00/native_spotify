#ifndef NATIVE_API_INTERNAL_H
#define NATIVE_API_INTERNAL_H

#include "api.h"
#include "platform.h"

bool api_paused(Spotify *spotify, const char *url, bool token, uint64_t now);
void api_record_limit(Spotify *spotify, const char *url, bool token, const HttpResponse *response,
                      uint64_t now);
void api_response_free(HttpResponse *response);
bool api_request_url(Spotify *spotify, const char *url, HttpResponse *response);
bool api_request(Spotify *spotify, const char *method, const char *url, const char *body, bool form,
                 HttpResponse *response);

bool top_items_parse(const char *json, ItemKind kind, CatalogItem *out, unsigned limit, unsigned *count);

// NOTE: Web API forms of spotify_browse, spotify_tracks_page and spotify_playlist_snapshot. Only
// the Web API playlist source and non-playlist requests call them directly.
bool api_web_browse(Spotify *spotify, const BrowseRequest *request, BrowsePage *page);
bool api_web_tracks_page(Spotify *spotify, const BrowseRequest *request, TrackPage *page);
bool api_web_playlist_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity,
                               char artwork[ARTWORK_URL_CAPACITY]);

#define API_PARALLEL_LIMIT 8

typedef struct {
    void (*run)(Spotify *spotify, void *context);
    void *context;
} ApiCall;

typedef struct {
    BrowseRequest request;
    BrowsePage page;
    bool ok;
} ApiBrowseCall;

typedef struct {
    BrowseRequest request;
    TrackPage page;
    bool ok;
} ApiTracksCall;

// NOTE: Runs independent requests concurrently on private copies of spotify, then merges token
// refreshes, rate-limit backoff and the reported status back into spotify.
void api_run_parallel(Spotify *spotify, const ApiCall *calls, unsigned count);
void api_browse_parallel(Spotify *spotify, ApiBrowseCall *calls, unsigned count);
void api_tracks_parallel(Spotify *spotify, ApiTracksCall *calls, unsigned count);

// NOTE: Artist-filtered song search; artist_id may be NULL, and decides matches when valid.
void api_rec_fetch_artist_songs(Spotify *spotify, const char *artist_name, const char *artist_id,
                                RecCandidate *pool, unsigned *pool_count, unsigned source_flags);

#endif
