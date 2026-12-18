#include "friends.h"

#include "browse.h"
#include "platform.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FRIENDS_SECRET_ACCOUNT "native-spotify-friends-session"
#define FRIENDS_SECRET_CAPACITY 2048

#ifdef HAVE_FRIENDS_BRIDGE
extern void friends_bridge_cleanup_legacy_dir(const char *dir);
extern void friends_bridge_set_open_url(void (*callback)(const char *url));
extern void friends_bridge_set_notify(void (*callback)(void));
extern int friends_bridge_has_update(void);
extern int friends_bridge_is_connected(void);
extern int friends_bridge_connect_stored(const char *creds_json, char *error_out, size_t error_capacity);
extern int friends_bridge_login(char **creds_out, char *error_out, size_t error_capacity);
extern void friends_bridge_cancel_login(void);
extern int friends_bridge_fetch(char **json_out, char *error_out, size_t error_capacity);
extern int friends_bridge_unsubscribe(void);
extern int friends_bridge_logout(void);
extern void friends_bridge_free_string(char *ptr);
#endif

static void copy_json_str(yyjson_val *object, const char *key, char *out, size_t capacity) {
    out[0] = '\0';

    if (!object || !yyjson_is_obj(object)) {
        return;
    }

    yyjson_val *value = yyjson_obj_get(object, key);

    if (!value || !yyjson_is_str(value)) {
        return;
    }

    const char *text = yyjson_get_str(value);

    if (!text) {
        return;
    }

    copy_utf8(out, capacity, text);
}

static bool extract_uri_id(const char *uri, const char *prefix, char out[23]) {
    out[0] = '\0';

    if (!uri || !prefix) {
        return false;
    }

    size_t prefix_len = strlen(prefix);

    if (strncmp(uri, prefix, prefix_len) != 0) {
        return false;
    }

    const char *id = uri + prefix_len;

    if (!spotify_id_valid(id)) {
        return false;
    }

    memcpy(out, id, 22);
    out[22] = '\0';
    return true;
}

static void parse_context_uri(const char *uri, ItemKind *kind_out, char id_out[23]) {
    *kind_out = ITEM_TRACK;
    id_out[0] = '\0';

    if (extract_uri_id(uri, "spotify:playlist:", id_out)) {
        *kind_out = ITEM_PLAYLIST;
        return;
    }

    if (extract_uri_id(uri, "spotify:album:", id_out)) {
        *kind_out = ITEM_ALBUM;
        return;
    }

    if (extract_uri_id(uri, "spotify:artist:", id_out)) {
        *kind_out = ITEM_ARTIST;
    }
}

static int compare_friends_desc(const void *left, const void *right) {
    const FriendActivity *a = (const FriendActivity *)left;
    const FriendActivity *b = (const FriendActivity *)right;

    if (a->is_playing != b->is_playing) {
        return a->is_playing ? -1 : 1;
    }

    if (a->timestamp_ms < b->timestamp_ms) {
        return 1;
    }

    if (a->timestamp_ms > b->timestamp_ms) {
        return -1;
    }

    return strcmp(a->user_name, b->user_name);
}

