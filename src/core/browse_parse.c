#include "browse_internal.h"
#include "catalog.h"
#include "core.h"
#include "yyjson.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static bool parse_item(yyjson_val *value, BrowseKind kind, CatalogItem *item) {
    if (kind == BROWSE_SAVED_TRACKS) {
        value = yyjson_obj_get(value, "track");
    }
    if (kind == BROWSE_SAVED_ALBUMS) {
        value = yyjson_obj_get(value, "album");
    }

    if (kind == BROWSE_PLAYLIST_TRACKS) {
        yyjson_val *current = yyjson_obj_get(value, "item");
        value = current ? current : yyjson_obj_get(value, "track");
    }

    ItemKind expected = kind == BROWSE_SAVED_ALBUMS || kind == BROWSE_ARTIST_ALBUMS ? ITEM_ALBUM : ITEM_TRACK;

    if (kind == BROWSE_PLAYLISTS || kind == BROWSE_PROFILE_PLAYLISTS) {
        expected = ITEM_PLAYLIST;
    }

    if (kind == BROWSE_FOLLOWED_ARTISTS) {
        expected = ITEM_ARTIST;
    }

    return catalog_item_parse(value, expected, item);
}

bool browse_parse_tracks(const char *json, const BrowseRequest *request, TrackPage *page) {
    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *items = yyjson_obj_get(root, "items");
    yyjson_val *total = yyjson_obj_get(root, "total");
    yyjson_val *next = yyjson_obj_get(root, "next");
    yyjson_val *offset = yyjson_obj_get(root, "offset");
    bool valid = yyjson_is_arr(items) && yyjson_arr_size(items) <= TRACKS_PAGE_SIZE &&
                 yyjson_is_uint(total) && yyjson_get_uint(total) <= UINT_MAX && yyjson_is_uint(offset) &&
                 yyjson_get_uint(offset) == request->offset &&
                 request->offset <= UINT_MAX - TRACKS_PAGE_SIZE &&
                 (yyjson_is_null(next) || yyjson_is_str(next));

    page->count = 0;
    page->scanned = valid ? (unsigned)yyjson_arr_size(items) : 0;
    page->total = valid ? (unsigned)yyjson_get_uint(total) : 0;
    page->has_next = valid && yyjson_is_str(next) && yyjson_get_len(next) > 0;
    valid = valid && (!page->has_next || page->scanned > 0);

    for (unsigned i = 0; valid && i < page->scanned; ++i) {
        if (parse_item(yyjson_arr_get(items, i), request->kind, &page->items[page->count])) {
            ++page->count;
        }
    }

    yyjson_doc_free(doc);
    return valid;
}

static bool read_paging(yyjson_val *root, const BrowseRequest *request, BrowsePage *page) {
    if (request->kind < BROWSE_SEARCH ||
        (request->kind > BROWSE_PLAYLIST_TRACKS && request->kind != BROWSE_ARTIST_ALBUMS &&
         request->kind != BROWSE_PROFILE_PLAYLISTS && request->kind != BROWSE_FOLLOWED_ARTISTS) ||
        request->offset > browse_maximum_offset(request->kind)) {
        return false;
    }

    yyjson_val *items = yyjson_obj_get(root, "items");
    yyjson_val *offset = yyjson_obj_get(root, "offset");
    yyjson_val *limit = yyjson_obj_get(root, "limit");
    yyjson_val *total = yyjson_obj_get(root, "total");
    yyjson_val *next = yyjson_obj_get(root, "next");

    if (!yyjson_is_arr(items) || yyjson_arr_size(items) > BROWSE_PAGE_SIZE) {
        return false;
    }

    if (request->kind != BROWSE_FOLLOWED_ARTISTS &&
        (!yyjson_is_uint(offset) || yyjson_get_uint(offset) != request->offset)) {
        return false;
    }

    if (!yyjson_is_uint(limit) || !yyjson_get_uint(limit) || yyjson_get_uint(limit) > BROWSE_PAGE_SIZE ||
        yyjson_arr_size(items) > yyjson_get_uint(limit)) {
        return false;
    }

    bool total_optional = request->kind == BROWSE_FOLLOWED_ARTISTS && (!total || yyjson_is_null(total));

    if ((!total_optional && (!yyjson_is_uint(total) || yyjson_get_uint(total) > UINT_MAX)) ||
        (!yyjson_is_null(next) && !yyjson_is_str(next))) {
        return false;
    }

    page->offset = request->offset;
    page->limit = (unsigned)yyjson_get_uint(limit);
    page->total = total_optional ? (unsigned)yyjson_arr_size(items) : (unsigned)yyjson_get_uint(total);
    page->has_next = yyjson_is_str(next) && yyjson_get_len(next) > 0 &&
                     page->offset <= browse_maximum_offset(request->kind) - page->limit;

    if (request->kind == BROWSE_FOLLOWED_ARTISTS && page->has_next) {
        const char *after = yyjson_get_str(yyjson_obj_get(yyjson_obj_get(root, "cursors"), "after"));

        if (!spotify_id_valid(after) && yyjson_arr_size(items) > 0) {
            after = yyjson_get_str(yyjson_obj_get(yyjson_arr_get(items, yyjson_arr_size(items) - 1), "id"));
        }

        if (!spotify_id_valid(after) || !strcmp(after, request->after)) {
            page->has_next = false;
        } else {
            snprintf(page->next_after, sizeof(page->next_after), "%s", after);
        }
    }

    return true;
}

