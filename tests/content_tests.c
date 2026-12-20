#include "app_content_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;

#define CHECK(expression)                                                                                    \
    do {                                                                                                     \
        ++checks;                                                                                            \
        if (!(expression)) {                                                                                 \
            fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expression);                          \
            exit(1);                                                                                         \
        }                                                                                                    \
    } while (0)

static void test_collection_pages(void) {
    const BrowseRequest request = {.kind = BROWSE_SAVED_TRACKS};
    static BrowsePage page = {.count = 1, .limit = 2, .total = 3, .has_next = true};
    page.items[0] = (CatalogItem){.title = "Zulu", .duration_known = true, .duration_ms = 100};

    CHECK(app_collection_store(&request, &page, false));
    CHECK(app_state.view.list.next_offset == 2);
    CHECK(app_state.view.list.more);
    CHECK(app_state.view.list.duration_known);

    page.offset = 1;
    page.has_next = false;
    page.items[0] = (CatalogItem){.title = "Alpha", .disc_number = 2};

    CHECK(!app_collection_store(&request, &page, true));
    CHECK(app_state.collection_count == 1);
    CHECK(app_state.view.list.more);

    page.offset = 2;
    app_state.view.list.sort = LIST_SORT_TITLE;

    CHECK(app_collection_store(&request, &page, true));
    CHECK(!app_state.view.list.more);
    CHECK(!app_state.view.list.duration_known);
    CHECK(app_state.view.list.duration_ms == 100);
    CHECK(app_state.view.list.max_disc == 2);
    CHECK(app_list_item(0) == &app_state.collection[1]);

    snprintf(app_state.view.list.filter, sizeof(app_state.view.list.filter), "zul");
    app_arrange_list_locked();

    CHECK(app_state.view.list.count == 1);
    CHECK(app_list_item(0) == &app_state.collection[0]);
    CHECK(app_list_item(1) == NULL);

    page.count = 0;
    CHECK(app_collection_store(&request, &page, false));
    CHECK(!app_state.collection && !app_state.order);
}

static void test_library_first_page(void) {
    BrowseRequest request = {.kind = BROWSE_SAVED_ALBUMS};
    static BrowsePage page = {.count = 1, .items = {{.title = "First"}}};

    app_store_library(&request, &page);
    CHECK(app_state.view.library_loaded[1]);
    CHECK(!app_state.view.library_loaded[0]);
    CHECK(!app_state.view.library_loaded[2]);

    request.offset = 1;
    page.count = 0;
    app_store_library(&request, &page);

    CHECK(app_state.view.library[1].count == 1);
    CHECK(!strcmp(app_state.view.library[1].items[0].title, "First"));
}

#define LIKED_SINGLE "0000000000000000single"
#define LIKED_ALBUM "0000000000000000albumA"
#define LIKED_PHONE "0000000000000000phoneB"
#define LIKED_ISRC "USABC2400001"

static void use_account(void) {
    app_liked_reset_locked();
    memset(app_state.like_status, 0, sizeof(app_state.like_status));
    app_state.view.profile.loaded = true;
    snprintf(app_state.view.profile.id, sizeof(app_state.view.profile.id), "listener");
}

static void page_of(TrackPage *page, const char *const *ids, unsigned count, unsigned total, bool has_next) {
    memset(page, 0, sizeof(*page));

    for (unsigned i = 0; i < count; ++i) {
        page->items[i] = (CatalogItem){.kind = ITEM_TRACK};
        snprintf(page->items[i].id, sizeof(page->items[i].id), "%s", ids[i]);
    }

    page->count = count;
    page->scanned = count;
    page->total = total;
    page->has_next = has_next;
}

static void test_like_precedence(void) {
    use_account();
    CatalogItem track = {.id = "0123456789abcdefghijkl"};

    // A server answer for one song is used while the liked set is not complete.
    LikeStatus *status = &app_state.like_status[0];
    *status = (LikeStatus){.known = true, .liked = true};
    snprintf(status->id, sizeof(status->id), "%s", track.id);
    CHECK(app_song_liked(track.id, ""));

    // Once the set is complete it answers instead.
    app_state.liked.full_at = 1;
    snprintf(app_state.liked.account, sizeof(app_state.liked.account), "listener");
    CHECK(!app_song_liked(track.id, ""));

    // The user's own like in this app wins over a set built before it.
    app_state.liked_base_ms = 1;
    app_remember_like_locked(track.id, true);
    CHECK(app_song_liked(track.id, ""));

    // A set built after that like wins again.
    app_state.liked_base_ms = platform_milliseconds() + 1;
    CHECK(!app_song_liked(track.id, ""));

    // Before the set is complete, the artist likes scan still counts.
    app_liked_reset_locked();
    memset(app_state.like_status, 0, sizeof(app_state.like_status));
    app_state.likes = &track;
    app_state.likes_count = 1;
    CHECK(app_song_liked(track.id, ""));

    app_state.likes = NULL;
    app_state.likes_count = 0;
}

