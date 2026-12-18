#include "browse_internal.h"
#include "catalog.h"
#include "core.h"
#include "yyjson.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

bool spotify_id_valid(const char *id) {
    if (!id || strlen(id) != 22) {
        return false;
    }

    for (size_t i = 0; i < 22; ++i) {
        unsigned char c = (unsigned char)id[i];

        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
            return false;
        }
    }

    return true;
}

unsigned maximum_offset(BrowseKind kind) {
    return kind == BROWSE_SEARCH ? 1000 : 100000;
}

bool browse_url(const BrowseRequest *request, char *out, size_t capacity) {
    if (request->offset > maximum_offset(request->kind)) {
        return false;
    }

    char path[1024];

    switch (request->kind) {
    case BROWSE_SEARCH: {
        char query[SEARCH_CAPACITY * 3];

        if (!request->query[0] || !url_encode(request->query, query, sizeof(query))) {
            return false;
        }

        const char *type = request->filter == SEARCH_ALL         ? "track,artist,album,playlist"
                           : request->filter == SEARCH_SONGS     ? "track"
                           : request->filter == SEARCH_ARTISTS   ? "artist"
                           : request->filter == SEARCH_ALBUMS    ? "album"
                           : request->filter == SEARCH_PLAYLISTS ? "playlist"
                                                                 : NULL;

        if (!type) {
            return false;
        }

        snprintf(path, sizeof(path), "search?type=%s&q=%s&", type, query);
        break;
    }

    case BROWSE_SAVED_TRACKS:
        snprintf(path, sizeof(path), "me/tracks?");
        break;

    case BROWSE_SAVED_ALBUMS:
        snprintf(path, sizeof(path), "me/albums?");
        break;

    case BROWSE_PLAYLISTS:
        snprintf(path, sizeof(path), "me/playlists?");
        break;

    case BROWSE_PROFILE_PLAYLISTS:
        if (request->query[0]) {
            if (!browse_user_id_valid(request->query)) {
                return false;
            }

            snprintf(path, sizeof(path), "users/%s/playlists?", request->query);
        } else {
            snprintf(path, sizeof(path), "me/playlists?");
        }

        break;

    case BROWSE_FOLLOWED_ARTISTS: {
        if (request->after[0] && !spotify_id_valid(request->after)) {
            return false;
        }

        int size = snprintf(out, capacity, "https://api.spotify.com/v1/me/following?type=artist&limit=%d%s%s",
                            BROWSE_PAGE_SIZE, request->after[0] ? "&after=" : "", request->after);
        return size > 0 && (size_t)size < capacity;
    }

    case BROWSE_ALBUM_TRACKS:
    case BROWSE_PLAYLIST_TRACKS:
        if (!spotify_id_valid(request->id)) {
            return false;
        }

        snprintf(path, sizeof(path), "%s/%s/%s?",
                 request->kind == BROWSE_ALBUM_TRACKS ? "albums" : "playlists", request->id,
                 request->kind == BROWSE_ALBUM_TRACKS ? "tracks" : "items");
        break;

    case BROWSE_ARTIST_ALBUMS:
        if (!spotify_id_valid(request->id)) {
            return false;
        }

        {
            const char *group = !request->query[0]                  ? "album,single"
                                : !strcmp(request->query, "album")  ? "album"
                                : !strcmp(request->query, "single") ? "single"
                                                                    : NULL;

            if (!group) {
                return false;
            }

            snprintf(path, sizeof(path), "artists/%s/albums?include_groups=%s&", request->id, group);
        }
        break;

    default:
        return false;
    }

    int size = snprintf(out, capacity, "https://api.spotify.com/v1/%slimit=%d&offset=%u", path,
                        BROWSE_PAGE_SIZE, request->offset);

    return size > 0 && (size_t)size < capacity;
}

const char *browse_label(BrowseKind kind) {
    switch (kind) {
    case BROWSE_SEARCH:
        return "Search";
    case BROWSE_SAVED_TRACKS:
        return "Saved tracks";
    case BROWSE_ARTIST_LIKES:
        return "Liked songs";
    case BROWSE_SONG_RADIO:
        return "Song Radio";
    case BROWSE_SETTINGS:
        return "Settings";
    case BROWSE_MIX_BUILDER:
        return "Mixtape";
    case BROWSE_SAVED_ALBUMS:
        return "Saved albums";
    case BROWSE_PLAYLISTS:
        return "Your playlists";
    case BROWSE_ALBUM_TRACKS:
        return "Album tracks";
    case BROWSE_PLAYLIST_TRACKS:
        return "Playlist tracks";
    case BROWSE_QUEUE:
        return "Queue";
    case BROWSE_ARTIST_ALBUMS:
        return "Artist albums";
    case BROWSE_PROFILE_PLAYLISTS:
        return "Profile";
    case BROWSE_FOLLOWED_ARTISTS:
        return "Followed artists";
    }

    return "Browse";
}

static const char *item_type(ItemKind kind) {
    switch (kind) {
    case ITEM_TRACK:
        return "track";
    case ITEM_ALBUM:
        return "album";
    case ITEM_PLAYLIST:
        return "playlist";
    case ITEM_EPISODE:
        return "episode";
    case ITEM_ARTIST:
        return "artist";
    }

    return NULL;
}

