#include "api.h"
#include "catalog.h"
#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void response_free(HttpResponse *response) {
    if (response->body) {
        platform_wipe(response->body, response->size);
        free(response->body);
    }
}

static bool ensure_token(Spotify *spotify);
static bool request(Spotify *spotify, const char *method, const char *url, const char *body, bool form,
                    HttpResponse *response);

static bool request_url(Spotify *spotify, const char *url, HttpResponse *response) {
    return request(spotify, "GET", url, NULL, false, response);
}

static bool request(Spotify *spotify, const char *method, const char *url, const char *body, bool form,
                    HttpResponse *response) {
    uint64_t now = platform_seconds();

    if (now < spotify->retry_at) {
        spotify->last_status = 429;
        snprintf(spotify->message, sizeof(spotify->message), "Rate limited. Try again in %llu seconds.",
                 (unsigned long long)(spotify->retry_at - now));

        return false;
    }

    spotify->last_status = 0;

    if (!platform_http(method, url, form ? NULL : spotify->tokens.access, body, form, response)) {
        snprintf(spotify->message, sizeof(spotify->message), "Network/TLS error. Check your connection.");

        return false;
    }

    if (response->status == 401 && !form) {
        response_free(response);
        *response = (HttpResponse){0};
        spotify->tokens.expires_at = 0;

        if (!ensure_token(spotify)) {
            return false;
        }

        if (!platform_http(method, url, spotify->tokens.access, body, false, response)) {
            snprintf(spotify->message, sizeof(spotify->message),
                     "Network/TLS error after refreshing authorization.");
            return false;
        }
    }

    spotify->last_status = response->status;

    if (response->status >= 200 && response->status < 300) {
        return true;
    }

    switch (response->status) {
    case 429:
        spotify->retry_at = now + (response->retry_after ? response->retry_after : 60);
        snprintf(spotify->message, sizeof(spotify->message),
                 "Spotify quota/rate limit reached. Requests paused.");
        break;

    case 400:
        if (form) {
            platform_wipe(&spotify->tokens, sizeof(spotify->tokens));
            snprintf(spotify->message, sizeof(spotify->message),
                     "Spotify could not renew this session. Log in again in your browser.");
            break;
        }

        snprintf(spotify->message, sizeof(spotify->message), "Spotify rejected this playback request.");
        break;

    case 401:
        spotify->tokens.expires_at = 0;
        snprintf(spotify->message, sizeof(spotify->message),
                 "Authorization expired. Retry to refresh, or reconnect.");
        break;

    case 403:
        snprintf(spotify->message, sizeof(spotify->message),
                 "Access denied. Reconnect if scopes changed; check Premium and app allowlist.");
        break;

    case 404:
        snprintf(spotify->message, sizeof(spotify->message), "%s",
                 strstr(url, "/me/player")
                     ? "No active Spotify playback session. Choose a track to start playback."
                     : "Spotify could not find this item, or it is not available to your account.");
        break;

    default:
        snprintf(spotify->message, sizeof(spotify->message), "Spotify request failed (HTTP %d).",
                 response->status);
        break;
    }

    response_free(response);
    response->body = NULL;

    return false;
}

static bool exchange(Spotify *spotify, const char *body) {
    HttpResponse response = {0};

    if (!request(spotify, "POST", "https://accounts.spotify.com/api/token", body, true, &response)) {
        return false;
    }

    Tokens tokens = spotify->tokens;
    bool ok = tokens_parse(response.body, platform_seconds(), &tokens);
    response_free(&response);

    if (!ok) {
        snprintf(spotify->message, sizeof(spotify->message), "Spotify returned an invalid token response.");
    }

    if (ok && !platform_secret_save(spotify->client_id, tokens.refresh)) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Cannot save refresh token. Check your credential storage, then reconnect.");
        ok = false;
    }

    if (ok) {
        spotify->tokens = tokens;
    }

    platform_wipe(&tokens, sizeof(tokens));

    return ok;
}

static bool ensure_token(Spotify *spotify) {
    if (spotify->tokens.access[0] && spotify->tokens.expires_at > platform_seconds() + 30) {
        return true;
    }

    if (!spotify->tokens.refresh[0]) {
        snprintf(spotify->message, sizeof(spotify->message), "Connect your Spotify account first.");

        return false;
    }
    char encoded[12288];
    char body[12544];

    if (!url_encode(spotify->tokens.refresh, encoded, sizeof(encoded))) {
        return false;
    }

    snprintf(body, sizeof(body), "grant_type=refresh_token&client_id=%s&refresh_token=%s", spotify->client_id,
             encoded);

    bool ok = exchange(spotify, body);

    platform_wipe(encoded, sizeof(encoded));
    platform_wipe(body, sizeof(body));

    return ok;
}

bool spotify_login(Spotify *spotify) {
    if (!client_id_valid(spotify->client_id)) {
        snprintf(spotify->message, sizeof(spotify->message), "Enter a valid Spotify Client ID.");

        return false;
    }

    Pkce pkce = {0};
    char url[2048];
    char code[2048] = {0};
    char encoded[6144] = {0};
    char body[6656] = {0};
    char redirect[128];

    Listener listener = loopback_open();

    if (listener == INVALID_LISTENER) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Cannot bind 127.0.0.1:43821. Another login may be running.");

        return false;
    }

    bool ok = pkce_create(&pkce) && authorization_url(spotify->client_id, &pkce, url, sizeof(url));

    if (ok && !platform_open_url(url)) {
        loopback_close(listener);
        platform_wipe(&pkce, sizeof(pkce));
        snprintf(spotify->message, sizeof(spotify->message),
                 "Could not open your default browser. Configure a system browser and try Log in again.");
        return false;
    }

    if (ok) {
        if (spotify->notify) {
            spotify->notify(
                "Browser opened. Approve Spotify access, then return here. Waiting up to 120 seconds…");
        }
        ok = loopback_authorize(listener, pkce.state, code, sizeof(code));
    }

    loopback_close(listener);

    if (!ok) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Login denied, invalid callback, or timed out after 120 seconds.");
    }

    if (ok) {
        if (spotify->notify) {
            spotify->notify("Authorization received. Securing your session and loading Spotify…");
        }
        ok = url_encode(code, encoded, sizeof(encoded)) &&
             url_encode(REDIRECT_URI, redirect, sizeof(redirect));

        if (ok) {
            snprintf(body, sizeof(body),
                     "grant_type=authorization_code&client_id=%s&redirect_uri=%s&code=%s&code_verifier=%s",
                     spotify->client_id, redirect, encoded, pkce.verifier);

            platform_wipe(&spotify->tokens, sizeof(spotify->tokens));
            ok = exchange(spotify, body);
        }
    }

    platform_wipe(&pkce, sizeof(pkce));
    platform_wipe(code, sizeof(code));
    platform_wipe(encoded, sizeof(encoded));
    platform_wipe(body, sizeof(body));

    if (ok) {
        snprintf(spotify->message, sizeof(spotify->message), "Connected. Refresh token saved.");
    }

    return ok;
}

bool spotify_restore(Spotify *spotify) {
    if (!client_id_valid(spotify->client_id)) {
        snprintf(spotify->message, sizeof(spotify->message), "Enter a valid Spotify Client ID.");

        return false;
    }

    if (!platform_secret_load(spotify->client_id, spotify->tokens.refresh, sizeof(spotify->tokens.refresh))) {
        snprintf(spotify->message, sizeof(spotify->message), SIGN_IN_PROMPT);

        return false;
    }

    return ensure_token(spotify);
}

