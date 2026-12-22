#include "api_internal.h"
#include "app_internal.h"
#include "app_workers_internal.h"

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

static void test_shared_cooldowns(void) {
    Spotify player = {.client_id = "fixture"};
    Spotify content = {.client_id = "fixture"};
    const char *queue = "https://api.spotify.com/v1/me/player/queue";
    const char *search = "https://api.spotify.com/v1/search?q=first";
    char body[] = "{\"error\":{\"status\":429,\"reason\":\"QUOTA_EXCEEDED\"}}";
    HttpResponse limit = {.status = 429, .retry_after = 23520, .body = body, .size = strlen(body)};

    api_record_limit(&player, queue, false, &limit, 100);
    CHECK(player.last_status == 429 && player.retry_at == 23620);
    CHECK(api_paused(&content, queue, false, 101));
    CHECK(strstr(content.message, "quota") && strstr(content.message, "23519"));
    CHECK(!api_paused(&content, search, false, 101));
    CHECK(!api_paused(&content, queue, false, 23620));

    api_record_limit(&content, search, false, &limit, 100);
    CHECK(api_paused(&player, "https://api.spotify.com/v1/search?q=second", false, 105));

    // A burst limit pauses all Web API reads. A shorter in-flight response
    // cannot remove the previous deadline, and OAuth has its own scope.
    limit = (HttpResponse){.status = 429, .retry_after = 12};
    api_record_limit(&player, queue, false, &limit, 24000);
    limit.retry_after = 2;
    api_record_limit(&content, search, false, &limit, 24001);
    CHECK(api_paused(&content, search, false, 24005));
    CHECK(strstr(content.message, "Rate limited") && strstr(content.message, "7 seconds"));
    CHECK(!api_paused(&content, "https://accounts.spotify.com/api/token", true, 24005));
    CHECK(!api_paused(&content, search, false, 24012));
}

static void test_queue_wakeups(void) {
    platform_lock();
    app_state.view.jam.active = true;

    // Neither progress ticks nor repeated playback events should fetch a Jam queue.
    unsigned requests = 0;

    for (uint64_t now = 0; now < 60000; now += 100) {
        requests += app_queue_poll_locked(now, true, true, now == 2000);
    }

    CHECK(requests == 1);
    CHECK(!app_queue_poll_locked(60000, true, false, false));

    app_queue_expect_push_locked();
    uint64_t deadline = UINT64_MAX;
    uint64_t start = platform_milliseconds();
    bool pushed = false;
    CHECK(!app_shared_queue_due_locked(start, &deadline, &pushed));
    CHECK(deadline > start && deadline <= start + 2000);
    CHECK(app_shared_queue_due_locked(deadline, &deadline, &pushed) && !pushed);
    CHECK(!app_shared_queue_due_locked(deadline + 60000, &deadline, &pushed));

    app_state.view.jam.active = false;
    CHECK(!app_queue_poll_locked(61000, true, true, false));
    CHECK(app_queue_poll_locked(62000, true, false, false));
    CHECK(!app_queue_poll_locked(62001, true, false, false));
    CHECK(app_queue_poll_locked(67000, true, false, false));
    platform_unlock();
}

static void test_normal_queue_refresh(void) {
    static Queue response;
    View *view = &app_state.view;
    Playback playback = {.uri = "spotify:track:a", .context_uri = "spotify:playlist:first"};

    platform_lock();
    CHECK(app_queue_prefetch_locked(&playback));
    view->playback = playback;
    CHECK(!app_queue_prefetch_locked(&playback));

    view->queue.has_current = true;
    view->queue.current = (CatalogItem){.id = "a"};
    copy_utf8(playback.context_uri, sizeof(playback.context_uri), "spotify:playlist:second");
    CHECK(app_queue_prefetch_locked(&playback));
    view->playback = playback;
    CHECK(!app_queue_prefetch_locked(&playback));

    copy_utf8(playback.uri, sizeof(playback.uri), "spotify:track:b");
    CHECK(app_queue_prefetch_locked(&playback));
    view->playback = playback;
    response.has_current = true;
    response.current = view->queue.current;
    response.count = 1;
    CHECK(app_queue_keep_stale_locked(&response, 1000));

    uint64_t deadline = UINT64_MAX;
    bool pushed = false;
    CHECK(!app_shared_queue_due_locked(1000, &deadline, &pushed));
    CHECK(deadline > 1000 && deadline < 5000);
    CHECK(app_shared_queue_due_locked(deadline, &deadline, &pushed) && !pushed);
    CHECK(app_queue_keep_stale_locked(&response, deadline));
    CHECK(!app_shared_queue_due_locked(10000, &deadline, &pushed));

    response.current = (CatalogItem){.id = "b"};
    CHECK(!app_queue_keep_stale_locked(&response, 10001));

    // A fresh result before the retry deadline cancels the extra request.
    copy_utf8(playback.uri, sizeof(playback.uri), "spotify:track:c");
    CHECK(app_queue_prefetch_locked(&playback));
    view->playback = playback;
    response = (Queue){0};
    CHECK(app_queue_keep_stale_locked(&response, 11000));
    response.has_current = true;
    response.current = (CatalogItem){.id = "c"};
    CHECK(!app_queue_keep_stale_locked(&response, 11100));
    CHECK(!app_shared_queue_due_locked(15000, &deadline, &pushed));

    view->playback = (Playback){0};
    view->queue = (Queue){0};
    app_state.sync = (PlayerSync){0};
    platform_unlock();
}

