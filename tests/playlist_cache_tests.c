#include "app_content_internal.h"
#include "cache_ttl.h"
#include "playlist_source.h"
#include "playlist_track_cache.h"
#include "spotify_bridge.h"
#include "test_storage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static unsigned checks;

#define CHECK(expression)                                                                                    \
    do {                                                                                                     \
        ++checks;                                                                                            \
        if (!(expression)) {                                                                                 \
            fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expression);                          \
            exit(1);                                                                                         \
        }                                                                                                    \
    } while (0)

#define PLAYLIST_ID "37i9dQZF1DXcBWIGoYBM5M"
#define OTHER_ID "0000000000000000000002"
#define SONG_ID "0000000000000000000001"

static void test_ttl_boundaries(void) {
    int64_t now = 1700000000;

    CHECK(content_cache_fresh(now, now));
    CHECK(content_cache_fresh(now - CONTENT_CACHE_TTL_SECONDS + 1, now));
    CHECK(!content_cache_fresh(now - CONTENT_CACHE_TTL_SECONDS, now));
    CHECK(!content_cache_fresh(0, now));

    // A save time ahead of the clock (the clock moved back) is not trusted.
    CHECK(!content_cache_fresh(now + 5, now));
}

static CatalogItem song(void) {
    CatalogItem item = {.kind = ITEM_TRACK, .playable = true, .duration_ms = 215000, .track_number = 3};
    snprintf(item.id, sizeof(item.id), "%s", SONG_ID);
    snprintf(item.title, sizeof(item.title), "Song");
    snprintf(item.detail, sizeof(item.detail), "Artist");
    snprintf(item.isrc, sizeof(item.isrc), "USABC2400001");
    snprintf(item.album_title, sizeof(item.album_title), "Album");
    snprintf(item.artwork, sizeof(item.artwork), "https://i.scdn.co/image/ab67616d0000b273");
    item.explicit_content = true;
    return item;
}

static void test_saved_songs_round_trip(void) {
    CatalogItem items[2] = {song(), song()};
    snprintf(items[1].title, sizeof(items[1].title), "Second");
    items[1].playable = false;

    CHECK(playlist_track_cache_save("listener", PLAYLIST_ID, "sp:abc", 1234, items, 2));

    PlaylistTrackCache loaded;
    CHECK(playlist_track_cache_load("listener", PLAYLIST_ID, &loaded));
    CHECK(loaded.count == 2);
    CHECK(loaded.saved_at == 1234);
    CHECK(!strcmp(loaded.snapshot, "sp:abc"));
    CHECK(!strcmp(loaded.items[0].isrc, "USABC2400001"));
    CHECK(loaded.items[0].duration_known && loaded.items[0].duration_ms == 215000);
    CHECK(loaded.items[0].explicit_content && loaded.items[0].track_number == 3);
    CHECK(!strcmp(loaded.items[1].title, "Second") && !loaded.items[1].playable);
    free(loaded.items);

    // Another account never sees this account's saved songs.
    CHECK(!playlist_track_cache_load("someone-else", PLAYLIST_ID, &loaded));
    CHECK(loaded.items == NULL);

    // A playlist that never was saved is a miss, even when it shares nothing with the saved one.
    CHECK(!playlist_track_cache_load("listener", OTHER_ID, &loaded));

    // An edit drops the saved songs.
    playlist_track_cache_forget(PLAYLIST_ID);
    CHECK(!playlist_track_cache_load("listener", PLAYLIST_ID, &loaded));

    // Sign-out drops every saved playlist.
    CHECK(playlist_track_cache_save("listener", PLAYLIST_ID, "sp:abc", 1234, items, 2));
    playlist_track_cache_clear();
    CHECK(!playlist_track_cache_load("listener", PLAYLIST_ID, &loaded));

    // Nothing is saved without an account or a snapshot to check it against later.
    CHECK(!playlist_track_cache_save("", PLAYLIST_ID, "sp:abc", 1234, items, 2));
    CHECK(!playlist_track_cache_save("listener", PLAYLIST_ID, "", 1234, items, 2));
}

static unsigned first_calls;
static unsigned second_calls;
static bool first_answers;

static bool always(void) {
    return true;
}

static bool first_tracks(Spotify *spotify, const BrowseRequest *request, TrackPage *page) {
    (void)spotify;
    (void)request;
    ++first_calls;
    page->count = 1;
    return first_answers;
}

