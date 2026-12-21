#include "app_internal.h"
#include "test_storage.h"
#include "app_session_internal.h"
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

static void test_dispatch(void) {
    CHECK(app_lane_for(ACTION_SEEK) == LANE_PLAYER);
    CHECK(app_lane_for(ACTION_PLAYBACK_FOLLOWUP) == LANE_STATE);
    CHECK(app_lane_for(ACTION_LYRICS) == LANE_LYRICS);
    CHECK(app_lane_for(ACTION_JAM) == LANE_FRIENDS);
    CHECK(!app_jam(JAM_START));
    CHECK(!app_jam(JAM_EXIT));
    CHECK(app_lane_for(ACTION_FRIENDS_FETCH) == LANE_FRIENDS);
    CHECK(app_lane_for(ACTION_CREDITS_FETCH) == LANE_FRIENDS);
    CHECK(app_lane_for(ACTION_CREDITS_LOGIN) == LANE_FRIENDS);
    CHECK(app_lane_for(ACTION_BROWSE) == LANE_CONTENT);
    CHECK(app_player_command(ACTION_RADIO));
    CHECK(!app_player_command(ACTION_SYNC_WEB));
}

static void test_create_jobs(void) {
    Job queued = {0};
    Worker paused = {.running = true, .jobs = &queued, .capacity = 1};
    app_state.view.authenticated = true;
    app_state.workers[LANE_CONTENT] = paused;

    CHECK(app_playlist_create("Weekend", NULL));
    CHECK(queued.action == ACTION_PLAYLIST_CREATE && !strcmp(queued.browse.title, "Weekend"));
    CHECK(!queued.item.id[0]);
    app_state.workers[LANE_CONTENT] = (Worker){0};

    if (friends_available()) {
        app_state.workers[LANE_FRIENDS] = paused;
        CHECK(!app_jam(JAM_START));
        app_state.view.friends.connected = true;
        CHECK(!app_jam(JAM_EXIT));
        CHECK(app_jam(JAM_START));
        CHECK(queued.action == ACTION_JAM && queued.value == JAM_START);
        CHECK(app_state.view.jam.busy && !app_jam(JAM_START));

        app_jam_clear_locked();
        app_state.view.friends.connected = false;
        app_run_jam(&queued);
        CHECK(!app_state.view.jam.busy && !app_state.view.jam.active);
        app_state.workers[LANE_FRIENDS] = (Worker){0};
    }

    app_state.view.authenticated = false;
}

static void test_jam_guest_permissions(void) {
    Jam jam = {.active = true, .owner = false, .queue_only = true};

    CHECK(!jam_can_control(&jam, ACTION_NEXT));
    CHECK(!jam_can_control(&jam, ACTION_PLAY_ITEM));
    CHECK(jam_can_control(&jam, ACTION_ENQUEUE));

    // An unknown volume policy is not a restriction; an explicit "disabled" is.
    CHECK(jam_can_control(&jam, ACTION_VOLUME));
    jam.volume_available = true;
    CHECK(!jam_can_control(&jam, ACTION_VOLUME));
    jam.volume_allowed = true;
    CHECK(jam_can_control(&jam, ACTION_VOLUME));

    jam.queue_only = false;
    CHECK(jam_can_control(&jam, ACTION_NEXT));

    jam.owner = true;
    jam.queue_only = true;
    jam.volume_allowed = false;
    CHECK(jam_can_control(&jam, ACTION_NEXT) && jam_can_control(&jam, ACTION_VOLUME));

    // A blocked guest command keeps the shown playback state and explains why.
    app_state.view.authenticated = true;
    app_state.view.jam = (Jam){.active = true, .queue_only = true};
    app_state.view.playback.playing = false;
    unsigned revision = app_state.view.playback_revision;
    CHECK(!app_command((Job){.action = ACTION_PLAY}));
    CHECK(!app_state.view.playback.playing && app_state.view.playback_revision == revision);
    CHECK(strstr(app_state.view.status, "Jam host") != NULL);

    app_state.view.jam = (Jam){0};
    app_state.view.status[0] = 0;
    app_state.view.authenticated = false;
}

