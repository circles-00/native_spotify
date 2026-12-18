#include "api_internal.h"
#include "catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool spotify_browse(Spotify *spotify, const BrowseRequest *browse, BrowsePage *page) {
    char url[1200];

    if (!browse_url(browse, url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message), "Invalid search or browse request.");
        return false;
    }

    if (!api_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!api_request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    bool ok = browse_parse(response.body, browse, page);
    api_response_free(&response);

    snprintf(spotify->message, sizeof(spotify->message), "%s",
             ok ? "Browse updated. Select a row to play a track or open a collection."
                : "Invalid browse response; previous results kept.");

    return ok;
}

bool spotify_recent_albums(Spotify *spotify, BrowsePage *page) {
    if (!api_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!api_request(spotify, "GET", "https://api.spotify.com/v1/me/player/recently-played?limit=50", NULL, false,
                 &response)) {
        return false;
    }

    bool ok = recent_albums_parse(response.body, page);
    api_response_free(&response);
    return ok;
}

bool spotify_collection(Spotify *spotify, ItemKind kind, const char *id, CollectionInfo *info) {
    if ((kind != ITEM_ALBUM && kind != ITEM_ARTIST) || !spotify_id_valid(id) || !api_ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/%s/%s", kind == ITEM_ALBUM ? "albums" : "artists",
             id);
    HttpResponse response = {0};

    if (!api_request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    bool ok = collection_parse(response.body, kind, info) && !strcmp(info->item.id, id);
    api_response_free(&response);
    return ok;
}

bool spotify_popular(Spotify *spotify, const char *id, CollectionInfo *info) {
    if (!spotify_id_valid(id) || !api_ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/artists/%s/top-tracks", id);
    HttpResponse response = {0};

    if (!api_request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    bool ok = collection_popular_parse(response.body, info);
    api_response_free(&response);
    return ok;
}

bool spotify_collection_saved(Spotify *spotify, const CatalogItem *item, bool *saved) {
    if ((item->kind != ITEM_ALBUM && item->kind != ITEM_ARTIST) || !spotify_id_valid(item->id) ||
        !api_ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/%s%s%s",
             item->kind == ITEM_ALBUM ? "albums/contains?ids=" : "following/contains?type=artist&ids=",
             item->id, "");
    HttpResponse response = {0};

    if (!api_request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(response.body, strlen(response.body), 0);
    yyjson_val *value = yyjson_arr_get(yyjson_doc_get_root(doc), 0);
    bool ok = yyjson_is_bool(value);

    if (ok) {
        *saved = yyjson_get_bool(value);
    }

    yyjson_doc_free(doc);
    api_response_free(&response);
    return ok;
}

bool spotify_save_collection(Spotify *spotify, const CatalogItem *item, bool saved) {
    if ((item->kind != ITEM_ALBUM && item->kind != ITEM_ARTIST) || !spotify_id_valid(item->id) ||
        !api_ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/%s%s",
             item->kind == ITEM_ALBUM ? "albums?ids=" : "following?type=artist&ids=", item->id);
    HttpResponse response = {0};
    bool ok = api_request(spotify, saved ? "PUT" : "DELETE", url, NULL, false, &response);
    api_response_free(&response);
    return ok;
}

static bool song_library_request(Spotify *spotify, const char *method, const char *id,
                                 bool contains, HttpResponse *response) {
    if (!spotify_id_valid(id) || !api_ensure_token(spotify)) {
        return false;
    }

    char url[160];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/library%s?uris=spotify%%3Atrack%%3A%s",
             contains ? "/contains" : "", id);

    if (api_request(spotify, method, url, NULL, false, response)) {
        return true;
    }

    if (spotify->last_status != 404 && spotify->last_status != 405) {
        return false;
    }

    snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/tracks%s?ids=%s",
             contains ? "/contains" : "", id);
    return api_request(spotify, method, url, NULL, false, response);
}

bool spotify_song_liked(Spotify *spotify, const char *id, bool *liked) {
    HttpResponse response = {0};

    if (!song_library_request(spotify, "GET", id, true, &response)) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(response.body, strlen(response.body), 0);
    yyjson_val *value = yyjson_arr_get(yyjson_doc_get_root(doc), 0);
    bool ok = yyjson_is_bool(value);
    *liked = yyjson_get_bool(value);
    yyjson_doc_free(doc);
    api_response_free(&response);

    if (!ok) {
        snprintf(spotify->message, sizeof(spotify->message), "Could not read this song's like status.");
    }

    return ok;
}

bool spotify_songs_liked(Spotify *spotify, const char ids[][23], unsigned count, bool *liked) {
    if (!count || count > LIKE_CHECK_LIMIT || !api_ensure_token(spotify)) {
        return false;
    }

    char url[64 + LIKE_CHECK_LIMIT * 48] = "https://api.spotify.com/v1/me/library/contains?uris=";

    for (unsigned i = 0; i < count; ++i) {
        if (!spotify_id_valid(ids[i])) {
            return false;
        }

        char entry[48];
        snprintf(entry, sizeof(entry), "%sspotify%%3Atrack%%3A%s", i ? "%2C" : "", ids[i]);
        strcat(url, entry);
    }

    HttpResponse response = {0};

    if (!api_request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(response.body, strlen(response.body), 0);
    yyjson_val *values = yyjson_doc_get_root(doc);
    bool ok = yyjson_is_arr(values) && yyjson_arr_size(values) == count;

    for (unsigned i = 0; ok && i < count; ++i) {
        yyjson_val *value = yyjson_arr_get(values, i);
        ok = yyjson_is_bool(value);

        if (ok) {
            liked[i] = yyjson_get_bool(value);
        }
    }

    yyjson_doc_free(doc);
    api_response_free(&response);
    return ok;
}

bool spotify_tracks_page(Spotify *spotify, const BrowseRequest *request, TrackPage *page) {
    char url[256];

    if (!browse_tracks_url(request, url, sizeof(url)) || !api_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!api_request_url(spotify, url, &response)) {
        return false;
    }

    bool ok = browse_parse_tracks(response.body, request, page);
    api_response_free(&response);

    if (!ok) {
        snprintf(spotify->message, sizeof(spotify->message), "Invalid track list response; try again.");
    }

    return ok;
}

bool spotify_playlist_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity) {
    char url[160];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s?fields=snapshot_id", id);

    if (!spotify_id_valid(id) || !api_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!api_request_url(spotify, url, &response)) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(response.body, strlen(response.body), 0);
    const char *snapshot = yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(doc), "snapshot_id"));
    bool ok = snapshot && snapshot[0] && strlen(snapshot) < capacity;

    if (ok) {
        snprintf(out, capacity, "%s", snapshot);
    }

    yyjson_doc_free(doc);
    api_response_free(&response);
    return ok;
}