bool friends_parse(const char *json, size_t size, Friends *out) {
    if (!json || !size || !out) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(json, size, 0);

    if (!doc) {
        return false;
    }

    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *array = root && yyjson_is_obj(root) ? yyjson_obj_get(root, "friends") : NULL;

    if (!array || !yyjson_is_arr(array)) {
        yyjson_doc_free(doc);
        return false;
    }

    Friends *parsed = calloc(1, sizeof(*parsed));

    if (!parsed) {
        yyjson_doc_free(doc);
        return false;
    }

    parsed->state = FRIENDS_READY;
    parsed->connected = true;

    size_t index = 0;
    size_t max = 0;
    yyjson_val *entry = NULL;

    yyjson_arr_foreach(array, index, max, entry) {
        if (parsed->count >= FRIENDS_LIMIT) {
            break;
        }

        if (!entry || !yyjson_is_obj(entry)) {
            continue;
        }

        yyjson_val *user = yyjson_obj_get(entry, "user");
        yyjson_val *track = yyjson_obj_get(entry, "track");

        if (!user || !yyjson_is_obj(user) || !track || !yyjson_is_obj(track)) {
            continue;
        }

        FriendActivity item = {0};

        yyjson_val *timestamp = yyjson_obj_get(entry, "timestamp");

        if (timestamp && yyjson_is_uint(timestamp)) {
            item.timestamp_ms = yyjson_get_uint(timestamp);
        } else if (timestamp && yyjson_is_sint(timestamp)) {
            int64_t signed_ts = yyjson_get_sint(timestamp);

            if (signed_ts > 0) {
                item.timestamp_ms = (uint64_t)signed_ts;
            }
        }

        yyjson_val *playing = yyjson_obj_get(entry, "isPlaying");

        if (playing && yyjson_is_bool(playing)) {
            item.is_playing = yyjson_get_bool(playing);
        }

        copy_json_str(user, "name", item.user_name, sizeof(item.user_name));
        copy_json_str(user, "uri", item.user_uri, sizeof(item.user_uri));
        copy_json_str(user, "imageUrl", item.user_image, sizeof(item.user_image));

        copy_json_str(track, "name", item.track_name, sizeof(item.track_name));
        copy_json_str(track, "imageUrl", item.track_image, sizeof(item.track_image));

        char track_uri[128] = {0};
        copy_json_str(track, "uri", track_uri, sizeof(track_uri));
        extract_uri_id(track_uri, "spotify:track:", item.track_id);

        yyjson_val *artist = yyjson_obj_get(track, "artist");
        copy_json_str(artist, "name", item.artist_name, sizeof(item.artist_name));
        copy_json_str(artist, "id", item.artist_id, sizeof(item.artist_id));

        if (!spotify_id_valid(item.artist_id)) {
            char artist_uri[128] = {0};
            copy_json_str(artist, "uri", artist_uri, sizeof(artist_uri));
            extract_uri_id(artist_uri, "spotify:artist:", item.artist_id);
        }

        yyjson_val *album = yyjson_obj_get(track, "album");
        copy_json_str(album, "name", item.album_name, sizeof(item.album_name));
        copy_json_str(album, "id", item.album_id, sizeof(item.album_id));

        if (!spotify_id_valid(item.album_id)) {
            char album_uri[128] = {0};
            copy_json_str(album, "uri", album_uri, sizeof(album_uri));
            extract_uri_id(album_uri, "spotify:album:", item.album_id);
        }

        yyjson_val *context = yyjson_obj_get(track, "context");
        copy_json_str(context, "name", item.context_name, sizeof(item.context_name));
        copy_json_str(context, "uri", item.context_uri, sizeof(item.context_uri));
        parse_context_uri(item.context_uri, &item.context_kind, item.context_id);

        if (!spotify_id_valid(item.context_id) && spotify_id_valid(item.album_id)) {
            item.context_kind = ITEM_ALBUM;
            memcpy(item.context_id, item.album_id, sizeof(item.context_id));

            if (!item.context_name[0]) {
                copy_utf8(item.context_name, sizeof(item.context_name), item.album_name);
            }
        }

        if (!item.user_name[0] && !item.track_name[0]) {
            continue;
        }

        parsed->items[parsed->count++] = item;
    }

    yyjson_doc_free(doc);

    if (parsed->count > 1) {
        qsort(parsed->items, parsed->count, sizeof(parsed->items[0]), compare_friends_desc);
    }

    parsed->revision = out->revision + 1;
    *out = *parsed;
    free(parsed);
    return true;
}

void friends_format_age(uint64_t timestamp_ms, uint64_t now_ms, char *out, size_t capacity) {
    if (!out || capacity == 0) {
        return;
    }

    out[0] = '\0';

    if (!timestamp_ms || now_ms <= timestamp_ms) {
        snprintf(out, capacity, "Now");
        return;
    }

    uint64_t diff_seconds = (now_ms - timestamp_ms) / 1000u;

    if (diff_seconds < 90u) {
        snprintf(out, capacity, "Now");
        return;
    }

    uint64_t minutes = diff_seconds / 60u;

    if (minutes < 60u) {
        snprintf(out, capacity, "%llu min", (unsigned long long)minutes);
        return;
    }

    uint64_t hours = minutes / 60u;

    if (hours < 24u) {
        snprintf(out, capacity, "%llu hr", (unsigned long long)hours);
        return;
    }

    uint64_t days = hours / 24u;

    if (days < 7u) {
        snprintf(out, capacity, "%llu d", (unsigned long long)days);
        return;
    }

    uint64_t weeks = days / 7u;
    snprintf(out, capacity, "%llu w", (unsigned long long)weeks);
}