static void test_queue_submission(void) {
    // Paused workers capture real tick submissions without touching the network.
    static Job jobs[LANE_COUNT][4];

    for (unsigned i = 0; i < LANE_COUNT; ++i) {
        app_state.workers[i] = (Worker){.running = true, .capacity = 4, .jobs = jobs[i]};
    }

    View *view = &app_state.view;
    view->authenticated = true;
    view->jam.active = true;
    view->list.loaded = true;
    view->list.request.kind = BROWSE_QUEUE;
    app_state.queue_visible = true;
    Worker *content = &app_state.workers[LANE_CONTENT];

    for (unsigned i = 0; i < 100; ++i) {
        app_state.sync.next_ms = 0;
        app_tick(true);
    }

    CHECK(!worker_queued_action(content, ACTION_QUEUE));
    CHECK(!worker_queued_action(content, ACTION_QUEUE_PANEL));

    // A missed track update should refresh both open views with one job.
    app_state.queue_track_due_ms = 1;
    app_tick(true);
    CHECK(worker_queued_action(content, ACTION_QUEUE));
    CHECK(!worker_queued_action(content, ACTION_QUEUE_PANEL));
    content->count = 0;
    app_tick(true);
    CHECK(!worker_queued_action(content, ACTION_QUEUE));

    view->jam.active = false;
    view->list.request.kind = BROWSE_PLAYLIST_TRACKS;
    app_action(ACTION_QUEUE_PANEL);
    CHECK(worker_queued_action(content, ACTION_QUEUE_PANEL));
    CHECK(view->list.request.kind == BROWSE_PLAYLIST_TRACKS && view->list.loaded);

    for (unsigned i = 0; i < LANE_COUNT; ++i) {
        app_state.workers[i] = (Worker){0};
    }

    view->list.loaded = false;
    view->authenticated = false;
    view->jam.active = false;
    app_state.queue_visible = false;
}

static void test_connect_order(void) {
    static Queue result;
    const char *json = "{\"device\":\"speaker\",\"playing\":\"spotify:track:a\",\"next\":["
                       "{\"uri\":\"spotify:track:c\",\"queued\":true,\"by\":\"bo\"},"
                       "{\"uri\":\"spotify:track:c\",\"queued\":true,\"by\":\"ana\"},"
                       "{\"uri\":\"spotify:track:b\",\"queued\":false}]}";
    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    CHECK(doc);
    yyjson_val *root = yyjson_doc_get_root(doc);

    platform_lock();
    View *view = &app_state.view;
    view->friends.connected = true;
    copy_utf8(view->playback.uri, sizeof(view->playback.uri), "spotify:track:a");
    copy_utf8(view->playback.device_id, sizeof(view->playback.device_id), "speaker");
    view->queue.has_current = true;
    view->queue.current = (CatalogItem){.id = "a"};
    view->queue.items[0] = (CatalogItem){.id = "b", .title = "Second"};
    view->queue.count = 1;
    CHECK(!app_queue_from_push_locked(&result, root));

    CHECK(app_jam_apply_locked("{\"id\":\"jam\",\"members\":[{\"username\":\"ana\"},{\"username\":\"bo\"}]}",
                               JAM_POLL));
    CHECK(!app_queue_from_push_locked(&result, root));
    view->queue.items[1] = (CatalogItem){.id = "c", .title = "Third"};
    view->queue.count = 2;
    CHECK(app_queue_from_push_locked(&result, root));
    CHECK(result.count == 3 && result.added == 2);
    CHECK(!strcmp(result.items[0].title, "Third") && !strcmp(result.items[2].title, "Second"));
    view->queue = result;
    platform_unlock();

    JamPeople people = {0};
    app_jam_people(view, &people);
    CHECK(people.added_by[0] == 2 && people.added_by[1] == 1 && people.added_by[2] == 0);

    platform_lock();
    view->playback.device_id[0] = 0;
    CHECK(!app_queue_from_push_locked(&result, root));
    platform_unlock();
    yyjson_doc_free(doc);
}

