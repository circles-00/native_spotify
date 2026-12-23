#include "playlist_source.h"
#include "platform.h"
#include "core.h"
#include "spotify_bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// NOTE: The spclient source, through the librespot bridge. Used only while the bridge is signed in;
// any failure here hands the call to the next source.

// A snapshot from this source starts with this, so it never equals a Web API snapshot_id.
#define SPCLIENT_SNAPSHOT_PREFIX "sp:"
// Library pages after the first reuse the list the first page read, for this long.
#define SPCLIENT_ROOTLIST_REUSE_MS 60000u

typedef struct {
    CatalogItem *items;
    unsigned count;
    char account[64];
    uint64_t fetched_ms;
} Rootlist;

#define PROFILE_PLAYLIST_SLOTS 4

typedef struct {
    CatalogItem *items;
    unsigned count;
    char user[64];
    uint64_t fetched_ms;
} ProfilePlaylists;

static Rootlist rootlist;
static ProfilePlaylists profile_lists[PROFILE_PLAYLIST_SLOTS];

static ProfilePlaylists *find_profile_playlists_locked(const char *user) {
    for (unsigned i = 0; i < PROFILE_PLAYLIST_SLOTS; ++i) {
        if (profile_lists[i].items && !strcmp(profile_lists[i].user, user)) {
            return &profile_lists[i];
        }
    }

    return NULL;
}

static bool refresh_profile_playlists(Spotify *spotify, const char *user) {
    CatalogItem *items = calloc(PLAYLIST_SOURCE_LIBRARY_LIMIT, sizeof(*items));

    if (!items) {
        return false;
    }

    unsigned count = 0;
    char error[160] = {0};

    if (!bridge_profile_playlists(user, items, PLAYLIST_SOURCE_LIBRARY_LIMIT, &count, error, sizeof(error))) {
        free(items);
        snprintf(spotify->message, sizeof(spotify->message), "%s", error);
        return false;
    }

    platform_lock();
    ProfilePlaylists *slot = find_profile_playlists_locked(user);

    if (!slot) {
        slot = &profile_lists[0];

        for (unsigned i = 0; i < PROFILE_PLAYLIST_SLOTS; ++i) {
            if (!profile_lists[i].items) {
                slot = &profile_lists[i];
                break;
            }

            if (profile_lists[i].fetched_ms < slot->fetched_ms) {
                slot = &profile_lists[i];
            }
        }

        free(slot->items);
    } else {
        free(slot->items);
    }

    slot->items = items;
    slot->count = count;
    slot->fetched_ms = platform_milliseconds();
    copy_utf8(slot->user, sizeof(slot->user), user);
    platform_unlock();
    return true;
}

static bool spclient_available(void) {
    return bridge_built() && bridge_has_login();
}

// Reads the whole list on the first page, so a full library costs one request instead of one per page.
static bool refresh_rootlist(Spotify *spotify) {
    CatalogItem *items = calloc(PLAYLIST_SOURCE_LIBRARY_LIMIT, sizeof(*items));

    if (!items) {
        return false;
    }

    char error[160] = {0};
    char account[sizeof(rootlist.account)] = {0};
    unsigned count = bridge_rootlist_account(items, PLAYLIST_SOURCE_LIBRARY_LIMIT, account, sizeof(account),
                                             spotify->timeout_ms, error, sizeof(error));

    if (!count) {
        free(items);
        snprintf(spotify->message, sizeof(spotify->message), "%s", error);
        return false;
    }

    platform_lock();
    free(rootlist.items);
    rootlist.items = items;
    rootlist.count = count;
    rootlist.fetched_ms = platform_milliseconds();
    copy_utf8(rootlist.account, sizeof(rootlist.account), account);
    platform_unlock();

    return true;
}