bool spotify_ensure_token(Spotify *spotify) {
    return ensure_token(spotify);
}

bool spotify_disconnect(Spotify *spotify) {
    platform_wipe(&spotify->tokens, sizeof(spotify->tokens));

    if (!platform_secret_delete(spotify->client_id)) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Session cleared, but stored credential could not be deleted. Check your credential storage "
                 "and retry.");

        return false;
    }

    snprintf(spotify->message, sizeof(spotify->message),
             "Disconnected locally. Revoke app access in Spotify account settings if desired.");

    return true;
}

bool spotify_playback(Spotify *spotify, Playback *playback) {
    if (!ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!request(spotify, "GET", "https://api.spotify.com/v1/me/player", NULL, false, &response)) {
        return false;
    }

    if (response.status == 204) {
        playback_reset(playback);
        snprintf(playback->title, sizeof(playback->title), "No active playback");
        snprintf(playback->device, sizeof(playback->device), "Open Spotify on a device to start playback");

        response_free(&response);
        snprintf(spotify->message, sizeof(spotify->message), "Connected; no active playback device.");

        return true;
    }

    bool ok = playback_parse(response.body, playback);
    response_free(&response);
    snprintf(spotify->message, sizeof(spotify->message), "%s",
             ok ? "Playback updated." : "Invalid playback response.");

    return ok;
}

bool spotify_command(Spotify *spotify, const Playback *target, const char *command) {
    bool post = !strcmp(command, "next") || !strcmp(command, "previous");

    if (!post && strcmp(command, "play") && strcmp(command, "pause")) {
        return false;
    }

    if (!ensure_token(spotify)) {
        return false;
    }

    char url[1024];

    if (!player_command_url(target, command, url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "This action needs an active, unrestricted Spotify device. Choose one in Devices.");
        return false;
    }

    HttpResponse response = {0};

    if (!request(spotify, post ? "POST" : "PUT", url, NULL, false, &response)) {
        return false;
    }

    response_free(&response);
    snprintf(spotify->message, sizeof(spotify->message),
             "Command accepted. Refresh to update playback state.");

    return true;
}

bool spotify_browse(Spotify *spotify, const BrowseRequest *browse, BrowsePage *page) {
    char url[1200];

    if (!browse_url(browse, url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message), "Invalid search or browse request.");
        return false;
    }

    if (!ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    bool ok = browse_parse(response.body, browse, page);
    response_free(&response);

    snprintf(spotify->message, sizeof(spotify->message), "%s",
             ok ? "Browse updated. Select a row to play a track or open a collection."
                : "Invalid browse response; previous results kept.");

    return ok;
}

bool spotify_recent_albums(Spotify *spotify, BrowsePage *page) {
    if (!ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!request(spotify, "GET", "https://api.spotify.com/v1/me/player/recently-played?limit=50", NULL, false,
                 &response)) {
        return false;
    }

    bool ok = recent_albums_parse(response.body, page);
    response_free(&response);
    return ok;
}

bool spotify_collection(Spotify *spotify, ItemKind kind, const char *id, CollectionInfo *info) {
    if ((kind != ITEM_ALBUM && kind != ITEM_ARTIST) || !spotify_id_valid(id) || !ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/%s/%s", kind == ITEM_ALBUM ? "albums" : "artists",
             id);
    HttpResponse response = {0};

    if (!request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    bool ok = collection_parse(response.body, kind, info) && !strcmp(info->item.id, id);
    response_free(&response);
    return ok;
}

bool spotify_popular(Spotify *spotify, const char *id, CollectionInfo *info) {
    if (!spotify_id_valid(id) || !ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/artists/%s/top-tracks", id);
    HttpResponse response = {0};

    if (!request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    bool ok = collection_popular_parse(response.body, info);
    response_free(&response);
    return ok;
}

bool spotify_collection_saved(Spotify *spotify, const CatalogItem *item, bool *saved) {
    if ((item->kind != ITEM_ALBUM && item->kind != ITEM_ARTIST) || !spotify_id_valid(item->id) ||
        !ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/%s%s%s",
             item->kind == ITEM_ALBUM ? "albums/contains?ids=" : "following/contains?type=artist&ids=",
             item->id, "");
    HttpResponse response = {0};

    if (!request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(response.body, strlen(response.body), 0);
    yyjson_val *value = yyjson_arr_get(yyjson_doc_get_root(doc), 0);
    bool ok = yyjson_is_bool(value);

    if (ok) {
        *saved = yyjson_get_bool(value);
    }

    yyjson_doc_free(doc);
    response_free(&response);
    return ok;
}

bool spotify_save_collection(Spotify *spotify, const CatalogItem *item, bool saved) {
    if ((item->kind != ITEM_ALBUM && item->kind != ITEM_ARTIST) || !spotify_id_valid(item->id) ||
        !ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/%s%s",
             item->kind == ITEM_ALBUM ? "albums?ids=" : "following?type=artist&ids=", item->id);
    HttpResponse response = {0};
    bool ok = request(spotify, saved ? "PUT" : "DELETE", url, NULL, false, &response);
    response_free(&response);
    return ok;
}

static bool song_library_request(Spotify *spotify, const char *method, const char *id,
                                 bool contains, HttpResponse *response) {
    if (!spotify_id_valid(id) || !ensure_token(spotify)) {
        return false;
    }

    char url[160];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/library%s?uris=spotify%%3Atrack%%3A%s",
             contains ? "/contains" : "", id);

    if (request(spotify, method, url, NULL, false, response)) {
        return true;
    }

    if (spotify->last_status != 404 && spotify->last_status != 405) {
        return false;
    }

    snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/tracks%s?ids=%s",
             contains ? "/contains" : "", id);
    return request(spotify, method, url, NULL, false, response);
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
    response_free(&response);

    if (!ok) {
        snprintf(spotify->message, sizeof(spotify->message), "Could not read this song's like status.");
    }

    return ok;
}

bool spotify_songs_liked(Spotify *spotify, const char ids[][23], unsigned count, bool *liked) {
    if (!count || count > LIKE_CHECK_LIMIT || !ensure_token(spotify)) {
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

    if (!request(spotify, "GET", url, NULL, false, &response)) {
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
    response_free(&response);
    return ok;
}

bool spotify_tracks_page(Spotify *spotify, const BrowseRequest *request, TrackPage *page) {
    char url[256];

    if (!browse_tracks_url(request, url, sizeof(url)) || !ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!request_url(spotify, url, &response)) {
        return false;
    }

    bool ok = browse_parse_tracks(response.body, request, page);
    response_free(&response);

    if (!ok) {
        snprintf(spotify->message, sizeof(spotify->message), "Invalid track list response; try again.");
    }

    return ok;
}

bool spotify_playlist_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity) {
    char url[160];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s?fields=snapshot_id", id);

    if (!spotify_id_valid(id) || !ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!request_url(spotify, url, &response)) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(response.body, strlen(response.body), 0);
    const char *snapshot = yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(doc), "snapshot_id"));
    bool ok = snapshot && snapshot[0] && strlen(snapshot) < capacity;

    if (ok) {
        snprintf(out, capacity, "%s", snapshot);
    }

    yyjson_doc_free(doc);
    response_free(&response);
    return ok;
}

bool spotify_save_song(Spotify *spotify, const char *id, bool liked) {
    HttpResponse response = {0};
    bool ok = song_library_request(spotify, liked ? "PUT" : "DELETE", id, false, &response);
    response_free(&response);
    return ok;
}

bool spotify_song(Spotify *spotify, const char *id, CatalogItem *item) {
    if (!spotify_id_valid(id) || !ensure_token(spotify)) {
        return false;
    }

    char url[128];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/tracks/%s", id);
    HttpResponse response = {0};

    if (!request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(response.body, strlen(response.body), 0);
    bool ok = catalog_item_parse(yyjson_doc_get_root(doc), ITEM_TRACK, item);
    yyjson_doc_free(doc);
    response_free(&response);
    return ok;
}

bool spotify_user_profile(Spotify *spotify, const char *id, ProfileInfo *profile) {
    if (id && !browse_user_id_valid(id)) {
        return false;
    }

    if (!ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};
    char url[128] = "https://api.spotify.com/v1/me";

    if (id) {
        snprintf(url, sizeof(url), "https://api.spotify.com/v1/users/%s", id);
    }

    if (!request(spotify, "GET", url, NULL, false, &response)) {
        return false;
    }

    bool ok = profile_parse(response.body, profile);
    response_free(&response);
    return ok;
}

bool spotify_profile(Spotify *spotify, ProfileInfo *profile) {
    return spotify_user_profile(spotify, NULL, profile);
}

bool spotify_enqueue(Spotify *spotify, const Playback *target, const CatalogItem *item) {
    if (!item_can_play(item) || !ensure_token(spotify)) {
        return false;
    }

    char url[1024];
    const char *kind = item->kind == ITEM_EPISODE ? "episode" : "track";

    if (target && target->has_device && target->device_id[0]) {
        char encoded_device[DEVICE_ID_CAPACITY * 3];

        if (!url_encode(target->device_id, encoded_device, sizeof(encoded_device))) {
            return false;
        }

        snprintf(url, sizeof(url),
                 "https://api.spotify.com/v1/me/player/queue?uri=spotify%%3A%s%%3A%s&device_id=%s", kind,
                 item->id, encoded_device);
    } else {
        snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/player/queue?uri=spotify%%3A%s%%3A%s", kind,
                 item->id);
    }

    HttpResponse response = {0};
    bool ok = request(spotify, "POST", url, NULL, false, &response);
    response_free(&response);

    if (ok) {
        snprintf(spotify->message, sizeof(spotify->message), "Added to queue.");
    }

    return ok;
}

static bool radio_track_is_new(const CatalogItem *track, const CatalogItem *seed, const CatalogItem *tracks,
                              unsigned count) {
    if (track->kind != ITEM_TRACK || !item_can_play(track) || !strcmp(track->id, seed->id)) {
        return false;
    }

    for (unsigned i = 0; i < count; ++i) {
        if (!strcmp(track->id, tracks[i].id)) {
            return false;
        }
    }

    return true;
}

/* Tops up the list with the seed artist's songs when co-occurrence comes back short. */
static unsigned radio_fill_from_search(Spotify *spotify, const CatalogItem *seed, CatalogItem *tracks,
                                       unsigned count, unsigned limit) {
    BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_SONGS};
    const char *query = seed->detail[0] ? seed->detail : seed->title;

    if (!query[0] || !search_append(search.query, query, strlen(query))) {
        return count;
    }

    for (unsigned attempt = 0; attempt < 12 && count < limit; ++attempt) {
        BrowsePage page;

        if (!spotify_browse(spotify, &search, &page)) {
            break;
        }

        for (unsigned i = 0; i < page.count && count < limit; ++i) {
            if (radio_track_is_new(&page.items[i], seed, tracks, count)) {
                tracks[count++] = page.items[i];
            }
        }

        if (!page.has_next || !page.limit) {
            break;
        }

        search.offset = page.offset + page.limit;
    }

    return count;
}