bool item_link(const CatalogItem *item, char *out, size_t capacity) {
    const char *type = item_type(item->kind);

    if (!type || !spotify_id_valid(item->id)) {
        return false;
    }

    int size = snprintf(out, capacity, "https://open.spotify.com/%s/%s", type, item->id);

    return size > 0 && (size_t)size < capacity;
}

bool item_can_play(const CatalogItem *item) {
    return (item->kind == ITEM_TRACK || item->kind == ITEM_EPISODE) && item->playable &&
           spotify_id_valid(item->id);
}

bool item_play_body(const CatalogItem *item, char *out, size_t capacity) {
    if (!item_can_play(item)) {
        return false;
    }

    int size = snprintf(out, capacity, "{\"uris\":[\"spotify:%s:%s\"]}", item_type(item->kind), item->id);

    return size > 0 && (size_t)size < capacity;
}

bool browse_user_id_valid(const char *id) {
    size_t length = strlen(id);

    if (!length || length >= 64 || !strcmp(id, ".") || !strcmp(id, "..")) {
        return false;
    }

    for (size_t i = 0; i < length; ++i) {
        char c = id[i];

        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
              c == '_' || c == '-')) {
            return false;
        }
    }

    return true;
}

bool item_context_body(const CatalogItem *item, const BrowseRequest *context, char *out, size_t capacity) {
    if ((item->kind == ITEM_ARTIST || item->kind == ITEM_ALBUM || item->kind == ITEM_PLAYLIST) &&
        spotify_id_valid(item->id)) {
        int size =
            snprintf(out, capacity, "{\"context_uri\":\"spotify:%s:%s\"}", item_type(item->kind), item->id);
        return size > 0 && (size_t)size < capacity;
    }

    if (context->kind == BROWSE_SAVED_TRACKS && item_can_play(item) && browse_user_id_valid(context->owner_id)) {
        int size = snprintf(out, capacity,
                            "{\"context_uri\":\"spotify:user:%s:collection\",\"offset\":{\"uri\":\"spotify:%s:%s\"}}",
                            context->owner_id, item_type(item->kind), item->id);
        return size > 0 && (size_t)size < capacity;
    }

    if (context->kind != BROWSE_ALBUM_TRACKS && context->kind != BROWSE_PLAYLIST_TRACKS) {
        return item_play_body(item, out, capacity);
    }

    if (!item_can_play(item) || !spotify_id_valid(context->id)) {
        return false;
    }

    int size =
        snprintf(out, capacity, "{\"context_uri\":\"spotify:%s:%s\",\"offset\":{\"uri\":\"spotify:%s:%s\"}}",
                 context->kind == BROWSE_ALBUM_TRACKS ? "album" : "playlist", context->id,
                 item_type(item->kind), item->id);
    return size > 0 && (size_t)size < capacity;
}

bool browse_tracks_url(const BrowseRequest *request, char *out, size_t capacity) {
    if (request->kind == BROWSE_SAVED_TRACKS) {
        int size = snprintf(out, capacity, "https://api.spotify.com/v1/me/tracks?limit=%d&offset=%u",
                            TRACKS_PAGE_SIZE, request->offset);
        return size > 0 && (size_t)size < capacity;
    }

    if (request->kind != BROWSE_PLAYLIST_TRACKS || !spotify_id_valid(request->id)) {
        return false;
    }

    int size = snprintf(out, capacity, "https://api.spotify.com/v1/playlists/%s/items?limit=%d&offset=%u",
                        request->id, TRACKS_PAGE_SIZE, request->offset);
    return size > 0 && (size_t)size < capacity;
}

static bool valid_input(const char *utf8, size_t size) {
    for (size_t i = 0; i < size;) {
        unsigned char lead = (unsigned char)utf8[i++];

        if (lead < 32 || lead == 127) {
            return false;
        }
        if (lead < 128) {
            continue;
        }

        unsigned trailing = lead >= 0xc2 && lead <= 0xdf   ? 1
                            : lead >= 0xe0 && lead <= 0xef ? 2
                            : lead >= 0xf0 && lead <= 0xf4 ? 3
                                                           : 0;

        if (!trailing || trailing > size - i) {
            return false;
        }

        unsigned char next = (unsigned char)utf8[i];

        if ((lead == 0xe0 && next < 0xa0) || (lead == 0xed && next >= 0xa0) ||
            (lead == 0xf0 && next < 0x90) || (lead == 0xf4 && next >= 0x90)) {
            return false;
        }

        for (unsigned j = 0; j < trailing; ++j) {
            if (((unsigned char)utf8[i++] & 0xc0) != 0x80) {
                return false;
            }
        }
    }

    return true;
}

bool search_append(char query[SEARCH_CAPACITY], const char *utf8, size_t size) {
    size_t length = strlen(query);

    if (size >= SEARCH_CAPACITY - length || !valid_input(utf8, size)) {
        return false;
    }

    memcpy(query + length, utf8, size);
    query[length + size] = 0;

    return true;
}

void search_backspace(char query[SEARCH_CAPACITY]) {
    size_t end = strlen(query);

    if (!end) {
        return;
    }

    --end;

    while (end > 0 && ((unsigned char)query[end] & 0xc0) == 0x80) {
        --end;
    }

    query[end] = 0;
}