static void test_passive_connect_keeps_local_queue_on_its_player(void) {
    static Queue shown;
    View *view = &app_state.view;
    CatalogItem pending = {.kind = ITEM_TRACK, .id = "0123456789abcdefghij01", .playable = true};
    Playback desktop = {.has_device = true, .device_id = "desktop"};
    Playback phone = {.has_device = true, .device_id = "phone", .uri = "spotify:track:0123456789abcdefghij99"};

    platform_lock();
    copy_utf8(view->engine_device_id, sizeof(view->engine_device_id), desktop.device_id);
    app_queue_target_locked("");
    app_state.up_next[0] = pending;
    app_state.up_next_count = 1;
    view->queue.count = 1;
    view->queue.items[0] = (CatalogItem){.id = "playlist-next"};
    view->playback = phone;

    CHECK(!app_queue_controls_locked(&phone));
    CHECK(!worker_radio_fallback_locked(&phone));
    app_compose_queue_locked(&view->queue, &shown, 0);
    CHECK(!shown.queued && shown.count == 1 && !strcmp(shown.items[0].id, "playlist-next"));
    CHECK(app_state.up_next_count == 1);

    Job submitted = {0};
    app_state.workers[LANE_PLAYER] = (Worker){.running = true, .jobs = &submitted, .capacity = 1};
    view->authenticated = true;
    platform_unlock();

    CHECK(!app_clear_queue());
    CatalogItem addition = {.kind = ITEM_TRACK, .id = "0123456789abcdefghij02", .playable = true};
    CHECK(app_enqueue_item(&addition));
    CHECK(submitted.action == ACTION_ENQUEUE && !strcmp(submitted.item.id, addition.id));
    CHECK(!strcmp(submitted.target.device_id, phone.device_id));

    platform_lock();
    CHECK(app_state.up_next_count == 1 && !app_queue_controls_locked(&phone));
    app_state.workers[LANE_PLAYER] = (Worker){0};
    view->authenticated = false;
    view->playback = desktop;
    CHECK(app_queue_controls_locked(&desktop));
    app_compose_queue_locked(&view->queue, &shown, 0);
    CHECK(shown.queued == 1 && !strcmp(shown.items[0].id, pending.id));

    app_queue_target_locked(phone.device_id);
    CHECK(app_queue_controls_locked(&phone));
    app_queue_target_locked(desktop.device_id);
    CHECK(!app_queue_controls_locked(&phone));

    app_state.up_next_count = 0;
    view->engine_device_id[0] = 0;
    view->playback = (Playback){0};
    view->queue = (Queue){0};
    platform_unlock();
}

static void test_optimistic_playlist_refresh(void) {
    platform_lock();
    View *view = &app_state.view;
    view->playback = (Playback){.uri = "spotify:track:a", .context_uri = "spotify:playlist:first"};
    view->queue.has_current = true;
    view->queue.current = (CatalogItem){.id = "a"};
    copy_utf8(app_state.sync.prefetched_uri, sizeof(app_state.sync.prefetched_uri), view->playback.uri);

    Job play = {.action = ACTION_PLAY_ITEM, .item = {.kind = ITEM_PLAYLIST, .id = "4uLU6hMCjMI75M1A2tKUQC"}};
    app_optimistic(&play);
    CHECK(app_queue_prefetch_locked(&view->playback));
    CHECK(!app_queue_prefetch_locked(&view->playback));

    view->playback = (Playback){0};
    view->queue = (Queue){0};
    app_state.sync = (PlayerSync){0};
    platform_unlock();
}

static void test_normal_enqueue_updates_snapshot(void) {
    static View snapshot;
    CatalogItem song = {.kind = ITEM_TRACK, .id = "4uLU6hMCjMI75M1A2tKUQC", .playable = true};
    Queue *remote = &app_state.view.queue;

    app_state.view.authenticated = true;
    remote->items[0] = (CatalogItem){.id = "next"};
    remote->count = 1;

    CHECK(app_enqueue_item(&song));
    app_snapshot_into(&snapshot);
    CHECK(snapshot.queue.queued == 1 && snapshot.queue.count == 2);
    CHECK(!strcmp(snapshot.queue.items[0].id, song.id));
    CHECK(!strcmp(snapshot.queue.items[1].id, "next"));

    CHECK(app_dequeue(song.id));
    app_snapshot_into(&snapshot);
    CHECK(snapshot.queue.queued == 0 && snapshot.queue.count == 1);
    CHECK(!strcmp(snapshot.queue.items[0].id, "next"));

    *remote = (Queue){0};
    app_state.view.authenticated = false;
}

