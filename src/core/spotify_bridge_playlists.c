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
extern int spotify_bridge_playlist_create(const char *name, const char *description, unsigned timeout_ms,
                                          char **json_out, char *error_out, size_t error_capacity);
extern int spotify_bridge_playlist_add_first(const char *playlist_id, const char *track_uri,
                                             unsigned timeout_ms, char **json_out, char *error_out,
                                             size_t error_capacity);
extern int spotify_bridge_playlist_remove_at(const char *playlist_id, const char *track_uri,
                                             unsigned position, unsigned timeout_ms, char **json_out,
                                             char *error_out, size_t error_capacity);
extern int spotify_bridge_rootlist_add_first(const char *playlist_uri, unsigned timeout_ms, char **json_out,
                                             char *error_out, size_t error_capacity);
extern unsigned spotify_bridge_playlist_covers_generation(void);
extern int spotify_bridge_playlist_covers_pending(void);
extern int spotify_bridge_playlist_cached_cover(const char *playlist_id, char *out, size_t capacity);
extern void spotify_bridge_free_string(char *ptr);
#endif

unsigned bridge_playlist_covers_generation(void) {
#ifdef HAVE_SPOTIFY_BRIDGE
    return spotify_bridge_playlist_covers_generation();
#else
    return 0;
#endif
}

bool bridge_playlist_covers_pending(void) {
#ifdef HAVE_SPOTIFY_BRIDGE
    return spotify_bridge_playlist_covers_pending() != 0;
#else
    return false;
#endif
}

bool bridge_playlist_cached_cover(const char *playlist_id, char artwork[ARTWORK_URL_CAPACITY]) {
    if (!artwork) {
        return false;
    }

    artwork[0] = 0;

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!playlist_id || !spotify_id_valid(playlist_id)) {
        return false;
    }

    char cover[ARTWORK_URL_CAPACITY] = {0};

    if (!spotify_bridge_playlist_cached_cover(playlist_id, cover, sizeof(cover)) ||
        !artwork_url_valid(cover)) {
        return false;
    }

    copy_utf8(artwork, ARTWORK_URL_CAPACITY, cover);
    return artwork[0] != 0;
#else
    (void)playlist_id;
    return false;
#endif
}

bool bridge_apply_playlist_cover(CatalogItem *item, const char *image) {
    if (!item || item->kind != ITEM_PLAYLIST || item->artwork[0] || !image ||
        !artwork_url_valid(image)) {
        return false;
    }

    copy_utf8(item->artwork, sizeof(item->artwork), image);
    return item->artwork[0] != 0;
}

unsigned bridge_refresh_playlist_covers(CatalogItem *items, unsigned count) {
    unsigned changed = 0;

    for (unsigned i = 0; items && i < count; ++i) {
        if (items[i].kind != ITEM_PLAYLIST || items[i].artwork[0]) {
            continue;
        }

        char cover[ARTWORK_URL_CAPACITY] = {0};

        if (bridge_playlist_cached_cover(items[i].id, cover) &&
            bridge_apply_playlist_cover(&items[i], cover)) {
            ++changed;
        }
    }

    return changed;
}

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

static unsigned parse_rootlist(const char *json, CatalogItem *out, unsigned limit, char *account,
                               size_t account_capacity) {
    if (account && account_capacity) {
        account[0] = 0;
    }

    if (!json || !out || !limit) {
        return 0;
    }

    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);

    if (!doc) {
        return 0;
    }

    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *playlists = yyjson_obj_get(root, "playlists");
    unsigned count = 0;
    size_t index;
    size_t max;
    yyjson_val *entry;

    if (account && account_capacity) {
        copy_utf8(account, account_capacity, json_str(root, "user"));
    }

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

unsigned bridge_parse_rootlist(const char *json, CatalogItem *out, unsigned limit) {
    return parse_rootlist(json, out, limit, NULL, 0);
}

unsigned bridge_parse_rootlist_account(const char *json, CatalogItem *out, unsigned limit, char *account,
                                       size_t account_capacity) {
    return parse_rootlist(json, out, limit, account, account_capacity);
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

    yyjson_val *entries = yyjson_obj_get(root, "items");

    if (yyjson_is_arr(entries)) {
        size_t index;
        size_t max;
        yyjson_val *entry;

        yyjson_arr_foreach(entries, index, max, entry) {
            if (out->item_count >= TRACKS_PAGE_SIZE) {
                break;
            }

            unsigned slot = out->item_count++;
            copy_utf8(out->item_uris[slot], sizeof(out->item_uris[slot]), json_str(entry, "uri"));

            yyjson_val *stamp = yyjson_obj_get(entry, "timestamp_ms");

            if (yyjson_is_sint(stamp)) {
                out->item_timestamps_ms[slot] = (long long)yyjson_get_sint(stamp);
            } else if (yyjson_is_uint(stamp)) {
                out->item_timestamps_ms[slot] = (long long)yyjson_get_uint(stamp);
            }
        }
    }

    yyjson_doc_free(doc);

    // NOTE: Songs use the same shape as bridge_tracks, so its parser reads them.
    out->count = bridge_parse_tracks(json, out->items, TRACKS_PAGE_SIZE);

    if (out->scanned > TRACKS_PAGE_SIZE) {
        out->scanned = TRACKS_PAGE_SIZE;
    }

    return true;
}

