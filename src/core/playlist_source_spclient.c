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
    uint64_t fetched_ms;
} Rootlist;

static Rootlist rootlist;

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
    unsigned count =
        bridge_rootlist(items, PLAYLIST_SOURCE_LIBRARY_LIMIT, spotify->timeout_ms, error, sizeof(error));

    if (!count) {
        free(items);
        snprintf(spotify->message, sizeof(spotify->message), "%s", error);
        return false;
    }

    platform_lock();
    free(rootlist.items);
    rootlist = (Rootlist){.items = items, .count = count, .fetched_ms = platform_milliseconds()};
    platform_unlock();

    return true;
}

static bool spclient_library_page(Spotify *spotify, const BrowseRequest *request, BrowsePage *page) {
    if (request->kind != BROWSE_PLAYLISTS) {
        return false;
    }

    platform_lock();
    uint64_t now = platform_milliseconds();
    bool reuse =
        request->offset > 0 && rootlist.items && now - rootlist.fetched_ms < SPCLIENT_ROOTLIST_REUSE_MS;
    platform_unlock();

    if (!reuse && !refresh_rootlist(spotify)) {
        return false;
    }

    memset(page, 0, sizeof(*page));
    platform_lock();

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

const PlaylistSource playlist_source_spclient = {
    .name = "spclient",
    .available = spclient_available,
    .library_page = spclient_library_page,
    .tracks_page = spclient_tracks_page,
    .snapshot = spclient_snapshot,
};