static void test_jam_enqueue_goes_to_shared_queue(void) {
    Job queued = {0};
    Worker paused = {.running = true, .jobs = &queued, .capacity = 1};
    CatalogItem song = {.kind = ITEM_TRACK, .id = "4uLU6hMCjMI75M1A2tKUQC", .playable = true};

    app_state.view.authenticated = true;
    app_state.view.playback.has_device = true;
    app_state.view.jam = (Jam){.active = true};
    app_state.workers[LANE_PLAYER] = paused;

    unsigned local = app_state.up_next_count;
    CHECK(app_enqueue_item(&song));
    CHECK(queued.action == ACTION_ENQUEUE && !strcmp(queued.item.id, song.id));
    CHECK(app_state.up_next_count == local);

    app_state.workers[LANE_PLAYER] = (Worker){0};
    app_state.view.jam = (Jam){0};
    app_state.view.playback.has_device = false;
    app_state.view.authenticated = false;
}

static void test_jam_invite_on_discovery(void) {
    platform_lock();
    app_jam_clear_locked();
    app_state.view.friends.connected = true;

    CHECK(!strcmp(app_jam_poll_operation_locked(), "status"));
    CHECK(app_jam_apply_locked("{}", JAM_POLL));
    CHECK(!strcmp(app_jam_poll_operation_locked(), "status"));
    CHECK(app_jam_apply_locked("{\"id\":\"first\",\"link\":\"https://spotify.link/invite\"}", JAM_POLL));
    CHECK(!strcmp(app_jam_poll_operation_locked(), "poll"));
    CHECK(app_jam_apply_locked("{\"id\":\"first\"}", JAM_POLL));
    unsigned revision = app_state.view.jam.revision;
    platform_unlock();

    char link[SEARCH_CAPACITY];
    CHECK(app_jam_invite(revision, link, sizeof(link)));
    CHECK(!strcmp(link, "https://spotify.link/invite"));

    platform_lock();

    // A push can discover another Jam without a link. Bound automatic retries per session.
    CHECK(app_jam_apply_locked("{\"id\":\"second\"}", JAM_POLL));
    CHECK(!app_state.view.jam.has_link);
    CHECK(!strcmp(app_jam_poll_operation_locked(), "status"));
    CHECK(app_jam_apply_locked("{\"id\":\"second\"}", JAM_POLL));
    CHECK(!strcmp(app_jam_poll_operation_locked(), "poll"));

    app_jam_clear_locked();
    app_state.view.friends.connected = false;
    platform_unlock();
}