static bool ascii_contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle || !needle[0]) {
        return false;
    }

    size_t nlen = strlen(needle);

    for (size_t i = 0; haystack[i]; ++i) {
        size_t j = 0;

        while (j < nlen && haystack[i + j]) {
            unsigned char a = (unsigned char)haystack[i + j];
            unsigned char b = (unsigned char)needle[j];

            if ((a >= 'A' && a <= 'Z' ? a + 32 : a) != (b >= 'A' && b <= 'Z' ? b + 32 : b)) {
                break;
            }

            ++j;
        }

        if (j == nlen) {
            return true;
        }
    }

    return false;
}

/* Discovers genre-coherent related tracks from curated playlists featuring the seed artist/track. */
static void rec_fetch_cooccurring_playlists(Spotify *spotify, const char *artist_name,
                                            const char *track_title, unsigned max_playlists,
                                            RecCandidate *pool, unsigned *pool_count, unsigned source_flags,
                                            unsigned seed_bit) {
    if (!artist_name || !artist_name[0] || !max_playlists || *pool_count >= REC_CANDIDATE_LIMIT) {
        return;
    }

    char queries[2][160];
    unsigned query_count = 0;

    if (track_title && track_title[0]) {
        snprintf(queries[query_count++], sizeof(queries[0]), "%.75s %.75s", artist_name, track_title);
    } else {
        snprintf(queries[query_count++], sizeof(queries[0]), "%.140s mix", artist_name);
    }

    snprintf(queries[query_count++], sizeof(queries[0]), "%.150s", artist_name);

    char seen_ids[8][23];
    unsigned seen_count = 0;
    unsigned fetched = 0;

    for (unsigned q = 0; q < query_count && fetched < max_playlists && *pool_count < REC_CANDIDATE_LIMIT; ++q) {
        BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_PLAYLISTS};

        if (!search_append(search.query, queries[q], strlen(queries[q]))) {
            continue;
        }

        BrowsePage page;

        if (!spotify_browse(spotify, &search, &page)) {
            continue;
        }

        for (unsigned i = 0; i < page.count && fetched < max_playlists && *pool_count < REC_CANDIDATE_LIMIT;
             ++i) {
            const CatalogItem *pl = &page.items[i];

            if (!spotify_id_valid(pl->id)) {
                continue;
            }

            bool already = false;

            for (unsigned s = 0; s < seen_count; ++s) {
                if (!strcmp(seen_ids[s], pl->id)) {
                    already = true;
                    break;
                }
            }

            if (already) {
                continue;
            }

            if (seen_count < 8) {
                snprintf(seen_ids[seen_count++], 23, "%s", pl->id);
            }

            BrowseRequest req = {.kind = BROWSE_PLAYLIST_TRACKS};
            snprintf(req.id, sizeof(req.id), "%s", pl->id);
            TrackPage *tpage = calloc(1, sizeof(*tpage));

            if (tpage && spotify_tracks_page(spotify, &req, tpage) && tpage->count >= 4) {
                /* Verify seed presence and reject >70% single-artist discography dumps. */
                unsigned seed_hits[TRACKS_PAGE_SIZE];
                unsigned seed_hit_count = 0;

                for (unsigned t = 0; t < tpage->count; ++t) {
                    if (ascii_contains_ci(tpage->items[t].detail, artist_name)) {
                        seed_hits[seed_hit_count++] = t;
                    }
                }

                bool relevant = seed_hit_count > 0;
                bool discography = seed_hit_count * 10 > tpage->count * 7;

                if (relevant && !discography) {
                    ++fetched;

                    for (unsigned t = 0; t < tpage->count && *pool_count < REC_CANDIDATE_LIMIT; ++t) {
                        bool is_neighbor = false;

                        for (unsigned h = 0; h < seed_hit_count; ++h) {
                            unsigned diff = t > seed_hits[h] ? t - seed_hits[h] : seed_hits[h] - t;

                            if (diff > 0 && diff <= 3) {
                                is_neighbor = true;
                                break;
                            }
                        }

                        rec_candidate_pool_add_signal(pool, pool_count, REC_CANDIDATE_LIMIT,
                                                      &tpage->items[t], source_flags, seed_bit, is_neighbor);
                    }
                }
            }

            free(tpage);
        }
    }
}

