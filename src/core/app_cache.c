#include "app_content_internal.h"
#include "cache_ttl.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HOME_SUGGESTIONS_TTL_SECONDS (24u * 60u * 60u)
#define HOME_SUGGESTIONS_FILE_LIMIT (128u * 1024u)
// NOTE: Holds the whole sidebar (up to PLAYLISTS_LIMIT playlists) besides the first library pages.
#define STARTUP_CACHE_FILE_LIMIT (1024u * 1024u)

bool content_cache_path(char path[PLATFORM_PATH_CAPACITY], const char *filename) {
    char dir[PLATFORM_PATH_CAPACITY];

    if (!platform_data_dir(dir, sizeof(dir))) {
        return false;
    }

    int length = snprintf(path, PLATFORM_PATH_CAPACITY, "%s/%s", dir, filename);
    return length > 0 && length < PLATFORM_PATH_CAPACITY;
}

const char *content_json_str(yyjson_val *obj, const char *key) {
    const char *value = yyjson_get_str(yyjson_obj_get(obj, key));
    return value ? value : "";
}

static void parse_cached_items_limit(yyjson_val *array, ItemKind default_kind, CatalogItem *out,
                                     unsigned *count, unsigned limit) {
    *count = 0;

    for (size_t i = 0; i < yyjson_arr_size(array) && *count < limit; ++i) {
        yyjson_val *entry = yyjson_arr_get(array, i);
        const char *id = content_json_str(entry, "id");
        const char *title = content_json_str(entry, "title");

        if (!spotify_id_valid(id) || !title[0]) {
            continue;
        }

        yyjson_val *kind_val = yyjson_obj_get(entry, "kind");
        ItemKind kind = default_kind;

        if (yyjson_is_uint(kind_val) && yyjson_get_uint(kind_val) <= ITEM_EPISODE) {
            kind = (ItemKind)yyjson_get_uint(kind_val);
        }

        CatalogItem *item = &out[(*count)++];
        *item = (CatalogItem){.kind = kind, .playable = true};
        snprintf(item->id, sizeof(item->id), "%s", id);
        copy_utf8(item->title, sizeof(item->title), title);
        copy_utf8(item->detail, sizeof(item->detail), content_json_str(entry, "detail"));
        copy_utf8(item->owner_id, sizeof(item->owner_id), content_json_str(entry, "owner_id"));
        copy_utf8(item->album_title, sizeof(item->album_title), content_json_str(entry, "album_title"));

        const char *artwork = content_json_str(entry, "artwork");

        if (artwork_url_valid(artwork)) {
            copy_utf8(item->artwork, sizeof(item->artwork), artwork);
        }

        const char *artist_id = content_json_str(entry, "artist_id");

        if (spotify_id_valid(artist_id)) {
            snprintf(item->artist_id, sizeof(item->artist_id), "%s", artist_id);
        }

        const char *album_id = content_json_str(entry, "album_id");

        if (spotify_id_valid(album_id)) {
            snprintf(item->album_id, sizeof(item->album_id), "%s", album_id);
        }

        yyjson_val *dur = yyjson_obj_get(entry, "duration_ms");

        if (yyjson_is_uint(dur) && yyjson_get_uint(dur) <= UINT32_MAX) {
            item->duration_ms = (unsigned)yyjson_get_uint(dur);
            item->duration_known = item->duration_ms > 0;
        }

        item->explicit_content = yyjson_is_true(yyjson_obj_get(entry, "explicit"));
        item->public_playlist = yyjson_is_true(yyjson_obj_get(entry, "public"));
    }
}

static void parse_cached_items(yyjson_val *array, ItemKind kind, CatalogItem *out, unsigned *count) {
    parse_cached_items_limit(array, kind, out, count, HOME_SUGGESTION_LIMIT);
}

