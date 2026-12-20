#include "credits.h"

#include "spotify_bridge.h"
#include "yyjson.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HAVE_SPOTIFY_BRIDGE
extern int spotify_bridge_track_credits(const char *track_id, char **json_out, char *error_out,
                                        size_t error_capacity);
extern void spotify_bridge_free_string(char *ptr);
#endif

static bool ascii_ieq(const char *left, const char *right) {
    if (!left || !right) {
        return false;
    }

    while (*left && *right) {
        if (tolower((unsigned char)*left) != tolower((unsigned char)*right)) {
            return false;
        }

        ++left;
        ++right;
    }

    return *left == '\0' && *right == '\0';
}

static bool extract_artist_uri_id(const char *uri, char out[23]) {
    out[0] = '\0';

    if (!uri) {
        return false;
    }

    const char *prefix = "spotify:artist:";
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

static void copy_trimmed(char *out, size_t capacity, const char *text) {
    if (!out || capacity == 0) {
        return;
    }

    out[0] = '\0';

    if (!text) {
        return;
    }

    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n') {
        ++text;
    }

    size_t len = strlen(text);

    while (len > 0 && (text[len - 1] == ' ' || text[len - 1] == '\t' || text[len - 1] == '\r' ||
                       text[len - 1] == '\n')) {
        --len;
    }

    if (len == 0) {
        return;
    }

    char scratch[256];

    if (len >= sizeof(scratch)) {
        len = sizeof(scratch) - 1;
    }

    memcpy(scratch, text, len);
    scratch[len] = '\0';
    copy_utf8(out, capacity, scratch);
}

void credits_format_role_title(const char *raw, char *out, size_t capacity) {
    if (!out || capacity == 0) {
        return;
    }

    char trimmed[64] = {0};
    copy_trimmed(trimmed, sizeof(trimmed), raw);

    if (ascii_ieq(trimmed, "Performers")) {
        copy_utf8(out, capacity, "Performed by");
        return;
    }

    if (ascii_ieq(trimmed, "Writers")) {
        copy_utf8(out, capacity, "Written by");
        return;
    }

    if (ascii_ieq(trimmed, "Producers")) {
        copy_utf8(out, capacity, "Produced by");
        return;
    }

    copy_utf8(out, capacity, trimmed);
}

static bool subrole_redundant(const char *role_title, const char *subrole) {
    if (!subrole || !subrole[0]) {
        return true;
    }

    if (ascii_ieq(role_title, "Performed by") &&
        (ascii_ieq(subrole, "main artist") || ascii_ieq(subrole, "performer"))) {
        return true;
    }

    if (ascii_ieq(role_title, "Written by") && ascii_ieq(subrole, "writer")) {
        return true;
    }

    if (ascii_ieq(role_title, "Produced by") && ascii_ieq(subrole, "producer")) {
        return true;
    }

    return false;
}

static bool subrole_already_listed(const char *existing, const char *candidate) {
    const char *cursor = existing;

    while (cursor && *cursor) {
        const char *comma = strchr(cursor, ',');
        size_t len = comma ? (size_t)(comma - cursor) : strlen(cursor);
        char part[64] = {0};

        if (len >= sizeof(part)) {
            len = sizeof(part) - 1;
        }

        memcpy(part, cursor, len);
        part[len] = '\0';

        char trimmed[64] = {0};
        copy_trimmed(trimmed, sizeof(trimmed), part);

        if (ascii_ieq(trimmed, candidate)) {
            return true;
        }

        cursor = comma ? comma + 1 : NULL;
    }

    return false;
}

static void append_subrole(CreditArtist *artist, const char *role_title, const char *raw) {
    char clean[64] = {0};
    copy_trimmed(clean, sizeof(clean), raw);

    if (!clean[0] || subrole_redundant(role_title, clean)) {
        return;
    }

    if (clean[0] >= 'a' && clean[0] <= 'z') {
        clean[0] = (char)(clean[0] - 'a' + 'A');
    }

    if (subrole_already_listed(artist->subroles, clean)) {
        return;
    }

    size_t current = strlen(artist->subroles);

    if (current > 0) {
        if (current + 2 >= sizeof(artist->subroles)) {
            return;
        }

        snprintf(artist->subroles + current, sizeof(artist->subroles) - current, ", %s", clean);
    } else {
        copy_utf8(artist->subroles, sizeof(artist->subroles), clean);
    }
}