static void test_jam_session_parsing(void) {
    platform_lock();

    const char *session = "{\"id\":\"s1\",\"owner\":false,\"queue_only\":true,\"volume\":\"DISABLED\","
                          "\"timestamp\":\"20\",\"link\":\"https://spotify.link/jam\","
                          "\"members\":[{\"username\":\"ana\",\"name\":\"Ana\",\"image\":\"https://i/a\","
                          "\"host\":true},{\"username\":\"bo\",\"name\":\"\",\"image\":\"http://i/b\","
                          "\"host\":false}],\"queue\":{\"playing\":\"spotify:track:x\","
                          "\"tracks\":[[\"spotify:track:a\",\"bo\"],[\"spotify:track:b\",\"\"]]}}";
    CHECK(app_jam_apply_locked(session, JAM_REFRESH));

    const Jam *jam = &app_state.view.jam;
    CHECK(jam->active && !jam->owner && jam->queue_only && jam->has_link);
    CHECK(jam->volume_available && !jam->volume_allowed && jam->timestamp == 20);

    // An older update for the same session is ignored.
    unsigned revision = jam->revision;
    CHECK(app_jam_apply_locked("{\"id\":\"s1\",\"owner\":true,\"timestamp\":10}", JAM_POLL));
    CHECK(jam->revision == revision && !jam->owner);

    // Attribution follows Spotify's queue positions into the shown rows.
    Queue *spotify = &app_state.view.queue;
    *spotify = (Queue){.count = 2, .received = 2, .total = 2, .has_current = true};
    copy_utf8(spotify->items[0].id, sizeof(spotify->items[0].id), "a");
    copy_utf8(spotify->items[1].id, sizeof(spotify->items[1].id), "b");
    copy_utf8(app_state.view.playback.uri, sizeof(app_state.view.playback.uri), "spotify:track:x");

    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);
    view->jam = *jam;
    view->friends.connected = true;
    view->playback = app_state.view.playback;
    app_compose_queue_locked(spotify, &view->queue, 0);
    platform_unlock();

    JamPeople *people = calloc(1, sizeof(*people));
    CHECK(people != NULL);
    app_jam_people(view, people);

    if (friends_available()) {
        CHECK(people->count == 2 && people->members[0].host && !strcmp(people->members[0].name, "Ana"));
        CHECK(!strcmp(people->members[1].name, "bo") && !people->members[1].image[0]);
        CHECK(people->added_by[0] == 2 && people->added_by[1] == 0);
    }

    // Membership updates can move an avatar without including a new queue.
    platform_lock();
    CHECK(app_jam_apply_locked("{\"id\":\"s1\",\"members\":[{\"username\":\"bo\"},{\"username\":\"ana\"}]}",
                               JAM_POLL));
    view->jam = *jam;
    platform_unlock();
    app_jam_people(view, people);
    CHECK(people->added_by[0] == 1 && !strcmp(people->members[0].name, "bo"));

    // Two people can queue the same song. Keep the avatar with its position.
    platform_lock();
    CHECK(app_jam_apply_locked("{\"id\":\"s1\",\"members\":[{\"username\":\"bo\"},{\"username\":\"ana\"}],"
                               "\"queue\":{\"playing\":\"spotify:track:x\",\"tracks\":["
                               "[\"spotify:track:a\",\"spotify:user:ana\"],[\"spotify:track:a\",\"bo\"]]}}",
                               JAM_POLL));
    view->jam = *jam;
    spotify->items[1] = spotify->items[0];
    app_compose_queue_locked(spotify, &view->queue, 0);
    platform_unlock();
    app_jam_people(view, people);
    CHECK(people->added_by[0] == 2 && people->added_by[1] == 1);

    // A different song playing means the attribution belongs to another queue.
    copy_utf8(view->playback.uri, sizeof(view->playback.uri), "spotify:track:y");
    app_jam_people(view, people);
    CHECK(people->added_by[0] == 0);

    platform_lock();
    CHECK(app_jam_apply_locked("{}", JAM_POLL));
    CHECK(!jam->active);
    *spotify = (Queue){0};
    app_state.view.playback.uri[0] = 0;
    platform_unlock();

    free(people);
    free(view);
}

static void test_jam_queue_is_spotifys(void) {
    CatalogItem order[3] = {0};
    const char *ids[3] = {"0000000000000000000cur", "000000000000000000min1", "000000000000000000min2"};

    for (unsigned i = 0; i < 3; ++i) {
        order[i].kind = ITEM_TRACK;
        order[i].playable = true;
        copy_utf8(order[i].id, sizeof(order[i].id), ids[i]);
    }

    platform_lock();
    app_capture_play_order_items_locked(order, 3);
    copy_utf8(app_state.view.playback.uri, sizeof(app_state.view.playback.uri),
              "spotify:track:0000000000000000000cur");
    app_state.view.playback.context_uri[0] = 0;

    Queue *spotify = &app_state.view.queue;
    *spotify = (Queue){.count = 1, .received = 1, .total = 1, .has_current = true};
    copy_utf8(spotify->items[0].id, sizeof(spotify->items[0].id), "guest");

    // Outside a Jam the app shows its own play order.
    static Queue shown;
    app_compose_queue_locked(spotify, &shown, 0);
    CHECK(shown.count == 2 && !strcmp(shown.items[0].id, "000000000000000000min1"));

    // In a Jam everyone must see the same queue, so it comes from Spotify.
    app_state.view.jam.active = true;
    app_compose_queue_locked(spotify, &shown, 0);
    CHECK(shown.count == 1 && !strcmp(shown.items[0].id, "guest"));

    // A pending local batch and a previous handoff must not change Spotify's rows.
    app_state.up_next[0] = order[1];
    app_state.up_next_count = 1;
    copy_utf8(app_state.handoff_id, sizeof(app_state.handoff_id), "guest");
    spotify->current = order[0];
    spotify->added = 1;
    spotify->items[1] = order[2];
    spotify->count = 2;
    app_compose_queue_locked(spotify, &shown, 0);
    CHECK(shown.count == 2 && shown.total == 2 && shown.queued == 0 && shown.added == 1);
    CHECK(!strcmp(shown.items[0].id, "guest") && !strcmp(shown.items[1].id, ids[2]));
    CHECK(app_queue_next_locked() == &spotify->items[0]);

    app_state.view.jam.active = false;
    CHECK(app_queue_next_locked() == &app_state.up_next[0]);
    app_state.up_next_count = 0;
    app_state.handoff_id[0] = 0;
    app_capture_play_order_items_locked(NULL, 0);
    *spotify = (Queue){0};
    app_state.view.playback.uri[0] = 0;
    platform_unlock();
}

