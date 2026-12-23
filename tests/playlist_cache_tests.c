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

#if defined(__GNUC__) || defined(__clang__)
#define TEST_BRIDGE_COVER_OVERRIDE 1

typedef struct {
    const char *id;
    const char *artwork;
} TestCachedPlaylistCover;

static TestCachedPlaylistCover test_cached_covers[4];
static unsigned test_cached_cover_count;

unsigned content_refresh_cached_playlist_covers(CatalogItem *items, unsigned count) {
    if (!test_cached_cover_count) {
        return bridge_refresh_playlist_covers(items, count);
    }

    unsigned changed = 0;

    for (unsigned i = 0; items && i < count; ++i) {
        if (items[i].kind != ITEM_PLAYLIST || items[i].artwork[0]) {
            continue;
        }

        for (unsigned j = 0; j < test_cached_cover_count; ++j) {
            if (strcmp(test_cached_covers[j].id, items[i].id)) {
                continue;
            }

            snprintf(items[i].artwork, sizeof(items[i].artwork), "%s", test_cached_covers[j].artwork);
            ++changed;
            break;
        }
    }

    return changed;
}

static void set_test_cached_cover(const char *id, const char *artwork) {
    if (test_cached_cover_count < sizeof(test_cached_covers) / sizeof(test_cached_covers[0])) {
        test_cached_covers[test_cached_cover_count++] =
            (TestCachedPlaylistCover){.id = id, .artwork = artwork};
    }
}

static void clear_test_cached_covers(void) {
    memset(test_cached_covers, 0, sizeof(test_cached_covers));
    test_cached_cover_count = 0;
}
#endif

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