static bool second_tracks(Spotify *spotify, const BrowseRequest *request, TrackPage *page) {
    (void)spotify;
    (void)request;
    ++second_calls;
    page->count = 2;
    return true;
}

static bool first_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity,
                           char artwork[ARTWORK_URL_CAPACITY]) {
    (void)spotify;
    (void)id;
    (void)artwork;
    ++first_calls;
    snprintf(out, capacity, "sp:first");
    return first_answers;
}

static bool second_snapshot(Spotify *spotify, const char *id, char *out, size_t capacity,
                            char artwork[ARTWORK_URL_CAPACITY]) {
    (void)spotify;
    (void)id;
    (void)artwork;
    ++second_calls;
    snprintf(out, capacity, "web");
    return true;
}

static void test_sources_fall_back_in_order(void) {
    const PlaylistSource first = {
        .name = "first", .available = always, .tracks_page = first_tracks, .snapshot = first_snapshot};
    const PlaylistSource second = {
        .name = "second", .available = always, .tracks_page = second_tracks, .snapshot = second_snapshot};
    const PlaylistSource *sources[] = {&first, &second};
    Spotify spotify = {0};
    BrowseRequest request = {.kind = BROWSE_PLAYLIST_TRACKS};
    TrackPage page = {0};
    char snapshot[64];

    // The first source answering means the second is never asked.
    first_answers = true;
    CHECK(playlist_sources_tracks_page(sources, 2, &spotify, &request, &page));
    CHECK(page.count == 1 && first_calls == 1 && second_calls == 0);

    // A failing first source hands the call to the next one.
    first_answers = false;
    CHECK(playlist_sources_tracks_page(sources, 2, &spotify, &request, &page));
    CHECK(page.count == 2 && first_calls == 2 && second_calls == 1);

    CHECK(playlist_sources_snapshot(sources, 2, &spotify, PLAYLIST_ID, snapshot, sizeof(snapshot), NULL));
    CHECK(!strcmp(snapshot, "web"));

    // With no source answering, no stale snapshot is left behind.
    CHECK(!playlist_sources_snapshot(sources, 1, &spotify, PLAYLIST_ID, snapshot, sizeof(snapshot), NULL));
    CHECK(snapshot[0] == 0);
}

static void test_web_api_is_the_only_source_without_bridge_login(void) {
    const PlaylistSource *sources[PLAYLIST_SOURCE_COUNT];

    // The test data directory holds no bridge sign-in.
    unsigned count = playlist_source_order(sources);

    CHECK(count == 1);
    CHECK(sources[0] == &playlist_source_webapi);
}

static void test_bridge_rootlist_parse(void) {
    const char *json =
        "{\"playlists\":["
        "{\"id\":\"" PLAYLIST_ID "\",\"name\":\"Mine\",\"owner_id\":\"listener\","
        "\"owner_name\":\"Listener\",\"public\":true,"
        "\"image\":\"https://i.scdn.co/image/ab67706c0000\"},"
        "{\"id\":\"bad\",\"name\":\"Skipped\"},"
        "{\"id\":\"" OTHER_ID "\",\"name\":\"\"},"
        "{\"id\":\"" OTHER_ID "\",\"name\":\"Theirs\",\"owner_id\":\"friend\",\"public\":false}"
        "]}";
    CatalogItem items[4];

    CHECK(bridge_parse_rootlist(json, items, 4) == 2);
    CHECK(items[0].kind == ITEM_PLAYLIST && items[0].public_playlist);
    CHECK(!strcmp(items[0].detail, "Listener") && !strcmp(items[0].owner_id, "listener"));
    CHECK(!strcmp(items[0].artwork, "https://i.scdn.co/image/ab67706c0000"));
    CHECK(!strcmp(items[1].title, "Theirs") && !items[1].public_playlist);
    CHECK(bridge_parse_rootlist(json, items, 1) == 1);
    CHECK(bridge_parse_rootlist("not json", items, 4) == 0);
}

