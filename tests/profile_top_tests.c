#include "api_internal.h"
#include "app_internal.h"
#include "profile_top.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            fprintf(stderr, "Line %d failed: %s\n", __LINE__, #condition);                                   \
            exit(EXIT_FAILURE);                                                                              \
        }                                                                                                    \
    } while (0)

static void fill_items(CatalogItem *artists, CatalogItem *tracks) {
    memset(artists, 0, 2 * sizeof(*artists));
    memset(tracks, 0, 2 * sizeof(*tracks));
    artists[0].kind = ITEM_ARTIST;
    snprintf(artists[0].id, sizeof(artists[0].id), "%s", "0000000000000000000001");
    snprintf(artists[0].title, sizeof(artists[0].title), "%s", "Top Artist 1");
    artists[1].kind = ITEM_ARTIST;
    snprintf(artists[1].id, sizeof(artists[1].id), "%s", "0000000000000000000002");
    snprintf(artists[1].title, sizeof(artists[1].title), "%s", "Top Artist 2");
    tracks[0].kind = ITEM_TRACK;
    snprintf(tracks[0].id, sizeof(tracks[0].id), "%s", "0000000000000000000011");
    snprintf(tracks[0].title, sizeof(tracks[0].title), "%s", "Top Track 1");
    tracks[0].duration_ms = 215000;
    tracks[0].duration_known = true;
    tracks[1].kind = ITEM_TRACK;
    snprintf(tracks[1].id, sizeof(tracks[1].id), "%s", "0000000000000000000012");
    snprintf(tracks[1].title, sizeof(tracks[1].title), "%s", "Top Track 2");
}

static void test_scope_labels_and_lane(void) {
    CHECK(strstr(AUTH_SCOPE, "user-top-read") != NULL);
    CHECK(!strcmp(browse_label(BROWSE_TOP_ARTISTS), "Top artists this month"));
    CHECK(!strcmp(browse_label(BROWSE_TOP_TRACKS), "Top tracks this month"));
    CHECK(app_lane_for(ACTION_PROFILE_TOP) == LANE_CONTENT);
}