static void test_playlist_invalidate_drops_caches(void) {
    app_reset_session();

    BrowseRequest request = {.kind = BROWSE_PLAYLIST_TRACKS};
    snprintf(request.id, sizeof(request.id), "%s", PLAYLIST_ID);
    BrowseRequest other = {.kind = BROWSE_PLAYLIST_TRACKS};
    snprintf(other.id, sizeof(other.id), "%s", OTHER_ID);
    BrowsePage page = {.count = 1, .limit = 1, .total = 1};
    page.items[0] = song();
    browse_cache_store(&app_state.browse_cache, &request, &page, platform_milliseconds());
    browse_cache_store(&app_state.browse_cache, &other, &page, platform_milliseconds());

    CatalogItem items[1] = {song()};
    CHECK(playlist_track_cache_save("listener", PLAYLIST_ID, "sp:abc", 1234, items, 1));

    app_state.track_cache[0] = (TrackCacheEntry){.used = 1};
    snprintf(app_state.track_cache[0].id, sizeof(app_state.track_cache[0].id), "%s", PLAYLIST_ID);

    BrowsePage cached;
    CHECK(browse_cache_get(&app_state.browse_cache, &request, platform_milliseconds(), &cached));

    // An edit made outside the playlist jobs drops every cached copy of that playlist.
    app_playlist_invalidate(PLAYLIST_ID);

    uint64_t now = platform_milliseconds();
    CHECK(!browse_cache_get(&app_state.browse_cache, &request, now, &cached));
    CHECK(app_state.track_cache[0].id[0] == 0);

    PlaylistTrackCache loaded;
    CHECK(!playlist_track_cache_load("listener", PLAYLIST_ID, &loaded));

    // Other playlists keep their cache.
    CHECK(browse_cache_get(&app_state.browse_cache, &other, now, &cached));

    // An empty or missing id is ignored.
    app_playlist_invalidate("");
    app_playlist_invalidate(NULL);
    CHECK(browse_cache_get(&app_state.browse_cache, &other, now, &cached));
    app_reset_session();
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

static bool first_library(Spotify *spotify, const BrowseRequest *request, BrowsePage *page) {
    (void)spotify;
    (void)request;
    (void)page;
    ++first_calls;
    return first_answers;
}

static bool second_library(Spotify *spotify, const BrowseRequest *request, BrowsePage *page) {
    (void)spotify;
    (void)request;
    ++second_calls;
    page->count = 3;
    return true;
}

static void test_profile_sources_fall_back_in_order(void) {
    const PlaylistSource first = {.name = "first", .available = always, .library_page = first_library};
    const PlaylistSource second = {.name = "second", .available = always, .library_page = second_library};
    const PlaylistSource *sources[] = {&first, &second};
    Spotify spotify = {0};
    BrowseRequest request = {.kind = BROWSE_PROFILE_PLAYLISTS};
    BrowsePage page = {0};

    first_answers = false;
    first_calls = 0;
    second_calls = 0;
    CHECK(playlist_sources_library_page(sources, 2, &spotify, &request, &page));
    CHECK(first_calls == 1 && second_calls == 1 && page.count == 3);

    // A profile listing with an owner query falls back the same way; the spclient source itself
    // refuses it so the Web API answers.
    snprintf(request.query, sizeof(request.query), "friend");
    first_answers = true;
    CHECK(playlist_sources_library_page(sources, 2, &spotify, &request, &page));
    CHECK(first_calls == 2 && second_calls == 1);
}

static bool first_remove(Spotify *spotify, const char *playlist_id, const char *track_id) {
    (void)spotify;
    (void)playlist_id;
    (void)track_id;
    ++first_calls;
    return first_answers;
}

static bool second_remove(Spotify *spotify, const char *playlist_id, const char *track_id) {
    (void)spotify;
    (void)playlist_id;
    (void)track_id;
    ++second_calls;
    return true;
}

static void test_remove_falls_back_in_order(void) {
    const PlaylistSource first = {.name = "first", .available = always, .remove_track = first_remove};
    const PlaylistSource second = {.name = "second", .available = always, .remove_track = second_remove};
    const PlaylistSource page_only = {.name = "page-only", .available = always};
    const PlaylistSource *sources[] = {&first, &second};
    Spotify spotify = {0};

    first_calls = 0;
    second_calls = 0;

    // The first source removing the song means the second is never asked.
    first_answers = true;
    CHECK(playlist_sources_remove_track(sources, 2, &spotify, PLAYLIST_ID, SONG_ID));
    CHECK(first_calls == 1 && second_calls == 0);

    // A failing first source hands the removal to the next one.
    first_answers = false;
    CHECK(playlist_sources_remove_track(sources, 2, &spotify, PLAYLIST_ID, SONG_ID));
    CHECK(first_calls == 2 && second_calls == 1);

    // A source that cannot remove songs is skipped, and no source removing it reports failure.
    const PlaylistSource *mixed[] = {&page_only, &first};
    CHECK(!playlist_sources_remove_track(mixed, 2, &spotify, PLAYLIST_ID, SONG_ID));
    CHECK(first_calls == 3 && second_calls == 1);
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
        "{\"user\":\"listener\",\"playlists\":["
        "{\"id\":\"" PLAYLIST_ID "\",\"name\":\"Mine\",\"owner_id\":\"listener\","
        "\"owner_name\":\"Listener\",\"public\":true,"
        "\"image\":\"https://i.scdn.co/image/ab67706c0000\"},"
        "{\"id\":\"bad\",\"name\":\"Skipped\"},"
        "{\"id\":\"" OTHER_ID "\",\"name\":\"\"},"
        "{\"id\":\"" OTHER_ID "\",\"name\":\"Theirs\",\"owner_id\":\"friend\",\"public\":false}"
        "]}";
    CatalogItem items[4];
    char account[32];

    CHECK(bridge_parse_rootlist(json, items, 4) == 2);
    CHECK(items[0].kind == ITEM_PLAYLIST && items[0].public_playlist);
    CHECK(!strcmp(items[0].detail, "Listener") && !strcmp(items[0].owner_id, "listener"));
    CHECK(!strcmp(items[0].artwork, "https://i.scdn.co/image/ab67706c0000"));
    CHECK(!strcmp(items[1].title, "Theirs") && !items[1].public_playlist);
    CHECK(bridge_parse_rootlist(json, items, 1) == 1);
    CHECK(bridge_parse_rootlist("not json", items, 4) == 0);

    CHECK(bridge_parse_rootlist_account(json, items, 4, account, sizeof(account)) == 2);
    CHECK(!strcmp(account, "listener"));
    CHECK(bridge_parse_rootlist_account("not json", items, 4, account, sizeof(account)) == 0);
    CHECK(account[0] == 0);
}

static void test_spclient_profile_page_filters_public_owned(void) {
    CatalogItem items[5] = {
        {.kind = ITEM_PLAYLIST,
         .id = PLAYLIST_ID,
         .title = "Public mine",
         .owner_id = "listener",
         .public_playlist = true},
        {.kind = ITEM_PLAYLIST,
         .id = OTHER_ID,
         .title = "Private mine",
         .owner_id = "listener",
         .public_playlist = false},
        {.kind = ITEM_PLAYLIST,
         .id = OTHER_ID,
         .title = "Public friend",
         .owner_id = "friend",
         .public_playlist = true},
        {.kind = ITEM_PLAYLIST,
         .id = OTHER_ID,
         .title = "Second public mine",
         .owner_id = "listener",
         .public_playlist = true},
        {.kind = ITEM_PLAYLIST,
         .id = OTHER_ID,
         .title = "Third public mine",
         .owner_id = "listener",
         .public_playlist = true},
    };
    BrowseRequest request = {.kind = BROWSE_PROFILE_PLAYLISTS, .offset = 0};
    BrowsePage page;

    CHECK(playlist_spclient_profile_page(items, 5, "listener", &request, &page));
    CHECK(page.total == 3 && page.count == 3 && !page.has_next);
    CHECK(!strcmp(page.items[0].title, "Public mine"));
    CHECK(!strcmp(page.items[1].title, "Second public mine"));
    CHECK(!strcmp(page.items[2].title, "Third public mine"));
    CHECK(page.offset == 0 && page.limit == BROWSE_PAGE_SIZE);

    // An account name from the bridge wins over the Web API profile ID fallback.
    request.offset = 1;
    CHECK(playlist_spclient_profile_page(items, 5, "listener", &request, &page));
    CHECK(page.total == 3 && page.count == 2 && !page.has_next);
    CHECK(!strcmp(page.items[0].title, "Second public mine"));

    // Without the bridge account, the request owner identifies the profile.
    request = (BrowseRequest){.kind = BROWSE_PROFILE_PLAYLISTS, .owner_id = "listener"};
    CHECK(playlist_spclient_profile_page(items, 5, "", &request, &page));
    CHECK(page.total == 3 && page.count == 3);

    // A different signed-in bridge account cannot answer this profile; the Web API does.
    request = (BrowseRequest){.kind = BROWSE_PROFILE_PLAYLISTS, .owner_id = "friend"};
    CHECK(!playlist_spclient_profile_page(items, 5, "listener", &request, &page));

    // Another user's profile is left to the Web API source.
    request = (BrowseRequest){.kind = BROWSE_PROFILE_PLAYLISTS, .query = "friend"};
    CHECK(!playlist_spclient_profile_page(items, 5, "listener", &request, &page));
    request = (BrowseRequest){.kind = BROWSE_PLAYLISTS};
    CHECK(!playlist_spclient_profile_page(items, 5, "listener", &request, &page));
    request = (BrowseRequest){.kind = BROWSE_PROFILE_PLAYLISTS};
    CHECK(!playlist_spclient_profile_page(items, 5, "", &request, &page));
}

static void test_profile_playlist_cache_keeps_each_profile(void) {
    BrowseCache cache = {0};
    BrowseRequest first = {.kind = BROWSE_PROFILE_PLAYLISTS};
    BrowseRequest second = {.kind = BROWSE_PROFILE_PLAYLISTS};
    BrowsePage first_page = {.count = 1, .limit = BROWSE_PAGE_SIZE, .total = 1};
    BrowsePage second_page = {.count = 2, .limit = BROWSE_PAGE_SIZE, .total = 2};
    BrowsePage cached;

    snprintf(first.query, sizeof(first.query), "friend");
    snprintf(second.query, sizeof(second.query), "other");
    snprintf(first_page.items[0].title, sizeof(first_page.items[0].title), "Friend");

    browse_cache_store(&cache, &first, &first_page, 1000);
    browse_cache_store(&cache, &second, &second_page, 1001);

    // Other profile listings are cached per query and ignore the owner id resolved from a header.
    BrowseRequest resolved = first;
    snprintf(resolved.owner_id, sizeof(resolved.owner_id), "friend");
    CHECK(browse_cache_get(&cache, &resolved, 1002, &cached));
    CHECK(cached.count == 1 && !strcmp(cached.items[0].title, "Friend"));
    CHECK(browse_cache_get(&cache, &second, 1002, &cached));
    CHECK(cached.count == 2);

    // Own profile listings keep their own slot.
    BrowseRequest own = {.kind = BROWSE_PROFILE_PLAYLISTS};
    CHECK(!browse_cache_get(&cache, &own, 1002, &cached));
    browse_cache_store(&cache, &own, &first_page, 1003);
    CHECK(browse_cache_get(&cache, &own, 1004, &cached));
}

static void test_profile_playlists_survive_web_api_header_failure(void) {
    Spotify spotify = {0};
    BrowsePage page = {.count = 1, .limit = BROWSE_PAGE_SIZE, .total = 1};
    page.items[0] = (CatalogItem){.kind = ITEM_PLAYLIST, .public_playlist = true};
    snprintf(page.items[0].id, sizeof(page.items[0].id), "%s", PLAYLIST_ID);
    snprintf(page.items[0].title, sizeof(page.items[0].title), "Bridge playlist");

    app_reset_session();
    app_state.view.authenticated = true;
    BrowseRequest own = {.kind = BROWSE_PROFILE_PLAYLISTS};
    BrowseRequest own_cached = own;
    snprintf(own_cached.owner_id, sizeof(own_cached.owner_id), "listener");
    browse_cache_store(&app_state.browse_cache, &own_cached, &page, platform_milliseconds());

    // The Web API profile header fails offline (no token), but the cached bridge listing opens.
    Job own_job = {.action = ACTION_BROWSE,
                   .browse = own,
                   .session = app_state.view.session_revision,
                   .browse_seq = app_state.browse_seq};
    content_handle_browse(&spotify, &own_job);
    CHECK(app_state.view.list.loaded && !app_state.view.list.loading);
    CHECK(app_state.collection_count == 1);
    CHECK(!strcmp(app_state.collection[0].title, "Bridge playlist"));
    CHECK(!app_state.view.profile.loaded && app_state.view.status[0] == 0);

    app_reset_session();
    app_state.view.authenticated = true;
    memset(&app_state.view.viewed_profile, 0, sizeof(app_state.view.viewed_profile));
    BrowseRequest other = {.kind = BROWSE_PROFILE_PLAYLISTS};
    snprintf(other.query, sizeof(other.query), "friend");
    snprintf(page.items[0].title, sizeof(page.items[0].title), "Friend playlist");
    snprintf(page.items[0].owner_id, sizeof(page.items[0].owner_id), "friend");
    BrowseRequest other_cached = other;
    snprintf(other_cached.owner_id, sizeof(other_cached.owner_id), "friend");
    browse_cache_store(&app_state.browse_cache, &other_cached, &page, platform_milliseconds());

    Job other_job = {.action = ACTION_BROWSE,
                     .browse = other,
                     .session = app_state.view.session_revision,
                     .browse_seq = app_state.browse_seq};
    content_handle_browse(&spotify, &other_job);
    CHECK(app_state.view.list.loaded && !app_state.view.list.loading);
    CHECK(app_state.collection_count == 1);
    CHECK(!strcmp(app_state.collection[0].title, "Friend playlist"));
    CHECK(!strcmp(app_state.view.list.request.owner_id, "friend"));
    CHECK(!app_state.view.viewed_profile.name[0]);

    // Without a cached listing the failure is still reported, not hidden.
    app_reset_session();
    app_state.view.authenticated = true;
    other_job.session = app_state.view.session_revision;
    other_job.browse_seq = app_state.browse_seq;
    content_handle_browse(&spotify, &other_job);
    CHECK(!app_state.view.list.loaded && !app_state.view.list.loading);
    CHECK(app_state.collection_count == 0 && app_state.view.status[0] != 0);
}

static void test_cached_playlist_page_keeps_known_artwork(void) {
    app_reset_session();
    app_state.view.authenticated = true;

    app_state.playlists = calloc(1, sizeof(*app_state.playlists));
    CHECK(app_state.playlists != NULL);
    app_state.playlist_capacity = 1;
    app_state.view.playlists.loaded = true;
    app_state.view.playlists.count = 1;
    app_state.playlists[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(app_state.playlists[0].id, sizeof(app_state.playlists[0].id), "%s", PLAYLIST_ID);
    snprintf(app_state.playlists[0].artwork, sizeof(app_state.playlists[0].artwork),
             "https://i.scdn.co/image/known-library");

    BrowseRequest library = {.kind = BROWSE_PLAYLISTS};
    BrowsePage library_page = {.count = 1, .limit = BROWSE_PAGE_SIZE, .total = 1};
    library_page.items[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(library_page.items[0].id, sizeof(library_page.items[0].id), "%s", PLAYLIST_ID);
    browse_cache_store(&app_state.browse_cache, &library, &library_page, platform_milliseconds());

    CHECK(app_browse(BROWSE_PLAYLISTS, NULL));
    CHECK(app_state.view.list.loaded && !app_state.view.list.loading);
    CHECK(app_state.collection_count == 1);
    CHECK(!strcmp(app_state.collection[0].artwork, "https://i.scdn.co/image/known-library"));

    app_reset_session();
    app_state.view.authenticated = true;
    app_state.collection = calloc(1, sizeof(*app_state.collection));
    CHECK(app_state.collection != NULL);
    app_state.collection_capacity = 1;
    app_state.collection_count = 1;
    app_state.collection[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(app_state.collection[0].id, sizeof(app_state.collection[0].id), "%s", OTHER_ID);
    snprintf(app_state.collection[0].artwork, sizeof(app_state.collection[0].artwork),
             "https://i.scdn.co/image/known-profile");

    BrowseRequest profile = {.kind = BROWSE_PROFILE_PLAYLISTS};
    snprintf(profile.query, sizeof(profile.query), "friend");
    BrowsePage profile_page = {.count = 1, .limit = BROWSE_PAGE_SIZE, .total = 1};
    profile_page.items[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(profile_page.items[0].id, sizeof(profile_page.items[0].id), "%s", OTHER_ID);
    browse_cache_store(&app_state.browse_cache, &profile, &profile_page, platform_milliseconds());

    CHECK(app_browse(BROWSE_PROFILE_PLAYLISTS, "friend"));
    CHECK(app_state.view.list.loaded && !app_state.view.list.loading);
    CHECK(app_state.collection_count == 1);
    CHECK(!strcmp(app_state.collection[0].artwork, "https://i.scdn.co/image/known-profile"));
    app_reset_session();
}

#ifdef TEST_BRIDGE_COVER_OVERRIDE
static void test_playlist_cache_hit_refreshes_bridge_covers(void) {
    const char *library_cover = "https://mosaic.scdn.co/640/librarycached";

    app_reset_session();
    app_state.view.authenticated = true;

    BrowsePage library_page = {.count = 2, .limit = BROWSE_PAGE_SIZE, .total = 2};
    library_page.items[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(library_page.items[0].id, sizeof(library_page.items[0].id), "%s", PLAYLIST_ID);
    snprintf(library_page.items[0].title, sizeof(library_page.items[0].title), "First");
    library_page.items[1] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(library_page.items[1].id, sizeof(library_page.items[1].id), "%s", OTHER_ID);
    snprintf(library_page.items[1].title, sizeof(library_page.items[1].title), "Second");
    snprintf(library_page.items[1].artwork, sizeof(library_page.items[1].artwork),
             "https://i.scdn.co/image/already-shown");

    set_test_cached_cover(PLAYLIST_ID, library_cover);
    set_test_cached_cover(OTHER_ID, "https://mosaic.scdn.co/640/ignored");

    BrowseRequest library = {.kind = BROWSE_PLAYLISTS};
    browse_cache_store(&app_state.browse_cache, &library, &library_page, platform_milliseconds());

    CHECK(app_browse(BROWSE_PLAYLISTS, NULL));
    CHECK(app_state.view.list.loaded && !app_state.view.list.loading);
    CHECK(app_state.collection_count == 2);
    CHECK(!strcmp(app_state.collection[0].artwork, library_cover));
    CHECK(!strcmp(app_state.collection[1].artwork, "https://i.scdn.co/image/already-shown"));

    clear_test_cached_covers();
    app_reset_session();
    app_state.view.authenticated = true;

    const char *profile_cover = "https://mosaic.scdn.co/640/profilecached";
    BrowsePage profile_page = {.count = 1, .limit = BROWSE_PAGE_SIZE, .total = 1};
    profile_page.items[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(profile_page.items[0].id, sizeof(profile_page.items[0].id), "%s", OTHER_ID);
    snprintf(profile_page.items[0].title, sizeof(profile_page.items[0].title), "Friend");
    set_test_cached_cover(OTHER_ID, profile_cover);

    BrowseRequest profile = {.kind = BROWSE_PROFILE_PLAYLISTS};
    snprintf(profile.query, sizeof(profile.query), "friend");
    browse_cache_store(&app_state.browse_cache, &profile, &profile_page, platform_milliseconds());

    CHECK(app_browse(BROWSE_PROFILE_PLAYLISTS, "friend"));
    CHECK(app_state.view.list.loaded && !app_state.view.list.loading);
    CHECK(app_state.collection_count == 1);
    CHECK(!strcmp(app_state.collection[0].artwork, profile_cover));

    clear_test_cached_covers();
    app_reset_session();

    const char *page_cover = "https://mosaic.scdn.co/640/pagecached";
    app_state.playlists = calloc(12, sizeof(*app_state.playlists));
    CHECK(app_state.playlists != NULL);
    app_state.playlist_capacity = 12;
    app_state.view.playlists.loaded = true;
    app_state.view.playlists.count = 10;
    app_state.view.playlists.total = 11;
    app_state.view.playlists.more = true;
    app_state.view.playlists.next_offset = 10;

    for (unsigned i = 0; i < 10; ++i) {
        app_state.playlists[i] = (CatalogItem){.kind = ITEM_PLAYLIST};
        snprintf(app_state.playlists[i].id, sizeof(app_state.playlists[i].id), "000000000000000000%04u", i);
        snprintf(app_state.playlists[i].title, sizeof(app_state.playlists[i].title), "Seen %u", i);
    }

    BrowsePage pagination = {.count = 1, .offset = 10, .limit = 10, .total = 11};
    pagination.items[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(pagination.items[0].id, sizeof(pagination.items[0].id), "%s", PLAYLIST_ID);
    snprintf(pagination.items[0].title, sizeof(pagination.items[0].title), "Paged");
    set_test_cached_cover(PLAYLIST_ID, page_cover);

    BrowseRequest next = {.kind = BROWSE_PLAYLISTS, .offset = 10};
    app_state.browse_cache.entries[0] = (BrowseCacheEntry){
        .request = next, .page = pagination, .fetched_ms = platform_milliseconds(), .used = 1, .valid = true};

    Spotify spotify = {0};
    Job job = {.action = ACTION_LIBRARY, .browse = next, .session = app_state.view.session_revision};
    content_handle_library(&spotify, &job);
    CHECK(app_state.view.playlists.count == 11);
    CHECK(!strcmp(app_state.playlists[10].artwork, page_cover));

    clear_test_cached_covers();
    app_reset_session();

    const char *profile_page_cover = "https://mosaic.scdn.co/640/profilepagecached";
    BrowsePage cached_profile = {.count = 1, .limit = BROWSE_PAGE_SIZE, .total = 1};
    cached_profile.items[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(cached_profile.items[0].id, sizeof(cached_profile.items[0].id), "%s", OTHER_ID);
    snprintf(cached_profile.items[0].title, sizeof(cached_profile.items[0].title), "Friend");
    set_test_cached_cover(OTHER_ID, profile_page_cover);

    BrowseRequest profile_listing = {.kind = BROWSE_PROFILE_PLAYLISTS};
    snprintf(profile_listing.query, sizeof(profile_listing.query), "friend");
    browse_cache_store(&app_state.browse_cache, &profile_listing, &cached_profile, platform_milliseconds());

    BrowsePage fetched = {0};
    CHECK(content_fetch_page(&spotify, &profile_listing, &fetched, false, app_state.view.session_revision));
    CHECK(fetched.count == 1 && !strcmp(fetched.items[0].artwork, profile_page_cover));

    clear_test_cached_covers();
    app_reset_session();
}

static void test_cover_generation_refreshes_every_playlist_view(void) {
    const char *cover = "https://mosaic.scdn.co/640/generated";

    app_reset_session();
    set_test_cached_cover(PLAYLIST_ID, cover);

    app_state.view.library_loaded[2] = true;
    app_state.view.library[2].count = 2;
    app_state.view.library[2].items[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(app_state.view.library[2].items[0].id, sizeof(app_state.view.library[2].items[0].id), "%s",
             PLAYLIST_ID);
    app_state.view.library[2].items[1] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(app_state.view.library[2].items[1].id, sizeof(app_state.view.library[2].items[1].id), "%s", OTHER_ID);
    snprintf(app_state.view.library[2].items[1].artwork, sizeof(app_state.view.library[2].items[1].artwork),
             "https://i.scdn.co/image/already-shown");

    app_state.playlists = calloc(1, sizeof(*app_state.playlists));
    CHECK(app_state.playlists != NULL);
    app_state.playlist_capacity = 1;
    app_state.view.playlists.loaded = true;
    app_state.view.playlists.count = 1;
    app_state.playlists[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(app_state.playlists[0].id, sizeof(app_state.playlists[0].id), "%s", PLAYLIST_ID);

    app_state.collection = calloc(1, sizeof(*app_state.collection));
    CHECK(app_state.collection != NULL);
    app_state.collection_capacity = 1;
    app_state.collection_count = 1;
    app_state.view.list.loaded = true;
    app_state.view.list.request.kind = BROWSE_PLAYLISTS;
    app_state.collection[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(app_state.collection[0].id, sizeof(app_state.collection[0].id), "%s", PLAYLIST_ID);

    CHECK(app_apply_playlist_covers_locked(1));
    CHECK(!strcmp(app_state.view.library[2].items[0].artwork, cover));
    CHECK(!strcmp(app_state.view.library[2].items[1].artwork, "https://i.scdn.co/image/already-shown"));
    CHECK(!strcmp(app_state.playlists[0].artwork, cover));
    CHECK(!strcmp(app_state.collection[0].artwork, cover));
    CHECK(app_state.view.list.revision == 1);
    CHECK(app_state.view.playlists.revision == 1);
    CHECK(!app_apply_playlist_covers_locked(1));

    clear_test_cached_covers();
    app_reset_session();
}
#endif

static void test_bridge_search_parse(void) {
    const char *json =
        "{\"tracks\":{\"items\":[{\"type\":\"track\",\"id\":\"" SONG_ID "\",\"name\":\"Song\","
        "\"artists\":[{\"id\":\"" OTHER_ID "\",\"name\":\"Artist\"}],"
        "\"album\":{\"id\":\"" OTHER_ID "\",\"name\":\"Album\","
        "\"images\":[{\"url\":\"https://i.scdn.co/image/ab67616d00001e02\"}]},"
        "\"duration_ms\":123000}],\"offset\":0,\"limit\":10,\"total\":1,\"next\":null},"
        "\"artists\":{\"items\":[{\"type\":\"artist\",\"id\":\"" OTHER_ID "\",\"name\":\"Artist\"}]},"
        "\"albums\":{\"items\":[]},"
        "\"playlists\":{\"items\":[{\"type\":\"playlist\",\"id\":\"" OTHER_ID "\",\"name\":\"This Is Artist\","
        "\"owner\":{\"id\":\"\",\"display_name\":\"Spotify\"},\"tracks\":{\"total\":50}}]},"
        "\"top\":{\"type\":\"playlist\",\"id\":\"" OTHER_ID "\",\"name\":\"This Is Artist\","
        "\"owner\":{\"id\":\"\",\"display_name\":\"Spotify\"}}}";
    BrowseRequest request = {.kind = BROWSE_SEARCH, .filter = SEARCH_ALL};
    BrowsePage page;

    CHECK(bridge_parse_search(json, &request, &page));
    CHECK(page.count == 1 && !strcmp(page.items[0].id, SONG_ID));
    CHECK(page.artist_count == 1 && page.playlist_count == 1);
    CHECK(!strcmp(page.playlists[0].title, "This Is Artist"));
    CHECK(!strcmp(page.playlists[0].detail, "Spotify"));
    CHECK(page.has_top && page.top.kind == ITEM_PLAYLIST);
    CHECK(!strcmp(page.top.title, "This Is Artist"));
    CHECK(!bridge_parse_search("not json", &request, &page));
    request.kind = BROWSE_ARTIST_ALBUMS;
    CHECK(!bridge_parse_search(json, &request, &page));
}


static void test_profile_social_failure_keeps_stale_cache(void) {
    app_reset_session();
    uint64_t now = platform_milliseconds();
    ProfileSocialCacheEntry *cached = &app_state.profile_social_cache[0];
    cached->used = true;
    cached->fetched_ms = now > PROFILE_CACHE_TTL_MS + 1 ? now - PROFILE_CACHE_TTL_MS - 1 : 1;
    cached->last_used = ++app_state.profile_cache_clock;
    cached->followers_known = true;
    cached->following_known = true;
    cached->followers = 24;
    cached->following = 26;
    snprintf(cached->user, sizeof(cached->user), "friend");
    snprintf(cached->id, sizeof(cached->id), "friend");
    snprintf(cached->name, sizeof(cached->name), "Friend");

    app_profile_social_failure("friend", "Spotify returned 429");
    CHECK(app_state.view.profile_social.loaded);
    CHECK(!app_state.view.profile_social.loading);
    CHECK(app_state.view.profile_social.followers_known && app_state.view.profile_social.followers == 24);
    CHECK(app_state.view.profile_social.following_known && app_state.view.profile_social.following == 26);
    CHECK(!strcmp(app_state.view.profile_social.user, "friend"));
    CHECK(app_state.view.profile_social.retry_ms > now);
    CHECK(strstr(app_state.view.profile_social.error, "rate limiting") != NULL);
    CHECK(app_profile_social_backed_off("friend"));

    app_reset_session();
    now = platform_milliseconds();
    app_profile_social_failure("stranger", "Spotify returned 500");
    CHECK(!app_state.view.profile_social.loaded);
    CHECK(!app_state.view.profile_social.loading);
    CHECK(app_state.view.profile_social.retry_ms > now);
    CHECK(strstr(app_state.view.profile_social.error, "500") != NULL);
    CHECK(app_profile_social_backed_off("stranger"));
    app_reset_session();
}

static void test_profile_social_parsers(void) {
    BridgeProfileCounts counts = {0};

    CHECK(bridge_parse_profile_counts("{\"user\":\"listener\",\"id\":\"listener\",\"name\":\"Listener\","
                                      "\"image\":\"https://i.scdn.co/p\",\"followers\":24,\"following\":26}",
                                      &counts));
    CHECK(counts.followers_known && counts.followers == 24);
    CHECK(counts.following_known && counts.following == 26);
    CHECK(!strcmp(counts.id, "listener") && !strcmp(counts.name, "Listener"));
    CHECK(!strcmp(counts.image, "https://i.scdn.co/p"));
    CHECK(bridge_parse_profile_counts("{\"image\":\"https://scontent.xx.fbcdn.net/v/a.jpg?oe=1\"}", &counts));
    CHECK(!strcmp(counts.image, "https://scontent.xx.fbcdn.net/v/a.jpg?oe=1"));
    CHECK(bridge_parse_profile_counts("{\"followers\":3,\"following\":null}", &counts));
    CHECK(counts.followers_known && counts.followers == 3 && !counts.following_known);
    CHECK(!bridge_parse_profile_counts("not json", &counts));

    const char *json =
        "{\"user\":\"listener\",\"people\":["
        "{\"user\":\"alice\",\"name\":\"Alice\",\"kind\":1,"
        "\"image\":\"https://i.scdn.co/a\"},"
        "{\"user\":\"bad/name\",\"name\":\"Skipped\"},"
        "{\"user\":\"bob\",\"name\":\"\",\"image\":\"https://scontent.xx.fbcdn.net/v/a.jpg?oe=1\"},"
        "{\"user\":\"carol\",\"name\":\"Carol\",\"kind\":2,\"image\":\"http://bad\"}"
        "]}";
    ProfilePerson people[4];

    CHECK(bridge_parse_profile_people(json, people, 4) == 3);
    CHECK(!strcmp(people[0].user, "alice") && !strcmp(people[0].name, "Alice"));
    CHECK(people[0].kind == PROFILE_PERSON_ARTIST);
    CHECK(!strcmp(people[0].image, "https://i.scdn.co/a"));
    CHECK(!strcmp(people[1].user, "bob") && !strcmp(people[1].name, "bob"));
    CHECK(people[1].kind == PROFILE_PERSON_PROFILE);
    CHECK(!strcmp(people[1].image, "https://scontent.xx.fbcdn.net/v/a.jpg?oe=1"));
    CHECK(!strcmp(people[2].user, "carol") && people[2].image[0] == 0);
    CHECK(people[2].kind == PROFILE_PERSON_PLAYLIST);
    CHECK(bridge_parse_profile_people(json, people, 1) == 1);
    CHECK(bridge_parse_profile_people("not json", people, 4) == 0);
}

static void test_profile_people_window_and_bridge_gate(void) {
    app_reset_session();
    app_state.view.friends.connected = false;

    // The follower/following feature stays off until the spclient bridge is connected.
    CHECK(!app_profile_social_request("listener"));
    CHECK(!app_profile_people_open(PROFILE_PEOPLE_FOLLOWERS, "listener"));

    ProfilePerson *people = calloc(3, sizeof(*people));
    CHECK(people != NULL);
    snprintf(people[0].user, sizeof(people[0].user), "first");
    snprintf(people[1].user, sizeof(people[1].user), "second");
    snprintf(people[2].user, sizeof(people[2].user), "third");
    people[0].kind = PROFILE_PERSON_PROFILE;
    people[1].kind = PROFILE_PERSON_ARTIST;
    people[2].kind = PROFILE_PERSON_PROFILE;
    app_state.profile_people_cache[0] = (ProfilePeopleCacheEntry){.used = true,
                                                                  .kind = PROFILE_PEOPLE_FOLLOWERS,
                                                                  .fetched_ms = platform_milliseconds(),
                                                                  .count = 3,
                                                                  .people = people};
    snprintf(app_state.profile_people_cache[0].user, sizeof(app_state.profile_people_cache[0].user),
             "listener");
    app_state.profile_people_items = people;
    app_state.view.profile_people = (ProfilePeopleView){
        .kind = PROFILE_PEOPLE_FOLLOWERS, .loaded = true, .total = 3, .filtered_total = 3};

    ProfilePerson out[2];
    CHECK(app_profile_people_rows(out, 1, 2) == 2);
    CHECK(!strcmp(out[0].user, "second") && !strcmp(out[1].user, "third"));
    CHECK(app_profile_people_rows(out, 3, 2) == 0);

    // A cached list reopens without another bridge request while the bridge is connected.
    app_state.view.profile.id[0] = 0;
    snprintf(app_state.view.profile.id, sizeof(app_state.view.profile.id), "listener");
    app_state.view.friends.connected = true;
    CHECK(app_profile_people_open(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    CHECK(app_state.view.list.request.kind == BROWSE_PROFILE_FOLLOWERS);
    CHECK(app_state.view.profile_people.loaded && !app_state.view.profile_people.loading);
    CHECK(app_state.view.profile_people.total == 3);
    CHECK(app_state.view.profile_people.filtered_total == 3);
    CHECK(app_state.profile_people_items == people);
    CHECK(app_state.view.list.count == 0 && app_state.view.list.total == 0);

    // The people page keeps its rows off the collection list, so snapshots stay in bounds.
    View *snapshot = calloc(1, sizeof(*snapshot));
    CHECK(snapshot != NULL);
    app_snapshot_into(snapshot);
    CHECK(snapshot->profile_people.loaded && snapshot->profile_people.rows_count == 3);
    CHECK(snapshot->list.count == 0);

    // The filter pills narrow the grid without fetching the list again.
    CHECK(app_state.view.profile_people.has_artists && app_state.view.profile_people.has_friends);
    CHECK(app_profile_people_set_filter(PROFILE_PEOPLE_FILTER_ARTISTS));
    app_snapshot_into(snapshot);
    CHECK(app_state.view.profile_people.filtered_total == 1);
    CHECK(snapshot->profile_people.filter == PROFILE_PEOPLE_FILTER_ARTISTS);
    CHECK(snapshot->profile_people.rows_count == 1);
    CHECK(!strcmp(snapshot->profile_people.rows[0].user, "second"));
    CHECK(app_profile_people_set_filter(PROFILE_PEOPLE_FILTER_FRIENDS));
    app_snapshot_into(snapshot);
    CHECK(app_state.view.profile_people.filtered_total == 2);
    CHECK(snapshot->profile_people.rows_count == 2);
    CHECK(!strcmp(snapshot->profile_people.rows[0].user, "first"));
    CHECK(!strcmp(snapshot->profile_people.rows[1].user, "third"));
    CHECK(app_profile_people_set_filter(PROFILE_PEOPLE_FILTER_ALL));
    free(snapshot);

    // A list with only friends has no filter pills and stays on All.
    ProfilePerson *friends_only = calloc(1, sizeof(*friends_only));
    CHECK(friends_only != NULL);
    snprintf(friends_only[0].user, sizeof(friends_only[0].user), "onlyfriend");
    friends_only[0].kind = PROFILE_PERSON_PROFILE;
    app_state.profile_people_cache[1] = (ProfilePeopleCacheEntry){.used = true,
                                                                  .kind = PROFILE_PEOPLE_FOLLOWERS,
                                                                  .fetched_ms = platform_milliseconds(),
                                                                  .count = 1,
                                                                  .people = friends_only};
    snprintf(app_state.profile_people_cache[1].user, sizeof(app_state.profile_people_cache[1].user),
             "onlyfriends");
    CHECK(app_profile_people_open(PROFILE_PEOPLE_FOLLOWERS, "onlyfriends"));
    CHECK(!app_state.view.profile_people.has_artists && app_state.view.profile_people.has_friends);
    CHECK(app_state.view.profile_people.filter == PROFILE_PEOPLE_FILTER_ALL);
    CHECK(!app_profile_people_set_filter(PROFILE_PEOPLE_FILTER_ARTISTS));
    CHECK(app_profile_people_set_filter(PROFILE_PEOPLE_FILTER_ALL));

    app_state.profile_social_cache[0] = (ProfileSocialCacheEntry){.used = true,
                                                                  .fetched_ms = platform_milliseconds(),
                                                                  .followers_known = true,
                                                                  .following_known = true,
                                                                  .followers = 24,
                                                                  .following = 26};
    snprintf(app_state.profile_social_cache[0].user, sizeof(app_state.profile_social_cache[0].user),
             "listener");
    CHECK(app_profile_social_request("listener"));
    CHECK(app_state.view.profile_social.loaded && !app_state.view.profile_social.loading);
    CHECK(app_state.view.profile_social.followers == 24);
    CHECK(app_state.view.profile_social.following == 26);

    // A failed bridge profile lookup records the rate-limit backoff once.
    app_profile_social_failure("friend", "Spotify returned 429");
    CHECK(app_profile_social_backed_off("friend"));
    CHECK(strstr(app_state.view.profile_social.error, "rate limiting"));

    app_reset_session();
    CHECK(app_state.profile_people_items == NULL);
    CHECK(app_state.profile_people_cache[0].people == NULL);
    CHECK(!app_state.view.profile_people.loaded && !app_state.view.profile_social.loaded);
}

static void test_bridge_playlist_page_parse(void) {
    const char *json = "{\"revision\":\"00ab\",\"name\":\"Mix\",\"owner_id\":\"spotify\",\"total\":120,"
                       "\"scanned\":50,\"track_ids\":2,\"items\":["
                       "{\"uri\":\"spotify:track:" SONG_ID "\",\"timestamp_ms\":1700000000000},"
                       "{\"uri\":\"spotify:local:a:b:c:10\",\"timestamp_ms\":0}],\"tracks\":["
                       "{\"id\":\"" SONG_ID "\",\"isrc\":\"USABC2400001\",\"title\":\"Song\","
                       "\"artist\":\"Artist\",\"duration_ms\":1000}"
                       "]}";
    BridgePlaylistPage *page = calloc(1, sizeof(*page));
    char created[23] = {0};

    CHECK(page != NULL);
    CHECK(bridge_parse_playlist_page(json, page));
    CHECK(!strcmp(page->revision, "00ab") && !strcmp(page->owner_id, "spotify"));
    CHECK(page->total == 120 && page->scanned == 50 && page->track_ids == 2);
    CHECK(page->count == 1 && !strcmp(page->items[0].isrc, "USABC2400001"));
    CHECK(page->item_count == 2 && !strcmp(page->item_uris[0], "spotify:track:" SONG_ID));
    CHECK(page->item_timestamps_ms[0] == 1700000000000LL && page->item_timestamps_ms[1] == 0);
    CHECK(!bridge_parse_playlist_page("[]", page));
    CHECK(bridge_parse_playlist_create("{\"uri\":\"spotify:playlist:" SONG_ID "\",\"id\":\"" SONG_ID "\"}",
                                       created) &&
          !strcmp(created, SONG_ID));
    CHECK(!bridge_parse_playlist_create("{\"id\":\"short\"}", created));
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
    test_playlist_invalidate_drops_caches();
    test_sources_fall_back_in_order();
    test_profile_sources_fall_back_in_order();
    test_remove_falls_back_in_order();
    test_web_api_is_the_only_source_without_bridge_login();
    test_bridge_rootlist_parse();
    test_spclient_profile_page_filters_public_owned();
    test_profile_playlist_cache_keeps_each_profile();
    test_profile_playlists_survive_web_api_header_failure();
    test_cached_playlist_page_keeps_known_artwork();
#ifdef TEST_BRIDGE_COVER_OVERRIDE
    test_playlist_cache_hit_refreshes_bridge_covers();
    test_cover_generation_refreshes_every_playlist_view();
#endif
    test_bridge_search_parse();
    test_profile_social_failure_keeps_stale_cache();
    test_profile_social_parsers();
    test_profile_people_window_and_bridge_gate();
    test_bridge_playlist_page_parse();
    test_startup_cache_freshness();
    test_old_startup_cache_counts_as_stale();

    printf("%u playlist cache checks passed\n", checks);
    return 0;
}
