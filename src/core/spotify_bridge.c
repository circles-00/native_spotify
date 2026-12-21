#include "spotify_bridge.h"

#include "core.h"
#include "platform.h"
#include "yyjson.h"

#include <stdio.h>
#include <string.h>

// NOTE: The account name predates the rename and must stay, or existing sign-ins are lost.
#define BRIDGE_SECRET_ACCOUNT "native-spotify-friends-session"
#define BRIDGE_SECRET_CAPACITY 2048

#ifdef HAVE_SPOTIFY_BRIDGE
extern int spotify_bridge_is_connected(void);
extern int spotify_bridge_connect_stored(const char *creds_json, char *error_out, size_t error_capacity);
extern int spotify_bridge_login(char **creds_out, char *error_out, size_t error_capacity);
extern void spotify_bridge_cancel_login(void);
extern int spotify_bridge_logout(void);
extern void spotify_bridge_free_string(char *ptr);
extern int spotify_bridge_contexts(const char *uris, unsigned per_context, char **json_out, char *error_out,
                                   size_t error_capacity);
extern int spotify_bridge_tracks(const char *ids, char **json_out, char *error_out, size_t error_capacity);
extern int spotify_bridge_made_for_you(char **json_out, char *error_out, size_t error_capacity);
#endif

static void set_error(char *error, size_t capacity, const char *text) {
    if (error && capacity) {
        copy_utf8(error, capacity, text);
    }
}

bool bridge_built(void) {
#ifdef HAVE_SPOTIFY_BRIDGE
    return true;
#else
    return false;
#endif
}

bool bridge_has_login(void) {
#ifdef HAVE_SPOTIFY_BRIDGE
    if (spotify_bridge_is_connected() != 0) {
        return true;
    }

    char probe[BRIDGE_SECRET_CAPACITY];
    bool ok = platform_secret_load(BRIDGE_SECRET_ACCOUNT, probe, sizeof(probe)) && probe[0] != '\0';
    platform_wipe(probe, sizeof(probe));

    return ok;
#else
    return false;
#endif
}