static void test_bridge_playlist_page_parse(void) {
    const char *json = "{\"revision\":\"00ab\",\"name\":\"Mix\",\"owner_id\":\"spotify\",\"total\":120,"
                       "\"scanned\":50,\"track_ids\":2,\"tracks\":["
                       "{\"id\":\"" SONG_ID "\",\"isrc\":\"USABC2400001\",\"title\":\"Song\","
                       "\"artist\":\"Artist\",\"duration_ms\":1000}"
                       "]}";
    BridgePlaylistPage *page = calloc(1, sizeof(*page));

    CHECK(page != NULL);
    CHECK(bridge_parse_playlist_page(json, page));
    CHECK(!strcmp(page->revision, "00ab") && !strcmp(page->owner_id, "spotify"));
    CHECK(page->total == 120 && page->scanned == 50 && page->track_ids == 2);
    CHECK(page->count == 1 && !strcmp(page->items[0].isrc, "USABC2400001"));
    CHECK(!bridge_parse_playlist_page("[]", page));
    free(page);
}

static void sign_in_with_sidebar(unsigned count) {
    app_reset_session();
    app_state.view.authenticated = true;
    app_state.view.profile.loaded = true;
    snprintf(app_state.view.profile.id, sizeof(app_state.view.profile.id), "listener");

    static BrowsePage page;
    memset(&page, 0, sizeof(page));
    page.count = count;
    page.total = count;
    page.limit = count;

    for (unsigned i = 0; i < count; ++i) {
        page.items[i] = (CatalogItem){.kind = ITEM_PLAYLIST};
        snprintf(page.items[i].id, sizeof(page.items[i].id), "00000000000000000000%02u", i);
        snprintf(page.items[i].title, sizeof(page.items[i].title), "Playlist %u", i);
    }

    content_store_library_playlists_locked(&page, 0, false);
    app_state.view.recent_count = 1;
    app_state.view.recent_loaded = true;
    app_state.view.recent[0] = song();
}

static void test_startup_cache_freshness(void) {
    int64_t now = (int64_t)time(NULL);

    sign_in_with_sidebar(3);
    app_state.library_synced_at = now - 60;
    app_state.home_synced_at = now - 120;
    CHECK(app_startup_cache_fresh_locked(now));
    app_save_startup_cache();

    // A restart shows the whole sidebar and Home from the file, still fresh.
    app_reset_session();
    CHECK(!app_startup_cache_fresh_locked(now));
    app_load_startup_cache_locked();
    CHECK(app_state.view.playlists.count == 3 && !app_state.view.playlists.more);
    CHECK(app_state.library_synced_at == now - 60 && app_state.home_synced_at == now - 120);
    CHECK(app_startup_cache_fresh_locked(now));

    // Once the TTL passes, the same cache is shown but counts as stale.
    CHECK(!app_startup_cache_fresh_locked(now + CONTENT_CACHE_TTL_SECONDS));

    // Home that Spotify never confirmed keeps the cache stale.
    sign_in_with_sidebar(2);
    app_state.library_synced_at = now;
    app_state.home_synced_at = 0;
    CHECK(!app_startup_cache_fresh_locked(now));

    // A sidebar still loading more pages is not saved as the whole list.
    app_state.home_synced_at = now;
    app_state.view.playlists.more = true;
    CHECK(!app_startup_cache_fresh_locked(now));
    app_save_startup_cache();
    app_reset_session();
    app_load_startup_cache_locked();
    CHECK(!app_startup_cache_fresh_locked(now));
}

static void test_old_startup_cache_counts_as_stale(void) {
    char path[PLATFORM_PATH_CAPACITY];
    int64_t now = (int64_t)time(NULL);

    CHECK(content_cache_path(path, "startup_cache.json"));
    CHECK(platform_write_file(path, "{\"playlists\":[{\"id\":\"0000000000000000000000\",\"title\":\"Old\"}],"
                                    "\"recent\":[{\"id\":\"" SONG_ID "\",\"title\":\"Song\"}]}"));

    app_reset_session();
    app_load_startup_cache_locked();
    CHECK(app_state.view.playlists.count == 1);
    CHECK(!app_startup_cache_fresh_locked(now));
}

int main(void) {
    if (!test_storage_init()) {
        fprintf(stderr, "could not create test storage\n");
        return 1;
    }

    test_ttl_boundaries();
    test_saved_songs_round_trip();
    test_sources_fall_back_in_order();
    test_web_api_is_the_only_source_without_bridge_login();
    test_bridge_rootlist_parse();
    test_bridge_playlist_page_parse();
    test_startup_cache_freshness();
    test_old_startup_cache_counts_as_stale();

    printf("%u playlist cache checks passed\n", checks);
    return 0;
}