static void test_top_parsers(void) {
    const char *artists_json =
        "{\"items\":["
        "{\"id\":\"0000000000000000000001\",\"name\":\"First Artist\",\"type\":\"artist\","
        "\"images\":[{\"url\":\"https://i.scdn.co/image/artist1\",\"width\":300}]},"
        "{\"id\":\"bad\",\"name\":\"Skipped\",\"type\":\"artist\"},"
        "{\"id\":\"0000000000000000000002\",\"name\":\"Second Artist\",\"type\":\"artist\","
        "\"images\":[]}]}";
    CatalogItem artists[4] = {0};
    unsigned count = 99;

    const char *bridge =
        "{\"artists\":[{\"id\":\"0000000000000000000001\",\"name\":\"Artist\"}],\"tracks\":null}";
    CHECK(top_items_parse(bridge, ITEM_ARTIST, artists, 4, &count) && count == 1);
    CHECK(!top_items_parse(bridge, ITEM_TRACK, artists, 4, &count) && count == 0);
    CHECK(top_items_parse("{\"tracks\":[]}", ITEM_TRACK, artists, 4, &count) && count == 0);

    CHECK(top_items_parse(artists_json, ITEM_ARTIST, artists, 4, &count));
    CHECK(count == 2);
    CHECK(artists[0].kind == ITEM_ARTIST && !strcmp(artists[0].id, "0000000000000000000001"));
    CHECK(!strcmp(artists[0].title, "First Artist"));
    CHECK(!strcmp(artists[0].artwork, "https://i.scdn.co/image/artist1"));
    CHECK(!strcmp(artists[1].title, "Second Artist"));
    CHECK(top_items_parse(artists_json, ITEM_ARTIST, artists, 1, &count) && count == 1);
    CHECK(!strcmp(artists[0].title, "First Artist"));
    CHECK(!top_items_parse("not json", ITEM_ARTIST, artists, 4, &count) && count == 0);
    CHECK(!top_items_parse("{}", ITEM_ARTIST, artists, 4, &count) && count == 0);
    CHECK(!top_items_parse("{\"items\":{}}", ITEM_ARTIST, artists, 4, &count) && count == 0);
    CHECK(!top_items_parse(artists_json, ITEM_ALBUM, artists, 4, &count) && count == 0);
    CHECK(!top_items_parse(artists_json, ITEM_ARTIST, artists, 51, &count) && count == 0);

    const char *tracks_json =
        "{\"items\":["
        "{\"id\":\"0000000000000000000011\",\"name\":\"First Track\",\"type\":\"track\","
        "\"explicit\":true,\"duration_ms\":215000,\"liked\":true,"
        "\"artists\":[{\"id\":\"0000000000000000000001\",\"name\":\"First Artist\"},"
        "{\"id\":\"0000000000000000000022\",\"name\":\"Guest Artist\"}],"
        "\"album\":{\"id\":\"0000000000000000000021\",\"name\":\"First Album\","
        "\"images\":[{\"url\":\"https://i.scdn.co/image/album1\",\"width\":300}]}},"
        "{\"id\":\"0000000000000000000012\",\"name\":\"Second Track\",\"type\":\"track\","
        "\"explicit\":false,\"duration_ms\":180000,"
        "\"artists\":[{\"id\":\"0000000000000000000002\",\"name\":\"Second Artist\"}],"
        "\"album\":{\"id\":\"0000000000000000000023\",\"name\":\"Second Album\",\"images\":[]}}]}";
    CatalogItem tracks[4] = {0};

    CHECK(top_items_parse(tracks_json, ITEM_TRACK, tracks, 4, &count));
    CHECK(count == 2);
    CHECK(tracks[0].kind == ITEM_TRACK && !strcmp(tracks[0].id, "0000000000000000000011"));
    CHECK(!strcmp(tracks[0].title, "First Track"));
    CHECK(!strcmp(tracks[0].detail, "First Artist"));
    CHECK(!strcmp(tracks[0].artist_id, "0000000000000000000001"));
    CHECK(!strcmp(tracks[0].guest_artist_ids[0], "0000000000000000000022"));
    CHECK(!strcmp(tracks[0].album_id, "0000000000000000000021"));
    CHECK(!strcmp(tracks[0].album_title, "First Album"));
    CHECK(!strcmp(tracks[0].artwork, "https://i.scdn.co/image/album1"));
    CHECK(tracks[0].duration_known && tracks[0].duration_ms == 215000);
    CHECK(tracks[0].explicit_content && tracks[0].liked);
    CHECK(!strcmp(tracks[1].title, "Second Track"));
    CHECK(tracks[1].duration_known && tracks[1].duration_ms == 180000);
    CHECK(!tracks[1].explicit_content && !tracks[1].liked);
    CHECK(top_items_parse(tracks_json, ITEM_TRACK, tracks, 1, &count) && count == 1);
    CHECK(!strcmp(tracks[0].title, "First Track"));

    count = 99;
    CHECK(!spotify_top_artists(NULL, artists, 1, &count) && count == 0);
    count = 99;
    CHECK(!spotify_top_tracks(NULL, tracks, 51, &count) && count == 0);
}