bool bridge_connect(char *error, size_t error_capacity, bool *needs_login) {
    if (needs_login) {
        *needs_login = false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (spotify_bridge_is_connected() != 0) {
        return true;
    }

    char stored[BRIDGE_SECRET_CAPACITY];
    bool loaded = platform_secret_load(BRIDGE_SECRET_ACCOUNT, stored, sizeof(stored)) && stored[0];

    if (!loaded) {
        platform_wipe(stored, sizeof(stored));

        if (needs_login) {
            *needs_login = true;
        }

        // NOTE: No error text: needs_login already says it, and callers word the prompt themselves.
        set_error(error, error_capacity, "");
        return false;
    }

    char reason[160] = {0};
    int rc = spotify_bridge_connect_stored(stored, reason, sizeof(reason));
    platform_wipe(stored, sizeof(stored));

    if (rc != 0) {
        if (needs_login) {
            *needs_login = true;
        }

        set_error(error, error_capacity, reason[0] ? reason : "Could not restore the Spotify session.");
        return false;
    }

    return true;
#else
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");
    return false;
#endif
}

bool bridge_login(char *error, size_t error_capacity, bool *cancelled) {
    if (cancelled) {
        *cancelled = false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (error && error_capacity > 0) {
        error[0] = '\0';
    }

    char *creds = NULL;
    int rc = spotify_bridge_login(&creds, error, error_capacity);

    if (rc != 0) {
        if (creds) {
            spotify_bridge_free_string(creds);
        }

        if (rc == -2 && cancelled) {
            *cancelled = true;
        }

        return false;
    }

    if (creds) {
        (void)platform_secret_save(BRIDGE_SECRET_ACCOUNT, creds);
        platform_wipe(creds, strlen(creds));
        spotify_bridge_free_string(creds);
    }

    return true;
#else
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");
    return false;
#endif
}

void bridge_cancel_login(void) {
#ifdef HAVE_SPOTIFY_BRIDGE
    spotify_bridge_cancel_login();
#endif
}

void bridge_logout(void) {
#ifdef HAVE_SPOTIFY_BRIDGE
    (void)spotify_bridge_logout();
    (void)platform_secret_delete(BRIDGE_SECRET_ACCOUNT);
#endif
}

static bool copy_track_id(BridgeContext *context, const char *id) {
    if (!spotify_id_valid(id) || context->count >= BRIDGE_TRACK_LIMIT) {
        return false;
    }

    snprintf(context->ids[context->count++], sizeof(context->ids[0]), "%s", id);
    return true;
}

bool bridge_parse_contexts(const char *json, const char *const *uris, unsigned count, BridgeContext *out) {
    for (unsigned i = 0; i < count; ++i) {
        out[i] = (BridgeContext){0};
        copy_utf8(out[i].uri, sizeof(out[i].uri), uris[i]);
    }

    yyjson_doc *doc = json ? yyjson_read(json, strlen(json), 0) : NULL;
    yyjson_val *contexts = yyjson_obj_get(yyjson_doc_get_root(doc), "contexts");

    if (!yyjson_is_arr(contexts)) {
        yyjson_doc_free(doc);
        return false;
    }

    bool any = false;

    // NOTE: Matched by URI, not position, so a skipped or reordered entry cannot misattribute tracks.
    for (unsigned i = 0; i < count; ++i) {
        size_t index;
        size_t max;
        yyjson_val *entry;

        yyjson_arr_foreach(contexts, index, max, entry) {
            const char *uri = yyjson_get_str(yyjson_obj_get(entry, "uri"));

            if (!uri || strcmp(uri, uris[i]) != 0) {
                continue;
            }

            yyjson_val *tracks = yyjson_obj_get(entry, "tracks");
            size_t track_index;
            size_t track_max;
            yyjson_val *track;

            yyjson_arr_foreach(tracks, track_index, track_max, track) {
                copy_track_id(&out[i], yyjson_get_str(track));
            }

            out[i].ok = out[i].count > 0;
            any = any || out[i].ok;
            break;
        }
    }

    yyjson_doc_free(doc);
    return any;
}

unsigned bridge_parse_tracks(const char *json, CatalogItem *out, unsigned limit) {
    if (!json || !out || !limit) {
        return 0;
    }

    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    yyjson_val *tracks = yyjson_obj_get(yyjson_doc_get_root(doc), "tracks");
    unsigned count = 0;
    size_t index;
    size_t max;
    yyjson_val *entry;

    yyjson_arr_foreach(tracks, index, max, entry) {
        if (count >= limit) {
            break;
        }

        const char *id = yyjson_get_str(yyjson_obj_get(entry, "id"));
        const char *title = yyjson_get_str(yyjson_obj_get(entry, "title"));

        if (!spotify_id_valid(id) || !title || !title[0]) {
            continue;
        }

        CatalogItem *item = &out[count++];
        *item = (CatalogItem){.kind = ITEM_TRACK, .playable = true};
        snprintf(item->id, sizeof(item->id), "%s", id);
        copy_utf8(item->title, sizeof(item->title), title);

        const char *artist = yyjson_get_str(yyjson_obj_get(entry, "artist"));
        const char *artist_id = yyjson_get_str(yyjson_obj_get(entry, "artist_id"));
        const char *guests = yyjson_get_str(yyjson_obj_get(entry, "guests"));
        const char *album = yyjson_get_str(yyjson_obj_get(entry, "album"));
        const char *album_id = yyjson_get_str(yyjson_obj_get(entry, "album_id"));
        const char *artwork = yyjson_get_str(yyjson_obj_get(entry, "artwork"));
        const char *release_date = yyjson_get_str(yyjson_obj_get(entry, "release_date"));

        if (artist) {
            copy_utf8(item->detail, sizeof(item->detail), artist);
        }

        if (artist_id && spotify_id_valid(artist_id)) {
            snprintf(item->artist_id, sizeof(item->artist_id), "%s", artist_id);
        }

        const char *isrc = yyjson_get_str(yyjson_obj_get(entry, "isrc"));

        if (isrc && strlen(isrc) < sizeof(item->isrc)) {
            copy_utf8(item->isrc, sizeof(item->isrc), isrc);
        }

        if (guests) {
            copy_utf8(item->guest_artists, sizeof(item->guest_artists), guests);
        }

        if (album) {
            copy_utf8(item->album_title, sizeof(item->album_title), album);
        }

        if (album_id && spotify_id_valid(album_id)) {
            snprintf(item->album_id, sizeof(item->album_id), "%s", album_id);
        }

        if (artwork && artwork_url_valid(artwork)) {
            copy_utf8(item->artwork, sizeof(item->artwork), artwork);
        }

        if (release_date) {
            copy_utf8(item->release_date, sizeof(item->release_date), release_date);
        }

        yyjson_val *duration = yyjson_obj_get(entry, "duration_ms");

        if (yyjson_is_uint(duration) && yyjson_get_uint(duration) <= UINT32_MAX) {
            item->duration_ms = (unsigned)yyjson_get_uint(duration);
            item->duration_known = item->duration_ms > 0;
        }

        item->explicit_content = yyjson_is_true(yyjson_obj_get(entry, "explicit"));

        yyjson_val *track_number = yyjson_obj_get(entry, "track_number");

        if (yyjson_is_uint(track_number) && yyjson_get_uint(track_number) <= UINT32_MAX) {
            item->track_number = (unsigned)yyjson_get_uint(track_number);
        }

        yyjson_val *disc_number = yyjson_obj_get(entry, "disc_number");

        if (yyjson_is_uint(disc_number) && yyjson_get_uint(disc_number) <= UINT32_MAX) {
            item->disc_number = (unsigned)yyjson_get_uint(disc_number);
        }

        yyjson_val *popularity = yyjson_obj_get(entry, "popularity");

        if (yyjson_is_uint(popularity) && yyjson_get_uint(popularity) <= 100) {
            item->popularity = (unsigned)yyjson_get_uint(popularity);
        }
    }

    yyjson_doc_free(doc);
    return count;
}

unsigned bridge_parse_made_for_you(const char *json, BridgePlaylist *out, unsigned limit) {
    yyjson_doc *doc = json ? yyjson_read(json, strlen(json), 0) : NULL;
    yyjson_val *playlists = yyjson_obj_get(yyjson_doc_get_root(doc), "playlists");
    unsigned count = 0;
    size_t index;
    size_t max;
    yyjson_val *entry;

    yyjson_arr_foreach(playlists, index, max, entry) {
        if (count >= limit) {
            break;
        }

        const char *id = yyjson_get_str(yyjson_obj_get(entry, "id"));
        const char *name = yyjson_get_str(yyjson_obj_get(entry, "name"));

        if (!spotify_id_valid(id) || !name || !name[0]) {
            continue;
        }

        const char *description = yyjson_get_str(yyjson_obj_get(entry, "description"));
        const char *image = yyjson_get_str(yyjson_obj_get(entry, "image"));
        BridgePlaylist *playlist = &out[count++];

        *playlist = (BridgePlaylist){0};
        snprintf(playlist->id, sizeof(playlist->id), "%s", id);
        copy_utf8(playlist->name, sizeof(playlist->name), name);
        copy_utf8(playlist->description, sizeof(playlist->description), description ? description : "");

        if (image && !strncmp(image, "https://", 8)) {
            copy_utf8(playlist->image, sizeof(playlist->image), image);
        }
    }

    yyjson_doc_free(doc);
    return count;
}

bool bridge_contexts(const char *const *uris, unsigned count, unsigned per_context, BridgeContext *out,
                     char *error, size_t error_capacity) {
    if (!uris || !out || !count || count > BRIDGE_CONTEXT_LIMIT) {
        set_error(error, error_capacity, "Invalid Spotify radio request.");
        return false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return false;
    }

    char list[BRIDGE_CONTEXT_LIMIT * 100];
    size_t used = 0;

    for (unsigned i = 0; i < count; ++i) {
        int written = snprintf(list + used, sizeof(list) - used, "%s\n", uris[i]);

        if (written < 0 || (size_t)written >= sizeof(list) - used) {
            set_error(error, error_capacity, "Spotify radio request is too long.");
            return false;
        }

        used += (size_t)written;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc = spotify_bridge_contexts(list, per_context, &json, reason, sizeof(reason));

    if (rc != 0 || !json) {
        if (json) {
            spotify_bridge_free_string(json);
        }

        set_error(error, error_capacity, reason[0] ? reason : "Spotify radio is unavailable.");
        return false;
    }

    bool ok = bridge_parse_contexts(json, uris, count, out);
    spotify_bridge_free_string(json);

    if (!ok) {
        set_error(error, error_capacity, "Spotify returned no songs for this radio.");
    }

    return ok;
#else
    (void)per_context;
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");
    return false;
#endif
}

unsigned bridge_tracks(const char ids[][23], unsigned count, CatalogItem *out, char *error,
                       size_t error_capacity) {
    if (!ids || !out || !count || count > BRIDGE_TRACK_BATCH_LIMIT) {
        set_error(error, error_capacity, "Invalid Spotify track metadata request.");
        return 0;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return 0;
    }

    char list[BRIDGE_TRACK_BATCH_LIMIT * 24];
    size_t used = 0;

    for (unsigned i = 0; i < count; ++i) {
        if (!spotify_id_valid(ids[i])) {
            continue;
        }

        int written = snprintf(list + used, sizeof(list) - used, "%s\n", ids[i]);

        if (written < 0 || (size_t)written >= sizeof(list) - used) {
            break;
        }

        used += (size_t)written;
    }

    if (!used) {
        return 0;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc = spotify_bridge_tracks(list, &json, reason, sizeof(reason));

    if (rc != 0 || !json) {
        if (json) {
            spotify_bridge_free_string(json);
        }

        set_error(error, error_capacity, reason[0] ? reason : "Track metadata is unavailable.");
        return 0;
    }

    unsigned resolved = bridge_parse_tracks(json, out, count);
    spotify_bridge_free_string(json);
    return resolved;
#else
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");
    return 0;
#endif
}

unsigned bridge_made_for_you(BridgePlaylist *out, unsigned limit, char *error, size_t error_capacity) {
    if (!out || !limit) {
        return 0;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return 0;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc = spotify_bridge_made_for_you(&json, reason, sizeof(reason));

    if (rc != 0 || !json) {
        if (json) {
            spotify_bridge_free_string(json);
        }

        set_error(error, error_capacity, reason[0] ? reason : "Made for you is unavailable.");
        return 0;
    }

    unsigned count = bridge_parse_made_for_you(json, out, limit);
    spotify_bridge_free_string(json);

    return count;
#else
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");
    return 0;
#endif
}