static unsigned spotify_radio_tracks_mode(Spotify *spotify, const CatalogItem *seed, CatalogItem *tracks,
                                          unsigned limit, bool discover_mode) {
    if (!seed || !tracks || !limit || !ensure_token(spotify)) {
        return 0;
    }

    RecCandidate *pool = calloc(REC_CANDIDATE_LIMIT, sizeof(*pool));

    if (!pool) {
        return radio_fill_from_search(spotify, seed, tracks, 0, limit);
    }

    unsigned pool_count = 0;
    unsigned api_limit = limit < SONG_RADIO_LIMIT ? limit : SONG_RADIO_LIMIT;

    /* Expand through genre-coherent playlists featuring the seed artist so mixes reach 50 varied songs. */
    const char *artist_query = seed->detail[0] ? seed->detail : seed->title;
    const char *song_title = (!discover_mode && seed->kind == ITEM_TRACK) ? seed->title : NULL;

    if (artist_query[0] && pool_count < REC_CANDIDATE_LIMIT) {
        rec_fetch_cooccurring_playlists(spotify, artist_query, song_title, discover_mode ? 6 : 4, pool,
                                        &pool_count, REC_CAND_PLAYLIST, 1u);
    }

    /* In discovery mode, remove the seed artist's own songs when we have enough peer-artist candidates. */
    if (discover_mode && artist_query[0] && pool_count >= 25) {
        unsigned kept = 0;

        for (unsigned i = 0; i < pool_count; ++i) {
            if (!pool[i].track.detail[0] || !ascii_contains_ci(pool[i].track.detail, artist_query)) {
                if (kept != i) {
                    pool[kept] = pool[i];
                }

                ++kept;
            }
        }

        if (kept >= 20) {
            pool_count = kept;
        }
    }

    /* Include a handful of the seed artist's own songs so standard mixes stay anchored to the seed. */
    if ((!discover_mode && pool_count < api_limit * 2) || (discover_mode && pool_count < 15)) {
        CatalogItem search_tracks[SONG_RADIO_LIMIT];
        unsigned search_target = pool_count < api_limit ? api_limit : 12;
        unsigned search_count = radio_fill_from_search(spotify, seed, search_tracks, 0, search_target);

        for (unsigned i = 0; i < search_count; ++i) {
            rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &search_tracks[i],
                                   REC_CAND_SEED | REC_CAND_SEARCH);
        }
    }

    /* If the seed track has guest artists, search them too for organic variety. */
    if (seed->guest_artists[0] && pool_count < REC_CANDIDATE_LIMIT) {
        BrowseRequest guest_search = {.kind = BROWSE_SEARCH, .filter = SEARCH_SONGS};

        if (search_append(guest_search.query, seed->guest_artists, strlen(seed->guest_artists))) {
            BrowsePage page;

            if (spotify_browse(spotify, &guest_search, &page)) {
                for (unsigned i = 0; i < page.count; ++i) {
                    if (strcmp(page.items[i].id, seed->id) != 0) {
                        rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &page.items[i],
                                               REC_CAND_SEARCH);
                    }
                }
            }
        }
    }

    RecEngine radio_cfg;
    rec_engine_default(&radio_cfg);
    radio_cfg.discovery = discover_mode ? 90 : 60;
    radio_cfg.diversity = discover_mode ? 80 : 45;
    radio_cfg.popularity = discover_mode ? 42 : 55;
    radio_cfg.era_weight = discover_mode ? 55 : 50;
    radio_cfg.track_limit = api_limit;
    radio_cfg.skip_recent = discover_mode;
    radio_cfg.allow_explicit = true;
    rec_engine_toggle_seed(&radio_cfg, seed);

    uint32_t rng = 1;
    platform_random((unsigned char *)&rng, sizeof(rng));

    RecContext ctx = {.recent = seed, .recent_count = 1, .engine = &radio_cfg, .random_seed = rng};
    RecResult *ranked = calloc(1, sizeof(*ranked));
    unsigned out_count = 0;

    if (ranked) {
        rec_rank_candidates(pool, pool_count, &ctx, ranked);

        for (unsigned i = 0; i < ranked->count && out_count < limit; ++i) {
            if (strcmp(ranked->tracks[i].id, seed->id) != 0) {
                tracks[out_count++] = ranked->tracks[i];
            }
        }

        free(ranked);
    }

    free(pool);
    return out_count;
}

unsigned spotify_radio_tracks(Spotify *spotify, const CatalogItem *seed, CatalogItem *tracks, unsigned limit) {
    return spotify_radio_tracks_mode(spotify, seed, tracks, limit, false);
}

static bool id_in_catalog(const CatalogItem *items, unsigned count, const char *id) {
    for (unsigned i = 0; i < count; ++i) {
        if (!strcmp(items[i].id, id)) {
            return true;
        }
    }

    return false;
}

static bool id_in_list(const char *const *ids, unsigned count, const char *id) {
    for (unsigned i = 0; i < count; ++i) {
        if (!strcmp(ids[i], id)) {
            return true;
        }
    }

    return false;
}

static unsigned random_index(unsigned bound) {
    unsigned char bytes[4] = {0};

    if (bound <= 1 || !platform_random(bytes, sizeof(bytes))) {
        return 0;
    }

    uint32_t value = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
                     ((uint32_t)bytes[3] << 24);
    return value % bound;
}

