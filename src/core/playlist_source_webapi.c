#include "api_internal.h"
#include "playlist_source.h"

// NOTE: The public Web API source. It always counts as available and is the last resort.

static bool webapi_available(void) {
    return true;
}

static bool webapi_library_page(Spotify *spotify, const BrowseRequest *request, BrowsePage *page) {
    return api_web_browse(spotify, request, page);
}

static bool webapi_tracks_page(Spotify *spotify, const BrowseRequest *request, TrackPage *page) {
    return api_web_tracks_page(spotify, request, page);
}

static bool webapi_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity,
                            char artwork[ARTWORK_URL_CAPACITY]) {
    return api_web_playlist_snapshot(spotify, id, out, capacity, artwork);
}

static bool webapi_remove_track(Spotify *spotify, const char *playlist_id, const char *track_id) {
    return spotify_remove_playlist_track(spotify, playlist_id, track_id);
}

const PlaylistSource playlist_source_webapi = {
    .name = "webapi",
    .available = webapi_available,
    .library_page = webapi_library_page,
    .tracks_page = webapi_tracks_page,
    .snapshot = webapi_snapshot,
    .remove_track = webapi_remove_track,
};