static void test_other_release_of_liked_song_shows_liked(void) {
    use_account();

    CHECK(liked_set_insert(&app_state.liked, LIKED_SINGLE, LIKED_ISRC));
    app_state.liked.full_at = 1;
    snprintf(app_state.liked.account, sizeof(app_state.liked.account), "listener");

    CHECK(app_song_liked(LIKED_SINGLE, ""));
    CHECK(app_song_liked(LIKED_ALBUM, LIKED_ISRC));
    CHECK(!app_song_liked(LIKED_ALBUM, ""));

    // A set for another account answers nothing beyond its entries and is not treated as complete.
    snprintf(app_state.view.profile.id, sizeof(app_state.view.profile.id), "someone-else");
    CHECK(!app_liked_ready_locked());

    app_liked_reset_locked();
}

static void test_liked_full_scan_keeps_likes_made_meanwhile(void) {
    use_account();

    content_liked_begin_full_locked();
    app_state.liked_build_ms = 0;
    app_remember_like_locked(LIKED_ALBUM, true);

    static TrackPage page;
    const char *first[] = {LIKED_PHONE};
    page_of(&page, first, 1, 2, true);

    char *text = NULL;
    CHECK(content_liked_absorb_full_locked(&page, &text) == LIKED_SYNC_FULL);
    CHECK(app_state.liked_offset == 1);
    CHECK(!app_liked_ready_locked());

    const char *second[] = {LIKED_SINGLE};
    page_of(&page, second, 1, 2, false);

    CHECK(content_liked_absorb_full_locked(&page, &text) == LIKED_SYNC_DONE);
    CHECK(text != NULL);
    CHECK(app_liked_ready_locked());
    CHECK(app_state.liked.total == 2);
    CHECK(liked_set_has_id(&app_state.liked, LIKED_PHONE));
    CHECK(liked_set_has_id(&app_state.liked, LIKED_SINGLE));

    // The like made during the scan is not lost when the scanned set replaces the old one.
    CHECK(liked_set_has_id(&app_state.liked, LIKED_ALBUM));

    free(text);
    app_liked_reset_locked();
}

static void test_liked_delta_sync(void) {
    use_account();

    CHECK(liked_set_insert(&app_state.liked, LIKED_SINGLE, ""));
    app_state.liked.total = 1;
    app_state.liked.full_at = 1;
    snprintf(app_state.liked.account, sizeof(app_state.liked.account), "listener");

    // A song liked on another device is picked up from the newest page, stopping at a known song.
    static TrackPage page;
    const char *newest[] = {LIKED_PHONE, LIKED_SINGLE};
    page_of(&page, newest, 2, 2, false);
    app_state.liked_delta_count = app_state.liked.count;

    char *text = NULL;
    CHECK(content_liked_absorb_delta_locked(&page, &text) == LIKED_SYNC_DONE);
    CHECK(text != NULL);
    CHECK(app_song_liked(LIKED_PHONE, ""));
    CHECK(app_state.liked.total == 2);
    free(text);
    text = NULL;

    // A song unliked elsewhere leaves the server total behind the set, which needs a full scan.
    const char *after_unlike[] = {LIKED_PHONE};
    page_of(&page, after_unlike, 1, 1, false);
    app_state.liked_delta_count = app_state.liked.count;

    CHECK(content_liked_absorb_delta_locked(&page, &text) == LIKED_SYNC_FULL);
    CHECK(text == NULL);
    CHECK(app_state.liked_offset == 0);

    // Songs the set skips, such as local files, keep the counts apart without forcing a full scan.
    app_state.liked.total = 5;
    app_state.liked_offset = 0;
    app_state.liked_delta_count = app_state.liked.count;
    page_of(&page, after_unlike, 1, 5, true);

    CHECK(content_liked_absorb_delta_locked(&page, &text) == LIKED_SYNC_DONE);
    free(text);

    app_liked_reset_locked();
}