void spotify_home_suggestions(Spotify *spotify, const CatalogItem *recent, unsigned recent_count,
                              const char *const *skip_playlists, unsigned skip_count, unsigned mask,
                              CatalogItem *playlists, unsigned *playlist_count, CatalogItem *tracks,
                              unsigned *track_count, unsigned limit) {
    *playlist_count = 0;
    *track_count = 0;

    if (!recent || !recent_count || !limit || !mask || !ensure_token(spotify)) {
        return;
    }

    // Collect distinct artists across all parsed recently played tracks, then sample up to 3.
    const char *artists[BROWSE_PAGE_SIZE] = {0};
    unsigned artist_count = 0;

    for (unsigned i = 0; i < recent_count && artist_count < BROWSE_PAGE_SIZE; ++i) {
        if (!recent[i].detail[0]) {
            continue;
        }

        bool seen = false;

        for (unsigned j = 0; j < artist_count; ++j) {
            if (!strcmp(artists[j], recent[i].detail)) {
                seen = true;
                break;
            }
        }

        if (!seen) {
            artists[artist_count++] = recent[i].detail;
        }
    }

    for (unsigned i = artist_count; i > 1; --i) {
        unsigned j = random_index(i);
        const char *swap = artists[i - 1];
        artists[i - 1] = artists[j];
        artists[j] = swap;
    }

    if (artist_count > 3) {
        artist_count = 3;
    }

    // 1. Official Spotify "Made for you" playlists (Discover Weekly & Release Radar), then artist playlists.
    if (mask & 2u) {
        static const char *const featured_names[2] = {"Discover Weekly", "Release Radar"};

        for (unsigned f = 0; f < 2 && *playlist_count < limit; ++f) {
            BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_PLAYLISTS};

            if (!search_append(search.query, featured_names[f], strlen(featured_names[f]))) {
                continue;
            }

            BrowsePage page;

            if (!spotify_browse(spotify, &search, &page)) {
                continue;
            }

            for (unsigned i = 0; i < page.count; ++i) {
                const CatalogItem *item = &page.items[i];

                if (!spotify_id_valid(item->id) || strcmp(item->owner_id, "spotify") != 0 ||
                    strcmp(item->title, featured_names[f]) != 0 ||
                    id_in_catalog(playlists, *playlist_count, item->id)) {
                    continue;
                }

                playlists[(*playlist_count)++] = *item;
                break;
            }
        }
    }

    unsigned per_artist = artist_count > 1 ? (limit + artist_count - 1) / artist_count : limit;

    for (unsigned a = 0; (mask & 2u) && a < artist_count && *playlist_count < limit; ++a) {
        BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_PLAYLISTS};

        if (!search_append(search.query, artists[a], strlen(artists[a]))) {
            continue;
        }

        BrowsePage page;

        if (!spotify_browse(spotify, &search, &page)) {
            continue;
        }

        unsigned added = 0;

        for (unsigned i = 0; i < page.count && *playlist_count < limit && added < per_artist; ++i) {
            const CatalogItem *item = &page.items[i];

            if (!spotify_id_valid(item->id) || id_in_list(skip_playlists, skip_count, item->id) ||
                id_in_catalog(playlists, *playlist_count, item->id)) {
                continue;
            }

            playlists[(*playlist_count)++] = *item;
            ++added;
        }
    }

    if (!(mask & 4u)) {
        return;
    }

    // 2. Recommended songs: gather via our local co-occurrence & artist search engine, then rank locally.
    RecCandidate *pool = calloc(REC_CANDIDATE_LIMIT, sizeof(*pool));
    unsigned pool_count = 0;

    for (unsigned a = 0; a < artist_count; ++a) {
        if (pool) {
            rec_fetch_cooccurring_playlists(spotify, artists[a], NULL, 2, pool, &pool_count,
                                            REC_CAND_PLAYLIST, 1u << a);
        }

        BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_SONGS};

        if (!search_append(search.query, artists[a], strlen(artists[a]))) {
            continue;
        }

        BrowsePage page;

        if (!spotify_browse(spotify, &search, &page)) {
            continue;
        }

        for (unsigned i = 0; i < page.count; ++i) {
            const CatalogItem *item = &page.items[i];

            if (!item->playable || !spotify_id_valid(item->id)) {
                continue;
            }

            if (pool) {
                rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, item,
                                       REC_CAND_RECENT_ARTIST | REC_CAND_SEARCH);
            } else if (*track_count < limit && !id_in_catalog(recent, recent_count, item->id) &&
                       !id_in_catalog(tracks, *track_count, item->id)) {
                tracks[(*track_count)++] = *item;
            }
        }
    }

    if (pool && pool_count > 0) {
        RecEngine home_cfg;
        rec_engine_default(&home_cfg);
        home_cfg.discovery = 65;
        home_cfg.diversity = 85;
        home_cfg.popularity = 55;
        home_cfg.track_limit = limit < 10 ? 10 : limit;
        home_cfg.skip_recent = true;

        uint32_t rng = 1;
        platform_random((unsigned char *)&rng, sizeof(rng));

        RecContext ctx = {.recent = recent,
                          .recent_count = recent_count,
                          .engine = &home_cfg,
                          .random_seed = rng};
        RecResult *ranked = calloc(1, sizeof(*ranked));

        if (ranked) {
            rec_rank_candidates(pool, pool_count, &ctx, ranked);

            for (unsigned i = 0; i < ranked->count && *track_count < limit; ++i) {
                tracks[(*track_count)++] = ranked->tracks[i];
            }

            free(ranked);
        }
    }

    free(pool);
}

static void rec_fetch_artist_search(Spotify *spotify, const char *query, RecCandidate *pool,
                                    unsigned *pool_count, unsigned source_flags) {
    if (!query || !query[0]) {
        return;
    }

    BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_SONGS};

    if (!search_append(search.query, query, strlen(query))) {
        return;
    }

    BrowsePage page;

    if (!spotify_browse(spotify, &search, &page)) {
        return;
    }

    for (unsigned i = 0; i < page.count; ++i) {
        rec_candidate_pool_add(pool, pool_count, REC_CANDIDATE_LIMIT, &page.items[i], source_flags);
    }
}