bool friends_track_item(const FriendActivity *entry, CatalogItem *out) {
    if (!entry || !out || !spotify_id_valid(entry->track_id)) {
        return false;
    }

    *out = (CatalogItem){0};
    out->kind = ITEM_TRACK;
    out->playable = true;
    copy_utf8(out->id, sizeof(out->id), entry->track_id);
    copy_utf8(out->title, sizeof(out->title), entry->track_name);
    copy_utf8(out->detail, sizeof(out->detail), entry->artist_name);
    copy_utf8(out->album_title, sizeof(out->album_title), entry->album_name);
    copy_utf8(out->album_id, sizeof(out->album_id), entry->album_id);
    copy_utf8(out->artist_id, sizeof(out->artist_id), entry->artist_id);
    copy_utf8(out->artwork, sizeof(out->artwork), entry->track_image);
    return true;
}

bool friends_artist_item(const FriendActivity *entry, CatalogItem *out) {
    if (!entry || !out || !spotify_id_valid(entry->artist_id)) {
        return false;
    }

    *out = (CatalogItem){0};
    out->kind = ITEM_ARTIST;
    copy_utf8(out->id, sizeof(out->id), entry->artist_id);
    copy_utf8(out->title, sizeof(out->title), entry->artist_name);
    copy_utf8(out->artwork, sizeof(out->artwork), entry->track_image);
    return true;
}

bool friends_album_item(const FriendActivity *entry, CatalogItem *out) {
    if (!entry || !out || !spotify_id_valid(entry->album_id)) {
        return false;
    }

    *out = (CatalogItem){0};
    out->kind = ITEM_ALBUM;
    copy_utf8(out->id, sizeof(out->id), entry->album_id);
    copy_utf8(out->title, sizeof(out->title), entry->album_name);
    copy_utf8(out->detail, sizeof(out->detail), entry->artist_name);
    copy_utf8(out->artist_id, sizeof(out->artist_id), entry->artist_id);
    copy_utf8(out->artwork, sizeof(out->artwork), entry->track_image);
    return true;
}

bool friends_context_item(const FriendActivity *entry, CatalogItem *out) {
    if (!entry || !out || !spotify_id_valid(entry->context_id)) {
        return false;
    }

    if (entry->context_kind != ITEM_ALBUM && entry->context_kind != ITEM_PLAYLIST &&
        entry->context_kind != ITEM_ARTIST) {
        return false;
    }

    *out = (CatalogItem){0};
    out->kind = entry->context_kind;
    copy_utf8(out->id, sizeof(out->id), entry->context_id);
    copy_utf8(out->title, sizeof(out->title),
              entry->context_name[0] ? entry->context_name : entry->album_name);
    copy_utf8(out->artwork, sizeof(out->artwork), entry->track_image);
    return true;
}

bool friends_profile_id(const FriendActivity *entry, char *out, size_t capacity) {
    if (!entry || !out || capacity == 0) {
        return false;
    }

    out[0] = '\0';

    const char *prefix = "spotify:user:";
    size_t prefix_len = strlen(prefix);

    if (strncmp(entry->user_uri, prefix, prefix_len) != 0) {
        return false;
    }

    const char *id = entry->user_uri + prefix_len;

    if (!browse_user_id_valid(id)) {
        return false;
    }

    copy_utf8(out, capacity, id);
    return true;
}

bool friends_available(void) {
#ifdef HAVE_FRIENDS_BRIDGE
    return true;
#else
    return false;
#endif
}

#ifdef HAVE_FRIENDS_BRIDGE
static void friends_open_url_cb(const char *url) {
    if (url && url[0]) {
        (void)platform_open_url(url);
    }
}
#endif

void friends_init(const char *cache_dir) {
#ifdef HAVE_FRIENDS_BRIDGE
    friends_bridge_set_open_url(friends_open_url_cb);

    if (cache_dir && cache_dir[0]) {
        friends_bridge_cleanup_legacy_dir(cache_dir);
    }
#else
    (void)cache_dir;
#endif
}

void friends_set_notify(void (*callback)(void)) {
#ifdef HAVE_FRIENDS_BRIDGE
    friends_bridge_set_notify(callback);
#else
    (void)callback;
#endif
}

bool friends_has_update(void) {
#ifdef HAVE_FRIENDS_BRIDGE
    return friends_bridge_has_update() != 0;
#else
    return false;
#endif
}