static void test_jam_guest_removal(void) {
    if (!friends_available()) {
        return;
    }

    Job queued = {0};
    Worker paused = {.running = true, .jobs = &queued, .capacity = 1};

    platform_lock();
    app_state.view.authenticated = true;
    app_state.view.friends.connected = true;
    CHECK(app_jam_apply_locked("{\"id\":\"s9\",\"owner\":true,\"members\":["
                               "{\"id\":\"h1\",\"username\":\"me\",\"name\":\"Me\",\"host\":true},"
                               "{\"id\":\"g2\",\"username\":\"ana\",\"name\":\"Ana\",\"host\":false}]}",
                               JAM_REFRESH));
    unsigned revision = app_state.view.jam.revision;
    app_state.workers[LANE_FRIENDS] = paused;
    platform_unlock();

    // The host cannot be removed, and a list that changed since it was shown is refused.
    CHECK(!app_jam_remove(0, revision));
    CHECK(!app_jam_remove(1, revision + 1));
    CHECK(!app_jam_remove(5, revision));
    CHECK(!app_jam(JAM_REMOVE_GUEST));

    CHECK(app_jam_remove(1, revision));
    CHECK(queued.action == ACTION_JAM && queued.value == ((unsigned)JAM_REMOVE_GUEST | 1u << 8));
    CHECK(app_state.view.jam.busy);

    platform_lock();
    app_state.workers[LANE_FRIENDS] = (Worker){0};
    app_jam_clear_locked();
    app_state.view.friends.connected = false;
    app_state.view.authenticated = false;
    platform_unlock();
}

static void test_pause_and_resume(void) {
    Playback *playback = &app_state.view.playback;
    playback->playing = true;
    playback->resuming_disallowed = true;
    playback->pausing_disallowed = true;

    app_optimistic(&(Job){.action = ACTION_PAUSE});
    CHECK(!playback->playing && !playback->resuming_disallowed);
    CHECK(playback->pausing_disallowed);
    CHECK(app_state.command_seq == 1 && app_state.view.playback_revision == 1);

    app_optimistic(&(Job){.action = ACTION_PLAY});
    CHECK(playback->playing && !playback->pausing_disallowed);
    CHECK(app_state.command_seq == 2 && app_state.view.playback_revision == 2);
}

static bool pause_during_sync(const char *device, Playback *out) {
    platform_lock();
    *out = app_state.view.playback;
    app_optimistic(&(Job){.action = ACTION_PAUSE});
    platform_unlock();

    return !strcmp(device, "test-device");
}

static EngineCommand accept_control(const char *command, unsigned value) {
    (void)command;
    (void)value;
    return ENGINE_COMMAND_ACCEPTED;
}