bool spotify_build_recommendations(Spotify *spotify, const RecEngine *engine, const CatalogItem *recent,
                                   unsigned recent_count, const CatalogItem *liked, unsigned liked_count,
                                   const CatalogItem *playlists, unsigned playlist_count,
                                   const CatalogItem *albums, unsigned album_count, RecResult *result) {
    memset(result, 0, sizeof(*result));

    if (!engine || !ensure_token(spotify)) {
        return false;
    }

    RecEngine cfg = *engine;
    rec_engine_normalize(&cfg);

    RecCandidate *pool = calloc(REC_CANDIDATE_LIMIT, sizeof(*pool));

    if (!pool) {
        snprintf(spotify->message, sizeof(spotify->message), "Out of memory while building mix.");
        return false;
    }

    unsigned pool_count = 0;

    /* 1. Custom seeds (tracks, artists, playlists, albums) via our local co-occurrence engine. */
    if ((cfg.sources & REC_SOURCE_SEEDS) && cfg.seed_count > 0) {
        for (unsigned i = 0; i < cfg.seed_count && i < REC_SEED_LIMIT; ++i) {
            const RecSeed *seed = &cfg.seeds[i];

            if (!spotify_id_valid(seed->id)) {
                continue;
            }

            unsigned seed_bit = 1u << (i < 16 ? i : 15);

            if (seed->kind == ITEM_PLAYLIST) {
                BrowseRequest req = {.kind = BROWSE_PLAYLIST_TRACKS};
                snprintf(req.id, sizeof(req.id), "%s", seed->id);
                TrackPage *tpage = calloc(1, sizeof(*tpage));

                if (tpage && spotify_tracks_page(spotify, &req, tpage)) {
                    for (unsigned t = 0; t < tpage->count; ++t) {
                        rec_candidate_pool_add_signal(pool, &pool_count, REC_CANDIDATE_LIMIT,
                                                      &tpage->items[t], REC_CAND_SEED | REC_CAND_PLAYLIST,
                                                      seed_bit, false);
                    }
                }

                free(tpage);
            } else if (seed->kind == ITEM_ALBUM) {
                BrowseRequest req = {.kind = BROWSE_ALBUM_TRACKS};
                snprintf(req.id, sizeof(req.id), "%s", seed->id);
                BrowsePage page;

                if (spotify_browse(spotify, &req, &page)) {
                    for (unsigned t = 0; t < page.count; ++t) {
                        rec_candidate_pool_add_signal(pool, &pool_count, REC_CANDIDATE_LIMIT, &page.items[t],
                                                      REC_CAND_SEED | REC_CAND_ALBUM, seed_bit, false);
                    }
                }
            }

            const char *query = seed->kind == ITEM_ARTIST ? seed->title : seed->detail;
            const char *song_title = seed->kind == ITEM_TRACK ? seed->title : NULL;

            if ((seed->kind == ITEM_TRACK || seed->kind == ITEM_ARTIST) && query[0]) {
                unsigned pl_budget = cfg.seed_count <= 2 ? 3 : 2;
                rec_fetch_cooccurring_playlists(spotify, query, song_title, pl_budget, pool, &pool_count,
                                                REC_CAND_PLAYLIST, seed_bit);
                rec_fetch_artist_search(spotify, query, pool, &pool_count, REC_CAND_SEED | REC_CAND_SEARCH);
            }
        }
    }

    /* 2. Recently played tracks + co-occurrence expansion. */
    if ((cfg.sources & REC_SOURCE_RECENT) && recent && recent_count > 0) {
        const char *artists[BROWSE_PAGE_SIZE] = {0};
        unsigned artist_count = 0;

        for (unsigned i = 0; i < recent_count; ++i) {
            rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &recent[i],
                                   REC_CAND_RECENT_ARTIST);

            if (recent[i].detail[0] && artist_count < BROWSE_PAGE_SIZE) {
                bool seen = false;

                for (unsigned j = 0; j < artist_count; ++j) {
                    if (!strcmp(artists[j], recent[i].detail)) {
                        seen = true;
                        break;
                    }
                }

                if (!seen) {
                    artists[artist_count++] = recent[i].detail;
                }
            }
        }

        for (unsigned i = artist_count; i > 1; --i) {
            unsigned j = random_index(i);
            const char *swap = artists[i - 1];
            artists[i - 1] = artists[j];
            artists[j] = swap;
        }

        unsigned search_artists = artist_count > 3 ? 3 : artist_count;

        for (unsigned a = 0; a < search_artists; ++a) {
            rec_fetch_cooccurring_playlists(spotify, artists[a], NULL, 2, pool, &pool_count,
                                            REC_CAND_PLAYLIST, 1u << a);
            rec_fetch_artist_search(spotify, artists[a], pool, &pool_count,
                                    REC_CAND_RECENT_ARTIST | REC_CAND_SEARCH);
        }
    }

    /* 3. Liked songs + artist discovery expansion. */
    if (cfg.sources & REC_SOURCE_LIKED) {
        TrackPage *fetched_likes = NULL;
        const CatalogItem *like_items = liked;
        unsigned like_total = liked_count;

        if (!like_items || !like_total) {
            fetched_likes = calloc(1, sizeof(*fetched_likes));
            BrowseRequest req = {.kind = BROWSE_SAVED_TRACKS};

            if (fetched_likes && spotify_tracks_page(spotify, &req, fetched_likes)) {
                like_items = fetched_likes->items;
                like_total = fetched_likes->count;
            }
        }

        for (unsigned i = 0; i < like_total; ++i) {
            CatalogItem item = like_items[i];
            item.liked = true;
            rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &item, REC_CAND_LIKED);
        }

        if (like_total > 0 && cfg.discovery >= 40) {
            unsigned searches = like_total > 2 ? 2 : like_total;

            for (unsigned s = 0; s < searches; ++s) {
                unsigned pick = random_index(like_total);

                if (like_items[pick].detail[0]) {
                    rec_fetch_artist_search(spotify, like_items[pick].detail, pool, &pool_count,
                                            REC_CAND_SEARCH);
                }
            }
        }

        free(fetched_likes);
    }

    /* 4. User playlists. */
    if ((cfg.sources & REC_SOURCE_PLAYLISTS) && playlists && playlist_count > 0) {
        unsigned sample = playlist_count > 2 ? 2 : playlist_count;
        unsigned picked[2] = {0, 0};

        for (unsigned s = 0; s < sample; ++s) {
            unsigned idx = random_index(playlist_count);

            if (s == 1 && idx == picked[0] && playlist_count > 1) {
                idx = (idx + 1) % playlist_count;
            }

            picked[s] = idx;

            if (!spotify_id_valid(playlists[idx].id)) {
                continue;
            }

            BrowseRequest req = {.kind = BROWSE_PLAYLIST_TRACKS};
            snprintf(req.id, sizeof(req.id), "%s", playlists[idx].id);
            TrackPage *tpage = calloc(1, sizeof(*tpage));

            if (tpage && spotify_tracks_page(spotify, &req, tpage)) {
                for (unsigned t = 0; t < tpage->count; ++t) {
                    rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &tpage->items[t],
                                           REC_CAND_PLAYLIST);
                }
            }

            free(tpage);
        }
    }

    /* 5. Saved albums. */
    if ((cfg.sources & REC_SOURCE_ALBUMS) && albums && album_count > 0) {
        unsigned sample = album_count > 2 ? 2 : album_count;
        unsigned picked[2] = {0, 0};

        for (unsigned s = 0; s < sample; ++s) {
            unsigned idx = random_index(album_count);

            if (s == 1 && idx == picked[0] && album_count > 1) {
                idx = (idx + 1) % album_count;
            }

            picked[s] = idx;

            if (!spotify_id_valid(albums[idx].id)) {
                continue;
            }

            BrowseRequest req = {.kind = BROWSE_ALBUM_TRACKS};
            snprintf(req.id, sizeof(req.id), "%s", albums[idx].id);
            BrowsePage page;

            if (spotify_browse(spotify, &req, &page)) {
                for (unsigned t = 0; t < page.count; ++t) {
                    rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &page.items[t],
                                           REC_CAND_ALBUM);
                }
            }
        }
    }

    uint32_t rng = 1;
    platform_random((unsigned char *)&rng, sizeof(rng));

    RecContext ctx = {.recent = recent,
                      .recent_count = recent_count,
                      .liked = liked,
                      .liked_count = liked_count,
                      .engine = &cfg,
                      .random_seed = rng};
    rec_rank_candidates(pool, pool_count, &ctx, result);
    free(pool);

    if (result->count == 0) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "No tracks matched these rules. Try enabling more sources or relaxing filters.");
        return false;
    }

    return true;
}

bool spotify_create_playlist(Spotify *spotify, const char *user_id, const char *name,
                             const char track_ids[][23], unsigned count, char created_id[23]) {
    if (created_id) {
        created_id[0] = 0;
    }

    if (!name || !name[0] || !track_ids || !count || count > SONG_RADIO_LIMIT || !ensure_token(spotify)) {
        snprintf(spotify->message, sizeof(spotify->message), "Cannot save playlist right now.");
        return false;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc) {
        return false;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_strcpy(doc, root, "name", name);
    yyjson_mut_obj_add_bool(doc, root, "public", false);
    yyjson_mut_obj_add_str(doc, root, "description", "Generated with Mixtape");
    char *body = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);

    if (!body) {
        return false;
    }

    HttpResponse response = {0};
    bool ok = request(spotify, "POST", "https://api.spotify.com/v1/me/playlists", body, false, &response);

    if (!ok && (spotify->last_status == 404 || spotify->last_status == 405) &&
        browse_user_id_valid(user_id)) {
        response_free(&response);
        char fallback_url[256];
        snprintf(fallback_url, sizeof(fallback_url), "https://api.spotify.com/v1/users/%s/playlists",
                 user_id);
        ok = request(spotify, "POST", fallback_url, body, false, &response);
    }

    free(body);

    char playlist_id[23] = {0};

    if (ok && response.body) {
        yyjson_doc *res_doc = yyjson_read(response.body, strlen(response.body), 0);
        yyjson_val *id_val = yyjson_obj_get(yyjson_doc_get_root(res_doc), "id");

        if (yyjson_is_str(id_val) && spotify_id_valid(yyjson_get_str(id_val))) {
            snprintf(playlist_id, sizeof(playlist_id), "%s", yyjson_get_str(id_val));
        }

        yyjson_doc_free(res_doc);
    }

    response_free(&response);

    if (!ok || !playlist_id[0]) {
        if (spotify->last_status == 403) {
            snprintf(spotify->message, sizeof(spotify->message),
                     "Reconnect Spotify to allow saving playlists.");
        }

        return false;
    }

    if (created_id) {
        snprintf(created_id, 23, "%s", playlist_id);
    }

    yyjson_mut_doc *add_doc = yyjson_mut_doc_new(NULL);

    if (!add_doc) {
        return false;
    }

    yyjson_mut_val *add_root = yyjson_mut_obj(add_doc);
    yyjson_mut_doc_set_root(add_doc, add_root);
    yyjson_mut_val *uris = yyjson_mut_arr(add_doc);

    for (unsigned i = 0; i < count; ++i) {
        if (!spotify_id_valid(track_ids[i])) {
            continue;
        }

        char uri[64];
        snprintf(uri, sizeof(uri), "spotify:track:%s", track_ids[i]);
        yyjson_mut_arr_add_strcpy(add_doc, uris, uri);
    }

    yyjson_mut_obj_add_val(add_doc, add_root, "uris", uris);
    char *add_body = yyjson_mut_write(add_doc, 0, NULL);
    yyjson_mut_doc_free(add_doc);

    if (!add_body) {
        return false;
    }

    char add_url[256];
    snprintf(add_url, sizeof(add_url), "https://api.spotify.com/v1/playlists/%s/items", playlist_id);
    HttpResponse add_res = {0};
    bool added = request(spotify, "POST", add_url, add_body, false, &add_res);

    if (!added && (spotify->last_status == 404 || spotify->last_status == 405)) {
        response_free(&add_res);
        snprintf(add_url, sizeof(add_url), "https://api.spotify.com/v1/playlists/%s/tracks", playlist_id);
        added = request(spotify, "POST", add_url, add_body, false, &add_res);
    }

    free(add_body);
    response_free(&add_res);

    if (!added && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message), "Reconnect Spotify to allow saving playlists.");
    }

    return added;
}