static void test_cache_backoff_and_snapshot(void) {
    static Job jobs[4];
    app_reset_session();
    Worker *content = &app_state.workers[LANE_CONTENT];
    *content = (Worker){.running = true, .jobs = jobs, .capacity = 4};

    app_state.view.authenticated = false;
    app_profile_top_request();
    CHECK(content->count == 0);

    app_state.view.authenticated = true;
    app_profile_top_request();
    CHECK(content->count == 1);
    Job job = jobs[content->head];
    CHECK(job.action == ACTION_PROFILE_TOP);
    CHECK(job.session == app_state.view.session_revision);
    CHECK(app_state.view.profile_top.loading);
    app_profile_top_request();
    CHECK(content->count == 1);

    CatalogItem artists[2];
    CatalogItem tracks[2];
    fill_items(artists, tracks);
    uint64_t now = platform_milliseconds();
    platform_lock();
    content->count = 0;
    content->head = 0;
    app_profile_top_apply_locked(artists, 2, tracks, 2, now);
    platform_unlock();

    CHECK(app_state.view.profile_top.loaded && !app_state.view.profile_top.loading);
    CHECK(app_state.view.profile_top.artist_count == 2 && app_state.view.profile_top.track_count == 2);
    const CatalogItem *artist = app_profile_top_artist(1);
    CHECK(artist && artist->kind == ITEM_ARTIST && !strcmp(artist->title, "Top Artist 2"));
    const CatalogItem *track = app_profile_top_track(0);
    CHECK(track && track->kind == ITEM_TRACK && !strcmp(track->title, "Top Track 1"));
    CHECK(app_profile_top_artist(2) == NULL && app_profile_top_track(2) == NULL);

    app_profile_top_request();
    CHECK(content->count == 0);

    View *snapshot = calloc(1, sizeof(*snapshot));
    CHECK(snapshot != NULL);
    app_snapshot_into(snapshot);
    CHECK(snapshot->profile_top.loaded && !snapshot->profile_top.loading);
    CHECK(snapshot->profile_top.artist_count == 2 && snapshot->profile_top.track_count == 2);
    free(snapshot);

    now = platform_milliseconds();
    platform_lock();
    app_profile_top_failed_locked("Rate limited.", true, now);
    platform_unlock();
    CHECK(app_state.view.profile_top.loaded && !app_state.view.profile_top.loading);
    CHECK(app_state.view.profile_top.artist_count == 2 && app_state.view.profile_top.track_count == 2);
    CHECK(app_state.view.profile_top.retry_ms > now);
    CHECK(app_state.view.profile_top.retry_ms <= now + 10000);
    artist = app_profile_top_artist(0);
    CHECK(artist && !strcmp(artist->title, "Top Artist 1"));
    app_profile_top_request();
    CHECK(content->count == 0);

    platform_lock();
    app_profile_top_failed_locked("Rate limited.", true, 1000);
    CHECK(app_state.view.profile_top.retry_ms == 11000);
    app_profile_top_failed_locked("Other failure.", false, 1000);
    CHECK(app_state.view.profile_top.retry_ms == 3000);
    platform_unlock();

    app_reset_session();
    platform_lock();
    app_profile_top_failed_locked("Rate limited.", true, 5000);
    platform_unlock();
    CHECK(!app_state.view.profile_top.loaded && !app_state.view.profile_top.loading);
    CHECK(app_state.view.profile_top.retry_ms == 15000);
    CHECK(strstr(app_state.view.profile_top.error, "rate limiting") != NULL);
    CHECK(app_profile_top_artist(0) == NULL && app_profile_top_track(0) == NULL);

    app_reset_session();
    app_state.view.authenticated = false;
    fill_items(artists, tracks);
    now = platform_milliseconds();
    platform_lock();
    app_profile_top_apply_locked(artists, 2, tracks, 2, now);
    platform_unlock();

    app_profile_top_open(BROWSE_TOP_ARTISTS);
    CHECK(app_state.view.list.request.kind == BROWSE_TOP_ARTISTS);
    CHECK(app_state.view.list.loaded && !app_state.view.list.loading);
    CHECK(app_state.view.list.count == 2 && app_state.view.list.total == 2);
    CHECK(!strcmp(app_state.view.list.request.title, "Top artists this month"));

    snapshot = calloc(1, sizeof(*snapshot));
    CHECK(snapshot != NULL);
    app_snapshot_into(snapshot);
    CHECK(snapshot->list.rows_count == 2);
    CHECK(!strcmp(snapshot->list.rows[0].title, "Top Artist 1"));
    CHECK(snapshot->list.rows[0].kind == ITEM_ARTIST);
    free(snapshot);

    app_profile_top_open(BROWSE_TOP_TRACKS);
    CHECK(app_state.view.list.request.kind == BROWSE_TOP_TRACKS);
    CHECK(app_state.view.list.loaded && !app_state.view.list.loading);
    CHECK(app_state.view.list.count == 2 && app_state.view.list.total == 2);
    CHECK(!strcmp(app_state.view.list.request.title, "Top tracks this month"));

    snapshot = calloc(1, sizeof(*snapshot));
    CHECK(snapshot != NULL);
    app_snapshot_into(snapshot);
    CHECK(snapshot->list.rows_count == 2);
    CHECK(!strcmp(snapshot->list.rows[0].title, "Top Track 1"));
    CHECK(snapshot->list.rows[0].kind == ITEM_TRACK);
    free(snapshot);

    *content = (Worker){0};
    app_reset_session();
}