static void test_cover_refresh_in_place(void) {
    static Job jobs[LANE_COUNT][16];
    static CatalogItem items[2];

    for (unsigned i = 0; i < LANE_COUNT; ++i) {
        app_state.workers[i] = (Worker){.running = true, .capacity = 16, .jobs = jobs[i]};
    }

    items[0] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(items[0].id, sizeof(items[0].id), "0000000000000000000001");
    copy_utf8(items[0].artwork, sizeof(items[0].artwork), "https://i.scdn.co/image/custom");
    items[1] = (CatalogItem){.kind = ITEM_PLAYLIST};
    snprintf(items[1].id, sizeof(items[1].id), "0000000000000000000002");

    CHECK(!bridge_apply_playlist_cover(&items[0], "https://mosaic.scdn.co/640/a1b2c3d4"));
    CHECK(!strcmp(items[0].artwork, "https://i.scdn.co/image/custom"));
    CHECK(!bridge_apply_playlist_cover(&items[1], "http://invalid"));
    CHECK(!items[1].artwork[0]);
    CHECK(bridge_apply_playlist_cover(&items[1], "https://mosaic.scdn.co/640/a1b2c3d4"));
    CHECK(!strcmp(items[1].artwork, "https://mosaic.scdn.co/640/a1b2c3d4"));

    View *view = &app_state.view;
    view->authenticated = true;
    view->connecting = false;
    view->list = (ListView){.loaded = true,
                            .revision = 4,
                            .next_offset = 20,
                            .request = {.kind = BROWSE_PROFILE_PLAYLISTS, .offset = 10}};
    copy_utf8(view->list.request.query, sizeof(view->list.request.query), "friend");
    copy_utf8(view->list.filter, sizeof(view->list.filter), "mix");
    view->playlists = (ListView){0};
    app_state.collection = items;
    app_state.collection_count = 2;
    app_state.collection_capacity = 0;
    app_state.playlist_covers_generation = bridge_playlist_covers_generation() + 7;
    app_state.next_content_refresh_ms = 0;
    app_state.sync.next_ms = UINT64_MAX;
    Worker *content = &app_state.workers[LANE_CONTENT];
    Worker *friends = &app_state.workers[LANE_FRIENDS];
    unsigned revision = view->list.revision;

    for (unsigned tick = 0; tick < 20; ++tick) {
        app_tick(true);
        CHECK(!worker_queued_action(content, ACTION_REFRESH));
        CHECK(!worker_queued_action(content, ACTION_LIBRARY));
    }

    unsigned social_jobs = 0;

    for (unsigned i = 0; i < friends->count; ++i) {
        if (friends->jobs[(friends->head + i) % friends->capacity].action == ACTION_PROFILE_SOCIAL) {
            ++social_jobs;
        }
    }

    CHECK(social_jobs == 1);

    CHECK(view->list.request.offset == 10);
    CHECK(view->list.next_offset == 20);
    CHECK(!strcmp(view->list.request.query, "friend"));
    CHECK(!strcmp(view->list.filter, "mix"));
    CHECK(view->list.revision == revision);
    CHECK(app_state.playlist_covers_generation == bridge_playlist_covers_generation());
    CHECK(!strcmp(items[0].artwork, "https://i.scdn.co/image/custom"));
    CHECK(!strcmp(items[1].artwork, "https://mosaic.scdn.co/640/a1b2c3d4"));

    for (unsigned i = 0; i < LANE_COUNT; ++i) {
        app_state.workers[i] = (Worker){0};
    }

    app_state.collection = NULL;
    app_state.collection_count = 0;
    view->authenticated = false;
    view->list = (ListView){0};
    app_state.sync.next_ms = 0;
}

int main(void) {
    test_shared_cooldowns();
    test_queue_wakeups();
    test_normal_queue_refresh();
    test_queue_submission();
    test_connect_order();
    test_cover_refresh_in_place();
    return 0;
}
