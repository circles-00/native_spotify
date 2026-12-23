#include "playlist_source.h"

unsigned playlist_source_order(const PlaylistSource *out[PLAYLIST_SOURCE_COUNT]) {
    unsigned count = 0;

    if (playlist_source_spclient.available()) {
        out[count++] = &playlist_source_spclient;
    }

    out[count++] = &playlist_source_webapi;
    return count;
}

bool playlist_sources_library_page(const PlaylistSource *const *sources, unsigned count, Spotify *spotify,
                                   const BrowseRequest *request, BrowsePage *page) {
    for (unsigned i = 0; i < count; ++i) {
        if (sources[i]->library_page(spotify, request, page)) {
            return true;
        }
    }

    return false;
}

bool playlist_sources_tracks_page(const PlaylistSource *const *sources, unsigned count, Spotify *spotify,
                                  const BrowseRequest *request, TrackPage *page) {
    for (unsigned i = 0; i < count; ++i) {
        if (sources[i]->tracks_page(spotify, request, page)) {
            return true;
        }
    }

    return false;
}

bool playlist_sources_snapshot(const PlaylistSource *const *sources, unsigned count, Spotify *spotify,
                               const char *id, char *out, size_t capacity,
                               char artwork[ARTWORK_URL_CAPACITY]) {
    for (unsigned i = 0; i < count; ++i) {
        if (sources[i]->snapshot(spotify, id, out, capacity, artwork)) {
            return true;
        }
    }

    if (capacity) {
        out[0] = 0;
    }

    return false;
}

bool playlist_sources_remove_track(const PlaylistSource *const *sources, unsigned count, Spotify *spotify,
                                   const char *playlist_id, const char *track_id) {
    for (unsigned i = 0; i < count; ++i) {
        if (sources[i]->remove_track && sources[i]->remove_track(spotify, playlist_id, track_id)) {
            return true;
        }
    }

    return false;
}

bool playlist_source_library_page(Spotify *spotify, const BrowseRequest *request, BrowsePage *page) {
    const PlaylistSource *sources[PLAYLIST_SOURCE_COUNT];
    unsigned count = playlist_source_order(sources);

    return playlist_sources_library_page(sources, count, spotify, request, page);
}

bool playlist_source_tracks_page(Spotify *spotify, const BrowseRequest *request, TrackPage *page) {
    const PlaylistSource *sources[PLAYLIST_SOURCE_COUNT];
    unsigned count = playlist_source_order(sources);

    return playlist_sources_tracks_page(sources, count, spotify, request, page);
}

bool playlist_source_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity,
                              char artwork[ARTWORK_URL_CAPACITY]) {
    const PlaylistSource *sources[PLAYLIST_SOURCE_COUNT];
    unsigned count = playlist_source_order(sources);

    return playlist_sources_snapshot(sources, count, spotify, id, out, capacity, artwork);
}

bool playlist_source_remove_track(Spotify *spotify, const char *playlist_id, const char *track_id) {
    const PlaylistSource *sources[PLAYLIST_SOURCE_COUNT];
    unsigned count = playlist_source_order(sources);

    return playlist_sources_remove_track(sources, count, spotify, playlist_id, track_id);
}