static bool profile_page_from_items(const CatalogItem *items, unsigned count, const char *owner,
                                    bool filter_owner, const BrowseRequest *request, BrowsePage *page) {
    if (!request || !page) {
        return false;
    }

    memset(page, 0, sizeof(*page));
    unsigned total = 0;

    for (unsigned i = 0; items && i < count; ++i) {
        const CatalogItem *item = &items[i];

        if (filter_owner &&
            (!item->public_playlist || !owner || !owner[0] || strcmp(item->owner_id, owner))) {
            continue;
        }

        if (total >= request->offset && page->count < BROWSE_PAGE_SIZE) {
            page->items[page->count++] = *item;
        }

        ++total;
    }

    page->offset = request->offset;
    page->limit = BROWSE_PAGE_SIZE;
    page->total = total;
    page->has_next = request->offset + page->count < total;
    return true;
}

bool playlist_spclient_profile_page(const CatalogItem *items, unsigned count, const char *account,
                                    const BrowseRequest *request, BrowsePage *page) {
    if (!request || !page || request->kind != BROWSE_PROFILE_PLAYLISTS || request->query[0]) {
        return false;
    }

    if (account && account[0] && request->owner_id[0] && strcmp(account, request->owner_id)) {
        return false;
    }

    const char *owner = request->owner_id[0] ? request->owner_id : account;

    if (!owner || !owner[0]) {
        return false;
    }

    return profile_page_from_items(items, count, owner, true, request, page);
}

static bool spclient_library_page(Spotify *spotify, const BrowseRequest *request, BrowsePage *page) {
    bool library = request->kind == BROWSE_PLAYLISTS;
    bool profile = request->kind == BROWSE_PROFILE_PLAYLISTS && !request->query[0];
    bool profile_user = request->kind == BROWSE_PROFILE_PLAYLISTS && request->query[0];

    if (!library && !profile && !profile_user) {
        return false;
    }

    if (profile_user) {
        platform_lock();
        ProfilePlaylists *cached = find_profile_playlists_locked(request->query);
        uint64_t now = platform_milliseconds();
        bool fresh =
            cached && now >= cached->fetched_ms && now - cached->fetched_ms < SPCLIENT_ROOTLIST_REUSE_MS;
        platform_unlock();

        if (!fresh && !refresh_profile_playlists(spotify, request->query)) {
            return false;
        }

        platform_lock();
        cached = find_profile_playlists_locked(request->query);
        bool built = false;

        if (cached) {
            bridge_refresh_playlist_covers(cached->items, cached->count);
            built = profile_page_from_items(cached->items, cached->count, NULL, false, request, page);
        }

        platform_unlock();

        if (!built) {
            return false;
        }

        spotify->message[0] = 0;
        return true;
    }

    platform_lock();
    uint64_t now = platform_milliseconds();
    // A profile listing can reuse the sidebar's fresh rootlist; only the library first page forces
    // a fresh read. Cached covers are filled in place, so a finished cover does not force a refetch.
    bool reuse = rootlist.items && now >= rootlist.fetched_ms &&
                 now - rootlist.fetched_ms < SPCLIENT_ROOTLIST_REUSE_MS &&
                 (request->offset > 0 || profile);
    platform_unlock();

    if (!reuse && !refresh_rootlist(spotify)) {
        return false;
    }

    platform_lock();
    bridge_refresh_playlist_covers(rootlist.items, rootlist.count);

    if (profile) {
        bool built =
            playlist_spclient_profile_page(rootlist.items, rootlist.count, rootlist.account, request, page);
        platform_unlock();

        if (!built) {
            return false;
        }

        spotify->message[0] = 0;
        return true;
    }

    memset(page, 0, sizeof(*page));
    unsigned offset = request->offset < rootlist.count ? request->offset : rootlist.count;
    unsigned remaining = rootlist.count - offset;
    unsigned count = remaining < BROWSE_PAGE_SIZE ? remaining : BROWSE_PAGE_SIZE;

    if (count) {
        memcpy(page->items, rootlist.items + offset, count * sizeof(*page->items));
    }

    page->count = count;
    page->offset = offset;
    page->limit = BROWSE_PAGE_SIZE;
    page->total = rootlist.count;
    page->has_next = offset + count < rootlist.count;
    platform_unlock();

    spotify->message[0] = 0;
    return true;
}