bool content_load_home_suggestions_cache(CatalogItem *mixes, unsigned *mix_count, CatalogItem *discover,
                                         unsigned *discover_count, CatalogItem *playlists,
                                         unsigned *playlist_count, CatalogItem *tracks, unsigned *track_count,
                                         bool *legacy_mixes) {
    *mix_count = 0;
    *discover_count = 0;
    *playlist_count = 0;
    *track_count = 0;

    char path[PLATFORM_PATH_CAPACITY];

    if (!content_cache_path(path, "home_suggestions.json")) {
        return false;
    }

    char *text = malloc(HOME_SUGGESTIONS_FILE_LIMIT);

    if (!text) {
        return false;
    }

    bool ok = false;

    if (platform_read_file(path, text, HOME_SUGGESTIONS_FILE_LIMIT)) {
        yyjson_doc *doc = yyjson_read(text, strlen(text), 0);
        yyjson_val *root = yyjson_doc_get_root(doc);
        yyjson_val *saved = yyjson_obj_get(root, "saved_at");
        time_t now = time(NULL);

        if (yyjson_is_uint(saved) && now > 0) {
            uint64_t saved_at = yyjson_get_uint(saved);
            uint64_t now_s = (uint64_t)now;

            if (now_s >= saved_at && now_s - saved_at < HOME_SUGGESTIONS_TTL_SECONDS) {
                parse_cached_items_limit(yyjson_obj_get(root, "mixes"), ITEM_TRACK, mixes, mix_count,
                                         BRIDGE_PLAYLIST_LIMIT);
                parse_cached_items_limit(yyjson_obj_get(root, "discover"), ITEM_TRACK, discover,
                                         discover_count, BRIDGE_PLAYLIST_LIMIT);
                parse_cached_items(yyjson_obj_get(root, "playlists"), ITEM_PLAYLIST, playlists,
                                   playlist_count);
                parse_cached_items(yyjson_obj_get(root, "tracks"), ITEM_TRACK, tracks, track_count);
                if (legacy_mixes) {
                    *legacy_mixes = !yyjson_obj_get(root, "mix_capacity");
                }

                ok = *playlist_count > 0 || *track_count > 0;
            }
        }

        yyjson_doc_free(doc);
    }

    free(text);
    return ok;
}

static void append_cached_items(yyjson_mut_doc *doc, yyjson_mut_val *root, const char *key,
                                const CatalogItem *items, unsigned count) {
    yyjson_mut_val *arr = yyjson_mut_arr(doc);

    if (!arr) {
        return;
    }

    for (unsigned i = 0; i < count; ++i) {
        const CatalogItem *item = &items[i];
        yyjson_mut_val *entry = yyjson_mut_obj(doc);

        if (!entry) {
            continue;
        }

        yyjson_mut_obj_add_uint(doc, entry, "kind", (unsigned)item->kind);
        yyjson_mut_obj_add_strcpy(doc, entry, "id", item->id);
        yyjson_mut_obj_add_strcpy(doc, entry, "title", item->title);
        yyjson_mut_obj_add_strcpy(doc, entry, "detail", item->detail);
        yyjson_mut_obj_add_strcpy(doc, entry, "artwork", item->artwork);
        yyjson_mut_obj_add_strcpy(doc, entry, "owner_id", item->owner_id);
        yyjson_mut_obj_add_strcpy(doc, entry, "album_id", item->album_id);
        yyjson_mut_obj_add_strcpy(doc, entry, "album_title", item->album_title);
        yyjson_mut_obj_add_strcpy(doc, entry, "artist_id", item->artist_id);
        yyjson_mut_obj_add_uint(doc, entry, "duration_ms", item->duration_ms);
        yyjson_mut_obj_add_bool(doc, entry, "explicit", item->explicit_content);
        yyjson_mut_obj_add_bool(doc, entry, "public", item->public_playlist);
        yyjson_mut_arr_append(arr, entry);
    }

    yyjson_mut_obj_add_val(doc, root, key, arr);
}

