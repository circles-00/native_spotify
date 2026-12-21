#include "playlist_track_cache.h"

#include "core.h"
#include "platform.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CACHE_DIR "playlist_tracks"
#define CACHE_VERSION 1
// A full playlist of long titles stays well below this.
#define CACHE_FILE_LIMIT (4u * 1024u * 1024u)

static unsigned slot_of(const char *id) {
    uint32_t hash = 2166136261u;

    for (const unsigned char *cursor = (const unsigned char *)id; *cursor; ++cursor) {
        hash ^= *cursor;
        hash *= 16777619u;
    }

    return hash % PLAYLIST_TRACK_CACHE_SLOTS;
}

static bool slot_path(unsigned slot, char path[PLATFORM_PATH_CAPACITY], bool make_dir) {
    char dir[PLATFORM_PATH_CAPACITY];

    if (!platform_data_dir(dir, sizeof(dir))) {
        return false;
    }

    char folder[PLATFORM_PATH_CAPACITY];
    int length = snprintf(folder, sizeof(folder), "%s/%s", dir, CACHE_DIR);

    if (length <= 0 || length >= (int)sizeof(folder)) {
        return false;
    }

    if (make_dir && !platform_make_dir(folder)) {
        return false;
    }

    length = snprintf(path, PLATFORM_PATH_CAPACITY, "%s/%02u.json", folder, slot);
    return length > 0 && length < PLATFORM_PATH_CAPACITY;
}

static bool cache_path(const char *id, char path[PLATFORM_PATH_CAPACITY], bool make_dir) {
    return spotify_id_valid(id) && slot_path(slot_of(id), path, make_dir);
}

static void add_item(yyjson_mut_doc *doc, yyjson_mut_val *array, const CatalogItem *item) {
    yyjson_mut_val *entry = yyjson_mut_obj(doc);

    if (!entry) {
        return;
    }

    yyjson_mut_obj_add_uint(doc, entry, "kind", (unsigned)item->kind);
    yyjson_mut_obj_add_strcpy(doc, entry, "id", item->id);
    yyjson_mut_obj_add_strcpy(doc, entry, "title", item->title);
    yyjson_mut_obj_add_strcpy(doc, entry, "detail", item->detail);
    yyjson_mut_obj_add_strcpy(doc, entry, "guests", item->guest_artists);
    yyjson_mut_obj_add_strcpy(doc, entry, "artwork", item->artwork);
    yyjson_mut_obj_add_strcpy(doc, entry, "artist_id", item->artist_id);
    yyjson_mut_obj_add_strcpy(doc, entry, "album_id", item->album_id);
    yyjson_mut_obj_add_strcpy(doc, entry, "album", item->album_title);
    yyjson_mut_obj_add_strcpy(doc, entry, "isrc", item->isrc);
    yyjson_mut_obj_add_strcpy(doc, entry, "release_date", item->release_date);
    yyjson_mut_obj_add_uint(doc, entry, "duration_ms", item->duration_ms);
    yyjson_mut_obj_add_bool(doc, entry, "explicit", item->explicit_content);
    yyjson_mut_obj_add_bool(doc, entry, "playable", item->playable);
    yyjson_mut_obj_add_uint(doc, entry, "track_number", item->track_number);
    yyjson_mut_obj_add_uint(doc, entry, "disc_number", item->disc_number);
    yyjson_mut_obj_add_uint(doc, entry, "popularity", item->popularity);
    yyjson_mut_arr_append(array, entry);
}

bool playlist_track_cache_save(const char *account, const char *id, const char *snapshot, int64_t saved_at,
                               const CatalogItem *items, unsigned count) {
    char path[PLATFORM_PATH_CAPACITY];

    if (!account || !account[0] || !snapshot || !snapshot[0] || !items || !count ||
        count > PLAYLIST_TRACK_CACHE_ITEM_LIMIT || saved_at <= 0 || !cache_path(id, path, true)) {
        return false;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    yyjson_mut_val *array = root ? yyjson_mut_arr(doc) : NULL;

    if (!array) {
        yyjson_mut_doc_free(doc);
        return false;
    }

    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_uint(doc, root, "version", CACHE_VERSION);
    yyjson_mut_obj_add_strcpy(doc, root, "account", account);
    yyjson_mut_obj_add_strcpy(doc, root, "id", id);
    yyjson_mut_obj_add_strcpy(doc, root, "snapshot", snapshot);
    yyjson_mut_obj_add_int(doc, root, "saved_at", saved_at);

    for (unsigned i = 0; i < count; ++i) {
        add_item(doc, array, &items[i]);
    }

    yyjson_mut_obj_add_val(doc, root, "items", array);

    char *text = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);

    bool ok = text && platform_write_file(path, text);
    free(text);

    return ok;
}

static void copy_str(yyjson_val *entry, const char *key, char *out, size_t capacity) {
    const char *value = yyjson_get_str(yyjson_obj_get(entry, key));

    copy_utf8(out, capacity, value ? value : "");
}

static unsigned read_uint(yyjson_val *entry, const char *key, unsigned limit) {
    yyjson_val *value = yyjson_obj_get(entry, key);

    if (!yyjson_is_uint(value) || yyjson_get_uint(value) > limit) {
        return 0;
    }

    return (unsigned)yyjson_get_uint(value);
}