static bool spclient_tracks_page(Spotify *spotify, const BrowseRequest *request, TrackPage *page) {
    if (request->kind != BROWSE_PLAYLIST_TRACKS) {
        return false;
    }

    BridgePlaylistPage *window = calloc(1, sizeof(*window));

    if (!window) {
        return false;
    }

    bool ok = bridge_playlist_page(request->id, request->offset, TRACKS_PAGE_SIZE, true, spotify->timeout_ms,
                                   window, spotify->message, sizeof(spotify->message));

    // NOTE: A window that moved nowhere, or whose songs Spotify could not describe, is a failure,
    // so the Web API gets a chance instead of the playlist showing up empty.
    bool stalled = ok && !window->scanned && request->offset < window->total;
    bool undescribed = ok && window->track_ids > 0 && !window->count;

    if (!ok || stalled || undescribed) {
        free(window);
        return false;
    }

    memset(page, 0, sizeof(*page));
    memcpy(page->items, window->items, window->count * sizeof(*page->items));
    page->count = window->count;
    page->scanned = window->scanned;
    page->total = window->total;
    page->has_next = request->offset + window->scanned < window->total;
    free(window);

    spotify->message[0] = 0;
    return true;
}

static bool spclient_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity,
                              char artwork[ARTWORK_URL_CAPACITY]) {
    BridgePlaylistPage *header = calloc(1, sizeof(*header));

    if (!header) {
        return false;
    }

    bool ok = bridge_playlist_page(id, 0, 1, false, spotify->timeout_ms, header, spotify->message,
                                   sizeof(spotify->message)) &&
              header->revision[0];

    if (ok) {
        int length = snprintf(out, capacity, "%s%s", SPCLIENT_SNAPSHOT_PREFIX, header->revision);
        ok = length > 0 && (size_t)length < capacity;
    }

    if (ok && artwork) {
        copy_utf8(artwork, ARTWORK_URL_CAPACITY, header->artwork);
    }

    free(header);
    return ok;
}

// Removes the first copy of a song through spclient. The spclient edit needs the item's position,
// so the playlist is scanned page by page until the song is found.
static bool spclient_remove_track(Spotify *spotify, const char *playlist_id, const char *track_id) {
    char uri[64];
    snprintf(uri, sizeof(uri), "spotify:track:%s", track_id);

    BridgePlaylistPage *window = calloc(1, sizeof(*window));

    if (!window) {
        return false;
    }

    bool removed = false;
    unsigned offset = 0;

    for (;;) {
        if (!bridge_playlist_page(playlist_id, offset, TRACKS_PAGE_SIZE, false, spotify->timeout_ms, window,
                                  spotify->message, sizeof(spotify->message))) {
            break;
        }

        unsigned position = 0;
        bool found = false;

        for (unsigned i = 0; i < window->item_count; ++i) {
            if (!strcmp(window->item_uris[i], uri)) {
                position = offset + i;
                found = true;
                break;
            }
        }

        if (found) {
            removed = bridge_playlist_remove_at(playlist_id, uri, position, spotify->timeout_ms,
                                                spotify->message, sizeof(spotify->message));
            break;
        }

        if (!window->scanned || offset + window->scanned >= window->total) {
            break;
        }

        offset += window->scanned;
    }

    free(window);
    return removed;
}

const PlaylistSource playlist_source_spclient = {
    .name = "spclient",
    .available = spclient_available,
    .library_page = spclient_library_page,
    .tracks_page = spclient_tracks_page,
    .snapshot = spclient_snapshot,
    .remove_track = spclient_remove_track,
};