static unsigned parse_search_section(yyjson_val *response, const char *key, ItemKind kind, CatalogItem *out) {
    yyjson_val *items = yyjson_obj_get(yyjson_obj_get(response, key), "items");
    unsigned count = 0;

    for (size_t i = 0; i < yyjson_arr_size(items) && count < 5; ++i) {
        if (catalog_item_parse(yyjson_arr_get(items, i), kind, &out[count])) {
            ++count;
        }
    }

    return count;
}

bool browse_parse(const char *json, const BrowseRequest *request, BrowsePage *page) {
    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);

    if (!doc) {
        return false;
    }

    yyjson_val *response = yyjson_doc_get_root(doc);
    yyjson_val *root = response;

    if (request->kind == BROWSE_SEARCH) {
        root = yyjson_obj_get(root, request->filter == SEARCH_ARTISTS     ? "artists"
                                    : request->filter == SEARCH_ALBUMS    ? "albums"
                                    : request->filter == SEARCH_PLAYLISTS ? "playlists"
                                                                          : "tracks");
    }

    if (request->kind == BROWSE_FOLLOWED_ARTISTS) {
        root = yyjson_obj_get(root, "artists");
    }

    BrowsePage parsed = {0};
    bool valid = read_paging(root, request, &parsed);

    if (valid) {
        yyjson_val *items = yyjson_obj_get(root, "items");

        for (size_t i = 0; i < yyjson_arr_size(items); ++i) {
            CatalogItem item = {0};

            bool catalog = request->kind == BROWSE_SEARCH &&
                           (request->filter == SEARCH_ARTISTS || request->filter == SEARCH_ALBUMS ||
                            request->filter == SEARCH_PLAYLISTS);
            ItemKind catalog_kind = request->filter == SEARCH_ARTISTS  ? ITEM_ARTIST
                                    : request->filter == SEARCH_ALBUMS ? ITEM_ALBUM
                                                                       : ITEM_PLAYLIST;
            bool ok = catalog ? catalog_item_parse(yyjson_arr_get(items, i), catalog_kind, &item)
                              : parse_item(yyjson_arr_get(items, i), request->kind, &item);

            if (ok &&
                (request->kind != BROWSE_PROFILE_PLAYLISTS || (request->owner_id[0] && item.public_playlist &&
                                                               !strcmp(item.owner_id, request->owner_id)))) {
                if (request->kind == BROWSE_ALBUM_TRACKS && !item.album_id[0] &&
                    spotify_id_valid(request->id)) {
                    snprintf(item.album_id, sizeof(item.album_id), "%s", request->id);
                    copy_utf8(item.album_title, sizeof(item.album_title), request->title);
                }

                parsed.items[parsed.count++] = item;
            }
        }

        if (request->kind == BROWSE_SEARCH && request->filter == SEARCH_ALL && !request->offset) {
            parsed.artist_count = parse_search_section(response, "artists", ITEM_ARTIST, parsed.artists);
            parsed.album_count = parse_search_section(response, "albums", ITEM_ALBUM, parsed.albums);
            parsed.playlist_count =
                parse_search_section(response, "playlists", ITEM_PLAYLIST, parsed.playlists);
        }

        *page = parsed;
    }

    yyjson_doc_free(doc);

    return valid;
}

