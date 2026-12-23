#include "api_internal.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *finish_playlist_body(yyjson_mut_doc *doc) {
    char *body = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);

    return body;
}

static bool playlist_items_request(Spotify *spotify, const char *method, const char *playlist_id,
                                   const char *body, const char *legacy_body) {
    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s/items", playlist_id);
    HttpResponse response = {0};
    bool ok = api_request(spotify, method, url, body, false, &response);

    if (!ok && (spotify->last_status == 404 || spotify->last_status == 405)) {
        api_response_free(&response);
        snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s/tracks", playlist_id);
        ok = api_request(spotify, method, url, legacy_body ? legacy_body : body, false, &response);
    }

    api_response_free(&response);

    return ok;
}

bool spotify_create_playlist(Spotify *spotify, const char *user_id, const char *name,
                             const char track_ids[][23], unsigned count, char created_id[23]) {
    if (created_id) {
        created_id[0] = 0;
    }

    if (!name || !name[0] || !track_ids || !count || count > SONG_RADIO_LIMIT ||
        !spotify_ensure_token(spotify)) {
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
    char *body = finish_playlist_body(doc);

    if (!body) {
        return false;
    }

    HttpResponse response = {0};
    bool ok = api_request(spotify, "POST", "https://api.spotify.com/v1/me/playlists", body, false, &response);

    if (!ok && (spotify->last_status == 404 || spotify->last_status == 405) &&
        browse_user_id_valid(user_id)) {
        api_response_free(&response);
        char fallback_url[256];
        snprintf(fallback_url, sizeof(fallback_url), "https://api.spotify.com/v1/users/%s/playlists",
                 user_id);
        ok = api_request(spotify, "POST", fallback_url, body, false, &response);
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

    api_response_free(&response);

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
    char *add_body = finish_playlist_body(add_doc);

    if (!add_body) {
        return false;
    }

    bool added = playlist_items_request(spotify, "POST", playlist_id, add_body, NULL);
    free(add_body);

    if (!added && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message), "Reconnect Spotify to allow saving playlists.");
    }

    return added;
}

bool spotify_create_user_playlist(Spotify *spotify, const char *user_id, const char *name,
                                  const char *track_id, char created_id[23]) {
    if (created_id) {
        created_id[0] = 0;
    }

    if (!name || !name[0] || !spotify_ensure_token(spotify)) {
        snprintf(spotify->message, sizeof(spotify->message), "Cannot create playlist right now.");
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
    yyjson_mut_obj_add_str(doc, root, "description", "");
    char *body = finish_playlist_body(doc);

    if (!body) {
        return false;
    }

    HttpResponse response = {0};
    bool ok = api_request(spotify, "POST", "https://api.spotify.com/v1/me/playlists", body, false, &response);

    if (!ok && (spotify->last_status == 404 || spotify->last_status == 405) &&
        browse_user_id_valid(user_id)) {
        api_response_free(&response);
        char fallback_url[256];
        snprintf(fallback_url, sizeof(fallback_url), "https://api.spotify.com/v1/users/%s/playlists",
                 user_id);
        ok = api_request(spotify, "POST", fallback_url, body, false, &response);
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

    api_response_free(&response);

    if (!ok || !playlist_id[0]) {
        if (spotify->last_status == 403) {
            snprintf(spotify->message, sizeof(spotify->message),
                     "Reconnect Spotify to allow creating playlists.");
        }

        return false;
    }

    if (created_id) {
        snprintf(created_id, 23, "%s", playlist_id);
    }

    if (track_id && spotify_id_valid(track_id)) {
        return spotify_add_playlist_track(spotify, playlist_id, track_id);
    }

    return true;
}

bool spotify_update_playlist(Spotify *spotify, const char *playlist_id, const char *name, int make_public) {
    if (!spotify_id_valid(playlist_id) || ((!name || !name[0]) && make_public < 0) ||
        !spotify_ensure_token(spotify)) {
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

    char *body = finish_playlist_body(doc);

    if (!body) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s", playlist_id);
    HttpResponse response = {0};
    bool ok = api_request(spotify, "PUT", url, body, false, &response);
    free(body);
    api_response_free(&response);

    if (!ok && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Reconnect Spotify or check playlist ownership to edit.");
    }

    return ok;
}

bool spotify_unfollow_playlist(Spotify *spotify, const char *playlist_id) {
    if (!spotify_id_valid(playlist_id) || !spotify_ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s/followers", playlist_id);
    HttpResponse response = {0};
    bool ok = api_request(spotify, "DELETE", url, NULL, false, &response);
    api_response_free(&response);

    if (!ok && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message), "Reconnect Spotify to remove this playlist.");
    }

    return ok;
}

bool spotify_add_playlist_track(Spotify *spotify, const char *playlist_id, const char *track_id) {
    if (!spotify_id_valid(playlist_id) || !spotify_id_valid(track_id) || !spotify_ensure_token(spotify)) {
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
    char *body = finish_playlist_body(doc);

    if (!body) {
        return false;
    }

    bool ok = playlist_items_request(spotify, "POST", playlist_id, body, NULL);
    free(body);

    if (!ok && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message), "You can only add songs to playlists you own.");
    }

    return ok;
}

// The /items endpoint names the removed entries "items"; the legacy /tracks endpoint says "tracks".
static char *playlist_remove_body(const char *key, const char *track_id) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc) {
        return NULL;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_val *entries = yyjson_mut_arr(doc);
    yyjson_mut_val *entry = yyjson_mut_obj(doc);
    char uri[64];
    snprintf(uri, sizeof(uri), "spotify:track:%s", track_id);
    yyjson_mut_obj_add_strcpy(doc, entry, "uri", uri);
    yyjson_mut_arr_append(entries, entry);
    yyjson_mut_obj_add_val(doc, root, key, entries);

    return finish_playlist_body(doc);
}

bool spotify_remove_playlist_track(Spotify *spotify, const char *playlist_id, const char *track_id) {
    if (!spotify_id_valid(playlist_id) || !spotify_id_valid(track_id) || !spotify_ensure_token(spotify)) {
        return false;
    }

    char *body = playlist_remove_body("items", track_id);
    char *legacy_body = playlist_remove_body("tracks", track_id);

    if (!body || !legacy_body) {
        free(body);
        free(legacy_body);
        return false;
    }

    bool ok = playlist_items_request(spotify, "DELETE", playlist_id, body, legacy_body);
    free(body);
    free(legacy_body);

    if (!ok && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "You can only remove songs from playlists you own.");
    }

    return ok;
}