static void test_playback_responses(void) {
    Spotify spotify = {0};
    engine_set_options((EngineOptions){.command = accept_control, .playback = pause_during_sync});
    app_state.view.engine = ENGINE_READY;
    snprintf(app_state.view.engine_device_id, sizeof(app_state.view.engine_device_id), "test-device");

    Playback *playback = &app_state.view.playback;
    *playback = (Playback){.has_device = true,
                           .device_id = "test-device",
                           .playing = true,
                           .uri = "spotify:track:old",
                           .position_known = true,
                           .duration_ms = 60000,
                           .position_ms = 9000};
    app_state.view.playback_received_ms = platform_milliseconds();

    Job pause = {.action = ACTION_PAUSE, .target = *playback};
    unsigned revision = app_state.view.playback_revision;
    Job poll = {.action = ACTION_SYNC, .seq = app_state.command_seq};

    app_state.workers[LANE_PLAYER].active = true;
    app_state.workers[LANE_PLAYER].action = ACTION_PAUSE;
    worker_run_sync(&spotify, &poll);
    CHECK(playback->playing && app_state.view.playback_revision == revision);
    app_state.workers[LANE_PLAYER].active = false;

    worker_run_sync(&spotify, &poll);
    CHECK(!playback->playing && app_state.view.playback_revision == revision + 1);
    CHECK(app_state.sync.next_ms <= platform_milliseconds() + 100);

    pause.seq = app_state.command_seq;
    Job shuffle = {.action = ACTION_SHUFFLE, .target = *playback, .value = 1};
    app_optimistic(&shuffle);
    CHECK(playback->shuffle && !playback->playing);

    Job repeat = {.action = ACTION_REPEAT, .target = *playback, .value = REPEAT_TRACK};
    app_optimistic(&repeat);
    CHECK(playback->repeat == REPEAT_TRACK);

    app_run_player(&spotify, &pause);
    app_run_player(&spotify, &shuffle);
    app_run_player(&spotify, &repeat);

    Playback stale = pause.target;
    uint64_t now = platform_milliseconds();
    CHECK(player_sync_waiting(&app_state.sync, &stale, now));
    stale.playing = false;
    CHECK(!player_sync_waiting(&app_state.sync, &stale, now));
    CHECK(player_sync_reconcile_options(&app_state.sync, &stale, now));
    CHECK(stale.shuffle && stale.repeat == REPEAT_TRACK);

    app_optimistic(&(Job){.action = ACTION_PLAY});
    CHECK(playback->playing);
    Job previous = {.action = ACTION_PREVIOUS, .target = *playback};
    app_optimistic(&previous);
    CHECK(app_state.view.changing_track && playback->position_ms == 0 && playback->playing);
    app_run_player(&spotify, &previous);
    CHECK(player_sync_waiting(&app_state.sync, &previous.target, platform_milliseconds()));

    Playback restarted = previous.target;
    restarted.position_ms = 50;
    CHECK(!player_sync_waiting(&app_state.sync, &restarted, platform_milliseconds()));
    CHECK(player_sync_waiting(&app_state.sync, &previous.target, platform_milliseconds()));

    app_state.view.changing_track = false;
    app_state.up_next_count = 1;
    app_state.up_next[0] = (CatalogItem){.kind = ITEM_TRACK, .id = "0123456789abcdefghij01", .title = "Next"};
    Job next = {.action = ACTION_NEXT, .target = *playback};
    app_optimistic(&next);
    CHECK(!strcmp(playback->title, "Next") && playback->playing && app_state.view.changing_track);
    CHECK(playback->position_ms == 0);

    app_state.up_next_count = 0;
    app_run_player(&spotify, &next);
    CHECK(player_sync_waiting(&app_state.sync, &next.target, platform_milliseconds()));
    CHECK(!player_sync_waiting(&app_state.sync, playback, platform_milliseconds()));

    app_state.view.changing_track = false;
    app_state.view.engine = ENGINE_OFF;
    app_state.view.engine_device_id[0] = 0;
    app_state.sync = (PlayerSync){0};
    engine_set_options((EngineOptions){0});
}

static void test_failed_submission_preserves_other_seeks(void) {
    player_seek_requested(&app_state.seek, 7, 1000);
    app_state.shutting_down = true;

    CHECK(!app_submit_command((Job){.action = ACTION_VOLUME}));
    CHECK(app_state.seek.pending);

    CHECK(!app_submit_command((Job){.action = ACTION_SEEK, .seq = 6}));
    CHECK(app_state.seek.pending);

    CHECK(!app_submit_command((Job){.action = ACTION_SEEK, .seq = 7}));
    CHECK(!app_state.seek.pending);

    app_state.shutting_down = false;
}

static void test_missing_session(void) {
    Spotify spotify = {0};
    Playback playback = {.playing = true};
    static BrowsePage page;

    CHECK(!spotify_playback(&spotify, &playback));
    CHECK(playback.playing);
    CHECK(!strcmp(spotify.message, "Connect your Spotify account first."));

    spotify.message[0] = 0;
    CHECK(!spotify_recent_albums(&spotify, &page));
    CHECK(!strcmp(spotify.message, "Connect your Spotify account first."));
}

static void test_playlist_end_does_not_insert_radio(void) {
    Playback track = {.playing = true,
                      .uri = "spotify:track:0123456789abcdefghij99",
                      .context_uri = "spotify:playlist:0123456789abcdefghij01",
                      .position_known = true,
                      .duration_ms = 180000,
                      .position_ms = 170000};

    platform_lock();
    CHECK(!worker_radio_fallback_locked(&track));
    track.shuffle = true;
    CHECK(!worker_radio_fallback_locked(&track));

    track.context_uri[0] = 0;
    CatalogItem song = {.kind = ITEM_TRACK, .playable = true, .id = "0123456789abcdefghij99"};
    app_capture_play_order_items_locked(&song, 1);
    CHECK(!worker_radio_fallback_locked(&track));
    app_capture_play_order_items_locked(NULL, 0);

    Queue *queue = &app_state.view.queue;
    queue->has_current = true;
    queue->current = song;
    queue->count = 1;
    CHECK(!worker_radio_fallback_locked(&track));

    *queue = (Queue){0};
    CHECK(worker_radio_fallback_locked(&track));
    platform_unlock();
}