bool spotify_update_playlist(Spotify *spotify, const char *playlist_id, const char *name, int make_public) {
    if (!spotify_id_valid(playlist_id) || ((!name || !name[0]) && make_public < 0) || !ensure_token(spotify)) {
        return false;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc) {
        return false;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    if (name && name[0]) {
        yyjson_mut_obj_add_strcpy(doc, root, "name", name);
    }

    if (make_public >= 0) {
        yyjson_mut_obj_add_bool(doc, root, "public", make_public != 0);
    }

    char *body = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);

    if (!body) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s", playlist_id);
    HttpResponse response = {0};
    bool ok = request(spotify, "PUT", url, body, false, &response);
    free(body);
    response_free(&response);

    if (!ok && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Reconnect Spotify or check playlist ownership to edit.");
    }

    return ok;
}

bool spotify_unfollow_playlist(Spotify *spotify, const char *playlist_id) {
    if (!spotify_id_valid(playlist_id) || !ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s/followers", playlist_id);
    HttpResponse response = {0};
    bool ok = request(spotify, "DELETE", url, NULL, false, &response);
    response_free(&response);

    if (!ok && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Reconnect Spotify to remove this playlist.");
    }

    return ok;
}

bool spotify_add_playlist_track(Spotify *spotify, const char *playlist_id, const char *track_id) {
    if (!spotify_id_valid(playlist_id) || !spotify_id_valid(track_id) || !ensure_token(spotify)) {
        return false;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc) {
        return false;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_val *uris = yyjson_mut_arr(doc);
    char uri[64];
    snprintf(uri, sizeof(uri), "spotify:track:%s", track_id);
    yyjson_mut_arr_add_strcpy(doc, uris, uri);
    yyjson_mut_obj_add_val(doc, root, "uris", uris);
    char *body = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);

    if (!body) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s/items", playlist_id);
    HttpResponse response = {0};
    bool ok = request(spotify, "POST", url, body, false, &response);

    if (!ok && (spotify->last_status == 404 || spotify->last_status == 405)) {
        response_free(&response);
        snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s/tracks", playlist_id);
        ok = request(spotify, "POST", url, body, false, &response);
    }

    free(body);
    response_free(&response);

    if (!ok && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "You can only add songs to playlists you own.");
    }

    return ok;
}

bool spotify_remove_playlist_track(Spotify *spotify, const char *playlist_id, const char *track_id) {
    if (!spotify_id_valid(playlist_id) || !spotify_id_valid(track_id) || !ensure_token(spotify)) {
        return false;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc) {
        return false;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_val *tracks = yyjson_mut_arr(doc);
    yyjson_mut_val *entry = yyjson_mut_obj(doc);
    char uri[64];
    snprintf(uri, sizeof(uri), "spotify:track:%s", track_id);
    yyjson_mut_obj_add_strcpy(doc, entry, "uri", uri);
    yyjson_mut_arr_append(tracks, entry);
    yyjson_mut_obj_add_val(doc, root, "tracks", tracks);

    char *body = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);

    if (!body) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s/items", playlist_id);
    HttpResponse response = {0};
    bool ok = request(spotify, "DELETE", url, body, false, &response);

    if (!ok && (spotify->last_status == 404 || spotify->last_status == 405)) {
        response_free(&response);
        snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s/tracks", playlist_id);
        ok = request(spotify, "DELETE", url, body, false, &response);
    }

    free(body);
    response_free(&response);

    if (!ok && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "You can only remove songs from playlists you own.");
    }

    return ok;
}

bool spotify_song_radio(Spotify *spotify, const CatalogItem *seed, SongRadio *radio) {
    if (seed->kind != ITEM_TRACK || !spotify_id_valid(seed->id)) {
        snprintf(spotify->message, sizeof(spotify->message), "Song radio requires a Spotify track.");
        return false;
    }

    bool is_daily_mix = !strncmp(seed->title, "Daily Mix ", 10);
    bool is_discover_mix = !strncmp(seed->title, "Discover · ", 11) ||
                           !strncmp(seed->title, "Deep Cuts · ", 12) ||
                           !strncmp(seed->title, "Fresh Finds · ", 14) ||
                           !strncmp(seed->title, "Hidden Gems · ", 14) ||
                           !strncmp(seed->title, "Beyond · ", 9);
    bool is_mix = is_daily_mix || is_discover_mix;

    if (is_mix) {
        CatalogItem real_seed = *seed;
        real_seed.title[0] = 0;
        radio->count = spotify_radio_tracks_mode(spotify, &real_seed, radio->tracks, SONG_RADIO_LIMIT,
                                                 is_discover_mix);
    } else {
        radio->tracks[0] = *seed;
        radio->count =
            1 + spotify_radio_tracks_mode(spotify, seed, radio->tracks + 1, SONG_RADIO_LIMIT - 1, false);
    }

    if ((is_mix ? radio->count == 0 : radio->count == 1) && spotify->last_status >= 200 &&
        spotify->last_status < 300) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Spotify returned no recommendations or songs for this artist.");
    }

    if ((is_mix ? radio->count == 0 : radio->count == 1) &&
        (spotify->last_status < 200 || spotify->last_status >= 300)) {
        char reason[160];
        copy_utf8(reason, sizeof(reason), spotify->message);
        snprintf(spotify->message, sizeof(spotify->message), "Could not load radio songs (HTTP %d): %s",
                 spotify->last_status, reason);
    }

    return true;
}