bool spotify_save_song(Spotify *spotify, const char *id, bool liked) {
    HttpResponse response = {0};
    bool ok = song_library_request(spotify, liked ? "PUT" : "DELETE", id, false, &response);
    api_response_free(&response);
    return ok;
}

bool spotify_song(Spotify *spotify, const char *id, CatalogItem *item) {
    if (!spotify_id_valid(id) || !api_ensure_token(spotify)) {
        return false;
    }

    char url[128];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/tracks/%s", id);
    HttpResponse response = {0};

    if (!api_request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(response.body, strlen(response.body), 0);
    bool ok = catalog_item_parse(yyjson_doc_get_root(doc), ITEM_TRACK, item);
    yyjson_doc_free(doc);
    api_response_free(&response);
    return ok;
}

bool spotify_user_profile(Spotify *spotify, const char *id, ProfileInfo *profile) {
    if (id && !browse_user_id_valid(id)) {
        return false;
    }

    if (!api_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};
    char url[128] = "https://api.spotify.com/v1/me";

    if (id) {
        snprintf(url, sizeof(url), "https://api.spotify.com/v1/users/%s", id);
    }

    if (!api_request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    bool ok = profile_parse(response.body, profile);
    api_response_free(&response);
    return ok;
}

bool spotify_profile(Spotify *spotify, ProfileInfo *profile) {
    return spotify_user_profile(spotify, NULL, profile);
}