static void test_unknown_until_answered(void) {
    use_account();
    CatalogItem song = {.kind = ITEM_TRACK, .id = LIKED_PHONE};

    // No set, no check and no click yet: the heart is unknown rather than "not liked".
    app_resolve_song_like_locked(&song, false);
    CHECK(song.like_unknown && !song.liked);

    // Songs in Liked Songs itself are known to be liked.
    app_resolve_song_like_locked(&song, true);
    CHECK(!song.like_unknown && song.liked);

    // A server answer for the song makes it known.
    LikeStatus *status = &app_state.like_status[0];
    *status = (LikeStatus){.known = true, .liked = false};
    snprintf(status->id, sizeof(status->id), "%s", LIKED_PHONE);
    app_resolve_song_like_locked(&song, false);
    CHECK(!song.like_unknown && !song.liked);

    // So does a complete liked set, for every song.
    memset(app_state.like_status, 0, sizeof(app_state.like_status));
    app_state.liked.full_at = 1;
    snprintf(app_state.liked.account, sizeof(app_state.liked.account), "listener");
    app_resolve_song_like_locked(&song, false);
    CHECK(!song.like_unknown && !song.liked);

    // Other kinds of item never have a heart to resolve.
    CatalogItem album = {.kind = ITEM_ALBUM, .id = LIKED_ALBUM};
    app_liked_reset_locked();
    app_resolve_song_like_locked(&album, false);
    CHECK(!album.like_unknown);
}

static void test_liked_apply_tracks_total(void) {
    use_account();

    app_liked_apply_locked(LIKED_SINGLE, LIKED_ISRC, true);
    app_liked_apply_locked(LIKED_SINGLE, LIKED_ISRC, true);
    CHECK(app_state.liked.total == 1);
    CHECK(liked_set_has_isrc(&app_state.liked, LIKED_ISRC));

    app_liked_apply_locked(LIKED_SINGLE, LIKED_ISRC, false);
    app_liked_apply_locked(LIKED_SINGLE, LIKED_ISRC, false);
    CHECK(app_state.liked.total == 0);
    CHECK(!liked_set_has_isrc(&app_state.liked, LIKED_ISRC));

    app_liked_reset_locked();
}

#define ARTIST_ID "0000000000000000artist"
#define OTHER_ID "00000000000000000other"

static Job lane_jobs[LANE_COUNT][8];

static void pause_workers(void) {
    memset(lane_jobs, 0, sizeof(lane_jobs));

    for (unsigned lane = 0; lane < LANE_COUNT; ++lane) {
        app_state.workers[lane] = (Worker){.running = true, .jobs = lane_jobs[lane], .capacity = 8};
    }
}

static void resume_workers(void) {
    for (unsigned lane = 0; lane < LANE_COUNT; ++lane) {
        app_state.workers[lane] = (Worker){0};
    }
}

static void test_duration_waits_for_last_page(void) {
    const BrowseRequest request = {.kind = BROWSE_PLAYLIST_TRACKS};
    static BrowsePage page = {.count = 1, .limit = 1, .total = 2, .has_next = true};
    app_state.view.list = (ListView){0};
    page.items[0] = (CatalogItem){.title = "One", .duration_known = true, .duration_ms = 60000};

    CHECK(app_collection_store(&request, &page, false));
    CHECK(app_state.view.list.duration_ms == 60000);
    CHECK(!app_list_duration_ready(&app_state.view.list));

    page.offset = 1;
    page.has_next = false;
    page.items[0] = (CatalogItem){.title = "Two", .duration_known = true, .duration_ms = 30000};

    CHECK(app_collection_store(&request, &page, true));
    CHECK(app_list_duration_ready(&app_state.view.list));
    CHECK(app_state.view.list.duration_ms == 90000);

    snprintf(app_state.view.list.filter, sizeof(app_state.view.list.filter), "two");
    app_arrange_list_locked();
    CHECK(app_state.view.list.count == 1);
    CHECK(app_list_duration_ready(&app_state.view.list));

    ListView cut = app_state.view.list;
    cut.next_offset = 1500;
    cut.total = 1600;
    cut.more = false;
    CHECK(!app_list_duration_ready(&cut));

    app_state.view.list.filter[0] = 0;
    app_arrange_list_locked();
}

static CatalogItem popular_track(const char *id) {
    CatalogItem track = {.kind = ITEM_TRACK, .playable = true, .duration_known = true, .duration_ms = 1000};
    snprintf(track.id, sizeof(track.id), "%s", id);
    snprintf(track.title, sizeof(track.title), "Song %s", id + 18);
    return track;
}

static void show_artist(const char *id) {
    app_state.view.details =
        (CollectionInfo){.loaded = true, .popular_loaded = true, .followers_known = true};
    app_state.view.details.item.kind = ITEM_ARTIST;
    snprintf(app_state.view.details.item.id, sizeof(app_state.view.details.item.id), "%s", id);
    snprintf(app_state.view.details.item.artwork, sizeof(app_state.view.details.item.artwork),
             "https://i.scdn.co/image/avatar");
    app_state.view.details.followers = 42;
    app_state.view.details.popular[0] = popular_track("000000000000000000pop1");
    app_state.view.details.popular[1] = popular_track("000000000000000000pop2");
    app_state.view.details.popular[2] = popular_track("000000000000000000pop3");
    app_state.view.details.popular_count = 3;
}

