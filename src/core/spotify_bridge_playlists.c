#include "spotify_bridge.h"

#include "core.h"
#include "yyjson.h"

#include <stdio.h>
#include <string.h>

// NOTE: The user's playlists and playlist songs through the bridge's spclient session. Callers pick
// between this and the Web API in playlist_source.c; nothing here knows about the Web API.

#ifdef HAVE_SPOTIFY_BRIDGE
extern int spotify_bridge_rootlist(unsigned timeout_ms, char **json_out, char *error_out,
                                   size_t error_capacity);
extern int spotify_bridge_playlist(const char *playlist_id, unsigned from, unsigned length, int resolve,
                                   unsigned timeout_ms, char **json_out, char *error_out,
                                   size_t error_capacity);
extern void spotify_bridge_free_string(char *ptr);
#endif

static void set_error(char *error, size_t capacity, const char *text) {
    if (error && capacity) {
        copy_utf8(error, capacity, text);
    }
}

static const char *json_str(yyjson_val *object, const char *key) {
    const char *value = yyjson_get_str(yyjson_obj_get(object, key));

    return value ? value : "";
}

static unsigned json_count(yyjson_val *object, const char *key) {
    yyjson_val *value = yyjson_obj_get(object, key);

    if (!yyjson_is_uint(value) || yyjson_get_uint(value) > UINT32_MAX) {
        return 0;
    }

    return (unsigned)yyjson_get_uint(value);
}

unsigned bridge_parse_rootlist(const char *json, CatalogItem *out, unsigned limit) {
    if (!json || !out || !limit) {
        return 0;
    }

    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    yyjson_val *playlists = yyjson_obj_get(yyjson_doc_get_root(doc), "playlists");
    unsigned count = 0;
    size_t index;
    size_t max;
    yyjson_val *entry;

    yyjson_arr_foreach(playlists, index, max, entry) {
        if (count >= limit) {
            break;
        }

        const char *id = json_str(entry, "id");
        const char *name = json_str(entry, "name");

        if (!spotify_id_valid(id) || !name[0]) {
            continue;
        }

        CatalogItem *item = &out[count++];
        *item = (CatalogItem){.kind = ITEM_PLAYLIST, .playable = true};
        snprintf(item->id, sizeof(item->id), "%s", id);
        copy_utf8(item->title, sizeof(item->title), name);
        copy_utf8(item->detail, sizeof(item->detail), json_str(entry, "owner_name"));
        copy_utf8(item->owner_id, sizeof(item->owner_id), json_str(entry, "owner_id"));
        item->public_playlist = yyjson_is_true(yyjson_obj_get(entry, "public"));

        const char *image = json_str(entry, "image");

        if (artwork_url_valid(image)) {
            copy_utf8(item->artwork, sizeof(item->artwork), image);
        }
    }

    yyjson_doc_free(doc);
    return count;
}

bool bridge_parse_playlist_page(const char *json, BridgePlaylistPage *out) {
    if (!json || !out) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    yyjson_val *root = yyjson_doc_get_root(doc);

    if (!yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        return false;
    }

    memset(out, 0, sizeof(*out));
    copy_utf8(out->revision, sizeof(out->revision), json_str(root, "revision"));
    copy_utf8(out->name, sizeof(out->name), json_str(root, "name"));
    copy_utf8(out->owner_id, sizeof(out->owner_id), json_str(root, "owner_id"));

    const char *image = json_str(root, "image");

    if (artwork_url_valid(image)) {
        copy_utf8(out->artwork, sizeof(out->artwork), image);
    }

    out->total = json_count(root, "total");
    out->scanned = json_count(root, "scanned");
    out->track_ids = json_count(root, "track_ids");
    yyjson_doc_free(doc);

    // NOTE: Songs use the same shape as bridge_tracks, so its parser reads them.
    out->count = bridge_parse_tracks(json, out->items, TRACKS_PAGE_SIZE);

    if (out->scanned > TRACKS_PAGE_SIZE) {
        out->scanned = TRACKS_PAGE_SIZE;
    }

    return true;
}

unsigned bridge_rootlist(CatalogItem *out, unsigned limit, unsigned timeout_ms, char *error,
                         size_t error_capacity) {
    if (!out || !limit) {
        set_error(error, error_capacity, "Invalid Spotify playlists request.");
        return 0;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return 0;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc = spotify_bridge_rootlist(timeout_ms, &json, reason, sizeof(reason));

    if (rc != 0 || !json) {
        if (json) {
            spotify_bridge_free_string(json);
        }

        set_error(error, error_capacity, reason[0] ? reason : "Spotify playlists are unavailable.");
        return 0;
    }

    unsigned count = bridge_parse_rootlist(json, out, limit);
    spotify_bridge_free_string(json);

    return count;
#else
    (void)timeout_ms;
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");

    return 0;
#endif
}

bool bridge_playlist_page(const char *playlist_id, unsigned from, unsigned length, bool resolve,
                          unsigned timeout_ms, BridgePlaylistPage *out, char *error, size_t error_capacity) {
    if (!out || !spotify_id_valid(playlist_id) || !length) {
        set_error(error, error_capacity, "Invalid Spotify playlist request.");
        return false;
    }

    if (length > TRACKS_PAGE_SIZE) {
        length = TRACKS_PAGE_SIZE;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return false;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc = spotify_bridge_playlist(playlist_id, from, length, resolve ? 1 : 0, timeout_ms, &json, reason,
                                     sizeof(reason));

    if (rc != 0 || !json) {
        if (json) {
            spotify_bridge_free_string(json);
        }

        set_error(error, error_capacity, reason[0] ? reason : "This playlist is unavailable.");
        return false;
    }

    bool ok = bridge_parse_playlist_page(json, out);
    spotify_bridge_free_string(json);

    if (!ok) {
        set_error(error, error_capacity, "Invalid playlist response.");
    }

    return ok;
#else
    (void)from;
    (void)resolve;
    (void)timeout_ms;
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");

    return false;
#endif
}
