#include "api_internal.h"
#include "yyjson.h"
#include "catalog.h"
#include "playlist_source.h"
#include "rec_provider.h"
#include "spotify_bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// NOTE: The user's playlist list, profile playlist listing and playlist songs go through
// playlist_source.c, which prefers spclient over the Web API; the api_web_* functions below are its
// Web API source.
bool spotify_browse(Spotify *spotify, const BrowseRequest *browse, BrowsePage *page) {
    if (browse->kind == BROWSE_PLAYLISTS || browse->kind == BROWSE_PROFILE_PLAYLISTS) {
        return playlist_source_library_page(spotify, browse, page);
    }

    if (browse->kind == BROWSE_SEARCH && bridge_search(browse, page)) {
        return true;
    }

    return api_web_browse(spotify, browse, page);
}

bool api_web_browse(Spotify *spotify, const BrowseRequest *browse, BrowsePage *page) {
    char url[1200];

    if (!browse_url(browse, url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message), "Invalid search or browse request.");
        return false;
    }

    if (!spotify_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!api_request_url(spotify, url, &response)) {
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
    if (!spotify_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!api_request_url(spotify, "https://api.spotify.com/v1/me/player/recently-played?limit=50",
                         &response)) {
        return false;
    }

    bool ok = recent_albums_parse(response.body, page);
    api_response_free(&response);
    return ok;
}

bool spotify_collection(Spotify *spotify, ItemKind kind, const char *id, CollectionInfo *info) {
    if ((kind != ITEM_ALBUM && kind != ITEM_ARTIST) || !spotify_id_valid(id) ||
        !spotify_ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/%s/%s", kind == ITEM_ALBUM ? "albums" : "artists",
             id);
    HttpResponse response = {0};

    if (!api_request_url(spotify, url, &response)) {
        return false;
    }

    bool ok = collection_parse(response.body, kind, info) && !strcmp(info->item.id, id);
    api_response_free(&response);
    return ok;
}