static void test_popular_song_queues_artist_top_tracks(void) {
    pause_workers();
    app_state.view.authenticated = true;
    app_state.view.remote_selected = true;
    app_state.view.playback.has_device = true;
    app_state.view.list = (ListView){.request = {.kind = BROWSE_ARTIST_ALBUMS, .id = ARTIST_ID}};
    show_artist(ARTIST_ID);

    CHECK(app_play_popular(1));

    const Job *play = NULL;

    for (unsigned i = 0; i < 8; ++i) {
        const Job *job = &lane_jobs[app_lane_for(ACTION_PLAY_ITEM)][i];

        if (job->action == ACTION_PLAY_ITEM) {
            play = job;
        }
    }

    CHECK(play != NULL);
    CHECK(play->track_count == 2);
    CHECK(!strcmp(play->track_ids[0], "000000000000000000pop2"));
    CHECK(!strcmp(play->track_ids[1], "000000000000000000pop3"));
    CHECK(app_state.play_order_count == 2);
    CHECK(!strcmp(app_state.play_order[1].id, "000000000000000000pop3"));

    resume_workers();
    app_state.view.authenticated = false;
    app_state.view.remote_selected = false;
    app_state.view.playback = (Playback){0};
}

static void test_reopening_artist_keeps_header(void) {
    pause_workers();
    show_artist(ARTIST_ID);

    Job job = {.action = ACTION_BROWSE, .browse = {.kind = BROWSE_ARTIST_ALBUMS, .id = ARTIST_ID}};
    snprintf(job.browse.query, sizeof(job.browse.query), "single");
    CHECK(app_begin_browse(job));
    CHECK(app_state.view.details.loaded);
    CHECK(app_state.view.details.popular_count == 3 && app_state.view.details.followers == 42);
    CHECK(!strcmp(app_state.view.details.item.artwork, "https://i.scdn.co/image/avatar"));

    app_state.detail_cache[0] = (DetailCacheEntry){.info = app_state.view.details, .fetched_ms = 0};
    job.browse = (BrowseRequest){.kind = BROWSE_ARTIST_ALBUMS, .id = OTHER_ID};
    CHECK(app_begin_browse(job));
    CHECK(!app_state.view.details.loaded && !app_state.view.details.popular_count);

    job.browse = (BrowseRequest){.kind = BROWSE_ARTIST_ALBUMS, .id = ARTIST_ID};
    CHECK(app_begin_browse(job));
    CHECK(app_state.view.details.loaded && app_state.view.details.popular_count == 3);

    memset(app_state.detail_cache, 0, sizeof(app_state.detail_cache));
    app_state.view.details = (CollectionInfo){0};
    resume_workers();
}

static void test_open_playlist_names_owner(void) {
    pause_workers();

    CatalogItem playlist = {.kind = ITEM_PLAYLIST,
                            .id = "0000000000000playlist1",
                            .title = "Road Trip",
                            .detail = "Ana",
                            .owner_id = "ana"};
    CHECK(app_open_item(&playlist));
    CHECK(app_state.view.list.request.kind == BROWSE_PLAYLIST_TRACKS);
    CHECK(!strcmp(app_state.view.list_owner, "Ana"));

    app_state.view.profile.loaded = true;
    snprintf(app_state.view.profile.id, sizeof(app_state.view.profile.id), "me");
    snprintf(app_state.view.profile.name, sizeof(app_state.view.profile.name), "Me");
    playlist = (CatalogItem){.kind = ITEM_PLAYLIST,
                             .id = "0000000000000playlist2",
                             .title = "Made by me",
                             .detail = "12 songs",
                             .owner_id = "me"};
    CHECK(app_open_item(&playlist));
    CHECK(!strcmp(app_state.view.list_owner, "Me"));

    app_state.view.profile = (ProfileInfo){0};
    resume_workers();
}

int main(void) {
    test_open_playlist_names_owner();
    test_duration_waits_for_last_page();
    test_popular_song_queues_artist_top_tracks();
    test_reopening_artist_keeps_header();
    test_collection_pages();
    test_library_first_page();
    test_like_precedence();
    test_other_release_of_liked_song_shows_liked();
    test_liked_full_scan_keeps_likes_made_meanwhile();
    test_liked_delta_sync();
    test_liked_apply_tracks_total();
    test_unknown_until_answered();

    printf("%u content checks passed\n", checks);
    return 0;
}