static void extract_artist_id_from_json(yyjson_val *obj, char out[23]) {
    out[0] = '\0';

    if (!obj || !yyjson_is_obj(obj)) {
        return;
    }

    const char *id = yyjson_get_str(yyjson_obj_get(obj, "id"));

    if (id && spotify_id_valid(id)) {
        memcpy(out, id, 22);
        out[22] = '\0';
        return;
    }

    const char *uri = yyjson_get_str(yyjson_obj_get(obj, "uri"));

    if (extract_artist_uri_id(uri, out)) {
        return;
    }

    const char *creator = yyjson_get_str(yyjson_obj_get(obj, "creatorUri"));
    extract_artist_uri_id(creator, out);
}

static void append_source(TrackCredits *credits, const char *raw) {
    if (credits->source_count >= CREDITS_SOURCE_LIMIT) {
        return;
    }

    char clean[128] = {0};
    copy_trimmed(clean, sizeof(clean), raw);

    if (!clean[0]) {
        return;
    }

    for (unsigned i = 0; i < credits->source_count; ++i) {
        if (ascii_ieq(credits->sources[i], clean)) {
            return;
        }
    }

    copy_utf8(credits->sources[credits->source_count++], sizeof(credits->sources[0]), clean);
}

bool credits_parse(const char *json, size_t size, TrackCredits *out) {
    if (!json || !size || !out) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(json, size, 0);

    if (!doc) {
        return false;
    }

    yyjson_val *root = yyjson_doc_get_root(doc);

    if (!root || !yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        return false;
    }

    TrackCredits *parsed = calloc(1, sizeof(*parsed));

    if (!parsed) {
        yyjson_doc_free(doc);
        return false;
    }

    parsed->state = CREDITS_READY;
    parsed->available = out->available;
    parsed->revision = out->revision + 1;
    copy_utf8(parsed->track_id, sizeof(parsed->track_id), out->track_id);
    copy_utf8(parsed->track_title, sizeof(parsed->track_title), out->track_title);
    copy_utf8(parsed->track_artist, sizeof(parsed->track_artist), out->track_artist);
    copy_utf8(parsed->track_artwork, sizeof(parsed->track_artwork), out->track_artwork);

    if (!parsed->track_title[0]) {
        const char *title = yyjson_get_str(yyjson_obj_get(root, "trackTitle"));

        if (!title || !title[0]) {
            title = yyjson_get_str(yyjson_obj_get(root, "trackName"));
        }

        if (title && title[0]) {
            copy_trimmed(parsed->track_title, sizeof(parsed->track_title), title);
        }
    }

    yyjson_val *role_list = yyjson_obj_get(root, "roleCredits");

    if (!role_list || !yyjson_is_arr(role_list)) {
        role_list = yyjson_obj_get(root, "roles");
    }

    if (role_list && yyjson_is_arr(role_list)) {
        size_t index = 0;
        size_t max = 0;
        yyjson_val *role_obj = NULL;

        yyjson_arr_foreach(role_list, index, max, role_obj) {
            if (parsed->role_count >= CREDITS_ROLE_LIMIT) {
                break;
            }

            if (!role_obj || !yyjson_is_obj(role_obj)) {
                continue;
            }

            const char *raw_title = yyjson_get_str(yyjson_obj_get(role_obj, "roleTitle"));

            if (!raw_title || !raw_title[0]) {
                raw_title = yyjson_get_str(yyjson_obj_get(role_obj, "title"));
            }

            CreditRole role = {0};
            credits_format_role_title(raw_title, role.title, sizeof(role.title));

            if (!role.title[0]) {
                continue;
            }

            yyjson_val *artists = yyjson_obj_get(role_obj, "artists");

            if (!artists || !yyjson_is_arr(artists)) {
                continue;
            }

            size_t a_idx = 0;
            size_t a_max = 0;
            yyjson_val *artist_obj = NULL;

            yyjson_arr_foreach(artists, a_idx, a_max, artist_obj) {
                if (!artist_obj || !yyjson_is_obj(artist_obj)) {
                    continue;
                }

                char name[128] = {0};
                copy_trimmed(name, sizeof(name), yyjson_get_str(yyjson_obj_get(artist_obj, "name")));

                if (!name[0]) {
                    continue;
                }

                char artist_id[23] = {0};
                extract_artist_id_from_json(artist_obj, artist_id);

                CreditArtist *target = NULL;

                for (unsigned i = 0; i < role.artist_count; ++i) {
                    if (ascii_ieq(role.artists[i].name, name)) {
                        target = &role.artists[i];
                        break;
                    }
                }

                if (!target) {
                    if (role.artist_count >= CREDITS_ARTIST_LIMIT) {
                        continue;
                    }

                    target = &role.artists[role.artist_count++];
                    copy_utf8(target->name, sizeof(target->name), name);
                }

                if (!target->artist_id[0] && artist_id[0]) {
                    copy_utf8(target->artist_id, sizeof(target->artist_id), artist_id);
                }

                yyjson_val *subroles = yyjson_obj_get(artist_obj, "subroles");

                if (subroles && yyjson_is_arr(subroles)) {
                    size_t s_idx = 0;
                    size_t s_max = 0;
                    yyjson_val *sub = NULL;

                    yyjson_arr_foreach(subroles, s_idx, s_max, sub) {
                        append_subrole(target, role.title, yyjson_get_str(sub));
                    }
                }
            }

            if (role.artist_count > 0) {
                parsed->roles[parsed->role_count++] = role;
            }
        }
    }

    yyjson_val *sources = yyjson_obj_get(root, "sourceNames");

    if (sources && yyjson_is_arr(sources)) {
        size_t s_idx = 0;
        size_t s_max = 0;
        yyjson_val *entry = NULL;

        yyjson_arr_foreach(sources, s_idx, s_max, entry) {
            append_source(parsed, yyjson_get_str(entry));
        }
    } else {
        const char *single = yyjson_get_str(yyjson_obj_get(root, "source"));
        append_source(parsed, single);
    }

    yyjson_doc_free(doc);
    *out = *parsed;
    free(parsed);
    return true;
}