bool spotify_popular(Spotify *spotify, const char *id, CollectionInfo *info) {
    if (!spotify_id_valid(id) || !spotify_ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/artists/%s/top-tracks", id);
    HttpResponse response = {0};

    if (!api_request_url(spotify, url, &response)) {
        return false;
    }

    bool ok = collection_popular_parse(response.body, info);
    api_response_free(&response);
    return ok;
}

bool spotify_collection_saved(Spotify *spotify, const CatalogItem *item, bool *saved) {
    if ((item->kind != ITEM_ALBUM && item->kind != ITEM_ARTIST) || !spotify_id_valid(item->id) ||
        !spotify_ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/%s%s%s",
             item->kind == ITEM_ALBUM ? "albums/contains?ids=" : "following/contains?type=artist&ids=",
             item->id, "");
    HttpResponse response = {0};

    if (!api_request_url(spotify, url, &response)) {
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
        !spotify_ensure_token(spotify)) {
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

static bool song_library_request(Spotify *spotify, const char *method, const char *id, bool contains,
                                 HttpResponse *response) {
    if (!spotify_id_valid(id) || !spotify_ensure_token(spotify)) {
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

    snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/tracks%s?ids=%s", contains ? "/contains" : "",
             id);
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
    if (!count || count > LIKE_CHECK_LIMIT || !spotify_ensure_token(spotify)) {
        return false;
    }

    char url[64 + LIKE_CHECK_LIMIT * 48] = "https://api.spotify.com/v1/me/library/contains?uris=";
    char fallback[64 + LIKE_CHECK_LIMIT * 26] = "https://api.spotify.com/v1/me/tracks/contains?ids=";

    for (unsigned i = 0; i < count; ++i) {
        if (!spotify_id_valid(ids[i])) {
            return false;
        }

        char entry[48];
        snprintf(entry, sizeof(entry), "%sspotify%%3Atrack%%3A%s", i ? "%2C" : "", ids[i]);
        strcat(url, entry);

        snprintf(entry, sizeof(entry), "%s%s", i ? "," : "", ids[i]);
        strcat(fallback, entry);
    }

    HttpResponse response = {0};
    bool fetched = api_request_url(spotify, url, &response);

    // Like the single-song check, fall back to the older endpoint when the library one is refused.
    if (!fetched && (spotify->last_status == 404 || spotify->last_status == 405)) {
        api_response_free(&response);
        response = (HttpResponse){0};
        fetched = api_request_url(spotify, fallback, &response);
    }

    if (!fetched) {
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

static bool use_bridge_for_generated(const Spotify *spotify) {
    return spotify && rec_provider_allows_bridge((RecProviderChoice)spotify->rec_provider) &&
           bridge_built() && bridge_has_login();
}

static bool is_spotify_curated_playlist(const char *id) {
    return id && !strncmp(id, "37i9dQZ", 7);
}

static bool is_spotify_generated_playlist(const BrowseRequest *request) {
    if (!request || request->kind != BROWSE_PLAYLIST_TRACKS) {
        return false;
    }

    return is_spotify_curated_playlist(request->id) || !strcmp(request->owner_id, "spotify");
}

// NOTE: The public API refuses Spotify's own personalized playlists (Daily Mix, Discover Weekly)
// for apps like ours. When the rec provider setting allows the bridge and it is signed in,
// list their tracks through spclient instead; Built-in stays on the public Web API.
static bool tracks_page_from_bridge(Spotify *spotify, const BrowseRequest *request, TrackPage *page) {
    if (request->kind != BROWSE_PLAYLIST_TRACKS || !use_bridge_for_generated(spotify)) {
        return false;
    }

    char uri[64];
    snprintf(uri, sizeof(uri), "spotify:playlist:%s", request->id);
    const char *uris[1] = {uri};
    BridgeContext *context = calloc(1, sizeof(*context));
    bool ok = context && bridge_contexts(uris, 1, BRIDGE_TRACK_LIMIT, context, NULL, 0);

    if (ok && request->offset < context->count) {
        unsigned remaining = context->count - request->offset;
        unsigned scanned = remaining < TRACKS_PAGE_SIZE ? remaining : TRACKS_PAGE_SIZE;
        unsigned resolved = 0;

        memset(page, 0, sizeof(*page));

        for (unsigned start = 0; start < scanned; start += TRACK_BATCH_LIMIT) {
            unsigned chunk = scanned - start < TRACK_BATCH_LIMIT ? scanned - start : TRACK_BATCH_LIMIT;
            resolved +=
                spotify_tracks_by_id(spotify, (const char (*)[23])context->ids[request->offset + start],
                                     chunk, page->items + resolved);
        }

        page->count = resolved;
        page->scanned = scanned;
        page->total = context->count;
        page->has_next = request->offset + scanned < context->count;
        ok = resolved > 0;
    } else {
        ok = false;
    }

    free(context);

    if (ok) {
        spotify->message[0] = 0;
    }

    return ok;
}

bool spotify_tracks_page(Spotify *spotify, const BrowseRequest *request, TrackPage *page) {
    if (request->kind == BROWSE_PLAYLIST_TRACKS) {
        return playlist_source_tracks_page(spotify, request, page);
    }

    return api_web_tracks_page(spotify, request, page);
}

bool api_web_tracks_page(Spotify *spotify, const BrowseRequest *request, TrackPage *page) {
    char url[1024];

    if (!browse_tracks_url(request, url, sizeof(url)) || !spotify_ensure_token(spotify)) {
        return false;
    }

    // NOTE: Spotify-generated playlists (Daily Mix, Discover Weekly, Release Radar, etc.)
    // go through spclient when the setting enables it, and fall back to normal Web API otherwise.
    if (is_spotify_generated_playlist(request) && tracks_page_from_bridge(spotify, request, page)) {
        return true;
    }

    HttpResponse response = {0};

    if (!api_request_url(spotify, url, &response)) {
        bool refused = spotify->last_status == 403 || spotify->last_status == 404;

        return refused && tracks_page_from_bridge(spotify, request, page);
    }

    bool ok = browse_parse_tracks(response.body, request, page);
    api_response_free(&response);

    if (ok && request->kind == BROWSE_PLAYLIST_TRACKS && request->offset == 0 && page->count == 0 &&
        page->total == 0 && tracks_page_from_bridge(spotify, request, page)) {
        return true;
    }

    if (!ok) {
        snprintf(spotify->message, sizeof(spotify->message), "Invalid track list response; try again.");
    }

    return ok;
}

bool spotify_playlist_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity,
                               char artwork[ARTWORK_URL_CAPACITY]) {
    return playlist_source_snapshot(spotify, id, out, capacity, artwork);
}

bool api_web_playlist_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity,
                               char artwork[ARTWORK_URL_CAPACITY]) {
    char url[160];
    const char *fields = artwork ? "snapshot_id,images" : "snapshot_id";
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s?fields=%s", id, fields);

    if (artwork) {
        artwork[0] = 0;
    }

    if (!spotify_id_valid(id) || (is_spotify_curated_playlist(id) && use_bridge_for_generated(spotify)) ||
        !spotify_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!api_request_url(spotify, url, &response)) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(response.body, strlen(response.body), 0);
    yyjson_val *root = yyjson_doc_get_root(doc);
    const char *snapshot = yyjson_get_str(yyjson_obj_get(root, "snapshot_id"));
    bool ok = snapshot && snapshot[0] && strlen(snapshot) < capacity;

    if (ok) {
        snprintf(out, capacity, "%s", snapshot);
    }

    if (artwork) {
        artwork_url_parse(yyjson_obj_get(root, "images"), artwork);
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
    if (!spotify_id_valid(id) || !spotify_ensure_token(spotify)) {
        return false;
    }

    char url[128];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/tracks/%s", id);
    HttpResponse response = {0};

    if (!api_request_url(spotify, url, &response)) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(response.body, strlen(response.body), 0);
    bool ok = catalog_item_parse(yyjson_doc_get_root(doc), ITEM_TRACK, item);
    yyjson_doc_free(doc);
    api_response_free(&response);
    return ok;
}

typedef struct {
    char id[23];
    CatalogItem item;
    bool ok;
} SingleTrackFetch;

static void fetch_single_track(Spotify *spotify, void *context) {
    SingleTrackFetch *req = context;
    req->ok = spotify_song(spotify, req->id, &req->item);
}

unsigned spotify_tracks_by_id(Spotify *spotify, const char ids[][23], unsigned count, CatalogItem *out) {
    if (!count || count > TRACK_BATCH_LIMIT) {
        return 0;
    }

    // NOTE: Resolve track metadata through spclient when the setting allows the bridge, since
    // Spotify restricted the public batch `/v1/tracks?ids=` endpoint for Development Mode apps.
    if (use_bridge_for_generated(spotify)) {
        unsigned resolved = bridge_tracks(ids, count, out, NULL, 0);

        if (resolved > 0) {
            return resolved;
        }
    }

    if (!spotify_ensure_token(spotify)) {
        return 0;
    }

    char url[64 + TRACK_BATCH_LIMIT * 23];
    size_t used = (size_t)snprintf(url, sizeof(url), "https://api.spotify.com/v1/tracks?ids=");

    for (unsigned i = 0; i < count; ++i) {
        if (!spotify_id_valid(ids[i])) {
            continue;
        }

        used +=
            (size_t)snprintf(url + used, sizeof(url) - used, "%s%s", url[used - 1] == '=' ? "" : ",", ids[i]);
    }

    HttpResponse response = {0};

    if (url[used - 1] != '=' && api_request_url(spotify, url, &response)) {
        unsigned parsed = catalog_parse_tracks_batch(response.body, out, count);
        api_response_free(&response);

        if (parsed > 0) {
            return parsed;
        }
    }

    // NOTE: When the batch endpoint is forbidden/unavailable and the bridge is not signed in,
    // fall back to parallel single-track lookups (`/v1/tracks/{id}`).
    SingleTrackFetch *reqs = calloc(count, sizeof(*reqs));
    ApiCall *calls = calloc(count, sizeof(*calls));
    unsigned call_count = 0;
    unsigned parsed = 0;

    if (reqs && calls) {
        for (unsigned i = 0; i < count; ++i) {
            if (!spotify_id_valid(ids[i])) {
                continue;
            }

            snprintf(reqs[call_count].id, sizeof(reqs[call_count].id), "%s", ids[i]);
            calls[call_count] = (ApiCall){fetch_single_track, &reqs[call_count]};
            ++call_count;
        }

        if (call_count > 0) {
            api_run_parallel(spotify, calls, call_count);

            for (unsigned i = 0; i < call_count; ++i) {
                if (reqs[i].ok) {
                    out[parsed++] = reqs[i].item;
                }
            }
        }
    }

    free(calls);
    free(reqs);
    return parsed;
}

bool spotify_user_profile(Spotify *spotify, const char *id, ProfileInfo *profile) {
    if (id && !browse_user_id_valid(id)) {
        return false;
    }

    if (!spotify_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};
    char url[128] = "https://api.spotify.com/v1/me";

    if (id) {
        snprintf(url, sizeof(url), "https://api.spotify.com/v1/users/%s", id);
    }

    if (!api_request_url(spotify, url, &response)) {
        return false;
    }

    bool ok = profile_parse(response.body, profile);
    api_response_free(&response);
    return ok;
}

bool spotify_profile(Spotify *spotify, ProfileInfo *profile) {
    return spotify_user_profile(spotify, NULL, profile);
}

bool top_items_parse(const char *json, ItemKind kind, CatalogItem *out, unsigned limit, unsigned *count) {
    if (!json || !out || !count || (kind != ITEM_ARTIST && kind != ITEM_TRACK) || !limit || limit > 50) {
        return false;
    }

    *count = 0;
    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);

    if (!doc) {
        return false;
    }

    yyjson_val *root = yyjson_doc_get_root(doc);
    bool root_object = yyjson_is_obj(root);
    yyjson_val *items = root_object ? yyjson_obj_get(root, "items") : NULL;
    if (!items && root_object) {
        items = yyjson_obj_get(root, kind == ITEM_ARTIST ? "artists" : "tracks");
    }

    bool valid = root_object && yyjson_is_arr(items);

    if (valid) {
        size_t index;
        size_t max;
        yyjson_val *value;

        yyjson_arr_foreach(items, index, max, value) {
            if (*count >= limit) {
                break;
            }

            CatalogItem item;

            if (!yyjson_is_obj(value) || !catalog_item_parse(value, kind, &item)) {
                continue;
            }

            if (kind == ITEM_TRACK) {
                yyjson_val *liked = yyjson_obj_get(value, "liked");

                if (yyjson_is_bool(liked)) {
                    item.liked = yyjson_get_bool(liked);
                }
            }

            out[(*count)++] = item;
        }
    }

    yyjson_doc_free(doc);
    return valid;
}

static bool spotify_top_items(Spotify *spotify, const char *type, ItemKind kind, CatalogItem *out,
                              unsigned limit, unsigned *count) {
    if (count) {
        *count = 0;
    }

    if (!spotify || !out || !count || !limit || limit > 50 || !spotify_ensure_token(spotify)) {
        return false;
    }

    char url[160];
    snprintf(url, sizeof(url),
             "https://api.spotify.com/v1/me/top/%s?time_range=short_term&limit=%u&offset=0", type, limit);
    HttpResponse response = {0};

    if (!api_request_url(spotify, url, &response)) {
        return false;
    }

    bool ok = top_items_parse(response.body, kind, out, limit, count);
    api_response_free(&response);

    if (!ok) {
        *count = 0;
        snprintf(spotify->message, sizeof(spotify->message), "Invalid top %s response; try again.", type);
    }

    return ok;
}

bool spotify_top_artists(Spotify *spotify, CatalogItem *out, unsigned limit, unsigned *count) {
    return spotify_top_items(spotify, "artists", ITEM_ARTIST, out, limit, count);
}

bool spotify_top_tracks(Spotify *spotify, CatalogItem *out, unsigned limit, unsigned *count) {
    return spotify_top_items(spotify, "tracks", ITEM_TRACK, out, limit, count);
}
