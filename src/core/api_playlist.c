#include "api_internal.h"
#include "catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool spotify_create_playlist(Spotify *spotify, const char *user_id, const char *name,
                             const char track_ids[][23], unsigned count, char created_id[23]) {
    if (created_id) {
        created_id[0] = 0;
    }

    if (!name || !name[0] || !track_ids || !count || count > SONG_RADIO_LIMIT || !api_ensure_token(spotify)) {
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
    char *add_body = yyjson_mut_write(add_doc, 0, NULL);
    yyjson_mut_doc_free(add_doc);

    if (!add_body) {
        return false;
    }

    char add_url[256];
    snprintf(add_url, sizeof(add_url), "https://api.spotify.com/v1/playlists/%s/items", playlist_id);
    HttpResponse add_res = {0};
    bool added = api_request(spotify, "POST", add_url, add_body, false, &add_res);

    if (!added && (spotify->last_status == 404 || spotify->last_status == 405)) {
        api_response_free(&add_res);
        snprintf(add_url, sizeof(add_url), "https://api.spotify.com/v1/playlists/%s/tracks", playlist_id);
        added = api_request(spotify, "POST", add_url, add_body, false, &add_res);
    }

    free(add_body);
    api_response_free(&add_res);

    if (!added && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message), "Reconnect Spotify to allow saving playlists.");
    }

    return added;
}

bool spotify_update_playlist(Spotify *spotify, const char *playlist_id, const char *name, int make_public) {
    if (!spotify_id_valid(playlist_id) || ((!name || !name[0]) && make_public < 0) || !api_ensure_token(spotify)) {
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
    if (!spotify_id_valid(playlist_id) || !api_ensure_token(spotify)) {
        return false;
    }

    char url[256];
    snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s/followers", playlist_id);
    HttpResponse response = {0};
    bool ok = api_request(spotify, "DELETE", url, NULL, false, &response);
    api_response_free(&response);

    if (!ok && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Reconnect Spotify to remove this playlist.");
    }

    return ok;
}

bool spotify_add_playlist_track(Spotify *spotify, const char *playlist_id, const char *track_id) {
    if (!spotify_id_valid(playlist_id) || !spotify_id_valid(track_id) || !api_ensure_token(spotify)) {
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
    bool ok = api_request(spotify, "POST", url, body, false, &response);

    if (!ok && (spotify->last_status == 404 || spotify->last_status == 405)) {
        api_response_free(&response);
        snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s/tracks", playlist_id);
        ok = api_request(spotify, "POST", url, body, false, &response);
    }

    free(body);
    api_response_free(&response);

    if (!ok && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "You can only add songs to playlists you own.");
    }

    return ok;
}

bool spotify_remove_playlist_track(Spotify *spotify, const char *playlist_id, const char *track_id) {
    if (!spotify_id_valid(playlist_id) || !spotify_id_valid(track_id) || !api_ensure_token(spotify)) {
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
    bool ok = api_request(spotify, "DELETE", url, body, false, &response);

    if (!ok && (spotify->last_status == 404 || spotify->last_status == 405)) {
        api_response_free(&response);
        snprintf(url, sizeof(url), "https://api.spotify.com/v1/playlists/%s/tracks", playlist_id);
        ok = api_request(spotify, "DELETE", url, body, false, &response);
    }

    free(body);
    api_response_free(&response);

    if (!ok && spotify->last_status == 403) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "You can only remove songs from playlists you own.");
    }

    return ok;
}