static unsigned fetch_rootlist(CatalogItem *out, unsigned limit, char *account, size_t account_capacity,
                               unsigned timeout_ms, char *error, size_t error_capacity) {
    if (account && account_capacity) {
        account[0] = 0;
    }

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

    unsigned count = bridge_parse_rootlist_account(json, out, limit, account, account_capacity);
    spotify_bridge_free_string(json);

    return count;
#else
    (void)account;
    (void)account_capacity;
    (void)timeout_ms;
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");

    return 0;
#endif
}

unsigned bridge_rootlist(CatalogItem *out, unsigned limit, unsigned timeout_ms, char *error,
                         size_t error_capacity) {
    return fetch_rootlist(out, limit, NULL, 0, timeout_ms, error, error_capacity);
}

unsigned bridge_rootlist_account(CatalogItem *out, unsigned limit, char *account, size_t account_capacity,
                                 unsigned timeout_ms, char *error, size_t error_capacity) {
    return fetch_rootlist(out, limit, account, account_capacity, timeout_ms, error, error_capacity);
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

bool bridge_parse_playlist_create(const char *json, char id_out[23]) {
    if (!json || !id_out) {
        return false;
    }

    id_out[0] = 0;

    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    yyjson_val *root = doc ? yyjson_doc_get_root(doc) : NULL;
    const char *id = yyjson_is_obj(root) ? json_str(root, "id") : "";

    bool ok = spotify_id_valid(id);

    if (ok) {
        snprintf(id_out, 23, "%s", id);
    }

    yyjson_doc_free(doc);
    return ok;
}

static bool track_uri_valid(const char *uri) {
    static const char prefix[] = "spotify:track:";

    return uri && !strncmp(uri, prefix, sizeof(prefix) - 1) && spotify_id_valid(uri + sizeof(prefix) - 1);
}

static bool playlist_uri_valid(const char *uri) {
    static const char prefix[] = "spotify:playlist:";

    return uri && !strncmp(uri, prefix, sizeof(prefix) - 1) && spotify_id_valid(uri + sizeof(prefix) - 1);
}

#ifdef HAVE_SPOTIFY_BRIDGE
static void bridge_free_json(char *json) {
    spotify_bridge_free_string(json);
}

static bool write_done(int rc, char *json, const char *reason, const char *fallback, char *error,
                       size_t error_capacity) {
    if (rc != 0 || !json) {
        if (json) {
            bridge_free_json(json);
        }

        set_error(error, error_capacity, reason[0] ? reason : fallback);
        return false;
    }

    bridge_free_json(json);
    return true;
}
#endif

bool bridge_playlist_create(const char *name, const char *description, unsigned timeout_ms, char id_out[23],
                            char *error, size_t error_capacity) {
    if (id_out) {
        id_out[0] = 0;
    }

    if (!name || !name[0] || !id_out) {
        set_error(error, error_capacity, "Invalid Spotify playlist request.");
        return false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return false;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc = spotify_bridge_playlist_create(name, description ? description : "", timeout_ms, &json, reason,
                                            sizeof(reason));

    if (rc != 0 || !json) {
        return write_done(rc, json, reason, "This playlist is unavailable.", error, error_capacity);
    }

    bool ok = bridge_parse_playlist_create(json, id_out);
    spotify_bridge_free_string(json);

    if (!ok) {
        set_error(error, error_capacity, "Invalid playlist response.");
    }

    return ok;
#else
    (void)description;
    (void)timeout_ms;
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");

    return false;
#endif
}

bool bridge_playlist_add_first(const char *playlist_id, const char *track_uri, unsigned timeout_ms,
                               char *error, size_t error_capacity) {
    if (!spotify_id_valid(playlist_id) || !track_uri_valid(track_uri)) {
        set_error(error, error_capacity, "Invalid Spotify playlist request.");
        return false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return false;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc =
        spotify_bridge_playlist_add_first(playlist_id, track_uri, timeout_ms, &json, reason, sizeof(reason));

    return write_done(rc, json, reason, "This playlist is unavailable.", error, error_capacity);
#else
    (void)timeout_ms;
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");

    return false;
#endif
}

bool bridge_playlist_remove_at(const char *playlist_id, const char *track_uri, unsigned position,
                               unsigned timeout_ms, char *error, size_t error_capacity) {
    if (!spotify_id_valid(playlist_id) || !track_uri_valid(track_uri)) {
        set_error(error, error_capacity, "Invalid Spotify playlist request.");
        return false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return false;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc = spotify_bridge_playlist_remove_at(playlist_id, track_uri, position, timeout_ms, &json, reason,
                                               sizeof(reason));

    return write_done(rc, json, reason, "This playlist is unavailable.", error, error_capacity);
#else
    (void)position;
    (void)timeout_ms;
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");

    return false;
#endif
}

bool bridge_rootlist_add_first(const char *playlist_uri, unsigned timeout_ms, char *error,
                               size_t error_capacity) {
    if (!playlist_uri_valid(playlist_uri)) {
        set_error(error, error_capacity, "Invalid Spotify playlist request.");
        return false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return false;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc = spotify_bridge_rootlist_add_first(playlist_uri, timeout_ms, &json, reason, sizeof(reason));

    return write_done(rc, json, reason, "This playlist is unavailable.", error, error_capacity);
#else
    (void)timeout_ms;
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");

    return false;
#endif
}
