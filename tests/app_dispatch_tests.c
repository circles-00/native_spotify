#include "app_internal.h"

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
    CHECK(app_lane_for(ACTION_FRIENDS_FETCH) == LANE_FRIENDS);
    CHECK(app_lane_for(ACTION_CREDITS_FETCH) == LANE_FRIENDS);
    CHECK(app_lane_for(ACTION_CREDITS_LOGIN) == LANE_FRIENDS);
    CHECK(app_lane_for(ACTION_BROWSE) == LANE_CONTENT);
    CHECK(app_player_command(ACTION_RADIO));
    CHECK(!app_player_command(ACTION_SYNC_WEB));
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

int main(void) {
    test_dispatch();
    test_pause_and_resume();
    test_missing_session();

    return 0;
}
