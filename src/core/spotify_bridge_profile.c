#include "spotify_bridge.h"

#include "core.h"
#include "api_internal.h"
#include "yyjson.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#ifdef HAVE_SPOTIFY_BRIDGE
extern int spotify_bridge_profile_top(const char *user, char **json_out);
extern int spotify_bridge_profile_social(const char *user, char **json_out, char *error_out,
                                         size_t error_capacity);
extern int spotify_bridge_profile_people(const char *user, int kind, char **json_out, char *error_out,
                                         size_t error_capacity);
extern int spotify_bridge_profile_playlists(const char *user, char **json_out, char *error_out,
                                            size_t error_capacity);
extern void spotify_bridge_free_string(char *ptr);
#endif

// UINT_MAX distinguishes a missing shelf from a successful, empty one.
void bridge_profile_top(const char *user, CatalogItem *artists, unsigned *artist_count,
                        CatalogItem *tracks, unsigned *track_count, unsigned limit) {
    *artist_count = UINT_MAX;
    *track_count = UINT_MAX;

#ifdef HAVE_SPOTIFY_BRIDGE
    char *json = NULL;

    if (!user || !user[0] || !bridge_connect(NULL, 0, NULL)) {
        return;
    }

    if (spotify_bridge_profile_top(user, &json) == 0 && json) {
        unsigned count = 0;

        if (top_items_parse(json, ITEM_ARTIST, artists, limit, &count)) {
            *artist_count = count;
        }

        if (top_items_parse(json, ITEM_TRACK, tracks, limit, &count)) {
            *track_count = count;
        }

        spotify_bridge_free_string(json);
    }
#else
    (void)user;
    (void)artists;
    (void)tracks;
    (void)limit;
#endif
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

static bool parse_count(yyjson_val *root, const char *key, bool *known, uint64_t *out) {
    yyjson_val *value = yyjson_obj_get(root, key);

    *known = yyjson_is_uint(value);

    if (*known) {
        *out = yyjson_get_uint(value);
    }

    return *known;
}

bool bridge_parse_profile_counts(const char *json, BridgeProfileCounts *out) {
    if (!json || !out) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);

    if (!doc) {
        return false;
    }

    yyjson_val *root = yyjson_doc_get_root(doc);
    bool valid = yyjson_is_obj(root);
    BridgeProfileCounts parsed = {0};

    if (valid) {
        parse_count(root, "followers", &parsed.followers_known, &parsed.followers);
        parse_count(root, "following", &parsed.following_known, &parsed.following);

        const char *id = json_str(root, "id");
        const char *name = json_str(root, "name");
        const char *image = json_str(root, "image");

        if (browse_user_id_valid(id)) {
            copy_utf8(parsed.id, sizeof(parsed.id), id);
        }

        copy_utf8(parsed.name, sizeof(parsed.name), name);

        if (artwork_image_url_valid(image)) {
            copy_utf8(parsed.image, sizeof(parsed.image), image);
        }
    }

    yyjson_doc_free(doc);

    if (valid) {
        *out = parsed;
    }

    return valid;
}

static bool parse_profile_people(const char *json, ProfilePerson *out, unsigned limit, unsigned *count) {
    *count = 0;

    if (!json || !out || !limit) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);

    if (!doc) {
        return false;
    }

    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *people = yyjson_obj_get(root, "people");
    bool valid = yyjson_is_arr(people);
    size_t index;
    size_t max;
    yyjson_val *entry;

    yyjson_arr_foreach(people, index, max, entry) {
        if (!valid || *count >= limit) {
            break;
        }

        const char *user = json_str(entry, "user");
        const char *name = json_str(entry, "name");

        if (!browse_user_id_valid(user)) {
            continue;
        }

        ProfilePerson *person = &out[(*count)++];
        *person = (ProfilePerson){.kind = PROFILE_PERSON_PROFILE};
        yyjson_val *kind = yyjson_obj_get(entry, "kind");

        if (yyjson_is_uint(kind)) {
            uint64_t value = yyjson_get_uint(kind);

            if (value <= PROFILE_PERSON_PLAYLIST) {
                person->kind = (ProfilePersonKind)value;
            }
        }

        copy_utf8(person->user, sizeof(person->user), user);
        copy_utf8(person->name, sizeof(person->name), name[0] ? name : user);

        const char *image = json_str(entry, "image");

        if (artwork_image_url_valid(image)) {
            copy_utf8(person->image, sizeof(person->image), image);
        }
    }

    yyjson_doc_free(doc);
    return valid;
}