bool credits_artist_item(const CreditArtist *artist, CatalogItem *out) {
    if (!artist || !out || !spotify_id_valid(artist->artist_id)) {
        return false;
    }

    *out = (CatalogItem){0};
    out->kind = ITEM_ARTIST;
    copy_utf8(out->id, sizeof(out->id), artist->artist_id);
    copy_utf8(out->title, sizeof(out->title), artist->name);
    return true;
}

bool credits_available(void) {
    return bridge_built();
}

bool credits_fetch(const char *track_id, TrackCredits *out, bool *needs_login) {
    if (needs_login) {
        *needs_login = false;
    }

    if (!out || !spotify_id_valid(track_id)) {
        return false;
    }

    out->available = credits_available();
    out->signing_in = false;

#ifdef HAVE_SPOTIFY_BRIDGE
    char error[160] = {0};
    bool must_login = false;

    if (!bridge_connect(error, sizeof(error), &must_login)) {
        if (needs_login) {
            *needs_login = must_login;
        }

        out->state = must_login ? CREDITS_NEEDS_LOGIN : CREDITS_ERROR;
        copy_utf8(out->error, sizeof(out->error), error[0] ? error : "Could not connect to Spotify.");
        out->revision++;
        return false;
    }

    char *json = NULL;
    int status = spotify_bridge_track_credits(track_id, &json, error, sizeof(error));

    if (status == -2) {
        if (json) {
            spotify_bridge_free_string(json);
        }

        if (needs_login) {
            *needs_login = true;
        }

        out->state = CREDITS_NEEDS_LOGIN;
        copy_utf8(out->error, sizeof(out->error), error);
        out->revision++;
        return false;
    }

    if (status != 0 || !json) {
        if (json) {
            spotify_bridge_free_string(json);
        }

        out->state = CREDITS_ERROR;
        copy_utf8(out->error, sizeof(out->error), error[0] ? error : "Could not load song credits.");
        out->revision++;
        return false;
    }

    bool parsed = credits_parse(json, strlen(json), out);
    spotify_bridge_free_string(json);

    if (!parsed) {
        out->state = CREDITS_ERROR;
        snprintf(out->error, sizeof(out->error), "Unexpected song credits response.");
        out->revision++;
        return false;
    }

    return true;
#else
    out->state = CREDITS_ERROR;
    snprintf(out->error, sizeof(out->error),
             "Song credits require the Spotify bridge, which is not enabled in this build.");
    out->revision++;
    return false;
#endif
}