void content_save_home_suggestions_cache(const CatalogItem *mixes, unsigned mix_count,
                                         const CatalogItem *discover, unsigned discover_count,
                                         const CatalogItem *playlists, unsigned playlist_count,
                                         const CatalogItem *tracks, unsigned track_count) {
    char path[PLATFORM_PATH_CAPACITY];
    time_t now = time(NULL);

    if ((!mix_count && !discover_count && !playlist_count && !track_count) || now <= 0 ||
        !content_cache_path(path, "home_suggestions.json")) {
        return;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    if (root) {
        yyjson_mut_obj_add_uint(doc, root, "saved_at", (uint64_t)now);
        yyjson_mut_obj_add_uint(doc, root, "mix_capacity", BRIDGE_PLAYLIST_LIMIT);
        append_cached_items(doc, root, "mixes", mixes, mix_count);
        append_cached_items(doc, root, "discover", discover, discover_count);
        append_cached_items(doc, root, "playlists", playlists, playlist_count);
        append_cached_items(doc, root, "tracks", tracks, track_count);
    }

    char *text = yyjson_mut_write(doc, 0, NULL);

    if (text) {
        platform_write_file(path, text);
    }

    free(text);
    yyjson_mut_doc_free(doc);
}

typedef struct {
    ProfileInfo profile;
    unsigned saved_tracks_total;
    BrowsePage playlists;
    BrowsePage albums;
    CatalogItem recent[BROWSE_PAGE_SIZE];
    unsigned recent_count;
    CatalogItem *sidebar;
    unsigned sidebar_count;
    unsigned sidebar_total;
    int64_t library_at;
    int64_t home_at;
} StartupSnapshot;

// The whole sidebar list, only once every page of it has loaded.
static void copy_sidebar_locked(StartupSnapshot *snap) {
    const ListView *playlists = &app_state.view.playlists;
    unsigned count = playlists->count;

    if (!playlists->loaded || playlists->more || !count || !app_state.playlists) {
        return;
    }

    snap->sidebar = malloc(count * sizeof(*snap->sidebar));

    if (!snap->sidebar) {
        return;
    }

    memcpy(snap->sidebar, app_state.playlists, count * sizeof(*snap->sidebar));
    snap->sidebar_count = count;
    snap->sidebar_total = playlists->total;
    snap->library_at = app_state.library_synced_at;
}

void app_save_startup_cache(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (!content_cache_path(path, "startup_cache.json")) {
        return;
    }

    StartupSnapshot *snap = calloc(1, sizeof(*snap));

    if (!snap) {
        return;
    }

    platform_lock();
    bool authed = app_state.view.authenticated;

    if (authed) {
        snap->profile = app_state.view.profile;
        snap->saved_tracks_total = app_state.view.library[0].total;
        snap->playlists = app_state.view.library[2];
        snap->albums = app_state.view.library[1];
        snap->recent_count = app_state.view.recent_count;

        if (snap->recent_count > BROWSE_PAGE_SIZE) {
            snap->recent_count = BROWSE_PAGE_SIZE;
        }

        if (snap->recent_count) {
            memcpy(snap->recent, app_state.view.recent, snap->recent_count * sizeof(*snap->recent));
        }

        snap->home_at = app_state.home_synced_at;
        copy_sidebar_locked(snap);
    }

    platform_unlock();

    if (!authed ||
        (!snap->playlists.count && !snap->albums.count && !snap->recent_count && !snap->profile.loaded)) {
        free(snap->sidebar);
        free(snap);
        return;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    if (root) {
        if (snap->profile.loaded) {
            yyjson_mut_val *prof = yyjson_mut_obj(doc);
            yyjson_mut_obj_add_strcpy(doc, prof, "id", snap->profile.id);
            yyjson_mut_obj_add_strcpy(doc, prof, "name", snap->profile.name);
            yyjson_mut_obj_add_strcpy(doc, prof, "artwork", snap->profile.artwork);
            yyjson_mut_obj_add_val(doc, root, "profile", prof);
        }

        yyjson_mut_obj_add_uint(doc, root, "saved_tracks_total", snap->saved_tracks_total);
        yyjson_mut_obj_add_uint(doc, root, "playlists_total", snap->playlists.total);
        yyjson_mut_obj_add_uint(doc, root, "albums_total", snap->albums.total);
        append_cached_items(doc, root, "playlists", snap->playlists.items, snap->playlists.count);
        append_cached_items(doc, root, "albums", snap->albums.items, snap->albums.count);
        append_cached_items(doc, root, "recent", snap->recent, snap->recent_count);
        yyjson_mut_obj_add_int(doc, root, "home_at", snap->home_at);

        if (snap->sidebar_count) {
            yyjson_mut_obj_add_uint(doc, root, "sidebar_total", snap->sidebar_total);
            yyjson_mut_obj_add_int(doc, root, "library_at", snap->library_at);
            append_cached_items(doc, root, "sidebar", snap->sidebar, snap->sidebar_count);
        }
    }

    char *text = yyjson_mut_write(doc, 0, NULL);

    if (text) {
        platform_write_file(path, text);
    }

    free(text);
    yyjson_mut_doc_free(doc);
    free(snap->sidebar);
    free(snap);
}

static int64_t cached_time(yyjson_val *root, const char *key) {
    yyjson_val *value = yyjson_obj_get(root, key);

    return yyjson_is_int(value) ? yyjson_get_sint(value) : 0;
}

// NOTE: Files written before the sidebar was saved lack it; they show the first page and count as stale.
static void load_sidebar_locked(yyjson_val *root) {
    CatalogItem *items = calloc(PLAYLISTS_LIMIT, sizeof(*items));
    unsigned count = 0;

    if (!items) {
        return;
    }

    parse_cached_items_limit(yyjson_obj_get(root, "sidebar"), ITEM_PLAYLIST, items, &count, PLAYLISTS_LIMIT);

    if (!count) {
        free(items);
        return;
    }

    yyjson_val *total = yyjson_obj_get(root, "sidebar_total");
    ListView *playlists = &app_state.view.playlists;

    app_sort_playlists_locked(items, count);
    free(app_state.playlists);
    app_state.playlists = items;
    app_state.playlist_capacity = PLAYLISTS_LIMIT;
    playlists->count = count;
    playlists->total =
        yyjson_is_uint(total) && yyjson_get_uint(total) >= count ? (unsigned)yyjson_get_uint(total) : count;
    playlists->loaded = true;
    playlists->more = false;
    playlists->loading = false;
    playlists->next_offset = count;
    ++playlists->revision;
    app_state.library_synced_at = cached_time(root, "library_at");
}

bool app_startup_cache_fresh_locked(int64_t now) {
    const ListView *playlists = &app_state.view.playlists;
    bool sidebar = playlists->loaded && !playlists->more && playlists->count > 0;

    return sidebar && app_state.view.recent_loaded && content_cache_fresh(app_state.library_synced_at, now) &&
           content_cache_fresh(app_state.home_synced_at, now);
}

/* Call with view lock held. Hydrates profile, library, recent, and home suggestions from disk on frame 0. */
void app_load_startup_cache_locked(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (content_cache_path(path, "startup_cache.json")) {
        char *text = malloc(STARTUP_CACHE_FILE_LIMIT);

        if (text && platform_read_file(path, text, STARTUP_CACHE_FILE_LIMIT)) {
            yyjson_doc *doc = yyjson_read(text, strlen(text), 0);
            yyjson_val *root = yyjson_doc_get_root(doc);

            if (yyjson_is_obj(root)) {
                yyjson_val *prof = yyjson_obj_get(root, "profile");

                if (yyjson_is_obj(prof)) {
                    const char *name = content_json_str(prof, "name");
                    const char *id = content_json_str(prof, "id");

                    if (name[0] || id[0]) {
                        app_state.view.profile.loaded = true;
                        copy_utf8(app_state.view.profile.id, sizeof(app_state.view.profile.id), id);
                        copy_utf8(app_state.view.profile.name, sizeof(app_state.view.profile.name), name);
                        const char *art = content_json_str(prof, "artwork");

                        if (artwork_url_valid(art)) {
                            copy_utf8(app_state.view.profile.artwork, sizeof(app_state.view.profile.artwork),
                                      art);
                        }
                    }
                }

                yyjson_val *saved_total = yyjson_obj_get(root, "saved_tracks_total");

                if (yyjson_is_uint(saved_total) && yyjson_get_uint(saved_total) <= UINT32_MAX) {
                    app_state.view.library[0].total = (unsigned)yyjson_get_uint(saved_total);
                }

                BrowsePage *playlists = calloc(1, sizeof(*playlists));

                if (playlists) {
                    parse_cached_items_limit(yyjson_obj_get(root, "playlists"), ITEM_PLAYLIST,
                                             playlists->items, &playlists->count, BROWSE_PAGE_SIZE);
                    yyjson_val *ptotal = yyjson_obj_get(root, "playlists_total");
                    playlists->total = yyjson_is_uint(ptotal) && yyjson_get_uint(ptotal) >= playlists->count
                                           ? (unsigned)yyjson_get_uint(ptotal)
                                           : playlists->count;
                    playlists->limit = playlists->count;

                    if (playlists->count > 0) {
                        BrowseRequest req = {.kind = BROWSE_PLAYLISTS};
                        app_store_library(&req, playlists);
                        content_store_library_playlists_locked(playlists, 0, false);
                    }

                    free(playlists);
                }

                BrowsePage *albums = calloc(1, sizeof(*albums));

                if (albums) {
                    parse_cached_items_limit(yyjson_obj_get(root, "albums"), ITEM_ALBUM, albums->items,
                                             &albums->count, BROWSE_PAGE_SIZE);
                    yyjson_val *atotal = yyjson_obj_get(root, "albums_total");
                    albums->total = yyjson_is_uint(atotal) && yyjson_get_uint(atotal) >= albums->count
                                        ? (unsigned)yyjson_get_uint(atotal)
                                        : albums->count;
                    albums->limit = albums->count;

                    if (albums->count > 0) {
                        BrowseRequest req = {.kind = BROWSE_SAVED_ALBUMS};
                        app_store_library(&req, albums);
                    }

                    free(albums);
                }

                unsigned recent_count = 0;
                parse_cached_items_limit(yyjson_obj_get(root, "recent"), ITEM_TRACK, app_state.view.recent,
                                         &recent_count, BROWSE_PAGE_SIZE);

                if (recent_count > 0) {
                    app_state.view.recent_count = recent_count;
                    app_state.view.recent_loaded = true;
                    app_state.home_synced_at = cached_time(root, "home_at");
                }

                load_sidebar_locked(root);
                content_keep_known_artwork_locked(app_state.view.library[2].items,
                                                 app_state.view.library[2].count);
                content_keep_known_artwork_locked(app_state.playlists, app_state.view.playlists.count);
            }

            yyjson_doc_free(doc);
        }

        free(text);
    }

    CatalogItem cached_mixes[BRIDGE_PLAYLIST_LIMIT];
    CatalogItem cached_discover[BRIDGE_PLAYLIST_LIMIT];
    CatalogItem cached_playlists[HOME_SUGGESTION_LIMIT];
    CatalogItem cached_tracks[HOME_SUGGESTION_LIMIT];
    unsigned cm = 0, cd = 0, cp = 0, ct = 0;

    if (content_load_home_suggestions_cache(cached_mixes, &cm, cached_discover, &cd, cached_playlists, &cp,
                                            cached_tracks, &ct, NULL)) {
        if (cm) {
            app_state.view.daily_mix_count = cm;
            memcpy(app_state.view.daily_mixes, cached_mixes, cm * sizeof(*cached_mixes));
        }

        if (cd) {
            app_state.view.discover_mix_count = cd;
            memcpy(app_state.view.discover_mixes, cached_discover, cd * sizeof(*cached_discover));
        }

        if (cp) {
            app_state.view.suggested_playlist_count = cp;
            memcpy(app_state.view.suggested_playlists, cached_playlists, cp * sizeof(*cached_playlists));
        }

        if (ct) {
            app_state.view.recommended_track_count = ct;
            memcpy(app_state.view.recommended_tracks, cached_tracks, ct * sizeof(*cached_tracks));
        }
    }
}