static void test_search_radio_ignores_autoplay_queue(void) {
    Spotify spotify = {0};
    Playback playback = {.playing = true, .uri = "spotify:track:0123456789abcdefghij99"};
    unsigned session = app_state.view.session_revision;
    app_state.radio_guarded_uri[0] = 0;
    app_state.up_next_count = 0;

    app_state.view.playback = playback;
    worker_playback_followup(&spotify, &playback, FOLLOW_RADIO, session);
    CHECK(!app_state.radio_guarded_uri[0]);

    // A late followup from search must not take over a new playlist.
    app_state.search_radio_seed = (CatalogItem){0};
    worker_playback_followup(&spotify, &playback, FOLLOW_RADIO | FOLLOW_SEED, session);
    CHECK(!app_state.radio_guarded_uri[0]);
    app_state.search_radio_seed = (CatalogItem){.kind = ITEM_TRACK, .id = "0123456789abcdefghij99"};
    CHECK(!app_state.radio_guarded_uri[0]);

    worker_playback_followup(&spotify, &playback, FOLLOW_RADIO | FOLLOW_SEED, session);
    CHECK(!strcmp(app_state.radio_guarded_uri, playback.uri));

    CHECK(!worker_claim_radio_locked(playback.uri, session, true));
    app_state.search_radio_seed = (CatalogItem){0};
    app_state.view.playback = (Playback){0};
    app_state.radio_guarded_uri[0] = 0;
}

static void test_search_radio_appends_after_current_song(void) {
    CatalogItem seed = {.kind = ITEM_TRACK, .id = "0123456789abcdefghij99", .playable = true};
    CatalogItem tracks[2] = {
        {.kind = ITEM_TRACK, .id = "0123456789abcdefghij01", .playable = true},
        {.kind = ITEM_TRACK, .id = "0123456789abcdefghij02", .playable = true},
    };
    unsigned session = app_state.view.session_revision;
    app_state.up_next_count = 0;
    app_state.radio_guarded_uri[0] = 0;

    unsigned stale = app_state.up_next_generation;
    app_replace_up_next_locked();
    CHECK(!worker_finish_radio_locked(&seed, tracks, 2, session, stale));
    CHECK(app_state.up_next_count == 0 && !app_state.radio_guarded_uri[0]);

    CHECK(worker_claim_radio_locked("spotify:track:0123456789abcdefghij99", session, true));
    CHECK(worker_finish_radio_locked(&seed, tracks, 2, session, app_state.up_next_generation));
    CHECK(app_state.up_next_count == 2);
    CHECK(!strcmp(app_state.up_next[0].id, tracks[0].id) && !strcmp(app_state.up_next[1].id, tracks[1].id));
    CHECK(!strcmp(app_state.radio_guarded_uri, "spotify:track:0123456789abcdefghij99"));

    app_state.up_next_count = 0;
    app_state.radio_guarded_uri[0] = 0;
}

int main(void) {
    CHECK(test_storage_init());

    char saved[PLATFORM_PATH_CAPACITY];
    CHECK(app_data_file_path("session-playback.json", saved));
    CHECK(!platform_file_exists(saved));

    test_dispatch();
    test_create_jobs();
    test_jam_guest_permissions();
    test_jam_enqueue_goes_to_shared_queue();
    test_jam_invite_on_discovery();
    test_jam_session_parsing();
    test_jam_queue_is_spotifys();
    test_jam_guest_removal();
    test_pause_and_resume();
    test_missing_session();
    test_playlist_end_does_not_insert_radio();
    test_search_radio_ignores_autoplay_queue();
    test_search_radio_appends_after_current_song();
    test_playback_responses();
    test_failed_submission_preserves_other_seeks();
    test_passive_connect_keeps_local_queue_on_its_player();
    test_normal_enqueue_updates_snapshot();
    test_optimistic_playlist_refresh();

    return 0;
}