void browser_reset(Browser *browser) {
    memset(browser, 0, sizeof(*browser));
    browser->selected = -1;
}

void browser_commit(Browser *browser, const BrowseRequest *request, const BrowsePage *page) {
    browser->request = *request;
    browser->page = *page;
    browser->selected = -1;
    browser->loaded = true;
}

bool browser_select(Browser *browser, int index) {
    if (index < -1 || (index >= 0 && (unsigned)index >= browser->page.count)) {
        return false;
    }

    browser->selected = index;

    return true;
}

const CatalogItem *browser_selected(const Browser *browser) {
    if (browser->selected < 0 || (unsigned)browser->selected >= browser->page.count) {
        return NULL;
    }

    return &browser->page.items[browser->selected];
}

bool browser_page_request(const Browser *browser, int direction, BrowseRequest *request) {
    if (!browser->loaded || !browser->page.limit || browser->page.limit > BROWSE_PAGE_SIZE ||
        (direction != -1 && direction != 1)) {
        return false;
    }

    if (direction == 1 &&
        (!browser->page.has_next ||
         browser->request.offset > browse_maximum_offset(browser->request.kind) - browser->page.limit)) {
        return false;
    }

    if (direction == -1 && !browser->request.offset) {
        return false;
    }

    *request = browser->request;

    if (direction == 1) {
        request->offset += browser->page.limit;
    }
    if (direction == -1) {
        request->offset = request->offset > browser->page.limit ? request->offset - browser->page.limit : 0;
    }

    return true;
}

bool browser_child_request(const Browser *browser, BrowseRequest *request) {
    const CatalogItem *item = browser_selected(browser);
    return item && item_browse_request(item, request);
}

bool item_browse_request(const CatalogItem *item, BrowseRequest *request) {
    if ((item->kind != ITEM_ALBUM && item->kind != ITEM_PLAYLIST && item->kind != ITEM_ARTIST) ||
        !spotify_id_valid(item->id)) {
        return false;
    }

    memset(request, 0, sizeof(*request));
    request->kind = item->kind == ITEM_ALBUM    ? BROWSE_ALBUM_TRACKS
                    : item->kind == ITEM_ARTIST ? BROWSE_ARTIST_ALBUMS
                                                : BROWSE_PLAYLIST_TRACKS;
    snprintf(request->id, sizeof(request->id), "%s", item->id);
    copy_utf8(request->title, sizeof(request->title), item->title);
    copy_utf8(request->artwork, sizeof(request->artwork), item->artwork);

    if (item->kind == ITEM_PLAYLIST) {
        copy_utf8(request->owner_id, sizeof(request->owner_id), item->owner_id);
    }

    return true;
}

void browse_playlist_owner(const char *owner_id, const char *detail, const char *my_id, const char *my_name,
                           char *out, size_t capacity) {
    if (!out || !capacity) {
        return;
    }

    out[0] = 0;

    if (!owner_id || !owner_id[0]) {
        return;
    }

    if (!strcmp(owner_id, "spotify")) {
        copy_utf8(out, capacity, "Spotify");
        return;
    }

    if (my_id && my_id[0] && !strcmp(owner_id, my_id)) {
        copy_utf8(out, capacity, my_name ? my_name : "");
        return;
    }

    // NOTE: Local Soundlab mixes are not Spotify playlists and their detail lists artists.
    if (!strcmp(owner_id, "soundlab")) {
        return;
    }

    copy_utf8(out, capacity, detail ? detail : "");
}
