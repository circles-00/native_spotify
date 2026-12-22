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
extern unsigned spotify_bridge_playlist_covers_generation(void);
extern int spotify_bridge_playlist_covers_pending(void);
extern int spotify_bridge_playlist_cached_cover(const char *playlist_id, char *out, size_t capacity);
extern void spotify_bridge_free_string(char *ptr);
extern int spotify_bridge_playlist_create(const char *name, const char *description, char *id_out,
                                          size_t id_capacity, char *error_out, size_t error_capacity);
extern int spotify_bridge_playlist_add(const char *playlist_id, const char *track_ids, char *error_out,
                                       size_t error_capacity);
extern int spotify_bridge_playlist_remove(const char *playlist_id, const char *track_ids, char *error_out,
                                          size_t error_capacity);
extern int spotify_bridge_playlist_replace(const char *playlist_id, const char *track_ids, char *error_out,
                                           size_t error_capacity);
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

static bool track_id_list(const char ids[][23], unsigned count, char *out, size_t capacity) {
    size_t used = 0;

    if (!out || !capacity) {
        return false;
    }

    out[0] = 0;

    if (!count) {
        return true;
    }

    for (unsigned i = 0; i < count; ++i) {
        if (!spotify_id_valid(ids[i])) {
            continue;
        }

        int written = snprintf(out + used, capacity - used, "%s\n", ids[i]);

        if (written < 0 || (size_t)written >= capacity - used) {
            return false;
        }

        used += (size_t)written;
    }

    return used > 0;
}

typedef int (*BridgePlaylistWrite)(const char *, const char *, char *, size_t);

static bool write_playlist(const char *playlist_id, const char ids[][23], unsigned count,
                           BridgePlaylistWrite write, char *error, size_t error_capacity) {
    char list[SONG_RADIO_LIMIT * 24];

    if (!spotify_id_valid(playlist_id) || count > SONG_RADIO_LIMIT ||
        !track_id_list(ids, count, list, sizeof(list))) {
        set_error(error, error_capacity, "Invalid Spotify playlist update.");
        return false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return false;
    }

    char reason[160] = {0};
    int rc = write(playlist_id, list, reason, sizeof(reason));

    if (rc != 0) {
        set_error(error, error_capacity, reason[0] ? reason : "Spotify could not update the playlist.");
        return false;
    }

    return true;
#else
    (void)write;
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");
    return false;
#endif
}

bool bridge_playlist_add(const char *playlist_id, const char ids[][23], unsigned count, char *error,
                         size_t error_capacity) {
#ifdef HAVE_SPOTIFY_BRIDGE
    return write_playlist(playlist_id, ids, count, spotify_bridge_playlist_add, error, error_capacity);
#else
    return write_playlist(playlist_id, ids, count, NULL, error, error_capacity);
#endif
}

bool bridge_playlist_remove(const char *playlist_id, const char ids[][23], unsigned count, char *error,
                            size_t error_capacity) {
#ifdef HAVE_SPOTIFY_BRIDGE
    return write_playlist(playlist_id, ids, count, spotify_bridge_playlist_remove, error, error_capacity);
#else
    return write_playlist(playlist_id, ids, count, NULL, error, error_capacity);
#endif
}

bool bridge_playlist_replace(const char *playlist_id, const char ids[][23], unsigned count, char *error,
                             size_t error_capacity) {
#ifdef HAVE_SPOTIFY_BRIDGE
    return write_playlist(playlist_id, ids, count, spotify_bridge_playlist_replace, error, error_capacity);
#else
    return write_playlist(playlist_id, ids, count, NULL, error, error_capacity);
#endif
}

bool bridge_playlist_create(const char *name, const char *description, char id[23], char *error,
                            size_t error_capacity) {
    if (!id) {
        set_error(error, error_capacity, "Invalid Spotify playlist request.");
        return false;
    }

    id[0] = 0;

    if (!name || !name[0]) {
        set_error(error, error_capacity, "Invalid Spotify playlist name.");
        return false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return false;
    }

    char created[23] = {0};
    char reason[160] = {0};
    int rc = spotify_bridge_playlist_create(name, description ? description : "", created, sizeof(created),
                                            reason, sizeof(reason));

    if (rc != 0 || !spotify_id_valid(created)) {
        set_error(error, error_capacity, reason[0] ? reason : "Spotify could not create the playlist.");
        return false;
    }

    snprintf(id, 23, "%s", created);
    return true;
#else
    (void)description;
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");
    return false;
#endif
}