bool friends_has_session(void) {
#ifdef HAVE_FRIENDS_BRIDGE
    if (friends_bridge_is_connected() != 0) {
        return true;
    }

    char probe[FRIENDS_SECRET_CAPACITY];
    bool ok = platform_secret_load(FRIENDS_SECRET_ACCOUNT, probe, sizeof(probe)) && probe[0] != '\0';
    platform_wipe(probe, sizeof(probe));
    return ok;
#else
    return false;
#endif
}

bool friends_login(char *error, size_t error_capacity, bool *cancelled) {
    if (cancelled) {
        *cancelled = false;
    }

#ifdef HAVE_FRIENDS_BRIDGE
    if (error && error_capacity > 0) {
        error[0] = '\0';
    }

    char *creds = NULL;
    int rc = friends_bridge_login(&creds, error, error_capacity);

    if (rc != 0) {
        if (creds) {
            friends_bridge_free_string(creds);
        }

        if (rc == -2 && cancelled) {
            *cancelled = true;
        }

        return false;
    }

    if (creds) {
        (void)platform_secret_save(FRIENDS_SECRET_ACCOUNT, creds);
        platform_wipe(creds, strlen(creds));
        friends_bridge_free_string(creds);
    }

    return true;
#else
    if (error && error_capacity > 0) {
        snprintf(error, error_capacity, "Listening Activity bridge is not enabled in this build.");
    }

    return false;
#endif
}

void friends_cancel_login(void) {
#ifdef HAVE_FRIENDS_BRIDGE
    friends_bridge_cancel_login();
#endif
}

bool friends_fetch(Friends *out, bool *needs_login) {
    if (needs_login) {
        *needs_login = false;
    }

    if (!out) {
        return false;
    }

#ifdef HAVE_FRIENDS_BRIDGE
    char error[160] = {0};

    if (friends_bridge_is_connected() == 0) {
        char stored[FRIENDS_SECRET_CAPACITY];
        bool loaded = platform_secret_load(FRIENDS_SECRET_ACCOUNT, stored, sizeof(stored)) && stored[0];

        if (!loaded) {
            platform_wipe(stored, sizeof(stored));

            if (needs_login) {
                *needs_login = true;
            }

            out->state = FRIENDS_NEEDS_LOGIN;
            out->connected = false;
            out->revision++;
            return false;
        }

        int rc = friends_bridge_connect_stored(stored, error, sizeof(error));
        platform_wipe(stored, sizeof(stored));

        if (rc != 0) {
            if (needs_login) {
                *needs_login = true;
            }

            out->state = FRIENDS_NEEDS_LOGIN;
            out->connected = false;
            copy_utf8(out->error, sizeof(out->error), error);
            out->revision++;
            return false;
        }
    }

    char *json = NULL;
    int status = friends_bridge_fetch(&json, error, sizeof(error));

    if (status == -2) {
        if (needs_login) {
            *needs_login = true;
        }

        out->state = FRIENDS_NEEDS_LOGIN;
        out->connected = false;
        copy_utf8(out->error, sizeof(out->error), error);
        out->revision++;
        return false;
    }

    if (status != 0 || !json) {
        if (json) {
            friends_bridge_free_string(json);
        }

        out->state = FRIENDS_ERROR;
        copy_utf8(out->error, sizeof(out->error),
                  error[0] ? error : "Could not load Listening Activity.");
        out->revision++;
        return false;
    }

    bool parsed = friends_parse(json, strlen(json), out);
    friends_bridge_free_string(json);

    if (!parsed) {
        out->state = FRIENDS_ERROR;
        snprintf(out->error, sizeof(out->error), "Unexpected Listening Activity response.");
        out->revision++;
        return false;
    }

    return true;
#else
    out->state = FRIENDS_ERROR;
    snprintf(out->error, sizeof(out->error), "Listening Activity bridge is not enabled in this build.");
    out->revision++;
    return false;
#endif
}

void friends_unsubscribe(void) {
#ifdef HAVE_FRIENDS_BRIDGE
    (void)friends_bridge_unsubscribe();
#endif
}

void friends_logout(void) {
#ifdef HAVE_FRIENDS_BRIDGE
    (void)friends_bridge_logout();
    (void)platform_secret_delete(FRIENDS_SECRET_ACCOUNT);
#endif
}