bool spotify_play_tracks(Spotify *spotify, const Playback *target, const char ids[][23], unsigned count) {
    char body[sizeof("{\"uris\":[]}") + SONG_RADIO_LIMIT * (sizeof("\"spotify:track:") + sizeof(ids[0]))] =
        "{\"uris\":[";

    if (!count || count > SONG_RADIO_LIMIT || !ensure_token(spotify)) {
        return false;
    }

    for (unsigned i = 0; i < count; ++i) {
        if (!spotify_id_valid(ids[i])) {
            return false;
        }

        char entry[64];
        snprintf(entry, sizeof(entry), "%s\"spotify:track:%s\"", i ? "," : "", ids[i]);
        strcat(body, entry);
    }

    strcat(body, "]}");
    char url[1024];

    if (!player_command_url(target, "play", url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Choose a Spotify device before starting radio.");
        return false;
    }

    HttpResponse response = {0};
    bool ok = request(spotify, "PUT", url, body, false, &response);
    response_free(&response);
    return ok;
}

static bool valid_track_or_episode_uri(const char *uri, ItemKind *kind_out) {
    if (!strncmp(uri, "spotify:track:", 14) && spotify_id_valid(uri + 14)) {
        if (kind_out) {
            *kind_out = ITEM_TRACK;
        }
        return true;
    }

    if (!strncmp(uri, "spotify:episode:", 16) && spotify_id_valid(uri + 16)) {
        if (kind_out) {
            *kind_out = ITEM_EPISODE;
        }
        return true;
    }

    return false;
}

static bool valid_offset_context_uri(const char *uri) {
    if (!strncmp(uri, "spotify:playlist:", 17) && spotify_id_valid(uri + 17)) {
        return true;
    }

    if (!strncmp(uri, "spotify:album:", 14) && spotify_id_valid(uri + 14)) {
        return true;
    }

    return false;
}

bool spotify_play_restored(Spotify *spotify, const Playback *target, const Playback *restored,
                           const Queue *queue) {
    if (!restored || !valid_track_or_episode_uri(restored->uri, NULL) || !ensure_token(spotify)) {
        return false;
    }

    char url[1024];

    if (!player_command_url(target, "play", url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "This action needs an active, unrestricted Spotify device. Choose one in Devices.");
        return false;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    if (!root) {
        yyjson_mut_doc_free(doc);
        return false;
    }

    if (valid_offset_context_uri(restored->context_uri)) {
        yyjson_mut_val *offset = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_str(doc, root, "context_uri", restored->context_uri);
        if (offset) {
            yyjson_mut_obj_add_str(doc, offset, "uri", restored->uri);
            yyjson_mut_obj_add_val(doc, root, "offset", offset);
        }
    } else {
        yyjson_mut_val *uris = yyjson_mut_arr(doc);
        yyjson_mut_arr_add_str(doc, uris, restored->uri);

        if (queue) {
            for (unsigned i = 0; i < queue->count && i < 20; ++i) {
                const CatalogItem *item = &queue->items[i];

                if (!item_can_play(item)) {
                    continue;
                }

                char quri[64];
                snprintf(quri, sizeof(quri), "spotify:%s:%s",
                         item->kind == ITEM_EPISODE ? "episode" : "track", item->id);
                yyjson_mut_arr_add_strcpy(doc, uris, quri);
            }
        }

        yyjson_mut_obj_add_val(doc, root, "uris", uris);
    }

    if (restored->position_ms > 0) {
        yyjson_mut_obj_add_uint(doc, root, "position_ms", restored->position_ms);
    }

    char *body = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);

    if (!body) {
        return false;
    }

    HttpResponse response = {0};
    bool ok = request(spotify, "PUT", url, body, false, &response);
    free(body);
    response_free(&response);
    return ok;
}

bool spotify_play_radio(Spotify *spotify, const Playback *target, const CatalogItem *seed, bool play_first) {
    CatalogItem tracks[BROWSE_PAGE_SIZE];
    unsigned count = spotify_radio_tracks(spotify, seed, tracks, BROWSE_PAGE_SIZE);

    if (!count) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Could not find radio tracks for this selection.");
        return false;
    }

    if (play_first) {
        char ids[BROWSE_PAGE_SIZE][23];

        for (unsigned i = 0; i < count; ++i) {
            memcpy(ids[i], tracks[i].id, sizeof(ids[i]));
        }

        return spotify_play_tracks(spotify, target, (const char (*)[23])ids, count);
    }

    unsigned queued = 0;

    for (unsigned i = 0; i < count && queued < 5; ++i) {
        if (spotify_enqueue(spotify, target, &tracks[i])) {
            ++queued;
        }
    }

    return queued > 0;
}

bool spotify_play_item(Spotify *spotify, const Playback *target, const CatalogItem *item,
                       const BrowseRequest *context) {
    char body[256];

    if (!item_context_body(item, context, body, sizeof(body))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "This row is not a playable Spotify track or episode.");
        return false;
    }

    if (!ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};
    char url[1024];

    if (!player_command_url(target, "play", url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Choose a Spotify device before playing a track.");
        return false;
    }

    if (!request(spotify, "PUT", url, body, false, &response)) {
        return false;
    }

    response_free(&response);
    snprintf(spotify->message, sizeof(spotify->message),
             "Track sent to your Spotify device. Refresh to update playback.");

    return true;
}

bool spotify_devices(Spotify *spotify, Devices *devices) {
    if (!ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!request(spotify, "GET", "https://api.spotify.com/v1/me/player/devices", NULL, false, &response)) {
        return false;
    }

    bool ok = devices_parse(response.body, devices);
    response_free(&response);

    snprintf(spotify->message, sizeof(spotify->message), "%s",
             !ok ? "Invalid device response; previous list kept."
             : devices->truncated
                 ? "Device snapshot updated (first 32 entries only)."
                 : "Device snapshot updated. Select a device and Transfer; Refresh confirms the result.");

    return ok;
}

bool spotify_queue(Spotify *spotify, Queue *queue) {
    if (!ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!request(spotify, "GET", "https://api.spotify.com/v1/me/player/queue", NULL, false, &response)) {
        return false;
    }

    bool ok = queue_parse(response.body, queue);
    response_free(&response);

    if (ok) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Queue snapshot: %u supported entries from %u returned%s. Pages are local; Queue reloads.",
                 queue->count, queue->received, queue->truncated ? " (first 50 inspected)" : "");
    }

    if (!ok) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Invalid queue response; previous snapshot kept.");
    }

    return ok;
}

static bool player_put(Spotify *spotify, const char *url, const char *body) {
    if (!ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!request(spotify, "PUT", url, body, false, &response)) {
        return false;
    }

    response_free(&response);
    snprintf(spotify->message, sizeof(spotify->message),
             "Command accepted. Refresh confirms playback/device state.");

    return true;
}

bool spotify_options(Spotify *spotify, const Playback *target, bool shuffle, unsigned value) {
    char url[1024];

    if (!player_options_url(target, shuffle, value, url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Playback options are unavailable on this device.");
        return false;
    }

    return player_put(spotify, url, NULL);
}

bool spotify_transfer(Spotify *spotify, const Device *device, bool playing) {
    char body[640];

    if (!device_transfer_body(device, playing, body, sizeof(body))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "This device has no usable ID or is restricted.");
        return false;
    }

    return player_put(spotify, "https://api.spotify.com/v1/me/player", body);
}

bool spotify_seek(Spotify *spotify, const Playback *playback, unsigned position) {
    char url[1024];

    if (!player_seek_url(playback, position, url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Seeking is unavailable or the position is outside this item.");
        return false;
    }

    return player_put(spotify, url, NULL);
}

bool spotify_volume(Spotify *spotify, const Playback *playback, unsigned percent) {
    char url[1024];

    if (!player_volume_url(playback, percent, url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Volume control is unavailable or outside 0-100%%.");
        return false;
    }

    return player_put(spotify, url, NULL);
}