unsigned bridge_parse_profile_people(const char *json, ProfilePerson *out, unsigned limit) {
    unsigned count = 0;
    return parse_profile_people(json, out, limit, &count) ? count : 0;
}

bool bridge_profile_counts(const char *user, BridgeProfileCounts *out, char *error, size_t error_capacity) {
    if (!out || !browse_user_id_valid(user)) {
        set_error(error, error_capacity, "Invalid profile user.");
        return false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return false;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc = spotify_bridge_profile_social(user, &json, reason, sizeof(reason));

    if (rc != 0 || !json) {
        if (json) {
            spotify_bridge_free_string(json);
        }

        set_error(error, error_capacity, reason[0] ? reason : "Spotify profile is unavailable.");
        return false;
    }

    bool ok = bridge_parse_profile_counts(json, out);
    spotify_bridge_free_string(json);

    if (!ok) {
        set_error(error, error_capacity, "Invalid Spotify profile response.");
    }

    return ok;
#else
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");
    return false;
#endif
}

bool bridge_profile_people(const char *user, ProfilePeopleKind kind, ProfilePerson *out, unsigned limit,
                           unsigned *count, char *error, size_t error_capacity) {
    if (count) {
        *count = 0;
    }

    if (!out || !limit || !count || !browse_user_id_valid(user)) {
        set_error(error, error_capacity, "Invalid profile list request.");
        return false;
    }

    if (limit > PROFILE_PEOPLE_LIMIT) {
        limit = PROFILE_PEOPLE_LIMIT;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return false;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc = spotify_bridge_profile_people(user, kind == PROFILE_PEOPLE_FOLLOWING ? 1 : 0, &json, reason,
                                           sizeof(reason));

    if (rc != 0 || !json) {
        if (json) {
            spotify_bridge_free_string(json);
        }

        set_error(error, error_capacity, reason[0] ? reason : "Spotify profile list is unavailable.");
        return false;
    }

    unsigned people = 0;
    bool valid = parse_profile_people(json, out, limit, &people);
    spotify_bridge_free_string(json);

    if (!valid) {
        set_error(error, error_capacity, "Invalid Spotify profile list response.");
        return false;
    }

    *count = people;
    return true;
#else
    (void)kind;
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");
    return false;
#endif
}

bool bridge_profile_playlists(const char *user, CatalogItem *out, unsigned limit, unsigned *count,
                              char *error, size_t error_capacity) {
    if (count) {
        *count = 0;
    }

    if (!out || !limit || !count || !browse_user_id_valid(user)) {
        set_error(error, error_capacity, "Invalid profile playlists request.");
        return false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (!bridge_connect(error, error_capacity, NULL)) {
        return false;
    }

    char *json = NULL;
    char reason[160] = {0};
    int rc = spotify_bridge_profile_playlists(user, &json, reason, sizeof(reason));

    if (rc != 0 || !json) {
        if (json) {
            spotify_bridge_free_string(json);
        }

        set_error(error, error_capacity, reason[0] ? reason : "Spotify profile playlists are unavailable.");
        return false;
    }

    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    bool valid = doc && yyjson_is_arr(yyjson_obj_get(yyjson_doc_get_root(doc), "playlists"));
    yyjson_doc_free(doc);

    if (!valid) {
        spotify_bridge_free_string(json);
        set_error(error, error_capacity, "Invalid Spotify profile playlists response.");
        return false;
    }

    *count = bridge_parse_rootlist_account(json, out, limit, NULL, 0);
    spotify_bridge_free_string(json);
    return true;
#else
    set_error(error, error_capacity, "The Spotify bridge is not part of this build.");
    return false;
#endif
}