static void test_top_like_resolution_and_full_page(void) {
    app_reset_session();
    CatalogItem artists[2];
    CatalogItem tracks[2];
    fill_items(artists, tracks);
    tracks[0].liked = false;
    tracks[1].liked = true;

    platform_lock();
    app_profile_top_apply_locked(artists, 2, tracks, 2, platform_milliseconds());
    app_remember_like_locked(tracks[0].id, true);
    platform_unlock();

    const CatalogItem *liked = app_profile_top_track(0);
    CHECK(liked && liked->liked && !liked->like_unknown);

    // The raw response value is ignored when the core has no like answer for the song yet.
    const CatalogItem *unknown = app_profile_top_track(1);
    CHECK(unknown && !unknown->liked && unknown->like_unknown);

    // Optimistic pending likes and unlikes win until the worker confirms or fails them.
    platform_lock();
    app_state.pending_likes[0] = (PendingLike){.ticket = ++app_state.like_ticket, .liked = false};
    snprintf(app_state.pending_likes[0].id, sizeof(app_state.pending_likes[0].id), "%s", tracks[0].id);
    app_state.pending_likes[1] = (PendingLike){.ticket = ++app_state.like_ticket, .liked = true};
    snprintf(app_state.pending_likes[1].id, sizeof(app_state.pending_likes[1].id), "%s", tracks[1].id);
    platform_unlock();

    liked = app_profile_top_track(0);
    CHECK(liked && !liked->liked && !liked->like_unknown);
    const CatalogItem *pending = app_profile_top_track(1);
    CHECK(pending && pending->liked && !pending->like_unknown);

    app_profile_top_open(BROWSE_TOP_TRACKS);
    CHECK(app_state.view.list.count == 2 && app_state.view.list.loaded);

    View *snapshot = calloc(1, sizeof(*snapshot));
    CHECK(snapshot != NULL);
    app_snapshot_into(snapshot);
    CHECK(snapshot->list.rows_count == 2);
    CHECK(!snapshot->list.rows[0].liked && !snapshot->list.rows[0].like_unknown);
    CHECK(snapshot->list.rows[1].liked && !snapshot->list.rows[1].like_unknown);
    CHECK(!app_state.collection[0].liked && app_state.collection[1].liked);

    // Once the pending unlike settles the confirmed like shows again without a refresh flicker.
    platform_lock();
    app_state.pending_likes[0] = (PendingLike){0};
    platform_unlock();
    app_snapshot_into(snapshot);
    CHECK(snapshot->list.rows[0].liked && !snapshot->list.rows[0].like_unknown);
    const CatalogItem *settled = app_profile_top_track(0);
    CHECK(settled && settled->liked);

    free(snapshot);
    app_reset_session();
}