static bool read_item(yyjson_val *entry, CatalogItem *item) {
    const char *id = yyjson_get_str(yyjson_obj_get(entry, "id"));
    const char *title = yyjson_get_str(yyjson_obj_get(entry, "title"));
    yyjson_val *kind = yyjson_obj_get(entry, "kind");

    if (!spotify_id_valid(id) || !title || !title[0] || !yyjson_is_uint(kind) ||
        yyjson_get_uint(kind) > ITEM_ARTIST) {
        return false;
    }

    *item = (CatalogItem){.kind = (ItemKind)yyjson_get_uint(kind)};
    snprintf(item->id, sizeof(item->id), "%s", id);
    copy_utf8(item->title, sizeof(item->title), title);
    copy_str(entry, "detail", item->detail, sizeof(item->detail));
    copy_str(entry, "guests", item->guest_artists, sizeof(item->guest_artists));
    copy_str(entry, "album", item->album_title, sizeof(item->album_title));
    copy_str(entry, "release_date", item->release_date, sizeof(item->release_date));

    const char *artwork = yyjson_get_str(yyjson_obj_get(entry, "artwork"));

    if (artwork && artwork_url_valid(artwork)) {
        copy_utf8(item->artwork, sizeof(item->artwork), artwork);
    }

    const char *artist_id = yyjson_get_str(yyjson_obj_get(entry, "artist_id"));

    if (artist_id && spotify_id_valid(artist_id)) {
        snprintf(item->artist_id, sizeof(item->artist_id), "%s", artist_id);
    }

    const char *album_id = yyjson_get_str(yyjson_obj_get(entry, "album_id"));

    if (album_id && spotify_id_valid(album_id)) {
        snprintf(item->album_id, sizeof(item->album_id), "%s", album_id);
    }

    const char *isrc = yyjson_get_str(yyjson_obj_get(entry, "isrc"));

    if (isrc && strlen(isrc) < sizeof(item->isrc)) {
        copy_utf8(item->isrc, sizeof(item->isrc), isrc);
    }

    item->duration_ms = read_uint(entry, "duration_ms", UINT32_MAX);
    item->duration_known = item->duration_ms > 0;
    item->explicit_content = yyjson_is_true(yyjson_obj_get(entry, "explicit"));
    item->playable = !yyjson_is_false(yyjson_obj_get(entry, "playable"));
    item->track_number = read_uint(entry, "track_number", UINT32_MAX);
    item->disc_number = read_uint(entry, "disc_number", UINT32_MAX);
    item->popularity = (unsigned char)read_uint(entry, "popularity", 100);

    return true;
}

static bool read_header(yyjson_val *root, const char *account, const char *id, PlaylistTrackCache *out) {
    const char *stored_account = yyjson_get_str(yyjson_obj_get(root, "account"));
    const char *stored_id = yyjson_get_str(yyjson_obj_get(root, "id"));
    const char *snapshot = yyjson_get_str(yyjson_obj_get(root, "snapshot"));
    yyjson_val *saved_at = yyjson_obj_get(root, "saved_at");

    bool matches = read_uint(root, "version", UINT32_MAX) == CACHE_VERSION && stored_account &&
                   !strcmp(stored_account, account) && stored_id && !strcmp(stored_id, id);

    if (!matches || !snapshot || !snapshot[0] || strlen(snapshot) >= sizeof(out->snapshot) ||
        !yyjson_is_int(saved_at)) {
        return false;
    }

    copy_utf8(out->snapshot, sizeof(out->snapshot), snapshot);
    out->saved_at = yyjson_get_sint(saved_at);
    return out->saved_at > 0;
}

bool playlist_track_cache_load(const char *account, const char *id, PlaylistTrackCache *out) {
    char path[PLATFORM_PATH_CAPACITY];

    *out = (PlaylistTrackCache){0};

    if (!account || !account[0] || !cache_path(id, path, false) || !platform_file_exists(path)) {
        return false;
    }

    char *text = malloc(CACHE_FILE_LIMIT);

    if (!text) {
        return false;
    }

    bool ok = platform_read_file(path, text, CACHE_FILE_LIMIT);
    yyjson_doc *doc = ok ? yyjson_read(text, strlen(text), 0) : NULL;
    free(text);

    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *array = yyjson_obj_get(root, "items");
    size_t size = yyjson_arr_size(array);

    ok = read_header(root, account, id, out) && size > 0 && size <= PLAYLIST_TRACK_CACHE_ITEM_LIMIT;
    out->items = ok ? calloc(size, sizeof(*out->items)) : NULL;
    ok = ok && out->items;

    for (size_t i = 0; ok && i < size; ++i) {
        if (read_item(yyjson_arr_get(array, i), &out->items[out->count])) {
            ++out->count;
        }
    }

    yyjson_doc_free(doc);

    if (!ok || !out->count) {
        free(out->items);
        *out = (PlaylistTrackCache){0};
        return false;
    }

    return true;
}

void playlist_track_cache_forget(const char *id) {
    char path[PLATFORM_PATH_CAPACITY];

    if (cache_path(id, path, false) && platform_file_exists(path)) {
        platform_write_file(path, "{}");
    }
}

void playlist_track_cache_clear(void) {
    for (unsigned slot = 0; slot < PLAYLIST_TRACK_CACHE_SLOTS; ++slot) {
        char path[PLATFORM_PATH_CAPACITY];

        if (slot_path(slot, path, false) && platform_file_exists(path)) {
            platform_write_file(path, "{}");
        }
    }
}