static void test_top_submit_backoff_and_reset_clears_copies(void) {
    static Job jobs[4];
    app_reset_session();
    Worker *content = &app_state.workers[LANE_CONTENT];
    *content = (Worker){.running = true, .jobs = jobs, .capacity = 4};
    app_state.view.authenticated = true;

    // A failed submission clears loading and backs off layout retries instead of hammering the lane.
    platform_lock();
    content->capacity = 0;
    content->count = 0;
    content->head = 0;
    platform_unlock();
    uint64_t now = platform_milliseconds();
    app_profile_top_request();
    platform_lock();
    CHECK(content->count == 0);
    CHECK(!app_state.view.profile_top.loading);
    CHECK(app_state.view.profile_top.retry_ms > now);
    CHECK(app_state.view.profile_top.retry_ms <= now + 5000);
    content->capacity = 4;
    platform_unlock();
    CHECK(strstr(app_state.view.profile_top.error, "Could not load") != NULL);
    app_profile_top_request();
    platform_lock();
    CHECK(content->count == 0);
    app_state.view.profile_top.retry_ms = platform_milliseconds();
    platform_unlock();
    app_profile_top_request();
    platform_lock();
    CHECK(content->count == 1);
    CHECK(content->jobs[content->head].action == ACTION_PROFILE_TOP);
    CHECK(content->jobs[content->head].session == app_state.view.session_revision);
    content->count = 0;
    content->head = 0;
    platform_unlock();

    CatalogItem artists[2];
    CatalogItem tracks[2];
    fill_items(artists, tracks);
    platform_lock();
    app_profile_top_apply_locked(artists, 2, tracks, 2, platform_milliseconds());
    platform_unlock();
    app_profile_top_open(BROWSE_TOP_TRACKS);
    CHECK(app_state.view.list.count == 2);

    // Clearing the top state also drops the full-page list copy instead of re-exposing stale rows.
    platform_lock();
    app_profile_top_clear_locked();
    platform_unlock();
    CHECK(app_profile_top_artist(0) == NULL && app_profile_top_track(0) == NULL);
    CHECK(!app_state.view.profile_top.loaded);

    View *snapshot = calloc(1, sizeof(*snapshot));
    CHECK(snapshot != NULL);
    app_snapshot_into(snapshot);
    CHECK(snapshot->list.count == 0 && snapshot->list.rows_count == 0);
    free(snapshot);

    // A full session reset likewise leaves nothing for the next session to re-expose.
    platform_lock();
    app_profile_top_apply_locked(artists, 2, tracks, 2, platform_milliseconds());
    platform_unlock();
    app_profile_top_open(BROWSE_TOP_ARTISTS);
    CHECK(app_state.view.list.count == 2);
    app_reset_session();
    CHECK(app_profile_top_artist(0) == NULL && app_profile_top_track(0) == NULL);
    app_profile_top_open(BROWSE_TOP_ARTISTS);
    CHECK(!app_state.view.profile_top.loaded && app_state.view.list.count == 0);

    snapshot = calloc(1, sizeof(*snapshot));
    CHECK(snapshot != NULL);
    app_snapshot_into(snapshot);
    CHECK(snapshot->list.rows_count == 0);
    free(snapshot);

    *content = (Worker){0};
    app_reset_session();
}

static void test_monthly_queue(void) {
    app_reset_session();
    app_state.view.authenticated = true;
    app_state.view.engine = ENGINE_STARTING;
    CatalogItem tracks[4] = {0};

    for (unsigned i = 0; i < 4; ++i) {
        tracks[i].kind = ITEM_TRACK;
        tracks[i].playable = i != 2;
        snprintf(tracks[i].id, sizeof(tracks[i].id), "%022u", i + 1);
    }

    app_profile_top_apply_locked(NULL, 0, tracks, 4, platform_milliseconds());
    app_state.view.list.request.kind = BROWSE_PROFILE_PLAYLISTS;
    CHECK(app_open_item(&tracks[1]));
    CHECK(app_state.has_deferred && app_state.deferred.track_count == 2);
    CHECK(!strcmp(app_state.deferred.track_ids[0], tracks[1].id));
    CHECK(!strcmp(app_state.deferred.track_ids[1], tracks[3].id));
    CHECK(app_state.play_order_count == 2 && !strcmp(app_state.play_order[1].id, tracks[3].id));

    app_profile_top_open(BROWSE_TOP_TRACKS);
    CHECK(app_open_item(&tracks[0]));
    CHECK(app_state.deferred.track_count == 3 && app_state.play_order_count == 3);
    CHECK(app_open_item(&tracks[3]));
    CHECK(app_state.deferred.track_count == 1 && app_state.play_order_count == 1);
    CHECK(app_play_track(&tracks[0]));
    CHECK(app_state.deferred.track_count == 0);
    app_reset_session();
}

int main(void) {
    test_monthly_queue();
    test_scope_labels_and_lane();
    test_top_parsers();
    test_cache_backoff_and_snapshot();
    test_top_like_resolution_and_full_page();
    test_top_submit_backoff_and_reset_clears_copies();
    puts("profile top checks passed");
    return 0;
}
