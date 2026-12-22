#define _POSIX_C_SOURCE 200809L
#include "app.h"
#include "app_content_internal.h"
#include "app_internal.h"
#include "app_workers_internal.h"
#include "test_storage.h"
#include "app_chat_internal.h"
#include "share_dialog.h"
#include "ui/create_dialog.h"
#include "app_session_internal.h"
#include "platform.h"
#include "player_fixture.h"
#include "ui/artwork_cache.h"
#include "ui/canvas_raster.h"
#include "ui/controller.h"
#include "ui/dark_palette.h"
#include "ui/scene.h"
#include "ui/scene_draw_internal.h"
#include "ui/scene_internal.h"
#include "ui/panel_chat.h"
#include "ui/profile_people_scene.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include "platform/linux_backend_internal.h"
#include "platform/linux_canvas.h"
#include "platform/linux_keys.h"
#ifdef HAVE_WAYLAND
#include "platform/linux_wayland_internal.h"
#endif
#include <fontconfig/fontconfig.h>
#endif

#ifdef _WIN32
#include <windows.h>
#include "platform/win32_canvas.h"
#else
#include <time.h>
#include <unistd.h>
#endif

static unsigned checks;

#if defined(__GNUC__) || defined(__clang__)
#define TEST_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define TEST_NOINLINE __declspec(noinline)
#else
#define TEST_NOINLINE
#endif

#define CHECK(expression)                                                                                    \
    do {                                                                                                     \
        ++checks;                                                                                            \
        if (!(expression)) {                                                                                 \
            fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expression);                          \
            exit(1);                                                                                         \
        }                                                                                                    \
    } while (0)

static void wait_loaded(void) {
    View *snapshot = malloc(sizeof(*snapshot));
    CHECK(snapshot != NULL);

    for (unsigned i = 0; i < 200; ++i) {
        app_snapshot_into(snapshot);

        if (!snapshot->list.loading) {
            break;
        }

#ifdef _WIN32
        Sleep(5);
#else
        struct timespec interval = {0, 5000000};
        nanosleep(&interval, NULL);
#endif
    }

    app_snapshot_into(snapshot);
    CHECK(!snapshot->list.loading);
    free(snapshot);
}

#ifndef _WIN32
static void fixture_list(View *view, const BrowseRequest *request, const BrowsePage *page) {
    view->list.request = *request;
    view->list.loaded = true;
    view->list.count = page->count;
    view->list.total = page->total;
    view->list.first = 0;
    view->list.rows_count = page->count;
    memcpy(view->list.rows, page->items, page->count * sizeof(page->items[0]));
}
#endif

static TEST_NOINLINE void test_no_session(void) {
    View *snapshot = malloc(sizeof(*snapshot));
    CHECK(snapshot != NULL);
    app_snapshot_into(snapshot);
    CHECK(snapshot->engine == ENGINE_OFF && !snapshot->list.loaded && !snapshot->list.loading);
    CHECK(!app_browse(BROWSE_SEARCH, ""));
    CHECK(!app_select(0));
    CHECK(!app_activate());
    CHECK(!app_open_link());
    CHECK(!app_transfer());
    CHECK(!app_seek(500));
    CHECK(!app_volume(50));
    CHECK(!app_select_device(0));
    CHECK(!app_load_more());
    CHECK(!list_row(&snapshot->list, 0));

    app_snapshot_into(snapshot);
    unsigned revision = snapshot->playback_revision;
    app_action(ACTION_PLAY);
    app_snapshot_into(snapshot);
    CHECK(!snapshot->playback.playing && snapshot->playback_revision == revision);
    CHECK(!strcmp(snapshot->status, "Connect your Spotify account first."));

    app_action(ACTION_DEVICES);
    app_snapshot_into(snapshot);
    CHECK(!snapshot->devices.count);

    app_action(ACTION_QUEUE);
    wait_loaded();
    app_snapshot_into(snapshot);
    CHECK(!snapshot->queue.count);
    CHECK(!strcmp(snapshot->status, "Connect your Spotify account first."));

    CHECK(!app_engine_key("short", 5));
    app_snapshot_into(snapshot);
    CHECK(strstr(snapshot->engine_message, "does not contain a Soloist key") != NULL);
    free(snapshot);
}

static TEST_NOINLINE void test_layout(void) {
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    view.authenticated = true;

    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.sidebar.x == 0 && scene.sidebar.y == 0 && scene.sidebar.w == 223);
    CHECK(scene.content.x == scene.sidebar.x + scene.sidebar.w);
    CHECK(scene_view_scale(1920, 1200, 1.0f, SCENE_ZOOM_DEFAULT) == 1.0f);
    CHECK(scene.player.y >= scene.content.y + scene.content.h);
    CHECK(scene.search.x > scene.content.x && scene.search.y + scene.search.h < scene.content.y);
    CHECK(scene.search.w > 320 && scene.search.h > 30);
    float content_center = scene.content.x + scene.content.w * 0.5f;
    float search_center = scene.search.x + scene.search.w * 0.5f;
    CHECK(search_center >= content_center - 1.0f && search_center <= content_center + 1.0f);

    Rect back = scene.hits[HIT_BACK].rect;
    Rect forward = scene.hits[HIT_FORWARD].rect;
    Rect top_home = scene.hits[HIT_TOP_HOME].rect;
    CHECK(back.x == scene.sidebar.w + 21 && back.y == 11 && back.w == 28 && back.h == 28);
    CHECK(forward.x == scene.sidebar.w + 57 && forward.y == 11 && forward.w == 28 && forward.h == 28);
    CHECK(scene.hits[HIT_TOP_HOME].enabled);
    CHECK(top_home.x > forward.x + forward.w && top_home.x + top_home.w < scene.search.x);
    CHECK(scene_hit(&scene, top_home.x + top_home.w * 0.5f, top_home.y + top_home.h * 0.5f) == HIT_TOP_HOME);

    CHECK(scene_hit(&scene, scene.search.x + 60, 24) == HIT_SEARCH);
    CHECK(scene_hit(&scene, 0, 0) == HIT_NONE);
    Rect library = scene.hits[HIT_LIBRARY_COLLAPSE].rect;
    CHECK(scene_hit(&scene, library.x + 12, library.y + 12) == HIT_LIBRARY_COLLAPSE);
    CHECK(!scene.hits[HIT_SEEK].enabled && !scene.hits[HIT_VOLUME].enabled);

    for (unsigned i = 0; i < 4; ++i) {
        Rect rect = scene.hits[HIT_HOME_QUICK_FIRST + i].rect;
        CHECK(rect.w > 100 && rect.x >= scene.content.x &&
              rect.x + rect.w < scene.content.x + scene.content.w);
        CHECK(rect.y + rect.h < scene.player.y);
        CHECK(scene_hit(&scene, rect.x + 20, rect.y + 20) == HIT_HOME_QUICK_FIRST + i);
    }

    CHECK(playback_parse(PLAYER_FIXTURE, &view.playback));
    ++view.playback_revision;
    scene_layout(&scene, &view, 960, 700);
    CHECK(scene.hits[HIT_SEEK].enabled && scene.hits[HIT_VOLUME].enabled);
    CHECK(scene.draft.seek == 250 && scene.draft.volume == 65);
    CHECK(scene.content.w > 600);
}

static TEST_NOINLINE void test_input_and_activation(void) {
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    view.authenticated = true;
    scene_layout(&scene, &view, 1280, 800);

    CHECK(scene.focus == HIT_NONE && !scene_input(&scene, "x", 1));
    scene.focus = HIT_SEARCH;

    CHECK(scene_input(&scene, "Björk ♫", strlen("Björk ♫")));
    CHECK(scene_key(&scene, &view, KEY_BACKSPACE, false));
    CHECK(!strcmp(scene.query, "Björk "));
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_SEARCH_CLEAR].enabled);
    Rect clear = scene.hits[HIT_SEARCH_CLEAR].rect;
    CHECK(scene_hit(&scene, clear.x + clear.w / 2, clear.y + clear.h / 2) == HIT_SEARCH_CLEAR);
    scene_activate(&scene, &view, HIT_SEARCH_CLEAR);
    CHECK(!scene.query[0] && scene.focus == HIT_SEARCH);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(!scene.hits[HIT_SEARCH_CLEAR].enabled);

    CHECK(scene_input(&scene, "Björk ", strlen("Björk ")));
    scene.select_all = true;
    CHECK(scene_input(&scene, "Jóga", strlen("Jóga")));
    CHECK(!strcmp(scene.query, "Jóga"));
    CHECK(scene_key(&scene, &view, KEY_ENTER, false));
    wait_loaded();
    CHECK(!scene.home);
    {
        View *status_view = malloc(sizeof(*status_view));
        CHECK(status_view != NULL);
        app_snapshot_into(status_view);
        CHECK(!strcmp(status_view->status, "Connect your Spotify account first."));
        free(status_view);
    }

    scene.home = true;
    scene_layout(&scene, &view, 1280, 800);
    Rect card = scene.hits[HIT_HOME_QUICK_FIRST + 1].rect;
    scene_press(&scene, &view, card.x + 20, card.y + 20, 1000);
    CHECK(scene.home);
    scene_release(&scene, &view, 0, 0);
    CHECK(scene.home);

    scene_press(&scene, &view, card.x + 20, card.y + 20, 1000);
    scene_release(&scene, &view, card.x + 20, card.y + 20);
    wait_loaded();
    CHECK(!scene.home && scene.section == BROWSE_SAVED_ALBUMS);

    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_BACK].enabled && !scene.hits[HIT_FORWARD].enabled);
    scene_activate(&scene, &view, HIT_BACK);
    wait_loaded();
    CHECK(!scene.home && scene.section == BROWSE_SEARCH && !strcmp(scene.query, "Jóga"));
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_FORWARD].enabled);
    scene_activate(&scene, &view, HIT_FORWARD);
    wait_loaded();
    CHECK(!scene.home && scene.section == BROWSE_SAVED_ALBUMS);

    CHECK(scene_key(&scene, &view, KEY_ESCAPE, false));
    CHECK(scene.focus == HIT_NONE);

    ++view.session_revision;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(!scene.query[0] && scene.home && scene.panel == PANEL_NONE);
}

static TEST_NOINLINE void test_animation(void) {
    Scene scene;
    scene_init(&scene);
    scene_hover(&scene, HIT_TOP_HOME, 1000);
    CHECK(scene.animating);
    CHECK(scene_tick(&scene, 1016));
    CHECK(scene.hover[HIT_TOP_HOME] > 0 && scene.hover[HIT_TOP_HOME] < 1);

    for (unsigned i = 2; i < 80; ++i) {
        scene_tick(&scene, 1000 + i * 16);
    }

    CHECK(!scene.animating && scene.hover[HIT_TOP_HOME] == 1);
    CHECK(!scene_tick(&scene, 10000));

    scene_hover(&scene, HIT_NONE, 10000);
    for (unsigned i = 1; i < 80; ++i) {
        scene_tick(&scene, 10000 + i * 16);
    }
    CHECK(!scene.animating && scene.hover[HIT_TOP_HOME] == 0);

    scene.entrance = 1;
    scene.animating = true;
    scene.last_ms = 20000;
    scene_tick(&scene, 20032);
    CHECK(scene.entrance == 1 && !scene.animating);
    for (unsigned i = 2; i < 20; ++i) {
        scene_tick(&scene, 20000 + i * 32);
    }
    CHECK(scene.entrance == 1 && !scene.animating);

    scene.pending_browse = true;
    scene.entrance = 0;
    scene.animating = true;
    CHECK(!scene_tick(&scene, 30000));
    CHECK(scene.entrance == 0 && !scene.animating);
}

static TEST_NOINLINE void test_content_geometry(void) {
    Scene scene;
    scene_init(&scene);
    scene.home = false;
    scene.section = BROWSE_SAVED_ALBUMS;

    View view = app_snapshot();
    view.authenticated = true;
    view.list.loaded = true;
    view.list.request.kind = BROWSE_SAVED_ALBUMS;
    view.list.count = 30;
    scene_layout(&scene, &view, 1280, 800);

    for (unsigned i = 0; i < 10; ++i) {
        Rect rect = scene.hits[HIT_ROW_FIRST + i].rect;
        CHECK(scene.hits[HIT_ROW_FIRST + i].enabled && rect.w > 100);
        CHECK(rect.y + rect.h <= scene.content.y + scene.content.h);
    }

    CHECK(!scene.hits[HIT_ROW_FIRST + 10].enabled);
    scene_scroll(&scene, &view, 1);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.first_row == 0 && scene.hits[HIT_ROW_FIRST].enabled && scene.hits[HIT_ROW_FIRST + 9].enabled);
    scene_scroll(&scene, &view, 1);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.first_row == 5 && scene.hits[HIT_ROW_FIRST + 9].enabled);

    for (unsigned i = 0; i < 10; ++i) {
        scene_scroll(&scene, &view, 1);
    }

    CHECK(scene.first_row == 15);
    scene_scroll(&scene, &view, -1);
    CHECK(scene.first_row == 10);
    scene.first_row = 0;
    scene.main_scroll = (Scroll){0};

    scene_layout(&scene, &view, 960, 700);
    scene_scroll(&scene, &view, 1);
    scene_scroll(&scene, &view, 1);
    scene_layout(&scene, &view, 960, 700);
    CHECK(scene.first_row == 4);
    CHECK(scene.hits[HIT_ROW_FIRST].enabled);

    view.list.selected = 12;
    scene_layout(&scene, &view, 960, 700);
    CHECK(scene.first_row <= 12 && scene.first_row % scene.main_columns == 0);
    CHECK(scene.hits[HIT_ROW_FIRST + (12 - scene.first_row)].enabled);

    scene.section = BROWSE_SAVED_TRACKS;
    scene.first_row = 0;
    scene.main_scroll = (Scroll){0};
    view.list.selected = -1;
    view.list.request.kind = BROWSE_SAVED_TRACKS;
    scene_layout(&scene, &view, 1280, 1400);
    CHECK(scene.hits[HIT_ROW_FIRST + 15].enabled);
    scene_scroll(&scene, &view, 1);
    scene_layout(&scene, &view, 1280, 1400);
    CHECK(scene.first_row == 0 && scene.hits[HIT_ROW_FIRST].enabled);
    scene_scroll(&scene, &view, 1);
    CHECK(scene.first_row == 1);
    scene.section = BROWSE_SAVED_ALBUMS;
    view.list.request.kind = BROWSE_SAVED_ALBUMS;
    scene.first_row = 0;
    scene.main_scroll = (Scroll){0};

    scene_activate(&scene, &view, HIT_DEVICES);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.panel == PANEL_DEVICES);
    Rect computer = scene.hits[HIT_TRANSFER].rect;
    CHECK(scene.hits[HIT_TRANSFER].enabled && computer.x >= scene.side_panel.x);
    CHECK(scene_hit(&scene, computer.x + 10, computer.y + 10) == HIT_TRANSFER);
    scene_activate(&scene, &view, HIT_TRANSFER);
    CHECK(scene.setup_popup);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_SETUP_PASTE].enabled && scene.hits[HIT_SETUP_KEY].enabled);
    CHECK(!scene.hits[HIT_SETUP_FORGET].enabled);
    Rect paste = scene.hits[HIT_SETUP_PASTE].rect;
    CHECK(scene_hit(&scene, paste.x + 10, paste.y + 10) == HIT_SETUP_PASTE);
    CHECK(scene_hit(&scene, scene.search.x + 60, 24) == HIT_NONE);
    CHECK(scene_key(&scene, &view, KEY_ESCAPE, false) && !scene.setup_popup);

    ++view.setup_revision;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.setup_popup);
    scene.setup_popup = false;

    view.engine = ENGINE_READY;
    scene.panel = PANEL_NONE;
    scene_activate(&scene, &view, HIT_DEVICES);
    CHECK(devices_parse(DEVICES_FIXTURE, &view.devices));
    view.devices.count = DEVICE_LIMIT;
    ++view.devices_revision;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(!scene.hits[HIT_TRANSFER].enabled);
    CHECK(scene.device_visible > 0 && scene.device_visible < DEVICE_LIMIT);
    CHECK(!scene.hits[HIT_DEVICE_LAST].rect.w);
    scene.over_panel = true;

    for (unsigned i = 0; i < 40; ++i) {
        scene_scroll(&scene, &view, 1);
    }

    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_DEVICE_LAST].rect.w > 0);
    CHECK(scene.hits[HIT_DEVICE_LAST].rect.y + scene.hits[HIT_DEVICE_LAST].rect.h <=
          scene.side_panel.y + scene.side_panel.h);
    scene.over_panel = false;
    view.engine = ENGINE_OFF;
    view.devices.count = 0;
    scene_activate(&scene, &view, HIT_PANEL_CLOSE);
    CHECK(scene.panel == PANEL_NONE);

    scene.home = true;
    scene_layout(&scene, &view, 960, 640);

    for (unsigned i = 0; i < 4; ++i) {
        Rect rect = scene.hits[HIT_HOME_QUICK_FIRST + i].rect;
        CHECK(rect.w > 100 && rect.y + rect.h <= scene.content.y + scene.content.h - 60);
    }

    CHECK(color_mix(0, 0xffffff, 0) == 0);
    CHECK(color_mix(0, 0xffffff, 1) == 0xffffff);
    CHECK(color_mix(0, 0xffffff, .5f) == 0x7f7f7f);
}

static TEST_NOINLINE void test_player_drag(void) {
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    view.authenticated = true;
    CHECK(playback_parse(PLAYER_FIXTURE, &view.playback));
    ++view.playback_revision;
    scene_layout(&scene, &view, 1280, 800);

    Rect seek = scene.hits[HIT_SEEK].rect;
    scene_press(&scene, &view, seek.x + 10, seek.y + 5, 1000);
    CHECK(scene.dragging == HIT_SEEK);
    scene_motion(&scene, seek.x + seek.w + 200);
    CHECK(scene.draft.seek == 1000);
    scene_release(&scene, &view, seek.x + seek.w, seek.y);
    CHECK(scene.dragging == HIT_NONE);

    view.playback.restricted = true;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(!scene.hits[HIT_SEEK].enabled && !scene.hits[HIT_VOLUME].enabled);
}

static TEST_NOINLINE void test_login_screen(void) {
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    view.settings.client_id[0] = 0;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.login_screen && scene.focus == HIT_CLIENT_ID);
    CHECK(scene.hits[HIT_CLIENT_ID].enabled && scene.hits[HIT_ACCOUNT].enabled);
    CHECK(scene.hits[HIT_DEV_DASHBOARD].enabled && scene.hits[HIT_DEV_GUIDE].enabled);
    CHECK(!scene.hits[HIT_ROW_FIRST].enabled && !scene.hits[HIT_CARD_FIRST].enabled);
    CHECK(scene.login_panel.x + scene.login_panel.w / 2 == 640);
    CHECK(scene.login_panel.y + scene.login_panel.h / 2 == 400);
    CHECK(scene.hits[HIT_ACCOUNT].rect.x + scene.hits[HIT_ACCOUNT].rect.w / 2 == 640);
    CHECK(!scene.hits[HIT_SEARCH].enabled && !scene.hits[HIT_VOLUME].enabled);
    CHECK(client_id_valid("0123456789abcdef0123456789abcdef"));
    CHECK(!client_id_valid(""));
    CHECK(app_tick(false) == -1 && app_tick(true) == -1);

    // The redirect URI has a Copy button so it can be pasted into the Spotify dashboard exactly.
    Rect copy = scene.hits[HIT_COPY_REDIRECT].rect;
    CHECK(scene.hits[HIT_COPY_REDIRECT].enabled);
    CHECK(copy.x + copy.w <= scene.login_panel.x + scene.login_panel.w);
    CHECK(copy.y + copy.h <= scene.hits[HIT_DEV_DASHBOARD].rect.y);
    CHECK(scene_hit(&scene, copy.x + copy.w / 2, copy.y + copy.h / 2) == HIT_COPY_REDIRECT);
    CHECK(!scene.redirect_copied && !scene.clipboard_pending);

    scene_activate(&scene, &view, HIT_COPY_REDIRECT);
    CHECK(scene.redirect_copied && scene.clipboard_pending);
    CHECK(!strcmp(scene.clipboard, REDIRECT_URI));

    Scene saved_login;
    scene_init(&saved_login);
    snprintf(view.settings.client_id, sizeof(view.settings.client_id), "%s",
             "0123456789abcdef0123456789abcdef");
    scene_layout(&saved_login, &view, 1280, 800);
    CHECK(saved_login.login_screen && saved_login.focus == HIT_ACCOUNT);
    CHECK(!strcmp(saved_login.client_id, "0123456789abcdef0123456789abcdef"));

    scene_layout(&scene, &view, 960, 640);
    CHECK(scene.login_panel.x + scene.login_panel.w / 2 == 480);
    CHECK(scene.login_panel.y + scene.login_panel.h / 2 == 320);
    view.connecting = true;
    scene_layout(&scene, &view, 960, 640);
    CHECK(!scene.hits[HIT_ACCOUNT].enabled && !scene.hits[HIT_CLIENT_ID].enabled);
    view.connecting = false;
    view.authenticated = true;
    scene_layout(&scene, &view, 960, 640);
    CHECK(!scene.login_screen && scene.focus == HIT_NONE);

    view.library[1].count = 1;
    view.library[2].count = 2;
    view.daily_mix_count = 1;
    view.discover_mix_count = 1;
    view.suggested_playlist_count = 1;
    view.recommended_track_count = 1;
    CHECK(scene_home_item(&view, 0) == NULL);
    CHECK(scene_home_item(&view, 1 * HOME_SHELF_COLUMNS) == &view.daily_mixes[0]);
    CHECK(scene_home_item(&view, 2 * HOME_SHELF_COLUMNS) == &view.discover_mixes[0]);
    CHECK(scene_home_item(&view, 3 * HOME_SHELF_COLUMNS) == &view.recommended_tracks[0]);
    CHECK(scene_home_item(&view, 4 * HOME_SHELF_COLUMNS) == &view.suggested_playlists[0]);
    CHECK(scene_home_item(&view, 5 * HOME_SHELF_COLUMNS) == NULL);
    CHECK(scene_home_item(&view, 6 * HOME_SHELF_COLUMNS) == &view.library[2].items[0]);
    CHECK(scene_home_item(&view, 6 * HOME_SHELF_COLUMNS + 1) == &view.library[2].items[1]);
    CHECK(scene_home_item(&view, 7 * HOME_SHELF_COLUMNS) == &view.library[1].items[0]);
    CHECK(scene_home_quick_item(&view, 0) == NULL);
    CHECK(scene_home_quick_item(&view, 1) == &view.library[2].items[0]);
}

static TEST_NOINLINE void test_search_and_library_geometry(void) {
    Scene scene;
    scene_init(&scene);
    scene.home = false;
    scene.section = BROWSE_SEARCH;
    View view = app_snapshot();
    view.authenticated = true;
    view.list.loaded = true;
    view.list.request.kind = BROWSE_SEARCH;
    view.list.count = 30;
    view.list.rows_count = 30;
    view.search_artist_count = 5;
    view.search_album_count = 5;
    view.search_playlist_count = 5;
    view.playlists.count = 100;
    view.playlists.rows_count = LIST_WINDOW;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_SEARCH_ALL].enabled && scene.hits[HIT_SEARCH_ALBUMS].enabled &&
          scene.hits[HIT_SEARCH_PLAYLISTS].enabled);
    CHECK(scene.hits[HIT_SEARCH_TOP].rect.x < scene.hits[HIT_ROW_FIRST].rect.x);
    CHECK(scene.hits[HIT_ROW_FIRST + 3].enabled && !scene.hits[HIT_ROW_FIRST + 4].enabled);
    CHECK(scene.hits[HIT_SEARCH_ARTIST_FIRST].enabled && scene.hits[HIT_SEARCH_ALBUM_FIRST].enabled &&
          scene.hits[HIT_SEARCH_PLAYLIST_FIRST].enabled);
    scene_scroll(&scene, &view, 1);
    CHECK(scene.search_scroll == 96 && scene.first_row == 0);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene_hit(&scene, scene.content.x + 40, scene.content.y + 20) == HIT_SEARCH_ALL);

    view.list.count = 0;
    view.search_artist_count = 0;
    view.search_album_count = 0;
    view.search_playlist_count = 0;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(!scene.hits[HIT_SEARCH_TOP].enabled && scene.main_scroll.extent == 0);
    CHECK(scene.search_scroll == 0);

    view.search_playlist_count = 1;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_SEARCH_PLAYLIST_FIRST].rect.y == scene.content.y + 434);
    CHECK(scene.hits[HIT_SEARCH_TOP].rect.w == scene.content.w - 48);

    view.list.loaded = false;
    view.list.loading = true;
    view.search_playlist_count = 0;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(!scene.hits[HIT_SEARCH_TOP].enabled && scene.hits[HIT_SEARCH_TOP].rect.w > 0);
    CHECK(!scene.hits[HIT_ROW_FIRST].enabled && scene.hits[HIT_ROW_FIRST].rect.h > 0);

    view.list.loaded = true;
    view.list.loading = false;
    view.list.count = 30;
    scene.search_scroll = 0;
    scene.main_scroll = (Scroll){0};
    scene.search_filter = SEARCH_ARTISTS;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_ROW_FIRST + 4].enabled);
    scene_scroll(&scene, &view, 1);
    CHECK(scene.first_row == 0);
    scene_scroll(&scene, &view, 1);
    CHECK(scene.first_row == 5);

    CHECK(scene.hits[HIT_LIBRARY_FIRST + 4].enabled);
    scene.over_library = true;
    scene_scroll(&scene, &view, 1);
    CHECK(scene.library_first == 3 && scene.first_row == 5);

    for (unsigned i = 0; i < 50; ++i) {
        scene_scroll(&scene, &view, 1);
    }

    unsigned end = scene.library_first;
    CHECK(end > 80 && end < view.playlists.count);
    scene_scroll(&scene, &view, -1);
    CHECK(scene.library_first < end);
    unsigned first = scene.library_first;
    scene.setup_popup = true;
    scene_scroll(&scene, &view, -1);
    CHECK(scene.library_first == first);
    app_viewport(0);
    app_library_viewport(0);
}

static TEST_NOINLINE void test_collection_clicks_do_not_play(void) {
    View *view = malloc(sizeof(*view));
    CHECK(view != NULL);

    CatalogItem artist = {.kind = ITEM_ARTIST, .id = "0123456789abcdefghijkl", .title = "Fixture artist"};
    app_snapshot_into(view);
    unsigned revision = view->playback_revision;
    CHECK(app_open_item(&artist));
    wait_loaded();
    app_snapshot_into(view);
    CHECK(view->list.request.kind == BROWSE_ARTIST_ALBUMS);
    CHECK(view->playback_revision == revision);

    Scene scene;
    scene_init(&scene);
    app_snapshot_into(view);
    view->authenticated = true;
    view->search_artists[0] = artist;
    view->search_artist_count = 1;
    scene.home = false;
    scene.section = BROWSE_SEARCH;
    scene_layout(&scene, view, 1280, 800);
    scene_activate(&scene, view, HIT_SEARCH_TOP);
    wait_loaded();
    CHECK(scene.section == BROWSE_ARTIST_ALBUMS && !scene.home);
    CHECK(!strcmp(scene.collection, "Fixture artist"));
    app_snapshot_into(view);
    CHECK(view->playback_revision == revision);

    CatalogItem album = {.kind = ITEM_ALBUM, .id = "0123456789abcdefghijkl", .title = "Fixture album"};
    CHECK(app_open_item(&album));
    wait_loaded();
    app_snapshot_into(view);
    CHECK(view->list.request.kind == BROWSE_ALBUM_TRACKS);
    CHECK(view->playback_revision == revision);

    CatalogItem playlist = {.kind = ITEM_PLAYLIST,
                            .id = "0123456789abcdefghijkl",
                            .title = "lofi beats",
                            .detail = "Spotify",
                            .owner_id = "spotify"};
    CatalogItem song = {.kind = ITEM_TRACK,
                        .id = "0123456789abcdefghijk2",
                        .title = "Bohemian Rhapsody - Remastered 2011",
                        .detail = "Queen",
                        .playable = true};
    app_snapshot_into(view);
    view->authenticated = true;
    view->list.loaded = true;
    view->list.request.kind = BROWSE_SEARCH;
    copy_utf8(view->list.request.query, sizeof(view->list.request.query), "Bohemian Rhapsody");
    view->list.count = 1;
    view->list.rows_count = 1;
    view->list.rows[0] = song;
    view->search_artists[0] =
        (CatalogItem){.kind = ITEM_ARTIST, .id = "0123456789abcdefghijk3", .title = "Queen"};
    view->search_artist_count = 1;
    view->search_playlists[0] = playlist;
    view->search_playlist_count = 1;
    scene_init(&scene);
    scene.home = false;
    scene.section = BROWSE_SEARCH;
    scene_layout(&scene, view, 1280, 800);
    CHECK(!scene.hits[HIT_TOP_LIKE].enabled);
    CHECK(scene.hits[HIT_SEARCH_TOP].enabled);

    copy_utf8(view->list.request.query, sizeof(view->list.request.query), "lofi beats");
    scene_layout(&scene, view, 1280, 800);
    CHECK(!scene.hits[HIT_TOP_LIKE].enabled);
    CHECK(scene.hits[HIT_SEARCH_TOP].enabled);
    scene_activate(&scene, view, HIT_SEARCH_TOP);
    wait_loaded();
    CHECK(scene.section == BROWSE_PLAYLIST_TRACKS && !strcmp(scene.collection, "lofi beats"));

    scene.home = false;
    scene.section = BROWSE_SEARCH;
    copy_utf8(scene.query, sizeof(scene.query), "lofi beats");
    Rect chip = scene.hits[HIT_SEARCH_PLAYLISTS].rect;
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene_hit(&scene, chip.x + 10, chip.y + 10) == HIT_SEARCH_PLAYLISTS);
    scene_activate(&scene, view, HIT_SEARCH_PLAYLISTS);
    wait_loaded();
    CHECK(scene.search_filter == SEARCH_PLAYLISTS && scene.section == BROWSE_SEARCH);
    free(view);
}

static TEST_NOINLINE void test_song_radio_and_art_play(void) {
    View view = app_snapshot();
    unsigned playback_revision = view.playback_revision;
    unsigned setup_revision = view.setup_revision;
    CatalogItem seed = {
        .kind = ITEM_TRACK, .id = "0123456789abcdefghijk2", .title = "Seed song", .playable = true};
    view.authenticated = true;
    view.list = (ListView){.request = {.kind = BROWSE_SAVED_TRACKS},
                           .loaded = true,
                           .selected = -1,
                           .count = 1,
                           .total = 1,
                           .rows_count = 1};
    view.list.rows[0] = seed;

    Scene scene;
    scene_init(&scene);
    scene.session_revision = view.session_revision;
    scene.home = false;
    scene.section = BROWSE_SAVED_TRACKS;
    scene_layout(&scene, &view, 1280, 800);
    Rect art = scene_song_art(&scene, HIT_ROW_FIRST);
    float x = art.x + art.w / 2;
    float y = art.y + art.h / 2;
    CHECK(scene_hit(&scene, x, y) == HIT_ROW_FIRST);
    scene_context_press(&scene, &view, x, y);
    CHECK(scene.menu.open);

    unsigned choice = 0;
    while (choice < scene.menu.count && scene.menu.actions[choice] != CTX_RADIO) {
        ++choice;
    }

    CHECK(choice < scene.menu.count);
    scene_activate(&scene, &view, (HitId)(HIT_CTX_FIRST + choice));
    wait_loaded();
    CHECK(scene.section == BROWSE_SONG_RADIO && !scene.home);
    app_snapshot_into(&view);
    CHECK(view.playback_revision == playback_revision && view.setup_revision == setup_revision);
    CHECK(view.list.request.kind == BROWSE_SONG_RADIO);

    platform_lock();
    Job radio = {.action = ACTION_BROWSE,
                 .browse = view.list.request,
                 .item = app_state.radio_seed,
                 .session = view.session_revision,
                 .browse_seq = app_state.browse_seq};
    platform_unlock();
    Spotify offline = {0};
    app_run_content(&offline, &radio);
    app_snapshot_into(&view);
    CHECK(view.list.loaded && view.list.request.kind == BROWSE_SONG_RADIO);
    CHECK(view.list.count == 1 && view.list.total == 1 && !view.list.more);
    CHECK(!strcmp(view.list.request.title, "Seed song Radio"));
    const CatalogItem *first = list_row(&view.list, 0);
    CHECK(first && !strcmp(first->id, seed.id));

    view.authenticated = true;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_OPEN].enabled && view.list.selected == -1);
    art = scene_song_art(&scene, HIT_ROW_FIRST);
    scene_press(&scene, &view, art.x + art.w / 2, art.y + art.h / 2, 1000);
    CHECK(scene.pressed_song_art && !scene.double_click);
    scene_release(&scene, &view, art.x + art.w / 2, art.y + art.h / 2);
    app_snapshot_into(&view);
    CHECK(view.list.selected == 0 && view.setup_revision == setup_revision + 1);

    platform_lock();
    app_state.view.setup_revision = setup_revision;
    EngineState previous_engine = app_state.view.engine;
    app_state.view.engine = ENGINE_STARTING;
    platform_unlock();

    SongRadio *fixture = malloc(sizeof(*fixture));
    CHECK(fixture != NULL);
    fixture->tracks[0] = seed;

    for (unsigned i = 1; i < SONG_RADIO_LIMIT; ++i) {
        fixture->tracks[i] = seed;
        snprintf(fixture->tracks[i].id, sizeof(fixture->tracks[i].id), "%022u", i);
    }

    for (unsigned count = 49; count <= 50; ++count) {
        fixture->count = count;
        platform_lock();
        bool stored = app_collection_store_radio(&view.list.request, fixture);
        platform_unlock();
        CHECK(stored);
        app_snapshot_into(&view);
        CHECK(view.list.count == count && view.list.total == count && !view.list.more);
        CHECK(app_play_song_radio());
        platform_lock();
        Job playback = app_state.deferred;
        platform_unlock();
        CHECK(playback.track_count == count);
        CHECK(!strcmp(playback.track_ids[0], seed.id));
        CHECK(!strcmp(playback.track_ids[count - 1], fixture->tracks[count - 1].id));
    }

    free(fixture);
    platform_lock();
    app_state.has_deferred = false;
    app_state.view.engine = previous_engine;
    platform_unlock();
}

static void wait_for_worker(Worker *worker) {
    for (unsigned i = 0; i < 200; ++i) {
        platform_lock();
        bool idle = !worker->running;
        platform_unlock();

        if (idle) {
            break;
        }

        platform_sleep(5);
    }
}

static TEST_NOINLINE void test_like_status_before_scan(void) {
    CatalogItem song = {
        .kind = ITEM_TRACK, .id = "0000000000000000000021", .title = "Liked", .playable = true};
    Worker *worker = &app_state.workers[LANE_STATE];

    wait_for_worker(worker);
    platform_lock();
    CHECK(!worker->running);
    app_state.view.authenticated = true;
    app_state.likes_ready = false;
    app_state.view.queue.count = 1;
    app_state.view.queue.items[0] = song;
    worker->running = true;
    unsigned queued = worker->count;
    platform_unlock();

    View *view = malloc(sizeof(*view));
    CHECK(view != NULL);
    app_snapshot_into(view);
    CHECK(!view->queue.items[0].liked);

    platform_lock();
    CHECK(worker->count == queued + 1);
    Job job = worker->jobs[(worker->head + worker->count - 1) % LANE_CAPACITY];
    worker->count = queued;
    platform_unlock();
    CHECK(job.action == ACTION_LIKE_STATUS && job.track_count == 1 && !strcmp(job.track_ids[0], song.id));

    app_snapshot_into(view);
    platform_lock();
    CHECK(worker->count == queued);
    platform_unlock();

    bool liked[] = {true};
    app_finish_like_status(&job, liked);
    app_snapshot_into(view);
    CHECK(view->queue.items[0].liked);

    platform_lock();
    worker->running = false;
    app_state.view.queue.count = 0;
    platform_unlock();
    free(view);
    app_reset_session();
}

// Loads a Jam into the core the same way a Spotify response does, then hands
// its public state to the test view.
static void fixture_jam(View *view, bool owner) {
    const char *host = "{\"id\":\"jam-1\",\"owner\":true,\"queue_only\":false,\"volume\":\"ENABLED\","
                       "\"link\":\"https://spotify.link/JamInvite\",\"members\":["
                       "{\"username\":\"me\",\"name\":\"Nika\",\"image\":\"\",\"host\":true},"
                       "{\"username\":\"ana\",\"name\":\"Ana\",\"image\":\"\",\"host\":false},"
                       "{\"username\":\"bo\",\"name\":\"Bo\",\"image\":\"\",\"host\":false},"
                       "{\"username\":\"cy\",\"name\":\"Cy\",\"image\":\"\",\"host\":false}]}";
    const char *guest = "{\"id\":\"jam-2\",\"owner\":false,\"queue_only\":true,\"volume\":\"DISABLED\","
                        "\"members\":[{\"username\":\"ana\",\"name\":\"Ana\",\"image\":\"\",\"host\":true},"
                        "{\"username\":\"me\",\"name\":\"Nika\",\"image\":\"\",\"host\":false}]}";

    platform_lock();
    app_state.view.friends.connected = true;
    CHECK(app_jam_apply_locked(owner ? host : guest, JAM_REFRESH));
    view->jam = app_state.view.jam;
    view->friends.connected = true;
    platform_unlock();
}

static void fixture_jam_end(View *view) {
    platform_lock();
    app_jam_clear_locked();
    app_state.view.friends.connected = false;
    platform_unlock();
    view->jam = (Jam){0};
}

static TEST_NOINLINE void test_queue_sections(void) {
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);

    // One song a person added, then the context: a "Next up" heading sits between them.
    view->queue = (Queue){.count = 3, .total = 3, .added = 1};
    CHECK(scene_queue_slots(view) == 4);
    CHECK(scene_queue_item(view, 0) == 0 && scene_queue_item(view, 1) == QUEUE_HEADING);
    CHECK(scene_queue_item(view, 2) == 1 && scene_queue_item(view, 3) == 2);

    // Only context, or only queued songs: no heading row.
    view->queue.added = 0;
    CHECK(scene_queue_slots(view) == 3 && scene_queue_item(view, 1) == 1);
    view->queue.queued = 3;
    CHECK(scene_queue_slots(view) == 3);

    free(view);
}

static TEST_NOINLINE void test_create_menu(void) {
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);
    view->authenticated = true;
    Scene scene;
    scene_init(&scene);
    scene_layout(&scene, view, 960, 700);
    Rect button = scene.hits[HIT_CREATE].rect;
    Rect mix = scene.hits[HIT_MIX_BUILDER].rect;
    CHECK(mix.x + mix.w <= button.x);
    CHECK(scene_hit(&scene, button.x + 8, button.y + 8) == HIT_CREATE);
    scene_activate(&scene, view, HIT_CREATE);
    scene_layout(&scene, view, 960, 700);
    CHECK(scene.hits[HIT_CREATE_PLAYLIST].enabled && !scene.hits[HIT_CREATE_JAM].enabled);
    CHECK(scene_hit(&scene, mix.x + 8, mix.y + 8) == HIT_NONE);
    scene_activate(&scene, view, HIT_CREATE_PLAYLIST);
    scene_layout(&scene, view, 960, 700);
    CHECK(scene.focus == HIT_CREATE_NAME && !scene.hits[HIT_CREATE_PRIMARY].enabled);
    CHECK(scene_input(&scene, "  ", 2));
    scene_layout(&scene, view, 960, 700);
    CHECK(!scene.hits[HIT_CREATE_PRIMARY].enabled);
    CHECK(scene_input(&scene, "Mix", 3));
    scene_layout(&scene, view, 960, 700);
    CHECK(scene.hits[HIT_CREATE_PRIMARY].enabled);
    CHECK(scene_key(&scene, view, KEY_ESCAPE, false));
    CHECK(scene.create_mode == CREATE_CLOSED && !scene.create_name[0]);

    view->friends.connected = true;
    scene_activate(&scene, view, HIT_CREATE);
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.hits[HIT_CREATE_JAM].enabled == friends_available());

    if (friends_available()) {
        // Host: the Jam lives at the top of the queue panel.
        create_close(&scene);
        fixture_jam(view, true);
        scene_layout(&scene, view, 1280, 800);
        CHECK(scene.hits[HIT_JAM_BAR].enabled && scene.jam_bar.y + scene.jam_bar.h == 800);
        CHECK(scene.player.y + scene.player.h <= scene.jam_bar.y);
        scene_activate(&scene, view, HIT_JAM_BAR);
        scene_layout(&scene, view, 1280, 800);
        CHECK(scene.panel == PANEL_QUEUE && scene.jam_invite_open);
        CHECK(scene.jam_people.count == 4 && scene.jam_qr.size > 0);
        CHECK(scene.hits[HIT_PANEL_JAM].enabled && scene.hits[HIT_JAM_INVITE].enabled);
        CHECK(scene.hits[HIT_JAM_END].enabled && scene.hits[HIT_JAM_COPY].enabled);
        CHECK(scene.hits[HIT_JAM_PLAYBACK_TOGGLE].enabled && scene.hits[HIT_JAM_VOLUME_TOGGLE].enabled);
        CHECK(scene.queue_jam_h > 0);

        // Every Jam control in the panel must answer a real pointer, not only scene_activate.
        static const HitId panel_controls[] = {HIT_PANEL_JAM,        HIT_JAM_INVITE, HIT_JAM_END,
                                               HIT_JAM_INVITE_CLOSE, HIT_JAM_COPY,   HIT_JAM_PLAYBACK_TOGGLE,
                                               HIT_JAM_VOLUME_TOGGLE};

        for (unsigned i = 0; i < sizeof(panel_controls) / sizeof(panel_controls[0]); ++i) {
            Rect control = scene.hits[panel_controls[i]].rect;
            CHECK(scene_hit(&scene, control.x + control.w / 2, control.y + control.h / 2) ==
                  panel_controls[i]);
        }

        Rect bar = scene.hits[HIT_JAM_BAR].rect;
        CHECK(scene_hit(&scene, bar.x + bar.w / 2, bar.y + bar.h / 2) == HIT_JAM_BAR);

        // Ending asks first, and Cancel leaves the Jam running.
        scene_activate(&scene, view, HIT_JAM_END);
        CHECK(scene.create_mode == CREATE_CONFIRM && scene.jam_confirm == JAM_CONFIRM_EXIT);
        scene_layout(&scene, view, 1280, 800);
        scene_activate(&scene, view, HIT_CREATE_SECONDARY);
        CHECK(scene.create_mode == CREATE_CLOSED);

        // People view: guests can be removed, the host cannot, and removal asks first.
        scene_activate(&scene, view, HIT_PANEL_JAM);
        scene_layout(&scene, view, 1280, 800);
        CHECK(scene.jam_people_open && !scene.hits[HIT_JAM_REMOVE_FIRST].enabled);
        CHECK(scene.hits[HIT_JAM_REMOVE_FIRST + 1].enabled && scene.hits[HIT_JAM_REMOVE_ALL].enabled);

        HitId people_controls[] = {HIT_JAM_BACK, HIT_JAM_REMOVE_ALL, (HitId)(HIT_JAM_REMOVE_FIRST + 1)};

        for (unsigned i = 0; i < 3; ++i) {
            Rect control = scene.hits[people_controls[i]].rect;
            CHECK(scene_hit(&scene, control.x + control.w / 2, control.y + control.h / 2) ==
                  people_controls[i]);
        }

        CHECK(!scene.hits[HIT_QUEUE_ROW_FIRST].enabled);
        scene_activate(&scene, view, HIT_JAM_REMOVE_FIRST + 1);
        CHECK(scene.create_mode == CREATE_CONFIRM && scene.jam_confirm == JAM_CONFIRM_REMOVE);
        CHECK(scene.jam_confirm_member == 1);
        scene_layout(&scene, view, 1280, 800);
        scene_activate(&scene, view, HIT_CREATE_SECONDARY);
        scene_activate(&scene, view, HIT_JAM_BACK);
        CHECK(!scene.jam_people_open);

        // Guest restricted to the queue: no host controls, and no skipping.
        fixture_jam(view, false);
        scene_layout(&scene, view, 1280, 800);
        CHECK(!scene.hits[HIT_JAM_PLAYBACK_TOGGLE].enabled && !scene.hits[HIT_JAM_VOLUME_TOGGLE].enabled);
        CHECK(!scene.hits[HIT_NEXT].enabled && !scene.hits[HIT_VOLUME].enabled);
        CHECK(scene.hits[HIT_JAM_END].enabled && scene.jam_qr.size == 0);

        // The background check supplies both invite controls without pressing Try again.
        platform_lock();
        CHECK(!strcmp(app_jam_poll_operation_locked(), "status"));
        CHECK(app_jam_apply_locked(
            "{\"id\":\"jam-2\",\"queue_only\":true,\"link\":\"https://spotify.link/guest\"}", JAM_POLL));
        view->jam = app_state.view.jam;
        platform_unlock();

        scene_layout(&scene, view, 1280, 800);
        CHECK(scene.jam_qr.size > 0);
        scene_activate(&scene, view, HIT_JAM_COPY);
        CHECK(scene.clipboard_pending && !strcmp(scene.clipboard, "https://spotify.link/guest"));

        view->friends.connected = false;
        scene_layout(&scene, view, 1280, 800);
        CHECK(!scene.hits[HIT_PANEL_JAM].enabled && !scene.hits[HIT_JAM_BAR].enabled);
        fixture_jam_end(view);
    }

    free(view);
}

static TEST_NOINLINE void test_chat_button_follows_connection(void) {
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);
    Scene scene;
    scene_init(&scene);
    view->authenticated = true;

    scene_layout(&scene, view, 1280, 800);
    CHECK(!scene.hits[HIT_CHAT].enabled && scene.hits[HIT_FRIENDS].enabled);

    if (!friends_available()) {
        free(view);
        return;
    }

    // NOTE: The chat button only appears once the Spotify (librespot) connection is active.
    view->friends.connected = true;
    scene_layout(&scene, view, 1280, 800);
    Rect chat = scene.hits[HIT_CHAT].rect;
    Rect friends = scene.hits[HIT_FRIENDS].rect;
    CHECK(scene.hits[HIT_CHAT].enabled);
    CHECK(chat.x + chat.w <= friends.x && chat.y == friends.y);
    CHECK(scene.search.x + scene.search.w <= chat.x);
    CHECK(scene_hit(&scene, chat.x + chat.w / 2, chat.y + chat.h / 2) == HIT_CHAT);

    scene_activate(&scene, view, HIT_CHAT);
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.panel == PANEL_MESSAGES && scene.hits[HIT_CHAT_REFRESH].enabled);
    CHECK(scene.hits[HIT_PANEL_CLOSE].enabled);

    // Escape leaves the message box first, then closes the panel.
    scene.focus = HIT_CHAT_INPUT;
    CHECK(scene_key(&scene, view, KEY_ESCAPE, false));
    CHECK(scene.panel == PANEL_MESSAGES && scene.focus == HIT_NONE);
    CHECK(scene_key(&scene, view, KEY_ESCAPE, false));
    CHECK(scene.panel == PANEL_NONE);

    scene_activate(&scene, view, HIT_CHAT);
    view->friends.connected = false;
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.panel == PANEL_NONE && !scene.hits[HIT_CHAT].enabled);
    free(view);
}

static TEST_NOINLINE void test_playlist_open_fills_missing_cover(void) {
    CatalogItem owned = {.kind = ITEM_PLAYLIST, .id = "0123456789abcdefghij07", .title = "Owned"};
    snprintf(owned.artwork, sizeof(owned.artwork), "https://i.scdn.co/image/owned");

    platform_lock();
    CatalogItem *previous = app_state.playlists;
    unsigned previous_count = app_state.view.playlists.count;
    CatalogItem library[1] = {owned};
    app_state.playlists = library;
    app_state.view.playlists.count = 1;
    platform_unlock();

    // NOTE: Shares and friend activity open playlists by id and title only.
    Job job = {.action = ACTION_BROWSE, .browse = {.kind = BROWSE_PLAYLIST_TRACKS, .title = "Owned"}};
    snprintf(job.browse.id, sizeof(job.browse.id), "%s", owned.id);
    app_begin_browse(job);

    platform_lock();
    CHECK(!strcmp(app_state.view.list.request.artwork, owned.artwork));
    platform_unlock();

    snprintf(job.browse.artwork, sizeof(job.browse.artwork), "https://i.scdn.co/image/shared");
    app_begin_browse(job);

    platform_lock();
    CHECK(!strcmp(app_state.view.list.request.artwork, "https://i.scdn.co/image/shared"));
    app_state.playlists = previous;
    app_state.view.playlists.count = previous_count;
    app_state.view.list = (ListView){.selected = -1};
    platform_unlock();
}

static TEST_NOINLINE void test_playlist_sort_filter_and_play(void) {
    BrowseRequest request = {.kind = BROWSE_PLAYLIST_TRACKS, .id = "0000000000000000000031", .title = "Mix"};
    BrowsePage page = {.count = 3, .limit = 3, .total = 3};
    const char *titles[] = {"Charlie", "alpha", "Bravo"};
    const unsigned durations[] = {200000, 300000, 100000};

    for (unsigned i = 0; i < 3; ++i) {
        page.items[i] = (CatalogItem){.kind = ITEM_TRACK, .playable = true, .duration_ms = durations[i]};
        snprintf(page.items[i].id, sizeof(page.items[i].id), "00000000000000000000%02u", 40 + i);
        copy_utf8(page.items[i].title, sizeof(page.items[i].title), titles[i]);
    }

    platform_lock();
    app_state.view.authenticated = true;
    app_state.view.list = (ListView){.request = request, .selected = -1};
    CHECK(app_collection_store(&request, &page, false));
    EngineState previous_engine = app_state.view.engine;
    app_state.view.engine = ENGINE_STARTING;
    platform_unlock();

    View *view = malloc(sizeof(*view));
    CHECK(view != NULL);
    Scene scene;
    scene_init(&scene);
    scene.session_revision = app_state.view.session_revision;
    scene.home = false;
    scene.section = BROWSE_PLAYLIST_TRACKS;
    app_snapshot_into(view);
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.hits[HIT_OPEN].enabled && view->list.selected == -1);
    CHECK(scene.hits[HIT_LIST_FILTER].enabled && scene.hits[HIT_SORT_TITLE].enabled);

    scene_activate(&scene, view, HIT_SORT_TITLE);
    app_snapshot_into(view);
    CHECK(view->list.sort == LIST_SORT_TITLE && !view->list.sort_descending);
    CHECK(!strcmp(list_row(&view->list, 0)->title, "alpha") &&
          !strcmp(list_row(&view->list, 2)->title, "Charlie"));

    scene_activate(&scene, view, HIT_SORT_TITLE);
    app_snapshot_into(view);
    CHECK(view->list.sort_descending && !strcmp(list_row(&view->list, 0)->title, "Charlie"));

    scene_layout(&scene, view, 1280, 800);
    scene_activate(&scene, view, HIT_OPEN);
    platform_lock();
    Job playback = app_state.deferred;
    platform_unlock();
    CHECK(playback.track_count == 3 && !strcmp(playback.track_ids[0], page.items[0].id));

    scene_activate(&scene, view, HIT_SORT_TITLE);
    app_snapshot_into(view);
    CHECK(view->list.sort == LIST_SORT_NONE && !strcmp(list_row(&view->list, 0)->title, "Charlie"));

    scene.focus = HIT_LIST_FILTER;
    CHECK(scene_input(&scene, "BRA", 3));
    app_snapshot_into(view);
    CHECK(view->list.count == 1 && !strcmp(list_row(&view->list, 0)->title, "Bravo"));
    CHECK(scene_key(&scene, view, KEY_BACKSPACE, false));
    app_snapshot_into(view);
    CHECK(!strcmp(view->list.filter, "BR"));

    scene_layout(&scene, view, 1280, 800);
    scene_activate(&scene, view, HIT_LIST_FILTER_CLEAR);
    app_snapshot_into(view);
    CHECK(view->list.count == 3 && !view->list.filter[0]);

    platform_lock();
    app_state.has_deferred = false;
    app_state.view.engine = previous_engine;
    platform_unlock();
    free(view);
    app_reset_session();
}

static TEST_NOINLINE void test_devices_panel_and_badge(void) {
    Worker *worker = &app_state.workers[LANE_PLAYER];
    platform_lock();
    app_state.view.authenticated = true;
    app_state.view.engine = ENGINE_READY;
    copy_utf8(app_state.view.engine_device_id, sizeof(app_state.view.engine_device_id), "local");
    app_state.view.devices.count = 2;
    app_state.view.devices.items[0] = (Device){.id = "local", .name = "Soloist", .type = "Computer"};
    app_state.view.devices.items[1] = (Device){
        .id = "kitchen", .name = "Kitchen", .type = "Speaker", .active = true, .supports_volume = true};
    app_state.view.playback = (Playback){.has_device = true,
                                         .playing = true,
                                         .device = "Kitchen",
                                         .device_id = "kitchen",
                                         .volume_percent = 40,
                                         .supports_volume = true};
    ++app_state.view.playback_revision;
    worker->running = true;
    unsigned queued = worker->count;
    platform_unlock();

    View *view = malloc(sizeof(*view));
    CHECK(view != NULL);
    app_snapshot_into(view);
    Scene scene;
    scene_init(&scene);
    scene.session_revision = view->session_revision;
    scene.caption_width = 120;
    scene_layout(&scene, view, 1280, 800);

    Rect badge = scene.hits[HIT_PLAYING_ON].rect;
    Rect profile = scene.hits[HIT_PROFILE].rect;
    CHECK(scene.hits[HIT_PLAYING_ON].enabled);
    CHECK(badge.x >= scene.search.x + scene.search.w + 8 && badge.x + badge.w <= profile.x);
    CHECK(badge.y + badge.h / 2 == profile.y + profile.h / 2);
    CHECK(profile.y + profile.h / 2 == scene.search.y + scene.search.h / 2);
    CHECK(profile.x + profile.w < scene.header.w - scene.caption_width);
    CHECK(scene_hit(&scene, badge.x + 10, badge.y + 10) == HIT_PLAYING_ON);
    scene_activate(&scene, view, HIT_PLAYING_ON);
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.panel == PANEL_DEVICES);
    CHECK(scene.side_panel.y == scene.header.h && scene.side_panel.y + scene.side_panel.h == scene.player.y);
    CHECK(scene.hits[HIT_PROFILE].rect.x == profile.x);
    CHECK(scene_hit(&scene, profile.x + profile.w / 2, profile.y + profile.h / 2) == HIT_PROFILE);

    CHECK(scene.hits[HIT_DEVICE_FIRST].enabled && !scene.hits[HIT_DEVICE_FIRST + 1].rect.w);
    CHECK(scene.hits[HIT_PANEL_PLAY].enabled);
    scene_activate(&scene, view, HIT_DEVICE_FIRST);
    platform_lock();
    CHECK(worker->count == queued + 1);
    Job transfer = worker->jobs[(worker->head + worker->count - 1) % LANE_CAPACITY];
    worker->count = queued;
    platform_unlock();
    CHECK(transfer.action == ACTION_TRANSFER && !strcmp(transfer.device.id, "local"));

    CHECK(scene.hits[HIT_MUTE].enabled && scene.draft.volume == 40);
    scene_activate(&scene, view, HIT_MUTE);
    CHECK(scene.draft.volume == 0);
    scene_activate(&scene, view, HIT_MUTE);
    CHECK(scene.draft.volume == 40);

    platform_lock();
    worker->count = queued;
    copy_utf8(app_state.view.playback.device_id, sizeof(app_state.view.playback.device_id), "local");
    worker->running = false;
    platform_unlock();
    app_snapshot_into(view);
    scene_layout(&scene, view, 1280, 800);
    CHECK(!scene.hits[HIT_PLAYING_ON].enabled);

    free(view);
    app_reset_session();
}

static CatalogItem queue_song(unsigned number) {
    CatalogItem song = {.kind = ITEM_TRACK, .playable = true, .duration_ms = 180000, .duration_known = true};
    snprintf(song.id, sizeof(song.id), "00000000000000000000%02u", number);
    snprintf(song.title, sizeof(song.title), "Song %u", number);
    return song;
}

static TEST_NOINLINE void test_app_managed_queue(void) {
    Spotify offline = {0};
    View *view = malloc(sizeof(*view));
    CHECK(view != NULL);

    platform_lock();
    app_state.view.authenticated = true;
    app_state.view.playback = (Playback){.has_device = true,
                                         .playing = true,
                                         .device_id = "phone",
                                         .uri = "spotify:track:0000000000000000000090"};
    app_state.view.queue = (Queue){.count = 2};
    app_state.view.queue.items[0] = queue_song(80);
    app_state.view.queue.items[1] = queue_song(81);
    platform_unlock();

    CatalogItem first = queue_song(1);
    CatalogItem second = queue_song(2);
    CatalogItem third = queue_song(3);
    CHECK(app_enqueue_item(&first) && app_enqueue_item(&second) && app_enqueue_item(&third));
    app_snapshot_into(view);
    CHECK(view->queue.queued == 3 && view->queue.count == 5);
    CHECK(!strcmp(view->queue.items[0].id, first.id) &&
          !strcmp(view->queue.items[3].id, "0000000000000000000080"));

    platform_lock();
    copy_utf8(app_state.handoff_id, sizeof(app_state.handoff_id), first.id);
    app_state.view.queue.items[0] = first;
    platform_unlock();
    app_snapshot_into(view);
    CHECK(view->queue.queued == 3 && view->queue.count == 4);

    Playback now = {.has_device = true, .device_id = "phone", .uri = "spotify:track:0000000000000000000001"};
    app_up_next_sync(&offline, &now, "spotify:track:0000000000000000000090", view->session_revision);
    app_snapshot_into(view);
    CHECK(view->queue.queued == 2 && !strcmp(view->queue.items[0].id, second.id));
    platform_lock();
    CHECK(!app_state.handoff_id[0]);
    platform_unlock();

    CHECK(app_dequeue(third.id));
    app_snapshot_into(view);
    CHECK(view->queue.queued == 1);

    Scene scene;
    scene_init(&scene);
    scene.session_revision = view->session_revision;
    scene.home = false;
    scene.section = BROWSE_SAVED_TRACKS;
    scene_activate(&scene, view, HIT_QUEUE);
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.panel == PANEL_QUEUE && scene.hits[HIT_QUEUE_CLEAR].enabled);
    Rect row = scene.hits[HIT_QUEUE_ROW_FIRST].rect;
    scene_context_press(&scene, view, row.x + row.w / 2, row.y + row.h / 2);
    CHECK(scene.menu.open);
    bool remove = false;

    for (unsigned i = 0; i < scene.menu.count; ++i) {
        remove = remove || scene.menu.actions[i] == CTX_DEQUEUE;
    }

    CHECK(remove);
    scene.menu.open = false;

    platform_lock();
    copy_utf8(app_state.handoff_id, sizeof(app_state.handoff_id), second.id);
    platform_unlock();
    scene_activate(&scene, view, HIT_QUEUE_CLEAR);
    CHECK(scene.confirm_remove_open && scene.confirm_kind == CONFIRM_QUEUE_CLEAR);
    app_snapshot_into(view);
    CHECK(view->queue.queued > 0);
    scene_activate(&scene, view, HIT_CONFIRM_REMOVE);
    CHECK(!scene.confirm_remove_open);
    app_snapshot_into(view);
    CHECK(view->queue.queued == 0);
    platform_lock();
    CHECK(!app_state.handoff_id[0] && !strcmp(app_state.stale_handoffs[0].id, second.id));
    app_state.view.queue.items[0] = second;
    platform_unlock();
    app_snapshot_into(view);
    CHECK(strcmp(view->queue.items[0].id, second.id) != 0);

    now = (Playback){.has_device = true, .device_id = "phone", .uri = "spotify:track:0000000000000000000002"};
    app_up_next_sync(&offline, &now, "spotify:track:0000000000000000000001", view->session_revision);
    platform_lock();
    CHECK(!app_state.stale_handoffs[0].id[0]);
    platform_unlock();

    CHECK(app_enqueue_item(&first) && app_enqueue_item(&third));
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    platform_lock();
    app_up_next_save_locked(doc, root);
    platform_unlock();
    char *json = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);
    CHECK(json != NULL);

    platform_lock();
    EngineState previous_engine = app_state.view.engine;
    app_state.view.engine = ENGINE_STARTING;
    platform_unlock();
    CatalogItem playlist = {.kind = ITEM_PLAYLIST, .id = "0000000000000000000070", .title = "Mix"};
    app_open_item(&playlist);
    CatalogItem other = queue_song(4);
    CHECK(app_play_search_history(&other));
    app_snapshot_into(view);
    CHECK(view->queue.queued == 0);

    yyjson_doc *saved = yyjson_read(json, strlen(json), 0);
    platform_lock();
    app_up_next_restore_locked(yyjson_doc_get_root(saved));
    platform_unlock();
    yyjson_doc_free(saved);
    free(json);
    app_snapshot_into(view);
    CHECK(view->queue.queued == 2 && !strcmp(view->queue.items[1].id, third.id));

    platform_lock();
    app_state.has_deferred = false;
    app_state.view.engine = previous_engine;
    platform_unlock();
    free(view);
    app_reset_session();
}

static TEST_NOINLINE void test_playlist_queue_and_cache(void) {
    BrowseRequest request = {.kind = BROWSE_PLAYLIST_TRACKS, .id = "0000000000000000000060", .title = "Long"};
    BrowsePage *page = calloc(1, sizeof(*page));
    CHECK(page != NULL);

    platform_lock();
    app_state.view.authenticated = true;
    app_state.view.list = (ListView){.request = request, .selected = -1};
    EngineState previous_engine = app_state.view.engine;
    app_state.view.engine = ENGINE_STARTING;

    for (unsigned offset = 0; offset < 120; offset += BROWSE_PAGE_SIZE) {
        *page =
            (BrowsePage){.offset = offset, .limit = BROWSE_PAGE_SIZE, .total = 120, .has_next = offset < 110};

        for (unsigned i = 0; i < BROWSE_PAGE_SIZE; ++i) {
            page->items[page->count++] = queue_song(0);
            snprintf(page->items[i].id, sizeof(page->items[i].id), "0000000000000000001%03u", offset + i);
        }

        CHECK(app_collection_store(&request, page, offset > 0));
    }

    platform_unlock();

    CHECK(app_play_collection());
    platform_lock();
    snprintf(app_state.view.playback.uri, sizeof(app_state.view.playback.uri), "spotify:track:%s",
             "0000000000000000001000");
    snprintf(app_state.view.playback.context_uri, sizeof(app_state.view.playback.context_uri),
             "spotify:playlist:%s", request.id);
    app_state.view.queue = (Queue){.count = 2};
    app_state.view.queue.items[0] = queue_song(98);
    app_state.view.queue.items[1] = queue_song(99);
    platform_unlock();

    View *view = malloc(sizeof(*view));
    CHECK(view != NULL);
    app_snapshot_into(view);
    CHECK(view->queue.total == 119 && view->queue.first == 0 && view->queue.count == QUEUE_LIMIT);
    CHECK(!strcmp(queue_row(&view->queue, 0)->id, "0000000000000000001001"));

    app_queue_viewport(100);
    app_snapshot_into(view);
    CHECK(view->queue.first == 92 && !strcmp(queue_row(&view->queue, 118)->id, "0000000000000000001119"));
    CHECK(!queue_row(&view->queue, 10));

    platform_lock();
    snprintf(app_state.view.playback.uri, sizeof(app_state.view.playback.uri), "spotify:track:%s",
             "0000000000000000001050");
    platform_unlock();
    app_queue_viewport(0);
    app_snapshot_into(view);
    CHECK(view->queue.total == 69 && !strcmp(queue_row(&view->queue, 0)->id, "0000000000000000001051"));

    CatalogItem later = *queue_row(&view->queue, 20);
    CHECK(app_play_upcoming(&later));
    app_snapshot_into(view);
    CHECK(view->queue.total == 48 && !strcmp(queue_row(&view->queue, 0)->id, "0000000000000000001072"));

    platform_lock();
    app_state.view.playback.context_uri[0] = 0;
    platform_unlock();
    app_snapshot_into(view);
    CHECK(view->queue.total == 2 && !strcmp(queue_row(&view->queue, 0)->id, "0000000000000000000098"));

    platform_lock();
    app_state.track_cache[0] = (TrackCacheEntry){
        .items = malloc(120 * sizeof(CatalogItem)), .count = 120, .snapshot = "abc", .used = 1};
    CHECK(app_state.track_cache[0].items != NULL);
    memcpy(app_state.track_cache[0].items, app_state.collection, 120 * sizeof(CatalogItem));
    copy_utf8(app_state.track_cache[0].id, sizeof(app_state.track_cache[0].id), request.id);
    platform_unlock();

    CatalogItem other = {.kind = ITEM_PLAYLIST, .id = "0000000000000000000061", .title = "Other"};
    CHECK(app_open_item(&other));
    app_snapshot_into(view);
    CHECK(view->list.count == 0);

    CatalogItem cached = {.kind = ITEM_PLAYLIST, .id = "0000000000000000000060", .title = "Long"};
    CHECK(app_open_item(&cached));
    app_snapshot_into(view);
    CHECK(view->list.loaded && view->list.count == 120 && !view->list.more);
    wait_loaded();

    platform_lock();
    app_state.has_deferred = false;
    app_state.view.engine = previous_engine;
    platform_unlock();
    free(page);
    free(view);
    app_reset_session();
}

static TEST_NOINLINE void test_home_scrolling_and_panels(void) {
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    view.authenticated = true;
    view.recent_count = 8;
    view.library[1].count = 10;
    view.library[2].count = 10;
    scene_layout(&scene, &view, 960, 640);
    CHECK(scene.home_extent > scene.content.h);
    CHECK(scene.hits[HIT_HOME_QUICK_FIRST + 7].rect.w > 100);
    HitId playlist_card = (HitId)(HIT_CARD_FIRST + 6 * HOME_SHELF_COLUMNS);
    CHECK(scene.hits[playlist_card].rect.h > scene.hits[playlist_card].rect.w);

    for (unsigned i = 0; i < 40; ++i) {
        scene_scroll(&scene, &view, 1);
    }

    scene_layout(&scene, &view, 960, 640);
    HitId bottom_id = (HitId)(HIT_CARD_FIRST + 7 * HOME_SHELF_COLUMNS);
    Rect bottom = scene.hits[bottom_id].rect;
    CHECK(bottom.w > 100 && bottom.y + bottom.h <= scene.content.y + scene.content.h - 16);
    CHECK(scene_hit(&scene, bottom.x + 16, scene.player.y + 4) != bottom_id);
    scene.home_scroll = 0;
    scene.main_scroll = (Scroll){0};

    scene_activate(&scene, &view, HIT_FRIENDS);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.panel == PANEL_FRIENDS && scene.side_panel.x >= scene.content.x);
    CHECK(scene_hit(&scene, scene.side_panel.x + 20, scene.side_panel.y + 320) == HIT_NONE);
    scene_activate(&scene, &view, HIT_FRIENDS);
    CHECK(scene.panel == PANEL_NONE);
    scene_activate(&scene, &view, HIT_LYRICS);
    CHECK(scene.panel == PANEL_LYRICS);
    scene_activate(&scene, &view, HIT_DEVICES);
    scene_layout(&scene, &view, 1600, 900);
    CHECK(scene.panel == PANEL_DEVICES);
    CHECK(scene.content.x + scene.content.w == scene.side_panel.x);
    scene_activate(&scene, &view, HIT_PANEL_CLOSE);
    scene_layout(&scene, &view, 1600, 900);
    CHECK(scene.panel == PANEL_NONE && scene.content.w > 1200);

    view.queue.count = 20;
    view.queue.total = 20;
    scene_activate(&scene, &view, HIT_QUEUE);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.panel == PANEL_QUEUE && scene.hits[HIT_PANEL_QUEUE].enabled);
    scene_activate(&scene, &view, HIT_PANEL_RECENT_TAB);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.panel_recent && scene.hits[HIT_PANEL_RECENT_FIRST].enabled);
    CHECK(!scene.hits[HIT_SCROLL_PANEL].enabled);
    scene_activate(&scene, &view, HIT_PANEL_QUEUE_TAB);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(!scene.panel_recent && scene.hits[HIT_SCROLL_PANEL].enabled);
    Rect panel_thumb = scene.hits[HIT_SCROLL_PANEL].rect;
    float beside_thumb = panel_thumb.x - 5;
    CHECK(scene_hit(&scene, beside_thumb, panel_thumb.y + panel_thumb.h / 2) == HIT_SCROLL_PANEL);
    CHECK(scene_hit(&scene, panel_thumb.x + 2, panel_thumb.y + panel_thumb.h / 2) == HIT_SCROLL_PANEL);
    scene.over_panel = true;

    for (unsigned i = 0; i < 20; ++i) {
        scene_scroll(&scene, &view, 1);
    }

    CHECK(scene.panel_first > 0 && scene.home_scroll == 0);
    CHECK(scene_key(&scene, &view, KEY_ESCAPE, false));
    CHECK(scene.panel == PANEL_NONE);

    CHECK(playback_parse(PLAYER_FIXTURE, &view.playback));
    ++view.playback_revision;
    scene_layout(&scene, &view, 1280, 800);
    scene.hot = HIT_VOLUME;
    unsigned before_vol = scene.draft.volume;
    scene_scroll(&scene, &view, -1);
    CHECK(scene.draft.volume == before_vol + 5 && scene.main_scroll.offset == 0);
    scene_scroll(&scene, &view, 1);
    CHECK(scene.draft.volume == before_vol);
    scene.hot = HIT_NONE;

    scene_layout(&scene, &view, 960, 640);
    CHECK(scene.hits[HIT_SCROLL_MAIN].enabled);
    Rect main_thumb = scene.hits[HIT_SCROLL_MAIN].rect;
    scene_press(&scene, &view, main_thumb.x + 2, main_thumb.y + 4, 2000);
    CHECK(scene.dragging == HIT_SCROLL_MAIN);
    scene_pointer_motion(&scene, main_thumb.x + 2, main_thumb.y + 120);
    CHECK(scene.main_scroll.offset > 0 && scene.home_scroll == scene.main_scroll.offset);
    scene_release(&scene, &view, main_thumb.x + 2, main_thumb.y + 120);
    CHECK(scene.dragging == HIT_NONE);

    scene.main_scroll = (Scroll){0};
    scene_layout(&scene, &view, 960, 640);
    scene.last_ms = 5000;
    scene_scroll(&scene, &view, 1);
    CHECK(scene.main_scroll.active && scene.animating);
    CHECK(scene_tick(&scene, 5050));
    CHECK(scene.main_scroll.offset > 0 && scene.main_scroll.offset < 96);
    CHECK(!scene_tick(&scene, 5120));
    CHECK(!scene.main_scroll.active && !scene.animating && scene.main_scroll.offset == 96);

    scene.home = false;
    scene.section = BROWSE_ALBUM_TRACKS;
    scene.main_scroll = (Scroll){0};
    view.details = (CollectionInfo){
        .loaded = true,
        .total_tracks = 2,
        .duration_ms = 441000,
        .duration_complete = true,
        .release_precision = "day",
        .label = "Apple Records",
        .copyrights = "© 2019 Apple",
        .item = {.kind = ITEM_ALBUM,
                 .id = "0123456789abcdefghijkl",
                 .title = "Abbey Road",
                 .release_date = "1969-09-26",
                 .album_type = "album"},
        .artist = {.kind = ITEM_ARTIST, .id = "abcdefghijkl0123456789", .title = "The Beatles"},
    };
    view.list.count = 2;
    view.list.total = 2;
    view.list.rows_count = 2;
    view.list.rows[0] = (CatalogItem){.kind = ITEM_TRACK,
                                      .id = "0123456789abcdefghijkl",
                                      .title = "Come Together",
                                      .detail = "The Beatles",
                                      .track_number = 1,
                                      .disc_number = 1,
                                      .duration_ms = 259000,
                                      .duration_known = true,
                                      .playable = true};
    view.list.rows[1] = view.list.rows[0];
    view.list.rows[1].track_number = 2;
    view.list.rows[1].explicit_content = true;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_DETAIL_PLAY].enabled && scene.hits[HIT_DETAIL_SAVE].enabled &&
          scene.hits[HIT_DETAIL_ARTIST].enabled && scene.hits[HIT_ROW_FIRST].enabled);

    scene_activate(&scene, &view, HIT_DETAIL_ARTIST);
    wait_loaded();
    CHECK(scene.section == BROWSE_ARTIST_ALBUMS);

    view.details.item.kind = ITEM_ARTIST;
    view.details.followers_known = true;
    view.details.followers = 28500000;
    view.details.popular_loaded = true;
    view.details.popular_count = 6;
    for (unsigned i = 0; i < 6; ++i) {
        view.details.popular[i] = view.list.rows[0];
    }
    scene_layout(&scene, &view, 1280, 1100);
    CHECK(scene.hits[HIT_POPULAR_FIRST + 4].enabled && !scene.hits[HIT_POPULAR_FIRST + 5].enabled);
    CHECK(scene.hits[HIT_DETAIL_ALL].enabled && scene.hits[HIT_DISC_ALL].enabled);
    scene_activate(&scene, &view, HIT_DETAIL_ALL);
    scene_layout(&scene, &view, 1280, 1100);
    CHECK(scene.popular_expanded && scene.hits[HIT_POPULAR_FIRST + 5].enabled);

    CHECK(scene.hits[HIT_FRIENDS].enabled && !scene.hits[HIT_ACCOUNT].enabled &&
          scene.hits[HIT_PROFILE].enabled);
    {
        View friends_view = view;
        friends_view.friends.state = FRIENDS_NEEDS_LOGIN;
        friends_view.friends.connected = false;
        scene_activate(&scene, &friends_view, HIT_FRIENDS);
        scene_layout(&scene, &friends_view, 1280, 1100);
        CHECK(scene.panel == PANEL_FRIENDS);

        if (friends_available()) {
            Rect btn = scene.hits[HIT_FRIENDS_CONNECT].rect;
            CHECK(scene.hits[HIT_FRIENDS_CONNECT].enabled);
            CHECK(scene_hit(&scene, btn.x + btn.w * 0.5f, btn.y + btn.h * 0.5f) == HIT_FRIENDS_CONNECT);
        }

        friends_view.friends.state = FRIENDS_READY;
        friends_view.friends.connected = true;
        friends_view.friends.count = 1;
        friends_view.friends.items[0].is_playing = true;
        snprintf(friends_view.friends.items[0].user_name, sizeof(friends_view.friends.items[0].user_name),
                 "Alice");
        snprintf(friends_view.friends.items[0].user_uri, sizeof(friends_view.friends.items[0].user_uri),
                 "spotify:user:alice123");
        snprintf(friends_view.friends.items[0].track_id, sizeof(friends_view.friends.items[0].track_id),
                 "2222222222222222222222");
        snprintf(friends_view.friends.items[0].track_name, sizeof(friends_view.friends.items[0].track_name),
                 "Generator");
        snprintf(friends_view.friends.items[0].artist_id, sizeof(friends_view.friends.items[0].artist_id),
                 "3333333333333333333333");
        snprintf(friends_view.friends.items[0].artist_name, sizeof(friends_view.friends.items[0].artist_name),
                 "HIGH SOCIETY");
        snprintf(friends_view.friends.items[0].album_id, sizeof(friends_view.friends.items[0].album_id),
                 "4444444444444444444444");
        snprintf(friends_view.friends.items[0].album_name, sizeof(friends_view.friends.items[0].album_name),
                 "Springplank 2");
        friends_view.friends.items[0].context_kind = ITEM_ALBUM;
        snprintf(friends_view.friends.items[0].context_id, sizeof(friends_view.friends.items[0].context_id),
                 "4444444444444444444444");
        snprintf(friends_view.friends.items[0].context_name,
                 sizeof(friends_view.friends.items[0].context_name), "Springplank 2");
        scene_layout(&scene, &friends_view, 1280, 1100);

        Rect refresh = scene.hits[HIT_FRIENDS_REFRESH].rect;
        Rect play_btn = scene.hits[HIT_FRIEND_PLAY_FIRST].rect;
        Rect user_btn = scene.hits[HIT_FRIEND_USER_FIRST].rect;
        Rect track_btn = scene.hits[HIT_FRIEND_TRACK_FIRST].rect;
        Rect artist_btn = scene.hits[HIT_FRIEND_ARTIST_FIRST].rect;
        Rect ctx_btn = scene.hits[HIT_FRIEND_CONTEXT_FIRST].rect;
        CHECK(scene_hit(&scene, refresh.x + refresh.w * 0.5f, refresh.y + refresh.h * 0.5f) ==
              HIT_FRIENDS_REFRESH);
        CHECK(scene_hit(&scene, play_btn.x + play_btn.w * 0.5f, play_btn.y + play_btn.h * 0.5f) ==
              HIT_FRIEND_PLAY_FIRST);
        CHECK(scene_hit(&scene, user_btn.x + user_btn.w * 0.5f, user_btn.y + user_btn.h * 0.5f) ==
              HIT_FRIEND_USER_FIRST);
        CHECK(scene_hit(&scene, track_btn.x + track_btn.w * 0.5f, track_btn.y + track_btn.h * 0.5f) ==
              HIT_FRIEND_TRACK_FIRST);
        CHECK(scene_hit(&scene, artist_btn.x + artist_btn.w * 0.5f, artist_btn.y + artist_btn.h * 0.5f) ==
              HIT_FRIEND_ARTIST_FIRST);
        CHECK(scene_hit(&scene, ctx_btn.x + ctx_btn.w * 0.5f, ctx_btn.y + ctx_btn.h * 0.5f) ==
              HIT_FRIEND_CONTEXT_FIRST);

        scene_activate(&scene, &friends_view, HIT_FRIENDS);
        scene_layout(&scene, &view, 1280, 1100);
        CHECK(scene.panel == PANEL_NONE);
    }
    scene_activate(&scene, &view, HIT_PROFILE);
    scene_layout(&scene, &view, 1280, 1100);
    CHECK(scene.menu.open && scene.menu.count == 3 && !strcmp(scene.menu.labels[0], "Profile") &&
          !strcmp(scene.menu.labels[1], "Settings") && !strcmp(scene.menu.labels[2], "Log out"));
    scene_activate(&scene, &view, HIT_CTX_FIRST + 1);
    scene_layout(&scene, &view, 1280, 1100);
    CHECK(!scene.menu.open && !scene.home && scene.section == BROWSE_SETTINGS);
    CHECK(scene.hits[HIT_SETTING_SEARCH_RADIO].enabled);
    scene_activate(&scene, &view, HIT_BACK);
    CHECK(scene.section != BROWSE_SETTINGS);
    scene_activate(&scene, &view, HIT_FORWARD);
    CHECK(!scene.home && scene.section == BROWSE_SETTINGS);
    scene_activate(&scene, &view, HIT_PROFILE);
    scene_layout(&scene, &view, 1280, 1100);
    scene_activate(&scene, &view, HIT_CTX_FIRST);
    wait_loaded();
    CHECK(!scene.menu.open && scene.section == BROWSE_PROFILE_PLAYLISTS);
    snprintf(view.playback.uri, sizeof(view.playback.uri), "spotify:track:0123456789abcdefghijkl");
    snprintf(view.playback.artist_id, sizeof(view.playback.artist_id), "abcdefghijkl0123456789");
    snprintf(view.playback.album_id, sizeof(view.playback.album_id), "0123456789abcdefghijkl");
    scene_context_press(&scene, &view, 40, scene.player.y + 20);
    scene_layout(&scene, &view, 1280, 900);
    CHECK(scene.menu.open && scene.menu.count >= 4);
    CHECK(scene_key(&scene, &view, KEY_ESCAPE, false) && !scene.menu.open);
}

static void check_text_center(const uint32_t *pixels, unsigned stride, Rect rect, bool dark) {
    unsigned left = (unsigned)(rect.x + rect.w);
    unsigned right = (unsigned)rect.x;
    unsigned top = (unsigned)(rect.y + rect.h);
    unsigned bottom = (unsigned)rect.y;

    for (unsigned y = (unsigned)rect.y + 6; y < (unsigned)(rect.y + rect.h) - 6; ++y) {
        for (unsigned x = (unsigned)rect.x + 24; x < (unsigned)(rect.x + rect.w) - 24; ++x) {
            uint32_t pixel = pixels[y * stride + x] & 0xffffff;
            bool ink = dark ? pixel < 0x404040 : pixel > 0xd0d0d0;
            if (!ink) {
                continue;
            }

            if (x < left) {
                left = x;
            }
            if (x > right) {
                right = x;
            }
            if (y < top) {
                top = y;
            }
            if (y > bottom) {
                bottom = y;
            }
        }
    }

    CHECK(left <= right && top <= bottom);
    CHECK(abs((int)(left + right + 1) - (int)(rect.x * 2 + rect.w)) <= 2);
    CHECK(abs((int)(top + bottom + 1) - (int)(rect.y * 2 + rect.h)) <= 2);
}

static double linear_channel(unsigned value) {
    double channel = (value & 255) / 255.0;

    if (channel <= 0.04045) {
        return channel / 12.92;
    }

    return pow((channel + 0.055) / 1.055, 2.4);
}

static double luminance(Color color) {
    return 0.2126 * linear_channel(color >> 16) + 0.7152 * linear_channel(color >> 8) +
           0.0722 * linear_channel(color);
}

static double contrast_ratio(Color lighter, Color darker) {
    return (luminance(lighter) + 0.05) / (luminance(darker) + 0.05);
}

static void test_theme_contrast(void) {
    const Color surfaces[] = {DARK_BODY,    DARK_CHROME,      DARK_TILE,
                              DARK_SHEET,   DARK_HOVER,       DARK_SELECTED,
                              DARK_CONTROL, DARK_ACCENT_TINT, DARK_ACCENT_TINT_HOVER};

    CHECK(luminance(DARK_BODY) < luminance(DARK_CHROME));
    CHECK(luminance(DARK_CHROME) < luminance(DARK_TILE));
    CHECK(luminance(DARK_TILE) < luminance(DARK_SHEET));
    CHECK(luminance(DARK_SHEET) < luminance(DARK_HOVER));

    for (unsigned i = 0; i < sizeof(surfaces) / sizeof(surfaces[0]); ++i) {
        CHECK(contrast_ratio(DARK_TEXT, surfaces[i]) >= 4.5);
        CHECK(contrast_ratio(DARK_MUTED, surfaces[i]) >= 4.5);
        CHECK(contrast_ratio(DARK_ACCENT, surfaces[i]) >= 4.5);
        CHECK(contrast_ratio(DARK_OUTLINE, surfaces[i]) >= 3);
    }

    CHECK(contrast_ratio(DARK_TEXT, DARK_BRAND) >= 4.5);
    CHECK(contrast_ratio(DARK_TEXT, DARK_BRAND_HOVER) >= 4.5);
    CHECK(contrast_ratio(DARK_TEXT, DARK_TEXT_SELECTION) >= 4.5);
    CHECK(contrast_ratio(DARK_ERROR, DARK_HOVER) >= 4.5);
    CHECK(contrast_ratio(DARK_TRACK, DARK_CHROME) >= 3);
    CHECK(contrast_ratio(DARK_TEXT, DARK_TRACK) >= 3);
    CHECK(contrast_ratio(DARK_ACCENT_HOVER, DARK_TRACK) >= 3);

    CHECK(contrast_ratio(DARK_TEXT, artwork_backdrop(0xffffff)) >= 4.5);
    CHECK(artwork_backdrop(0) != 0);
    CHECK(artwork_backdrop(0x30c060) == DARK_ART_TINT);
    CHECK(contrast_ratio(DARK_TEXT, DARK_ART_TINT) >= 4.5);
}

static TEST_NOINLINE void test_picker_pixels(Canvas *canvas, float scale, const uint32_t *pixels,
                                             unsigned stride) {
    Scene scene;
    scene_init(&scene);
    RecSeedItem song = {.kind = ITEM_TRACK, .title = "Twilight", .detail = "bôa"};
    HitId id = HIT_BUILDER_RESULT_FIRST;
    canvas->box(canvas->context, (Rect){0, 0, 510, 256}, 0, DARK_TILE);

    for (unsigned state = 0; state < 4; ++state) {
        Rect row = {20, 7 + state * 64, 470, 50};
        scene.hits[id] = (Hit){row, true};
        scene.hot = state ? id : HIT_NONE;
        scene.hover[id] = state ? 1 : 0;
        scene.pressed = state == 2 ? id : HIT_NONE;
        scene_draw_picker_row(&scene, canvas, id, &song, state == 3 ? SONG_ADD_DONE : SONG_ADD_IDLE);
    }

#ifdef _WIN32
    GdiFlush();
#else
    LinuxCanvas *backend = canvas->context;
    cairo_surface_t *surface = cairo_get_target(backend->paint);
    cairo_surface_flush(surface);
    const char *directory = getenv("NATIVE_RENDER_OUTPUT");

    if (directory) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/native-picker-%u.png", directory, (unsigned)(scale * 100));
        CHECK(cairo_surface_write_to_png(surface, path) == CAIRO_STATUS_SUCCESS);
    }
#endif

    unsigned x = (unsigned)(406 * scale);
    unsigned y = (unsigned)(32 * scale);
    unsigned step = (unsigned)(64 * scale) * stride;
    const uint32_t *sample = pixels + y * stride + x;
    CHECK((sample[0] & 0xffffff) == DARK_TILE);
    CHECK((sample[step] & 0xffffff) == DARK_TEXT);
    CHECK((sample[2 * step] & 0xffffff) != DARK_TEXT);
    CHECK((sample[2 * step] & 0xff) > 160);
    CHECK((sample[3 * step] & 0xffffff) == color_mix(DARK_HOVER, DARK_ACCENT, .13f));
    CHECK(contrast_ratio(DARK_ACCENT_HOVER, sample[3 * step]) >= 4.5);
}

static TEST_NOINLINE void test_label_alignment(void) {
    static const float scales[] = {1, 1.25f, 1.5f, 2};
    static const unsigned heights[] = {24, 32, 40, 48, 56, 64};
    static const char *labels[] = {"Play",  "Music",       "Log out", "Continue with Spotify",
                                   "Björk", "Quick glyphs"};

#ifdef _WIN32
    windows_load_font();
#else
    linux_load_font();
#endif

    for (unsigned scale = 0; scale < sizeof(scales) / sizeof(scales[0]); ++scale) {
        unsigned width = (unsigned)(510 * scales[scale]);
        unsigned height = (unsigned)(256 * scales[scale]);
        Canvas canvas;

#ifdef _WIN32
        WindowsCanvas backend = {0};
        HDC paint = CreateCompatibleDC(NULL);
        BITMAPINFO info = {0};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = (LONG)width;
        info.bmiHeader.biHeight = -(LONG)height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void *data = NULL;
        HBITMAP image = CreateDIBSection(paint, &info, DIB_RGB_COLORS, &data, NULL, 0);
        CHECK(paint && image && data);
        HGDIOBJ previous = SelectObject(paint, image);
        uint32_t *pixels = data;
        unsigned stride = width;
        WindowsBuffer buffer = {.dc = paint, .pixels = pixels, .width = (int)width, .height = (int)height};
        windows_canvas_begin(&backend, &buffer, scales[scale], &canvas);
#else
        LinuxCanvas backend = {0};
        cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, (int)width, (int)height);
        cairo_t *paint = cairo_create(surface);
        cairo_scale(paint, scales[scale], scales[scale]);
        linux_canvas_begin(&backend, paint, &canvas);
        uint32_t *pixels = (uint32_t *)cairo_image_surface_get_data(surface);
        unsigned stride = (unsigned)cairo_image_surface_get_stride(surface) / 4;
#endif

        for (unsigned label = 0; label < sizeof(labels) / sizeof(labels[0]); ++label) {
            Rect rect = {40, 16, 320, (float)heights[label]};
            canvas.box(canvas.context, (Rect){0, 0, 400, 96}, 0, 0);
            canvas.box(canvas.context, rect, 0, 0xffffff);
            canvas.text(canvas.context, labels[label], rect, 14, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, 0);

#ifdef _WIN32
            GdiFlush();
#else
            cairo_surface_flush(surface);
#endif

            check_text_center(pixels, stride,
                              (Rect){rect.x * scales[scale], rect.y * scales[scale], rect.w * scales[scale],
                                     rect.h * scales[scale]},
                              true);
        }

        test_picker_pixels(&canvas, scales[scale], pixels, stride);

#ifdef _WIN32
        windows_canvas_destroy(&backend);
        SelectObject(paint, previous);
        DeleteObject(image);
        DeleteDC(paint);
#else
        linux_canvas_end(&backend);
        linux_canvas_destroy(&backend);
        cairo_destroy(paint);
        cairo_surface_destroy(surface);
#endif
    }
}

#ifndef _WIN32
static TEST_NOINLINE void test_linux_rounded_artwork(void) {
    const float scales[] = {1, 1.25f, 1.5f, 2};
    uint32_t white[] = {0xffffff, 0xffffff, 0xffffff, 0xffffff};
    const Image source = {.pixels = white, .width = 2, .height = 2};
    Rect shape = {3.25f, 4.25f, 26, 18};
    LinuxCanvas backend = {0};

    for (unsigned i = 0; i < sizeof(scales) / sizeof(*scales); ++i) {
        cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 128, 64);
        cairo_t *paint = cairo_create(surface);
        cairo_scale(paint, scales[i], scales[i]);
        Canvas canvas;
        linux_canvas_begin(&backend, paint, &canvas);
        canvas.box(canvas.context, (Rect){0, 0, 128, 64}, 0, 0);
        canvas.box(canvas.context, shape, 8, 0xffffff);
        shape.x += 32;
        linux_canvas_paint_image(&backend, &source, shape, 8);
        shape.x -= 32;
        cairo_surface_flush(surface);

        const uint32_t *pixels = (const uint32_t *)cairo_image_surface_get_data(surface);
        unsigned stride = (unsigned)cairo_image_surface_get_stride(surface) / 4;
        unsigned offset = (unsigned)(32 * scales[i]);
        unsigned partial = 0;

        for (unsigned y = 0; y < 64; ++y) {
            bool same = true;

            for (unsigned x = 0; x < offset; ++x) {
                uint32_t fill = pixels[y * stride + x] & 0xffffff;
                uint32_t art = pixels[y * stride + x + offset] & 0xffffff;
                same = same && fill == art;
                partial += fill > 0 && fill < 0xffffff;
            }

            CHECK(same);
        }

        CHECK(partial >= 20);
        linux_canvas_end(&backend);
        cairo_destroy(paint);
        cairo_surface_destroy(surface);
    }

    linux_canvas_destroy(&backend);
}

static TEST_NOINLINE void test_navigation_rendering(void) {
    LinuxCanvas backend = {0};
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    view.authenticated = true;
    snprintf(view.status, sizeof(view.status), "OFFLINE TEST FIXTURE · Navigation verification");
    scene_layout(&scene, &view, 1280, 800);

    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 800);
    cairo_t *paint = cairo_create(surface);
    Canvas canvas;
    linux_canvas_begin(&backend, paint, &canvas);
    scene_draw(&scene, &view, &canvas);
    cairo_surface_flush(surface);
    unsigned stride = (unsigned)cairo_image_surface_get_stride(surface) / 4;
    uint32_t *pixels = (uint32_t *)cairo_image_surface_get_data(surface);
    uint32_t *outgoing = malloc(stride * 800 * sizeof(*outgoing));
    CHECK(outgoing != NULL);
    memcpy(outgoing, pixels, stride * 800 * sizeof(*outgoing));

    scene_activate(&scene, &view, HIT_TRACKS);
    wait_loaded();
    CHECK(!scene.retain_content && scene.pending_browse && scene.entrance == 1);
    view.list.loading = true;
    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, &canvas);
    CHECK(backend.retained == NULL && !scene.retain_content);
    CHECK(!scene_tick(&scene, scene.last_ms + 2000));
    CHECK(!scene.animating && scene.entrance == 1);
    CHECK(!scene.hits[HIT_ROW_FIRST].enabled && !scene.hits[HIT_OPEN].enabled);
    unsigned sample = ((unsigned)scene.content.y + 30) * stride + (unsigned)scene.content.x + 30;
    uint32_t loaded = 0;

    for (unsigned frame = 0; frame < 4; ++frame) {
        if (frame == 1) {
            view.list.loading = false;
            view.list.loaded = true;
            view.list.request.kind = BROWSE_SAVED_TRACKS;
            scene_layout(&scene, &view, 1280, 800);
            CHECK(!scene.pending_browse && !scene.animating && scene.entrance == 1);
        }

        if (frame == 2) {
            scene_tick(&scene, scene.last_ms + 45);
            scene_tick(&scene, scene.last_ms + 45);
            CHECK(scene.entrance == 1);
        }

        if (frame == 3) {
            for (unsigned tick = 0; tick < 4; ++tick) {
                scene_tick(&scene, scene.last_ms + 45);
            }

            CHECK(!scene.animating && scene.entrance == 1);
        }

        scene_draw(&scene, &view, &canvas);
        cairo_surface_flush(surface);
        bool unchanged = true;

        for (unsigned y = (unsigned)scene.content.y + 8;
             y < (unsigned)(scene.content.y + scene.content.h) - 8; ++y) {
            unchanged = unchanged && !memcmp(pixels + y * stride + (unsigned)scene.content.x + 8,
                                             outgoing + y * stride + (unsigned)scene.content.x + 8,
                                             ((unsigned)scene.content.w - 16) * sizeof(*pixels));
        }

        CHECK(!unchanged);

        if (frame == 1) {
            loaded = pixels[sample];
        }

        if (frame == 3) {
            CHECK(pixels[sample] == loaded);
        }

        const char *directory = getenv("NATIVE_RENDER_OUTPUT");

        if (directory) {
            char path[1024];
            snprintf(path, sizeof(path), "%s/native-transition-%u-fixture.png", directory, frame);
            CHECK(cairo_surface_write_to_png(surface, path) == CAIRO_STATUS_SUCCESS);
        }
    }

    CHECK(backend.retained == NULL);
    scene_activate(&scene, &view, HIT_TOP_HOME);
    CHECK(!scene.retain_content && scene.entrance == 1);
    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, &canvas);
    CHECK(backend.retained == NULL);
    scene_layout(&scene, &view, 960, 640);
    CHECK(!scene.retain_content && scene.entrance == 1);
    scene_draw(&scene, &view, &canvas);
    CHECK(backend.retained == NULL);
    ++view.session_revision;
    scene.pending_browse = true;
    scene_layout(&scene, &view, 960, 640);
    CHECK(!scene.pending_browse && scene.home);

    free(outgoing);
    linux_canvas_end(&backend);
    linux_canvas_destroy(&backend);
    cairo_destroy(paint);
    cairo_surface_destroy(surface);
}

static void fixture_chat(bool open) {
    platform_lock();
    app_chat_clear_locked();
    app_chat.inbox_state = CHAT_READY;
    app_chat.count = 3;
    const char *names[] = {"Ana Lima", "Weekend crew", "Dee"};
    const char *previews[] = {"Did you hear the new single?", "You: Shared a playlist", "Message request"};

    for (unsigned i = 0; i < 3; ++i) {
        ChatConversation *chat = &app_chat.chats[i];
        snprintf(chat->id, sizeof(chat->id), "chat-%u", i);
        snprintf(chat->name, sizeof(chat->name), "%s", names[i]);
        snprintf(chat->preview, sizeof(chat->preview), "%s", previews[i]);
        snprintf(chat->user, sizeof(chat->user), "%s", i == 1 ? "" : i ? "dee" : "ana");
        chat->group = i == 1;
        chat->unread = i == 0;
        chat->request = i == 2 ? 2 : 0;
    }

    if (open) {
        app_chat.open = true;
        app_chat.active = app_chat.chats[0];
        app_chat.history_state = CHAT_READY;
        app_chat.history_count = 3;
        snprintf(app_chat.history[0].id, sizeof(app_chat.history[0].id), "m1");
        snprintf(app_chat.history[0].text, sizeof(app_chat.history[0].text),
                 "Did you hear the new single? It has been on repeat all week, the bridge is unreal.");
        snprintf(app_chat.history[1].id, sizeof(app_chat.history[1].id), "m2");
        snprintf(app_chat.history[1].uri, sizeof(app_chat.history[1].uri),
                 "spotify:track:0123456789abcdefghijkl");
        snprintf(app_chat.history[1].share_title, sizeof(app_chat.history[1].share_title), "Fixture Song");
        snprintf(app_chat.history[1].share_detail, sizeof(app_chat.history[1].share_detail),
                 "Fixture Artist");
        app_chat.history[1].share_resolved = true;
        snprintf(app_chat.history[2].id, sizeof(app_chat.history[2].id), "m3");
        snprintf(app_chat.history[2].text, sizeof(app_chat.history[2].text), "Love it, adding it now");
        app_chat.history[2].mine = true;
        app_chat.history[0].time_ms = 1764000000000ULL;
        app_chat.history[1].time_ms = 1764000100000ULL;
        app_chat.history[2].time_ms = 1764000200000ULL;
        snprintf(app_chat.pending, sizeof(app_chat.pending), "Sending one more");
        app_chat.sending = true;
    }

    ++app_chat.revision;
    platform_unlock();
}

static void render_chat(Scene *scene, const View *view, LinuxCanvas *backend, cairo_surface_t *surface,
                        const char *name) {
    scene_layout(scene, view, 1280, 800);
    cairo_t *paint = cairo_create(surface);
    Canvas canvas;
    linux_canvas_begin(backend, paint, &canvas);
    scene_draw(scene, view, &canvas);
    linux_canvas_end(backend);
    cairo_destroy(paint);

    const char *directory = getenv("NATIVE_RENDER_OUTPUT");

    if (directory && *directory) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", directory, name);
        cairo_surface_flush(surface);
        CHECK(cairo_surface_write_to_png(surface, path) == CAIRO_STATUS_SUCCESS);
    }
}

// NOTE: Share and New message search conversations, Friend Activity, and followed people by
// display name, case-insensitively beyond ASCII.
static void test_chat_recipient_search(View *view) {
    static Chat chat;
    static ChatRecipient rows[16];
    unsigned saved_friends = view->friends.count;
    view->friends.count = 0;

    chat = (Chat){0};
    chat.count = 1;
    snprintf(chat.chats[0].id, sizeof(chat.chats[0].id), "chat-d0cc");
    snprintf(chat.chats[0].user, sizeof(chat.chats[0].user), "d0cc");
    snprintf(chat.chats[0].name, sizeof(chat.chats[0].name), "d0cc");

    chat.people_count = 3;
    snprintf(chat.people[0].user, sizeof(chat.people[0].user), "31ufoasiouhgrla3waqvvyp5qgx4");
    snprintf(chat.people[0].name, sizeof(chat.people[0].name), "Aleksandra");
    snprintf(chat.people[1].user, sizeof(chat.people[1].user), "31aw7lojy4jtzerp7jdpuobr6gky");
    snprintf(chat.people[1].name, sizeof(chat.people[1].name), "\u0411\u043e\u0440\u0438\u0441");
    snprintf(chat.people[2].user, sizeof(chat.people[2].user), "d0cc");
    snprintf(chat.people[2].name, sizeof(chat.people[2].name), "d0cc again");

    unsigned count = chat_recipients(view, &chat, "", false, rows, 16);
    CHECK(count == 3);
    CHECK(!strcmp(rows[0].user, "d0cc") && rows[0].recent);
    CHECK(!strcmp(rows[1].name, "Aleksandra") && !rows[1].recent);

    count = chat_recipients(view, &chat, "aleks", false, rows, 16);
    CHECK(count == 1 && !rows[0].exact && !strcmp(rows[0].name, "Aleksandra"));

    count = chat_recipients(view, &chat, "\u0431\u043e\u0440", false, rows, 16);
    CHECK(count == 1 && !strcmp(rows[0].user, "31aw7lojy4jtzerp7jdpuobr6gky"));

    count = chat_recipients(view, &chat, "d0cc", false, rows, 16);
    CHECK(count == 1 && !rows[0].exact && !strcmp(rows[0].chat_id, "chat-d0cc"));

    count = chat_recipients(view, &chat, "newperson", false, rows, 16);
    CHECK(count == 1 && rows[0].exact && !strcmp(rows[0].user, "newperson"));

    view->friends.count = saved_friends;
}

static void test_chat_panels(Scene *scene, View *view, LinuxCanvas *backend, cairo_surface_t *surface) {
    // Shares tab lists the shared song under its month and filters by kind.
    fixture_chat(true);
    scene_activate(scene, view, HIT_CHAT_TAB_SHARES);
    render_chat(scene, view, backend, surface, "native-chat-shares-fixture.png");
    CHECK(scene->chat_shares && scene->hits[HIT_CHAT_SORT].enabled && !scene->hits[HIT_CHAT_INPUT].enabled);
    CHECK(scene->hits[HIT_CHAT_SHARE_FIRST].enabled && scene->chat_share_message[0] == 1);
    scene_activate(scene, view, HIT_CHAT_FILTER_FIRST + 2);
    scene_layout(scene, view, 1280, 800);
    CHECK(scene->chat_share_filter == 3 && !scene->hits[HIT_CHAT_SHARE_FIRST].enabled);
    scene_activate(scene, view, HIT_CHAT_FILTER_FIRST + 2);
    scene_activate(scene, view, HIT_CHAT_TAB_MESSAGES);
    CHECK(!scene->chat_shares);

    // A long conversation scrolls with the wheel.
    platform_lock();
    app_chat.history_count = 60;

    for (unsigned i = 3; i < 60; ++i) {
        snprintf(app_chat.history[i].id, sizeof(app_chat.history[i].id), "m%u", i);
        snprintf(app_chat.history[i].text, sizeof(app_chat.history[i].text), "Message number %u", i);
        app_chat.history[i].mine = i % 2;
    }

    ++app_chat.revision;
    platform_unlock();
    render_chat(scene, view, backend, surface, "native-chat-long-fixture.png");
    float bottom = scene->panel_scroll.offset;
    CHECK(bottom > 0 && scene->panel_scroll.extent > scene->panel_scroll.viewport);
    scene->over_panel = true;
    scene_wheel(scene, view, -3, 3, false);
    scroll_tick(&scene->panel_scroll, platform_milliseconds() + 1000);
    CHECK(scene->panel_scroll.offset < bottom);

    // New message lists recent people and friends, and offers an exact username.
    fixture_chat(false);
    scene_layout(scene, view, 1280, 800);
    CHECK(scene->hits[HIT_CHAT_NEW].enabled);
    snprintf(view->friends.items[0].user_name, sizeof(view->friends.items[0].user_name), "Zed Friend");
    snprintf(view->friends.items[0].user_uri, sizeof(view->friends.items[0].user_uri), "spotify:user:zed");
    view->friends.count = 1;
    view->friends.state = FRIENDS_READY;
    scene_activate(scene, view, HIT_CHAT_NEW);
    render_chat(scene, view, backend, surface, "native-chat-new-fixture.png");
    CHECK(scene->chat_composing && scene->focus == HIT_CHAT_RECIPIENT_SEARCH);
    CHECK(scene->hits[HIT_CHAT_RECIPIENT_FIRST].enabled && scene->hits[HIT_CHAT_RECIPIENT_FIRST + 1].enabled);
    CHECK(!scene->hits[HIT_CHAT_RECIPIENT_FIRST + 2].enabled);
    CHECK(scene_input(scene, "zed", 3));
    scene_layout(scene, view, 1280, 800);
    CHECK(scene->hits[HIT_CHAT_RECIPIENT_FIRST].enabled &&
          !scene->hits[HIT_CHAT_RECIPIENT_FIRST + 1].enabled);
    CHECK(scene_input(scene, "x", 1));
    scene_layout(scene, view, 1280, 800);
    CHECK(scene->hits[HIT_CHAT_RECIPIENT_FIRST].enabled);
    scene_activate(scene, view, HIT_CHAT_BACK);
    CHECK(!scene->chat_composing);

    // Many conversations scroll in the inbox.
    platform_lock();
    app_chat.count = 40;

    for (unsigned i = 3; i < 40; ++i) {
        app_chat.chats[i] = app_chat.chats[0];
        snprintf(app_chat.chats[i].id, sizeof(app_chat.chats[i].id), "chat-%u", i);
    }

    ++app_chat.revision;
    platform_unlock();
    scene_layout(scene, view, 1280, 800);
    scene_wheel(scene, view, 3, 3, false);
    scroll_tick(&scene->panel_scroll, platform_milliseconds() + 1000);
    CHECK(scene->panel_scroll.offset > 0);

    // Share in Messages offers conversations, groups and friends.
    CatalogItem song = {.kind = ITEM_TRACK, .id = "0123456789abcdefghijkl", .title = "Fixture Song"};
    CHECK(share_dialog_available(view, &song));
    char uri[CHAT_URI_CAPACITY];
    CHECK(share_item_uri(&song, uri, sizeof(uri)) && !strcmp(uri, "spotify:track:0123456789abcdefghijkl"));
    share_dialog_open(scene, view, &song);
    render_chat(scene, view, backend, surface, "native-share-dialog-fixture.png");
    CHECK(scene->share_open && scene->focus == HIT_SHARE_SEARCH);
    // NOTE: Ana appears once, the group is offered, Dee's pending request is not, and Zed is a friend.
    CHECK(scene->hits[HIT_SHARE_ROW_FIRST + 2].enabled && !scene->hits[HIT_SHARE_ROW_FIRST + 3].enabled);
    Rect row = scene->hits[HIT_SHARE_ROW_FIRST].rect;
    CHECK(scene_hit(scene, row.x + 10, row.y + 10) == HIT_SHARE_ROW_FIRST);

    // The link card above Messages copies the open.spotify.com link through the platform clipboard.
    char link[CHAT_URI_CAPACITY + 64];
    CHECK(share_item_link(&song, link, sizeof(link)) &&
          !strcmp(link, "https://open.spotify.com/track/0123456789abcdefghijkl"));
    Rect copy = scene->hits[HIT_SHARE_COPY].rect;
    CHECK(scene->hits[HIT_SHARE_COPY].enabled && copy.y + copy.h < scene->hits[HIT_SHARE_SEARCH].rect.y);
    CHECK(scene_hit(scene, copy.x + copy.w / 2, copy.y + copy.h / 2) == HIT_SHARE_COPY);
    CHECK(!scene->share_copied && !scene->clipboard_pending);
    CHECK(share_dialog_activate(scene, HIT_SHARE_COPY));
    CHECK(scene->share_open && scene->share_copied && scene->clipboard_pending);
    CHECK(!strcmp(scene->clipboard, link));
    render_chat(scene, view, backend, surface, "native-share-dialog-copied-fixture.png");
    CHECK(scene_key(scene, view, KEY_ESCAPE, false) && !scene->share_open);

    // Without Messages the link card stays and the Messages section explains how to connect.
    view->friends.connected = false;
    CHECK(share_dialog_available(view, &song));
    share_dialog_open(scene, view, &song);
    scene_layout(scene, view, 1280, 800);
    CHECK(scene->share_open && !scene->share_messages && scene->focus == HIT_SHARE_COPY);
    CHECK(scene->hits[HIT_SHARE_COPY].enabled && !scene->hits[HIT_SHARE_SEARCH].enabled);
    CHECK(!scene->hits[HIT_SHARE_ROW_FIRST].enabled);
    render_chat(scene, view, backend, surface, "native-share-dialog-link-only-fixture.png");
    CHECK(scene_key(scene, view, KEY_ESCAPE, false) && !scene->share_open);

    CatalogItem local = {.kind = ITEM_TRACK, .title = "Local file"};
    CHECK(!share_dialog_available(view, &local));
    view->friends.connected = true;
}

static TEST_NOINLINE void test_chat_rendering(LinuxCanvas *backend) {
    if (!friends_available()) {
        return;
    }

    Scene scene;
    scene_init(&scene);
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);
    view->authenticated = true;
    view->friends.connected = true;
    scene_activate(&scene, view, HIT_CHAT);
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 800);
    const char *directory = getenv("NATIVE_RENDER_OUTPUT");

    scene_activate(&scene, view, HIT_CREATE);
    render_chat(&scene, view, backend, surface, "native-create-fixture.png");
    scene_activate(&scene, view, HIT_CREATE_PLAYLIST);
    render_chat(&scene, view, backend, surface, "native-create-playlist-fixture.png");
    CHECK(scene_key(&scene, view, KEY_ESCAPE, false));
    scene.create_mode = CREATE_JAM;
    render_chat(&scene, view, backend, surface, "native-jam-start-fixture.png");
    create_close(&scene);

    if (friends_available()) {
        fixture_jam(view, true);
        SidePanel panel = scene.panel;
        scene.panel = PANEL_QUEUE;
        scene.jam_was_active = false;
        render_chat(&scene, view, backend, surface, "native-jam-queue-fixture.png");
        scene_activate(&scene, view, HIT_JAM_END);
        render_chat(&scene, view, backend, surface, "native-jam-confirm-fixture.png");
        create_close(&scene);
        scene_activate(&scene, view, HIT_PANEL_JAM);
        render_chat(&scene, view, backend, surface, "native-jam-people-fixture.png");
        scene_activate(&scene, view, HIT_JAM_REMOVE_FIRST + 1);
        render_chat(&scene, view, backend, surface, "native-jam-remove-fixture.png");
        create_close(&scene);
        scene.jam_people_open = false;
        scene.panel = panel;
        fixture_jam_end(view);
    }

    for (unsigned pass = 0; pass < 2; ++pass) {
        fixture_chat(pass == 1);
        scene_layout(&scene, view, 1280, 800);

        cairo_t *paint = cairo_create(surface);
        Canvas canvas;
        linux_canvas_begin(backend, paint, &canvas);
        scene_draw(&scene, view, &canvas);
        linux_canvas_end(backend);
        cairo_destroy(paint);

        if (pass == 0) {
            CHECK(scene.hits[HIT_CHAT_ROW_FIRST].enabled && scene.hits[HIT_CHAT_ROW_FIRST + 2].enabled);
            CHECK(!scene.hits[HIT_CHAT_INPUT].enabled && !scene.hits[HIT_CHAT_BACK].enabled);
        } else {
            Rect input = scene.hits[HIT_CHAT_INPUT].rect;
            CHECK(scene.hits[HIT_CHAT_BACK].enabled && scene.hits[HIT_CHAT_INPUT].enabled);
            CHECK(!scene.hits[HIT_CHAT_SEND].enabled && scene.hits[HIT_CHAT_SHARE_FIRST].enabled);
            CHECK(scene.chat_share_message[0] == 1);
            CHECK(input.y + input.h <= scene.side_panel.y + scene.side_panel.h);
            CHECK(scene.hits[HIT_CHAT_SHARE_FIRST].rect.y + scene.hits[HIT_CHAT_SHARE_FIRST].rect.h <=
                  input.y);
        }

        if (directory && *directory) {
            char path[1024];
            snprintf(path, sizeof(path), "%s/%s", directory,
                     pass ? "native-chat-thread-fixture.png" : "native-chat-inbox-fixture.png");
            cairo_surface_flush(surface);
            CHECK(cairo_surface_write_to_png(surface, path) == CAIRO_STATUS_SUCCESS);
        }
    }

    // Typing enables Send. The draft is limited to one message, not the search field size.
    scene.focus = HIT_CHAT_INPUT;
    char text[400];
    memset(text, 'a', sizeof(text) - 1);
    text[sizeof(text) - 1] = 0;
    CHECK(scene_input(&scene, text, strlen(text)));
    CHECK(strlen(scene.chat_draft) == sizeof(text) - 1);
    platform_lock();
    app_chat.pending[0] = 0;
    app_chat.sending = false;
    ++app_chat.revision;
    platform_unlock();
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.hits[HIT_CHAT_SEND].enabled);

    scene.chat_draft[0] = 0;
    test_chat_recipient_search(view);
    test_chat_panels(&scene, view, backend, surface);

    platform_lock();
    app_chat_clear_locked();
    platform_unlock();
    cairo_surface_destroy(surface);
    free(view);
}

static TEST_NOINLINE void test_rendering(void) {
    linux_load_font();
    LinuxCanvas backend = {0};
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    snprintf(view.status, sizeof(view.status),
             "OFFLINE TEST FIXTURE · Renderer verification, not Spotify account data.");
    BrowseRequest request = {.kind = BROWSE_SAVED_TRACKS};
    BrowsePage page;
    CHECK(browse_parse(
        "{\"offset\":0,\"limit\":10,\"total\":1,\"next\":null,\"items\":[{\"track\":" QUEUE_TRACK "}]}",
        &request, &page));
    fixture_list(&view, &request, &page);
    view.library[0] = page;
    view.library_loaded[0] = true;
    BrowseRequest albums = {.kind = BROWSE_SAVED_ALBUMS};
    CHECK(browse_parse("{\"offset\":0,\"limit\":10,\"total\":1,\"next\":null,\"items\":[{\"album\":{\"type\":"
                       "\"album\",\"id\":\"0123456789abcdefghijkl\",\"name\":\"Fixture "
                       "album\",\"artists\":[{\"name\":\"Offline renderer\"}]}}]}",
                       &albums, &view.library[1]));
    BrowseRequest playlists = {.kind = BROWSE_PLAYLISTS};
    CHECK(browse_parse("{\"offset\":0,\"limit\":10,\"total\":1,\"next\":null,\"items\":[{\"type\":"
                       "\"playlist\",\"id\":\"0123456789abcdefghijkl\",\"name\":\"Fixture "
                       "playlist\",\"owner\":{\"display_name\":\"Offline renderer\"}}]}",
                       &playlists, &view.library[2]));
    CHECK(devices_parse(DEVICES_FIXTURE, &view.devices));

    view.playlists.loaded = true;
    view.playlists.count = 30;
    view.playlists.rows_count = 30;

    for (unsigned i = 0; i < 30; ++i) {
        view.playlists.rows[i] = view.library[2].items[0];
        snprintf(view.playlists.rows[i].title, sizeof(view.playlists.rows[i].title), "Fixture playlist %u",
                 i + 1);
    }

    for (unsigned state = 0; state < 33; ++state) {
        unsigned width = state == 9                                               ? 1600
                         : state == 2 || state == 5 || state == 10 || state == 11 ? 960
                                                                                  : 1280;
        unsigned height = state == 9                                               ? 900
                          : state == 2 || state == 5 || state == 10 || state == 11 ? 640
                                                                                   : 800;
        scene.menu = (ContextMenu){0};
        scene.home = state == 3 || (state >= 9 && state <= 15) || state == 19 || state >= 22;
        scene.library_collapsed = state == 23;
        scene.library_width = state == 24 ? 300 : 0;
        scene.panel_width = state == 24 ? 400 : 0;
        scene.hover[HIT_PANEL_RESIZE] = state == 24 ? 1 : 0;
        scene.home_scroll = state == 11 ? UINT32_MAX : 0;
        scene.main_scroll.offset = state == 11 ? 100000.0f : state == 8 ? 340.0f : 0;
        scene.main_scroll.target = scene.main_scroll.offset;
        scene.panel = state == 12 || state == 4    ? PANEL_DEVICES
                      : state == 13                ? PANEL_FRIENDS
                      : state == 14                ? PANEL_LYRICS
                      : state == 15 || state == 24 ? PANEL_QUEUE
                                                   : PANEL_NONE;
        scene.setup_popup = state == 6;
        scene.search_history_open = state == 19;
        view.engine = state == 6 ? ENGINE_NEEDS_KEY : ENGINE_OFF;
        scene.section = state == 7 || state == 8 ? BROWSE_SEARCH
                        : state == 16            ? BROWSE_ALBUM_TRACKS
                        : state == 17            ? BROWSE_ARTIST_ALBUMS
                        : state == 18            ? BROWSE_PROFILE_PLAYLISTS
                        : state == 20            ? BROWSE_SETTINGS
                                                 : BROWSE_SAVED_TRACKS;
        scene.search_scroll = state == 8 ? 340 : 0;

        if (state >= 16) {
            view.details = (CollectionInfo){
                .loaded = true,
                .total_tracks = 4,
                .duration_ms = 842000,
                .duration_complete = true,
                .followers = 28500000,
                .followers_known = true,
                .release_precision = "day",
                .label = "Apple Records",
                .copyrights = "© 2019 Apple Corps Ltd.\n℗ 2019 Calderstone Productions Limited",
                .item = {.kind = state == 17 ? ITEM_ARTIST : ITEM_ALBUM,
                         .id = "0123456789abcdefghijkl",
                         .detail = "The Beatles",
                         .release_date = "1969-09-26",
                         .album_type = "album"},
                .artist = {.kind = ITEM_ARTIST, .id = "0123456789abcdefghijkl", .title = "The Beatles"},
                .popular_loaded = true,
                .popular_count = 5,
            };
            snprintf(view.details.item.title, sizeof(view.details.item.title), "%s",
                     state == 17 ? "The Beatles" : "Abbey Road (Remastered)");

            for (unsigned i = 0; i < 5; ++i) {
                view.details.popular[i] = page.items[0];
                view.details.popular[i].duration_ms = 185000 + i * 17000;
                view.details.popular[i].duration_known = true;
                view.details.popular[i].explicit_content = i == 2;
                snprintf(view.details.popular[i].title, sizeof(view.details.popular[i].title),
                         "Here Comes The Sun %u", i + 1);
            }

            view.list.count = 4;
            view.list.total = 4;
            view.list.rows_count = 4;

            for (unsigned i = 0; i < 4; ++i) {
                view.list.rows[i] = state == 16 ? view.details.popular[i] : view.library[1].items[0];
                view.list.rows[i].track_number = i + 1;
                view.list.rows[i].disc_number = i >= 2 ? 2 : 1;
                snprintf(view.list.rows[i].release_date, sizeof(view.list.rows[i].release_date), "1969");
                snprintf(view.list.rows[i].album_type, sizeof(view.list.rows[i].album_type), "Album");
            }

            view.profile = (ProfileInfo){.loaded = true, .id = "user123", .name = "Native Listener"};
        }

        if (state == 18) {
            view.friends.connected = true;
            view.profile_social = (ProfileSocialState){.loaded = true,
                                                       .followers_known = true,
                                                       .following_known = true,
                                                       .followers = 24,
                                                       .following = 26};
            copy_utf8(view.profile_social.user, sizeof(view.profile_social.user), "user123");
        }

        if (state == 7 || state == 8) {
            view.list.request.kind = BROWSE_SEARCH;
            view.list.count = 4;
            view.list.rows_count = 4;
            view.search_artist_count = 5;
            view.search_album_count = 5;
            view.search_playlist_count = 5;
            snprintf(scene.query, sizeof(scene.query), "label:stereofox");

            for (unsigned i = 0; i < 5; ++i) {
                view.search_artists[i] = (CatalogItem){.kind = ITEM_ARTIST, .id = "0123456789abcdefghijkl"};
                snprintf(view.search_artists[i].title, sizeof(view.search_artists[i].title),
                         "Fixture artist %u", i + 1);
                view.search_albums[i] = view.library[1].items[0];
                view.search_playlists[i] = view.library[2].items[0];
                snprintf(view.search_playlists[i].title, sizeof(view.search_playlists[i].title),
                         "Fixture playlist %u", i + 1);

                if (i < 4) {
                    view.list.rows[i] = page.items[0];
                    view.list.rows[i].duration_ms = 142000;
                    snprintf(view.list.rows[i].title, sizeof(view.list.rows[i].title), "Fixture song %u",
                             i + 1);
                    snprintf(view.list.rows[i].detail, sizeof(view.list.rows[i].detail), "Offline renderer");
                }
            }
        }

        if (state >= 9) {
            view.recent_count = 8;
            view.library[1].count = 5;
            view.library[2].count = 5;

            for (unsigned i = 0; i < 8; ++i) {
                view.recent[i] = page.items[0];
                snprintf(view.recent[i].title, sizeof(view.recent[i].title), "Fixture recent song %u", i + 1);

                if (i < 5) {
                    view.library[1].items[i] = view.library[1].items[0];
                    view.library[2].items[i] = view.library[2].items[0];
                }
            }

            CHECK(playback_parse(PLAYER_FIXTURE, &view.playback));
            if (state == 19) {
                scene.query[0] = 0;
                snprintf(view.playback.uri, sizeof(view.playback.uri),
                         "spotify:track:0123456789abcdefghijkl");
                snprintf(view.playback.artist, sizeof(view.playback.artist), "Björk");
                view.playback_liked = true;
                view.search_history_count = 3;

                for (unsigned i = 0; i < 3; ++i) {
                    view.search_history[i] = page.items[0];
                    snprintf(view.search_history[i].title, sizeof(view.search_history[i].title),
                             "Recent song %u", i + 1);
                    snprintf(view.search_history[i].detail, sizeof(view.search_history[i].detail),
                             "Fixture artist");
                }
            }
            view.queue.count = 20;
            view.queue.total = 20;

            for (unsigned i = 0; i < view.queue.count; ++i) {
                view.queue.items[i] = page.items[0];
                snprintf(view.queue.items[i].title, sizeof(view.queue.items[i].title),
                         "Fixture queue song %u", i + 1);
            }
        }
        if (state >= 25) {
            scene.home = false;
            scene.section = state <= 27 ? BROWSE_MIX_BUILDER : BROWSE_SAVED_TRACKS;
            scene.builder_advanced_open = state == 27;
            if (scene.builder_advanced_open) {
                scene.main_scroll.offset = 100000.0f;
                scene.main_scroll.target = scene.main_scroll.offset;
            }

            view.rec_preview.loading = state == 26;
            scene.builder_search_due = state == 26 ? 1 : 0;
            scene.add_song_open = state == 28 || state == 29;
            scene.add_song_due = state == 28 ? 1 : 0;
            snprintf(scene.add_song_query, sizeof(scene.add_song_query), "Example");
            view.rec_seed_browser.count = state == 28 ? 6 : 0;
        }

        if (state == 30) {
            scene.section = BROWSE_PLAYLIST_TRACKS;
            scene.panel = PANEL_QUEUE;
            scene.panel_width = PANEL_MAX_WIDTH;
            scene.library_width = 340;
            scene.playlist_editing = true;
            copy_utf8(scene.playlist_rename, sizeof(scene.playlist_rename), "Evening rotation");
            view.list.request.kind = BROWSE_PLAYLIST_TRACKS;
            copy_utf8(view.list.request.id, sizeof(view.list.request.id), "0123456789abcdefghijkl");
            view.list.loaded = true;
        }

        if (state == 32) {
            scene.home = false;
            scene.section = BROWSE_PROFILE_FOLLOWERS;
            view.profile_people = (ProfilePeopleView){.kind = PROFILE_PEOPLE_FOLLOWERS,
                                                      .loaded = true,
                                                      .has_artists = true,
                                                      .has_friends = true,
                                                      .total = 3,
                                                      .filtered_total = 3,
                                                      .rows_count = 3};
            snprintf(view.profile_people.user, sizeof(view.profile_people.user), "user123");

            for (unsigned i = 0; i < 3; ++i) {
                ProfilePerson *person = &view.profile_people.rows[i];
                snprintf(person->user, sizeof(person->user), "person%u", i + 1);
                snprintf(person->name, sizeof(person->name), "Fixture person %u", i + 1);
                snprintf(person->image, sizeof(person->image), "https://i.scdn.co/image/%u", i + 1);
                person->kind = i == 1 ? PROFILE_PERSON_ARTIST : PROFILE_PERSON_PROFILE;
            }
        }

        if (state == 31) {
            scene.add_song_open = true;
            scene.add_song_query[0] = 0;
            scene.hot = HIT_ADD_SONG_ROW_FIRST + 3;
            scene.hover[scene.hot] = 1;
            copy_utf8(scene.add_song_playlist_id, sizeof(scene.add_song_playlist_id),
                      "0123456789abcdefghijkl");
            copy_utf8(scene.add_song_playlist_title, sizeof(scene.add_song_playlist_title),
                      "Evening rotation");
            view.recent_count = 4;
            view.addition_revision = 3;
            const SongAddState states[] = {SONG_ADD_PENDING, SONG_ADD_DONE, SONG_ADD_FAILED};

            for (unsigned i = 0; i < view.recent_count; ++i) {
                CatalogItem *song = &view.recent[i];
                snprintf(song->id, sizeof(song->id), "%022u", i + 1);

                if (i < 3) {
                    PlaylistAddition *addition = &view.additions[i + 1];
                    addition->revision = i + 1;
                    addition->state = states[i];
                    copy_utf8(addition->playlist_id, sizeof(addition->playlist_id),
                              scene.add_song_playlist_id);
                    copy_utf8(addition->track_id, sizeof(addition->track_id), song->id);
                }
            }
        }

        view.loading_intro = state == 21;
        view.authenticated = state != 1 && state != 2;
        scene_layout(&scene, &view, (float)width, (float)height);

        if (scene.login_screen) {
            scene.focus = state == 2 ? HIT_CLIENT_ID : HIT_ACCOUNT;
        }

        if (state == 30) {
            Rect shuffle = scene.hits[HIT_PLAYLIST_SHUFFLE].rect;
            Rect more = scene.hits[HIT_PLAYLIST_MORE].rect;
            Rect save = scene.hits[HIT_PLAYLIST_EDIT].rect;
            Rect filter = scene.hits[HIT_LIST_FILTER].rect;
            Rect album = scene.hits[HIT_SORT_ALBUM].rect;
            CHECK(scene.content.w == CONTENT_MIN_WIDTH);
            CHECK(scene.hits[HIT_PLAYLIST_SHUFFLE].enabled && scene.hits[HIT_LIST_FILTER].enabled);
            CHECK(shuffle.x + shuffle.w <= more.x && more.x + more.w <= save.x && save.x + save.w < filter.x);
            CHECK(filter.w >= 110 && album.x + album.w <= scene.hits[HIT_SORT_DURATION].rect.x);
        }

        if (state == 26) {
            CHECK(!scene.hits[HIT_BUILDER_RESULT_FIRST].enabled);
            CHECK(scene.hits[HIT_BUILDER_RESULT_FIRST].rect.h > 0);
            CHECK(!scene.hits[HIT_BUILDER_GENERATE].enabled);
        }

        if (state == 18) {
            CHECK(scene.hits[HIT_PROFILE_FOLLOWERS].enabled);
            CHECK(scene.hits[HIT_PROFILE_FOLLOWING].enabled);
        }

        if (state == 28) {
            CHECK(!scene.hits[HIT_ADD_SONG_ROW_FIRST].enabled);
            CHECK(scene.hits[HIT_ADD_SONG_ROW_FIRST].rect.h > 0);
            CHECK(!scene.hits[HIT_ADD_SONG_ROW_FIRST + 5].enabled);
        }

        if (state == 32) {
            CHECK(scene.hits[HIT_ROW_FIRST].enabled && scene.hits[HIT_ROW_FIRST + 2].enabled);
            CHECK(scene.hits[HIT_PROFILE_FILTER_ALL].enabled &&
                  scene.hits[HIT_PROFILE_FILTER_ARTISTS].enabled &&
                  scene.hits[HIT_PROFILE_FILTER_FRIENDS].enabled);
            Rect pill = scene.hits[HIT_PROFILE_FILTER_ARTISTS].rect;
            CHECK(scene_hit(&scene, pill.x + pill.w / 2, pill.y + pill.h / 2) == HIT_PROFILE_FILTER_ARTISTS);
            CHECK(!strcmp(view.profile_people.rows[0].name, "Fixture person 1"));
        }

        if (state == 22) {
            scene_activate(&scene, &view, HIT_PROFILE);
            scene_layout(&scene, &view, (float)width, (float)height);
        }

        cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, (int)width, (int)height);
        cairo_t *paint = cairo_create(surface);
        Canvas canvas;
        linux_canvas_begin(&backend, paint, &canvas);
        scene_draw(&scene, &view, &canvas);
        linux_canvas_end(&backend);
        cairo_destroy(paint);
        cairo_surface_flush(surface);
        CHECK(cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS);
        uint32_t *pixels = (uint32_t *)cairo_image_surface_get_data(surface);
        unsigned stride = (unsigned)cairo_image_surface_get_stride(surface) / 4;
        Rect panel = scene.login_screen ? scene.login_panel : scene.content;
        if (scene.intro_screen) {
            CHECK((pixels[0] & 0xffffff) == DARK_BODY);
        } else if (scene.add_song_open) {
            CHECK((pixels[0] & 0xffffff) < DARK_CHROME);
            unsigned x = (unsigned)scene.add_song_panel.x + 20;
            unsigned y = (unsigned)scene.add_song_panel.y + 12;
            CHECK((pixels[y * stride + x] & 0xffffff) == DARK_TILE);
        } else if (scene.login_screen) {
            CHECK((pixels[(unsigned)panel.y * stride + (unsigned)panel.x] & 0xffffff) == DARK_BODY);
            if (state == 2) {
                Rect field = scene.hits[HIT_CLIENT_ID].rect;
                unsigned x = (unsigned)(field.x + field.w / 2);
                CHECK((pixels[(unsigned)field.y * stride + x] & 0xffffff) == DARK_ACCENT);
            }

            check_text_center(pixels, stride, scene.hits[HIT_ACCOUNT].rect, true);
            check_text_center(pixels, stride, (Rect){panel.x + 32, panel.y + 108, panel.w - 64, 40}, false);
        } else {
            CHECK((pixels[0] & 0xffffff) == DARK_CHROME);
            CHECK((pixels[(unsigned)scene.player.y * stride] & 0xffffff) == DARK_BORDER);
            CHECK((pixels[((unsigned)scene.player.y + 1) * stride] & 0xffffff) == DARK_CHROME);

            unsigned edge =
                pixels[(unsigned)scene.side_panel.y * stride + (unsigned)scene.side_panel.x] & 0xffffff;

            if (scene.panel != PANEL_NONE && scene.hover[HIT_PANEL_RESIZE] == 0) {
                CHECK(edge == DARK_BORDER);
            }

            if (scene.panel != PANEL_NONE && scene.hover[HIT_PANEL_RESIZE] == 1) {
                CHECK((edge & 0xff) > (DARK_BORDER & 0xff));
            }
        }

        if (scene.setup_popup) {
            check_text_center(pixels, stride, scene.hits[HIT_SETUP_PASTE].rect, true);
        }

        if (scene.menu.open && scene.menu.count >= 2 && scene.menu.actions[1] == CTX_SETTINGS) {
            Rect row = scene.hits[HIT_CTX_FIRST + 1].rect;
            unsigned icx = (unsigned)(row.x + 19.0f);
            unsigned icy = (unsigned)(row.y + row.h * 0.5f);
            CHECK((pixels[icy * stride + icx] & 0xffffff) == DARK_TILE);
            bool has_top_tooth = false;

            for (unsigned dy = 6; dy <= 8; ++dy) {
                if ((pixels[(icy - dy) * stride + icx] & 0xff) > 0x70) {
                    has_top_tooth = true;
                }
            }

            CHECK(has_top_tooth);
        }

        const char *directory = getenv("NATIVE_RENDER_OUTPUT");

        if (directory) {
            char path[1024];
            static const char *names[] = {
                "native-library-fixture.png",         "native-login-render.png",
                "native-compact-login.png",           "native-home-fixture.png",
                "native-devices-fixture.png",         "native-compact-library-fixture.png",
                "native-setup-fixture.png",           "native-search-fixture.png",
                "native-search-scrolled-fixture.png", "native-home-wide-fixture.png",
                "native-home-compact-fixture.png",    "native-home-bottom-fixture.png",
                "native-now-playing-fixture.png",     "native-friends-panel-fixture.png",
                "native-lyrics-panel-fixture.png",    "native-queue-panel-fixture.png",
                "native-album-detail-fixture.png",    "native-artist-detail-fixture.png",
                "native-profile-detail-fixture.png",  "native-player-like-recent-fixture.png",
                "native-settings-fixture.png",        "native-intro-fixture.png",
                "native-profile-menu-fixture.png",    "native-collapsed-library-fixture.png",
                "native-resized-panels-fixture.png",  "native-mixtape-fixture.png",
                "native-mixtape-loading.png",         "native-mixtape-advanced.png",
                "native-add-song-loading.png",        "native-add-song-empty.png",
                "native-narrow-playlist.png",         "native-add-song-feedback.png"};
            snprintf(path, sizeof(path), "%s/%s", directory, names[state]);
            CHECK(cairo_surface_write_to_png(surface, path) == CAIRO_STATUS_SUCCESS);
        }

        cairo_surface_destroy(surface);
    }

    test_chat_rendering(&backend);
    linux_canvas_destroy(&backend);
    test_linux_rounded_artwork();
    test_navigation_rendering();
    pango_cairo_font_map_set_default(NULL);
    cairo_debug_reset_static_data();
    FcConfigAppFontClear(FcConfigGetCurrent());
    FcFini();
}
#endif

#ifdef _WIN32
static TEST_NOINLINE void test_windows_frame_pixels(void) {
    WindowsBuffer frame = {0};
    WindowsCanvas backend = {0};
    Canvas canvas;
    const uint32_t background = 0x15181c;
    uint32_t pixels[] = {0xff0000, 0x00ff00, 0x0000ff, 0xffff00};
    const Image image = {.width = 2, .height = 2, .pixels = pixels};

    for (int width = 80; width <= 100; width += 20) {
        CHECK(windows_buffer_resize(&frame, NULL, width, 60));
        HBITMAP original = frame.bitmap;
        CHECK(windows_buffer_resize(&frame, NULL, width, 60) && frame.bitmap == original);
        windows_canvas_begin(&backend, &frame, 1.25f, &canvas);
        canvas.box(canvas.context, (Rect){0, 0, 80, 48}, 0, background);
        canvas.clip(canvas.context, (Rect){0, 0, 64, 48}, 0);
        canvas.gradient(canvas.context, (Rect){36, 4, 20, 32}, 5, 0xff0000, 0x0000ff);
        CHECK(windows_canvas_paint_image(&backend, &image, (Rect){4, 4, 32, 32}, 6));
        canvas.unclip(canvas.context);
        GdiFlush();

        CHECK((frame.pixels[5 * width + 5] & 0xffffff) == background);
        CHECK((frame.pixels[12 * width + 12] & 0xffffff) == 0xff0000);
        CHECK((frame.pixels[12 * width + 37] & 0xffffff) == 0x00ff00);
        CHECK((frame.pixels[37 * width + 12] & 0xffffff) == 0x0000ff);
        CHECK((frame.pixels[37 * width + 37] & 0xffffff) == 0xffff00);
        CHECK(GetPixel(frame.dc, 12, 37) == RGB(0, 0, 255));
        CHECK((frame.pixels[10 * width + 55] & 0xff0000) > 0xc00000);
        CHECK((frame.pixels[40 * width + 55] & 0xff) > 0xc0);
    }

    windows_canvas_destroy(&backend);
    windows_buffer_destroy(&frame);
}

static TEST_NOINLINE void test_native_text_compositor(void) {
    WindowsCanvas backends[2] = {0};
    Canvas canvases[2];
    HDC paints[2];
    HBITMAP images[2];
    HGDIOBJ originals[2];
    uint32_t *pixels[2];

    for (unsigned i = 0; i < 2; ++i) {
        unsigned scale = i == 0 ? 2 : 1;
        paints[i] = CreateCompatibleDC(NULL);
        BITMAPINFO info = {0};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = (LONG)(256 * scale);
        info.bmiHeader.biHeight = -(LONG)(128 * scale);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void *data = NULL;
        images[i] = CreateDIBSection(paints[i], &info, DIB_RGB_COLORS, &data, NULL, 0);
        CHECK(paints[i] && images[i] && data);
        pixels[i] = data;
        originals[i] = SelectObject(paints[i], images[i]);
        WindowsBuffer buffer = {
            .dc = paints[i], .pixels = pixels[i], .width = 256 * scale, .height = 128 * scale};
        windows_canvas_begin(&backends[i], &buffer, (float)scale, &canvases[i]);
    }

    windows_canvas_defer_text(&backends[0], &backends[1]);
    canvases[1].box(canvases[1].context, (Rect){0, 0, 256, 128}, 0, 0x552233);
    canvases[0].box(canvases[0].context, (Rect){0, 0, 256, 128}, 0, 0);
    canvases[0].text(canvases[0].context, "Hidden behind modal", (Rect){20, 20, 210, 40}, 14, 0, 0xffffff);
    canvases[0].box(canvases[0].context, (Rect){0, 0, 256, 70}, 0, 0);
    canvases[0].box(canvases[0].context, (Rect){20, 76, 40, 20}, 10, 0xffffff);
    canvases[0].ellipse(canvases[0].context, (Rect){80, 76, 20, 20}, true, 1, 0xffffff);
    canvases[0].text(canvases[0].context, "gypq", (Rect){20, 82, 210, 4}, 14, 0, 0x00ff00);
    GdiFlush();
    CHECK((pixels[1][30 * 256 + 30] & 0xffffff) == 0x552233);
    CHECK(windows_canvas_present(&backends[0], paints[1], 256, 128));
    GdiFlush();
    unsigned visible = 0;
    unsigned partial = 0;

    for (unsigned y = 0; y < 128; ++y) {
        for (unsigned x = 0; x < 256; ++x) {
            if (y < 70) {
                CHECK((pixels[1][y * 256 + x] & 0xffffff) == 0);
            }

            if (y >= 74 && y <= 98 && x >= 18 && x <= 104) {
                uint32_t red = (pixels[1][y * 256 + x] >> 16) & 255;
                if (red > 8 && red < 248) {
                    ++partial;
                }
            }

            if (y > 86 && (pixels[1][y * 256 + x] & 0x00ff00)) {
                ++visible;
            }
        }
    }

    CHECK(visible > 0 && partial > 0);

    HBITMAP frame = backends[0].frame_image;

    for (unsigned i = 0; i < 4; ++i) {
        windows_canvas_defer_text(&backends[0], &backends[1]);
        canvases[0].box(canvases[0].context, (Rect){0, 0, 256, 128}, 0, 0x102030);
        canvases[0].text(canvases[0].context, "Hover repaint", (Rect){20, 20, 210, 30}, 14, 0, 0xffffff);
        GdiFlush();
        CHECK((pixels[1][0] & 0xffffff) == (i ? 0x102030 : 0));
        CHECK(windows_canvas_present(&backends[0], paints[1], 256, 128));
        GdiFlush();
        CHECK((pixels[1][0] & 0xffffff) == 0x102030);
        CHECK(backends[0].frame_image == frame);
        CHECK(backends[0].text_target == NULL);
    }

    windows_canvas_defer_text(&backends[0], &backends[1]);
    canvases[0].text(canvases[0].context, "Discarded frame", (Rect){20, 20, 210, 30}, 14, 0, 0xffffff);
    CHECK(!windows_canvas_present(&backends[0], paints[1], 0, 128));
    CHECK(backends[0].text_target == NULL);
    CHECK(windows_canvas_present(&backends[0], paints[1], 128, 64));
    CHECK(backends[0].frame_width == 128 && backends[0].frame_height == 64);

    for (unsigned i = 0; i < 2; ++i) {
        windows_canvas_destroy(&backends[i]);
        SelectObject(paints[i], originals[i]);
        DeleteObject(images[i]);
        DeleteDC(paints[i]);
    }
}
#endif

static TEST_NOINLINE void test_controller_and_raster(void) {
    UiController controller;
    ui_controller_init(&controller, 1000);
    CHECK(ui_controller_cursor(&controller) == UI_CURSOR_ARROW);
    ui_controller_layout(&controller, 1280, 800);
    CHECK(controller.scene.login_screen);
    CHECK(controller.scene.focus == HIT_CLIENT_ID && ui_controller_is_editing(&controller));
    CHECK(ui_controller_shortcut(&controller, 'l', true) == UI_SHORTCUT_HANDLED);
    CHECK(controller.scene.focus == HIT_CLIENT_ID && ui_controller_is_editing(&controller));
    controller.scene.focus = HIT_ACCOUNT;
    CHECK(!ui_controller_is_editing(&controller));

    controller.scene.hot = HIT_SEARCH;
    CHECK(ui_controller_cursor(&controller) == UI_CURSOR_IBEAM);
    controller.scene.hot = HIT_TOP_HOME;
    CHECK(ui_controller_cursor(&controller) == UI_CURSOR_HAND);

    controller.scene.login_screen = false;
    controller.scene.focus = HIT_NONE;
    CHECK(ui_controller_shortcut(&controller, 'L', true) == UI_SHORTCUT_HANDLED);
    CHECK(controller.scene.focus == HIT_SEARCH && controller.scene.select_all);
    CHECK(ui_controller_is_editing(&controller));
    CHECK(ui_controller_text(&controller, "bach", 4));
    CHECK(!strcmp(controller.scene.query, "bach") && !controller.scene.select_all);
    CHECK(ui_controller_shortcut(&controller, 'a', true) == UI_SHORTCUT_HANDLED);
    CHECK(controller.scene.select_all);
    CHECK(ui_controller_shortcut(&controller, 'v', true) == UI_SHORTCUT_PASTE_SEARCH);
    CHECK(ui_controller_shortcut(&controller, 'u', true) == UI_SHORTCUT_HANDLED);
    CHECK(!controller.scene.query[0]);

    // NOTE: Share and Messages fields must accept typed text like the search box.
    controller.scene.focus = HIT_SHARE_SEARCH;
    CHECK(ui_controller_is_editing(&controller));
    CHECK(ui_controller_text(&controller, "lari", 4));
    CHECK(!strcmp(controller.scene.share_query, "lari"));

    controller.scene.focus = HIT_CHAT_RECIPIENT_SEARCH;
    CHECK(ui_controller_is_editing(&controller));
    CHECK(ui_controller_text(&controller, "al", 2));
    CHECK(!strcmp(controller.scene.chat_recipient_query, "al"));

    controller.scene.focus = HIT_CHAT_INPUT;
    CHECK(ui_controller_is_editing(&controller));
    CHECK(ui_controller_text(&controller, "hi", 2));
    CHECK(!strcmp(controller.scene.chat_draft, "hi"));

    controller.scene.focus = HIT_CLIENT_ID;
    CHECK(!ui_controller_is_editing(&controller));
    controller.scene.focus = HIT_NONE;

    bool cursor_changed = false;
    CHECK(ui_controller_motion(&controller, 0, 0, 1016, &cursor_changed));
    CHECK(cursor_changed && ui_controller_cursor(&controller) == UI_CURSOR_ARROW);
    ui_controller_leave(&controller, 1032);
    CHECK(controller.scene.hot == HIT_NONE);

    uint32_t pixels[64 * 64] = {0};
    RasterSurface surface = {
        .pixels = pixels,
        .width = 64,
        .height = 64,
        .clip = {0, 0, 64, 64},
        .scale = 1.0f,
    };
    canvas_raster_round_rect(&surface, (Rect){8, 8, 32, 32}, 8, 0xffffff, 0xffffff);
    CHECK(pixels[24 * 64 + 24] == 0xffffff);
    CHECK(pixels[8 * 64 + 8] == 0);

    canvas_raster_ellipse(&surface, (Rect){10, 10, 20, 20}, false, 2, DARK_ACCENT);
    CHECK(pixels[10 * 64 + 20] != 0);

    Point tri[3] = {{40, 40}, {56, 40}, {48, 56}};
    canvas_raster_path(&surface, tri, 3, true, true, 1, 0x336699);
    CHECK(pixels[44 * 64 + 48] == 0x336699);

    memset(pixels, 0, sizeof(pixels));
    canvas_raster_round_rect(&surface, (Rect){2.5f, 2.5f, 5, 5}, 0, 0xffffff, 0xffffff);
    CHECK(pixels[2 * 64 + 2] == 0x404040);

    const float scales[] = {1, 1.25f, 1.5f, 2};
    uint32_t clipped[64 * 64];
    uint32_t solid[] = {0xffffff, 0xffffff, 0xffffff, 0xffffff};
    const Image image = {.pixels = solid, .width = 2, .height = 2};
    const RasterRoundClip round = {.rect = {3.25f, 4.25f, 26, 18}, .radius = 8};

    for (unsigned i = 0; i < sizeof(scales) / sizeof(*scales); ++i) {
        memset(pixels, 0, sizeof(pixels));
        memset(clipped, 0, sizeof(clipped));
        surface.scale = scales[i];
        canvas_raster_round_rect(&surface, round.rect, round.radius, 0xffffff, 0xffffff);

        RasterSurface mask = surface;
        mask.pixels = clipped;
        mask.round_clips = &round;
        mask.round_clip_depth = 1;
        canvas_raster_image(&mask, &image, round.rect, round.radius);
        CHECK(!memcmp(pixels, clipped, sizeof(pixels)));

        unsigned partial = 0;

        for (unsigned p = 0; p < 64 * 64; ++p) {
            if (pixels[p] && pixels[p] != 0xffffff) {
                ++partial;
            }
        }

        CHECK(partial >= 20);
    }

    surface.scale = 1;
    memset(pixels, 0, sizeof(pixels));
    const RasterRoundClip left_strip = {.rect = {4, 4, 0.4f, 8}};
    surface.round_clips = &left_strip;
    surface.round_clip_depth = 1;
    canvas_raster_round_rect(&surface, (Rect){4.6f, 4, 8, 8}, 0, 0xffffff, 0xffffff);
    CHECK(pixels[5 * 64 + 4] == 0);
    surface.round_clip_depth = 0;

    uint32_t landscape[] = {0xff0000, 0x00ff00, 0x00ff00, 0x0000ff, 0xff0000, 0x00ff00, 0x00ff00, 0x0000ff};
    const Image wide = {.pixels = landscape, .width = 4, .height = 2};
    canvas_raster_image(&surface, &wide, (Rect){12, 12, 2, 2}, 0);
    CHECK(pixels[12 * 64 + 12] == 0x00ff00 && pixels[13 * 64 + 13] == 0x00ff00);

    canvas_raster_ellipse(&surface, (Rect){20, 20, 22, 12}, true, 0, 0xffffff);
    CHECK(pixels[26 * 64 + 31] == 0xffffff && pixels[20 * 64 + 20] == 0);
    uint32_t edge = pixels[20 * 64 + 25];
    CHECK(edge > 0 && edge < 0xffffff && edge == pixels[20 * 64 + 36]);
    ui_controller_destroy(&controller);
    app_reset_session();
}

static TEST_NOINLINE void test_loading_placeholders(void) {
    const BrowseKind kinds[] = {BROWSE_SAVED_TRACKS,  BROWSE_SAVED_ALBUMS,      BROWSE_ALBUM_TRACKS,
                                BROWSE_ARTIST_ALBUMS, BROWSE_PROFILE_PLAYLISTS, BROWSE_SEARCH};

    for (unsigned i = 0; i < sizeof(kinds) / sizeof(*kinds); ++i) {
        Scene scene;
        scene_init(&scene);
        scene.home = false;
        scene.section = kinds[i];
        View view = {.authenticated = true, .list = {.loading = true, .selected = -1}};
        view.list.request.kind = kinds[i];
        scene_layout(&scene, &view, 1280, 800);
        Hit row = scene.hits[HIT_ROW_FIRST];
        CHECK(row.rect.w > 0 && !row.enabled);
        CHECK(scene_hit(&scene, row.rect.x + 1, row.rect.y + 1) != HIT_ROW_FIRST);
        CHECK(!scene.animating);

        view.list.loading = false;
        view.list.loaded = true;
        scene_layout(&scene, &view, 1280, 800);
        CHECK(scene.hits[HIT_ROW_FIRST].rect.w == 0);

        if (kinds[i] == BROWSE_SAVED_ALBUMS) {
            view.list.count = 1;
            view.list.more = true;
            view.list.loading = true;
            scene_layout(&scene, &view, 1280, 800);
            CHECK(scene.hits[HIT_ROW_FIRST].enabled);
            CHECK(scene.hits[HIT_ROW_FIRST + 1].rect.w > 0 && !scene.hits[HIT_ROW_FIRST + 1].enabled);
        }
    }
}

static TEST_NOINLINE void test_play_pause_burst(void) {
    Worker *worker = &app_state.workers[LANE_PLAYER];
    platform_lock();
    worker->running = true;
    app_state.view.authenticated = true;
    app_state.view.playback = (Playback){.has_device = true, .device_id = "fixture"};
    platform_unlock();

    View *snapshot = malloc(sizeof(*snapshot));
    CHECK(snapshot != NULL);

    for (unsigned i = 0; i < 40; ++i) {
        app_action(ACTION_TOGGLE_PLAYBACK);
        app_snapshot_into(snapshot);
        CHECK(snapshot->playback.playing == (i % 2 == 0));
    }

    free(snapshot);

    CHECK(worker->count == 1 && worker->jobs[worker->head].action == ACTION_PAUSE);
    CHECK(app_submit((Job){.action = ACTION_NEXT}));
    app_action(ACTION_TOGGLE_PLAYBACK);
    CHECK(worker->count == 3);
    CHECK(worker->jobs[(worker->head + 1) % LANE_CAPACITY].action == ACTION_NEXT);
    CHECK(worker->jobs[(worker->head + 2) % LANE_CAPACITY].action == ACTION_PLAY);

    platform_lock();
    worker->running = false;
    worker->count = 0;
    platform_unlock();
    app_reset_session();
}

static TEST_NOINLINE void test_space_toggles_playback(void) {
    Worker *worker = &app_state.workers[LANE_PLAYER];
    platform_lock();
    worker->running = true;
    app_state.view.authenticated = true;
    app_state.view.playback = (Playback){.has_device = true, .device_id = "fixture"};
    platform_unlock();

    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    scene_layout(&scene, &view, 1280, 800);

    scene.focus = HIT_TOP_HOME;
    CHECK(scene_key(&scene, &view, KEY_SPACE, false));
    CHECK(worker->count == 1 && worker->jobs[worker->head].action == ACTION_PLAY);
    CHECK(scene.home && scene.focus == HIT_TOP_HOME);

    scene.focus = HIT_LIST_FILTER;
    CHECK(scene_key(&scene, &view, KEY_SPACE, false) && worker->count == 1);
    scene.focus = HIT_SEARCH;
    CHECK(scene_key(&scene, &view, KEY_SPACE, false) && worker->count == 1);

    scene.focus = HIT_NONE;
    scene.menu.open = true;
    CHECK(!scene_key(&scene, &view, KEY_SPACE, false) && worker->count == 1);

    platform_lock();
    worker->running = false;
    worker->count = 0;
    platform_unlock();
    app_reset_session();
}

static TEST_NOINLINE void test_sidebar_resize_and_collapse(void) {
    Scene scene;
    scene_init(&scene);
    View view = {.authenticated = true};
    view.playlists.count = 3;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.sidebar.w == 223 && !scene.library_collapsed);

    Rect edge = scene.hits[HIT_LIBRARY_RESIZE].rect;
    CHECK(edge.x == scene.sidebar.w && edge.y == scene.header.h);
    CHECK(scene_hit(&scene, edge.x + 2, 400) == HIT_LIBRARY_RESIZE);
    CHECK(scene_hit(&scene, edge.x + 2, 20) != HIT_LIBRARY_RESIZE);

    UiController controller;
    ui_controller_init(&controller, 0);
    controller.scene.hot = HIT_LIBRARY_RESIZE;
    CHECK(ui_controller_cursor(&controller) == UI_CURSOR_RESIZE);
    ui_controller_destroy(&controller);

    scene_press(&scene, &view, edge.x + 2, 400, 100);
    CHECK(scene.dragging == HIT_LIBRARY_RESIZE);
    scene_pointer_motion(&scene, 302, 400);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.sidebar.w == 300 && scene.content.x == 300);
    scene_pointer_motion(&scene, 1000, 400);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.sidebar.w == scene_library_max(1280));
    scene_pointer_motion(&scene, 302, 400);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.sidebar.w == 300);
    scene_release(&scene, &view, 302, 400);
    CHECK(scene.dragging == HIT_NONE && app_snapshot().settings.library_width == 300);

    edge = scene.hits[HIT_LIBRARY_RESIZE].rect;
    scene_press(&scene, &view, edge.x + 2, 400, 200);
    scene_pointer_motion(&scene, 100, 400);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.library_collapsed && scene.sidebar.w == LIBRARY_COLLAPSED_WIDTH);
    scene_release(&scene, &view, 100, 400);
    CHECK(app_snapshot().settings.library_collapsed);
    CHECK(!scene.hits[HIT_PLAYLISTS].enabled && !scene.hits[HIT_REFRESH].enabled);
    CHECK(scene.hits[HIT_TRACKS].enabled && scene.hits[HIT_LIBRARY_FIRST].enabled);
    CHECK(scene.hits[HIT_LIBRARY_FIRST].rect.x + scene.hits[HIT_LIBRARY_FIRST].rect.w <= scene.sidebar.w);

    Rect toggle = scene.hits[HIT_LIBRARY_COLLAPSE].rect;
    scene_press(&scene, &view, toggle.x + 4, toggle.y + 4, 400);
    scene_release(&scene, &view, toggle.x + 4, toggle.y + 4);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(!scene.library_collapsed && scene.sidebar.w == 300);

    scene_activate(&scene, &view, HIT_QUEUE);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.panel == PANEL_QUEUE && scene.side_panel.w == 320);
    Rect panel_edge = scene.hits[HIT_PANEL_RESIZE].rect;
    CHECK(scene_hit(&scene, scene.side_panel.x + 2, 400) == HIT_PANEL_RESIZE);
    scene_press(&scene, &view, scene.side_panel.x + 2, 400, 500);
    CHECK(scene.dragging == HIT_PANEL_RESIZE);
    scene_pointer_motion(&scene, scene.side_panel.x - 78, 400);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.side_panel.w == 400 && scene.content.x + scene.content.w == scene.side_panel.x);
    scene_pointer_motion(&scene, 0, 400);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.content.w >= CONTENT_MIN_WIDTH && scene.side_panel.w <= PANEL_MAX_WIDTH);
    scene_pointer_motion(&scene, 1270, 400);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.side_panel.w == PANEL_MIN_WIDTH);
    scene_release(&scene, &view, 1270, 400);
    CHECK(app_snapshot().settings.panel_width == PANEL_MIN_WIDTH);
    CHECK(panel_edge.h == scene.side_panel.h);

    scene_activate(&scene, &view, HIT_PANEL_CLOSE);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.panel == PANEL_NONE && !scene.hits[HIT_PANEL_RESIZE].enabled);

    Scene restored;
    scene_init(&restored);
    View saved = app_snapshot();
    saved.authenticated = true;
    scene_layout(&restored, &saved, 1280, 800);
    CHECK(restored.sidebar.w == 300 && restored.panel_width == PANEL_MIN_WIDTH);
    app_set_layout(0, false, 0);
}

static TEST_NOINLINE void test_recent_search_popup(void) {
    Scene scene;
    scene_init(&scene);
    View view = {.authenticated = true, .search_history_count = SEARCH_HISTORY_LIMIT};
    scene_layout(&scene, &view, 1280, 800);
    float x = scene.search.x + 10;
    float y = scene.search.y + 8;
    scene_press(&scene, &view, x, y, 100);
    scene_release(&scene, &view, x, y);
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.search_history_open);
    CHECK(scene.search_history_panel.x == scene.search.x && scene.search_history_panel.w == scene.search.w);
    CHECK(scene.search_history_scroll.extent == 5 * HISTORY_ROW_HEIGHT);
    CHECK(scene.hits[HIT_HISTORY_FIRST + 4].enabled);
    CHECK(!scene.hits[HIT_HISTORY_FIRST + 5].enabled);

    Rect remove = scene.hits[HIT_HISTORY_REMOVE_FIRST].rect;
    CHECK(scene_hit(&scene, remove.x + 2, remove.y + 2) == HIT_HISTORY_REMOVE_FIRST);
    scene.over_search_history = true;
    scene_wheel(&scene, &view, .5f, 2, false);
    CHECK(scene.search_history_scroll.target == 0);
    CHECK(scene.main_scroll.target == 0);
    scene_press(&scene, &view, 10, 480, 120);
    CHECK(!scene.search_history_open);

    view.search_history_count = 0;
    scene.search_history_open = true;
    scene_layout(&scene, &view, 960, 640);
    CHECK(scene.search_history_panel.x == scene.search.x && scene.search_history_panel.w == scene.search.w);

    scene.home = false;
    Worker *worker = &app_state.workers[LANE_CONTENT];
    wait_for_worker(worker);
    platform_lock();
    CHECK(!worker->running && worker->count == 0);
    worker->running = true;
    platform_unlock();
    Rect top_home = scene.hits[HIT_TOP_HOME].rect;
    scene_press(&scene, &view, top_home.x + top_home.w * 0.5f, top_home.y + top_home.h * 0.5f, 140);
    scene_release(&scene, &view, top_home.x + top_home.w * 0.5f, top_home.y + top_home.h * 0.5f);
    CHECK(!scene.search_history_open && scene.home);
    CHECK(worker->count == 1 && worker->jobs[worker->head].action == ACTION_HOME);
    platform_lock();
    worker->running = false;
    worker->count = 0;
    platform_unlock();
    app_reset_session();
}

static TEST_NOINLINE void test_view_zoom(void) {
    // The view scale is the display scale times the zoom, independent of window size.
    CHECK(scene_view_scale(1920, 1200, 1.0f, 100) == 1.0f);
    CHECK(scene_view_scale(960, 640, 1.0f, 100) == 1.0f);
    CHECK(scene_view_scale(2560, 1600, 1.5f, 100) == 1.5f);
    CHECK(scene_view_scale(2560, 1600, 1.0f, 150) == 1.5f);
    CHECK(scene_view_scale(2560, 1600, 1.25f, 50) == 0.625f);

    // Zooming in stops at the minimum logical viewport, but never below the display scale.
    CHECK(scene_view_scale(1440, 1400, 1.0f, 300) == 1440 / SCENE_MIN_VIEW_WIDTH);
    CHECK(scene_view_scale(700, 500, 1.0f, 200) == 1.0f);
    CHECK(scene_view_scale(700, 500, 1.5f, 200) == 1.5f);

    // Unknown zoom or display values fall back to the defaults.
    CHECK(scene_view_scale(1920, 1200, 0.0f, 100) == 1.0f);
    CHECK(scene_view_scale(1920, 1200, 1.0f, 0) == 1.0f);
    CHECK(scene_view_scale(1920, 1200, 1.0f, 999) == 1.0f);

    CHECK(scene_zoom_step(100, 1) == 110 && scene_zoom_step(100, -1) == 90);
    CHECK(scene_zoom_step(150, 1) == 175 && scene_zoom_step(175, -1) == 150);
    CHECK(scene_zoom_step(300, 1) == 300 && scene_zoom_step(50, -1) == 50);
    CHECK(scene_zoom_step(250, 0) == 100);
    CHECK(scene_zoom_step(140, 1) == 150 && scene_zoom_step(140, -1) == 125);

    platform_lock();
    AppSettings saved = app_state.view.settings;
    platform_unlock();

    UiController controller = {0};
    ui_controller_init(&controller, 0);
    CHECK(ui_controller_zoom_percent(&controller) == 100);
    CHECK(!ui_controller_zoom(&controller, 0));
    CHECK(ui_controller_zoom(&controller, 1) && ui_controller_zoom(&controller, 1));
    CHECK(ui_controller_zoom_percent(&controller) == 125);
    CHECK(app_zoom_percent() == 125 && app_snapshot().settings.zoom_percent == 125);

    char path[PLATFORM_PATH_CAPACITY];
    char text[4096];
    CHECK(app_data_file_path("settings.json", path));
    CHECK(platform_read_file(path, text, sizeof(text)) && strstr(text, "\"zoom_percent\":125"));

    // The persisted zoom survives a reload; out-of-range values keep the default.
    app_load_settings();
    CHECK(app_zoom_percent() == 125);
    CHECK(platform_write_file(path, "{\"zoom_percent\":900}"));
    app_load_settings();
    CHECK(app_zoom_percent() == 100);
    CHECK(platform_write_file(path, "{\"search_radio\":false}"));
    app_load_settings();
    CHECK(app_zoom_percent() == 100 && !app_snapshot().settings.search_radio);

    app_set_zoom_percent(175);
    ui_controller_init(&controller, 0);
    CHECK(ui_controller_zoom_percent(&controller) == 175);
    CHECK(ui_controller_zoom(&controller, -1) && ui_controller_zoom_percent(&controller) == 150);
    CHECK(ui_controller_zoom(&controller, 0) && ui_controller_zoom_percent(&controller) == 100);
    ui_controller_destroy(&controller);

    // Later tests depend on the layout settings from earlier ones.
    platform_lock();
    app_state.view.settings = saved;
    app_save_settings_locked();
    platform_unlock();
}

static TEST_NOINLINE void test_wheel_settings(void) {
    Scene scene;
    scene_init(&scene);
    View view = {0};
    scene.home = true;
    scene.last_ms = 100;
    scroll_layout(&scene.main_scroll, 2400, 600);

    scene_wheel(&scene, &view, .25f, 2, false);
    CHECK(scene.main_scroll.target == 16);
    scene_wheel(&scene, &view, .75f, 2, false);
    CHECK(scene.main_scroll.target == 64);
    scene_wheel(&scene, &view, 1, 0, false);
    CHECK(scene.main_scroll.target == 64);
    scene_wheel(&scene, &view, 2, 0, true);
    CHECK(scene.main_scroll.target == 1264);

    // Settings has its own rows even when no Spotify list has loaded.
    scene_init(&scene);
    view.authenticated = true;
    scene.home = false;
    scene.section = BROWSE_SETTINGS;
    scene_layout(&scene, &view, 960, 540);
    CHECK(scene.main_scroll.extent > scene.main_scroll.viewport);
    Rect toggle = scene.hits[HIT_SETTING_SEARCH_RADIO].rect;
    scene_pointer_motion(&scene, toggle.x + 5, toggle.y + 5);
    scene.last_ms = 100;

    scene_wheel(&scene, &view, 1, 1, false);
    CHECK(scene.main_scroll.active && scene.main_scroll.target > 0);
    scene_tick(&scene, 250);
    scene_layout(&scene, &view, 960, 540);
    CHECK(scene.hits[HIT_SETTING_SEARCH_RADIO].rect.y < toggle.y);

    scene_wheel(&scene, &view, -1, 0, true);
    scene_tick(&scene, 400);
    scene_layout(&scene, &view, 960, 540);
    CHECK(scene.main_scroll.offset == 0);
    CHECK(scene_hit(&scene, toggle.x + 5, toggle.y + 5) == HIT_SETTING_SEARCH_RADIO);
}

static TEST_NOINLINE void test_artist_likes(void) {
    CatalogItem artist = {.kind = ITEM_ARTIST, .id = "0000000000000000000001", .title = "Artist"};
    CatalogItem likes[] = {
        {.kind = ITEM_TRACK, .id = "0000000000000000000011", .artist_id = "0000000000000000000001"},
        {.kind = ITEM_TRACK, .id = "0000000000000000000012", .guest_artist_ids = {"0000000000000000000001"}},
        {.kind = ITEM_TRACK, .id = "0000000000000000000013", .artist_id = "0000000000000000000002"},
    };
    platform_lock();
    app_state.view.authenticated = true;
    app_state.likes = likes;
    app_state.likes_count = 3;
    Worker *worker = &app_state.workers[LANE_CONTENT];
    worker->running = true;
    app_state.view.artist_likes_failed = true;
    app_state.view.list.request = (BrowseRequest){.kind = BROWSE_ARTIST_ALBUMS};
    copy_utf8(app_state.view.list.request.id, sizeof(app_state.view.list.request.id), artist.id);
    copy_utf8(app_state.view.list.request.title, sizeof(app_state.view.list.request.title), artist.title);
    platform_unlock();

    Scene scene;
    scene_init(&scene);
    scene.session_revision = app_state.view.session_revision;
    scene.home = false;
    scene.section = BROWSE_ARTIST_ALBUMS;
    View view = app_snapshot();
    scene_layout(&scene, &view, 1280, 800);
    Rect hit = scene.hits[HIT_ARTIST_LIKES].rect;
    CHECK(scene_hit(&scene, hit.x + 2, hit.y + 2) == HIT_ARTIST_LIKES);
    scene_activate(&scene, &view, HIT_ARTIST_LIKES);
    view = app_snapshot();
    CHECK(view.list.request.kind == BROWSE_ARTIST_LIKES);
    CHECK(view.list.count == 2 && view.artist_liked_count == 2);
    CHECK(!view.artist_likes_ready && !view.artist_likes_failed);
    CHECK(list_row(&view.list, 0)->liked && list_row(&view.list, 1)->liked);
    CHECK(!strcmp(list_row(&view.list, 1)->id, likes[1].id));
    CHECK(worker->count == 1 && worker->jobs[worker->head].action == ACTION_LIKES);

    platform_lock();
    app_state.likes = NULL;
    worker->running = false;
    worker->count = 0;
    platform_unlock();
    app_reset_session();
}

static TEST_NOINLINE void test_playlist_add_feedback(void) {
    Worker *worker = &app_state.workers[LANE_CONTENT];
    const CatalogItem song = {.kind = ITEM_TRACK, .id = "0000000000000000000011", .title = "Twilight"};

    platform_lock();
    worker->running = true;
    app_state.view.authenticated = true;
    app_state.view.recent_count = 1;
    app_state.view.recent[0] = song;
    platform_unlock();

    UiController controller;
    ui_controller_init(&controller, 0);
    ui_controller_layout(&controller, 1280, 800);
    Scene *scene = &controller.scene;
    scene->home = false;
    scene->section = BROWSE_PLAYLIST_TRACKS;
    scene->add_song_open = true;
    copy_utf8(scene->add_song_playlist_id, sizeof(scene->add_song_playlist_id), "0123456789abcdefghijkl");
    ui_controller_layout(&controller, 1280, 800);

    HitId row = HIT_ADD_SONG_ROW_FIRST;
    Rect rect = scene->hits[row].rect;
    CHECK(scene->hits[row].enabled);
    scene->focus = HIT_ADD_SONG_SEARCH;
    CHECK(scene_key(scene, controller.snapshot, KEY_TAB, false));
    CHECK(scene->keyboard_focus && scene->focus == row);
    CHECK(scene_key(scene, controller.snapshot, KEY_TAB, false));
    CHECK(scene->focus == HIT_ADD_SONG_CLOSE);
    CHECK(scene_key(scene, controller.snapshot, KEY_TAB, true));
    CHECK(scene->focus == row);

    ui_controller_motion(&controller, rect.x + 20, rect.y + 20, 10, NULL);
    CHECK(!scene->keyboard_focus && scene->hot == row);
    unsigned before = worker->count;
    scene_activate(scene, controller.snapshot, row);
    CHECK(!app_playlist_add_track(scene->add_song_playlist_id, song.id));
    CHECK(worker->count == before + 1);

    Job first = worker->jobs[(worker->head + before) % LANE_CAPACITY];
    ui_controller_layout(&controller, 1280, 800);
    CHECK(scene->add_song_states[0] == SONG_ADD_PENDING);
    CHECK(!scene->hits[row].enabled && scene->hot != row);

    app_finish_playlist_add(&first, "Write failed");
    ui_controller_layout(&controller, 1280, 800);
    CHECK(scene->add_song_states[0] == SONG_ADD_FAILED);
    CHECK(scene->hits[row].enabled && scene->hot == row);

    scene_activate(scene, controller.snapshot, row);
    CHECK(worker->count == before + 2);
    Job retry = worker->jobs[(worker->head + before + 1) % LANE_CAPACITY];
    app_finish_playlist_add(&retry, NULL);
    app_finish_playlist_add(&first, "Stale response");
    ui_controller_layout(&controller, 1280, 800);
    CHECK(scene->add_song_states[0] == SONG_ADD_DONE);
    CHECK(!scene->hits[row].enabled);
    CHECK(!strcmp(controller.snapshot->status, "Added song to playlist."));
    ui_controller_destroy(&controller);

    platform_lock();
    worker->running = false;
    worker->count = 0;
    platform_unlock();
    app_reset_session();
}

static TEST_NOINLINE void test_optimistic_likes(void) {
    const CatalogItem song = {.kind = ITEM_TRACK, .id = "0000000000000000000011"};
    Worker *worker = &app_state.workers[LANE_CONTENT];
    platform_lock();
    worker->running = true;
    app_state.view.authenticated = true;
    app_state.view.queue.count = 1;
    app_state.view.queue.items[0] = song;
    snprintf(app_state.view.playback.uri, sizeof(app_state.view.playback.uri), "spotify:track:%s", song.id);
    platform_unlock();

    CHECK(app_toggle_song_like(&song));
    View *view = malloc(sizeof(*view));
    CHECK(view != NULL);
    app_snapshot_into(view);
    CHECK(view->playback_liked && view->queue.items[0].liked);
    Job first = worker->jobs[worker->head];
    CHECK(first.value == 1);
    CHECK(app_toggle_song_like(&song));
    app_snapshot_into(view);
    CHECK(!view->playback_liked);
    Job second = worker->jobs[(worker->head + 1) % LANE_CAPACITY];
    CHECK(second.value == 0);

    app_finish_song_like(&first, "Write failed");
    app_snapshot_into(view);
    CHECK(!view->playback_liked);
    app_finish_song_like(&second, "Write failed");
    app_snapshot_into(view);
    CHECK(!view->queue.items[0].liked);
    CHECK(app_toggle_song_like(&song));
    app_snapshot_into(view);
    CHECK(view->playback_liked);
    app_finish_song_like(&worker->jobs[(worker->head + 2) % LANE_CAPACITY], "Write failed");
    app_snapshot_into(view);
    CHECK(!view->playback_liked);
    CHECK(!strcmp(view->status, "Write failed"));
    free(view);

    platform_lock();
    worker->running = false;
    worker->count = 0;
    platform_unlock();
    app_reset_session();
}

static TEST_NOINLINE void test_lyrics_parser(void) {
    Playback track = {
        .uri = "spotify:track:fixture", .title = "Song", .artist = "Artist", .duration_ms = 30000};
    Lyrics lyrics = {0};
    const char *exact = "{\"syncedLyrics\":\"[ar:Artist]\\n[00:08.123][00:02.5]  Héllo\\r\\n"
                        "[00:04.00] \\n[00:42.00] Too late\\n[offset:100]\",\"plainLyrics\":\"Fallback\"}";
    CHECK(lyrics_parse(exact, strlen(exact), &track, false, &lyrics));
    CHECK(lyrics_match(&lyrics, &track) && lyrics.state == LYRICS_SYNCED && lyrics.count == 3);
    CHECK(lyrics.lines[0].time_ms == 2400 && lyrics.lines[2].time_ms == 8023);
    CHECK(!strcmp(lyrics.text + lyrics.lines[0].text, "Héllo"));
    CHECK(lyrics_active_line(&lyrics, 2399) == -1 && lyrics_active_line(&lyrics, 2400) == 0);
    CHECK(lyrics_active_line(&lyrics, 4000) == 1 && lyrics.text[lyrics.lines[1].text] == 0);
    CHECK(lyrics_active_line(&lyrics, 8023) == 2);

    const char *plain = "{\"syncedLyrics\":\"[bad] unparseable\",\"plainLyrics\":\"Line one\\n\\nLine two\"}";
    CHECK(lyrics_parse(plain, strlen(plain), &track, false, &lyrics));
    CHECK(lyrics.state == LYRICS_PLAIN && lyrics.count == 3 && lyrics_active_line(&lyrics, 2000) == -1);

    const char *search = "[{\"trackName\":\"Song\",\"artistName\":\"Artist\",\"duration\":38,"
                         "\"syncedLyrics\":\"[00:02.00] Wrong version\"},"
                         "{\"trackName\":\"song\",\"artistName\":\"ARTIST\",\"duration\":30.5,"
                         "\"syncedLyrics\":\"[00:03.25] Matching version\"}]";
    CHECK(lyrics_parse(search, strlen(search), &track, true, &lyrics));
    CHECK(lyrics.state == LYRICS_SYNCED && lyrics.count == 1 && lyrics.lines[0].time_ms == 3250);

    const char *word_yaml =
        "{\"hasWordSync\":true,\"syncedLyrics\":\"[00:01.00] Fallback\","
        "\"lyricsfile\":\"version: \\\"1.0\\\"\\nlines:\\n"
        "- text: \\\"I'm enough\\\"\\n  start_ms: 1000\\n  end_ms: 2600\\n  voice: v1\\n  words:\\n"
        "  - text: 'I''m '\\n    start_ms: 1000\\n    end_ms: 1400\\n"
        "  - text: e\\n    start_ms: 1400\\n    end_ms: 1800\\n"
        "  - text: \\\"nough \\\"\\n    start_ms: 1800\\n    end_ms: 2600\\n"
        "- text: \\\"Echo\\\"\\n  start_ms: 7000\\n  end_ms: 8200\\n  background: true\\n  voice: v2\\n"
        "  words:\\n  - text: Echo\\n    start_ms: 7000\\n\"}";
    Lyrics *word_lyrics = calloc(1, sizeof(*word_lyrics));
    CHECK(word_lyrics != NULL);
    CHECK(lyrics_parse(word_yaml, strlen(word_yaml), &track, false, word_lyrics));
    CHECK(word_lyrics->state == LYRICS_SYNCED && word_lyrics->word_synced && word_lyrics->count == 2);
    CHECK(!strcmp(word_lyrics->text + word_lyrics->lines[0].text, "I'm enough"));
    CHECK(word_lyrics->lines[0].word_count == 3 && word_lyrics->lines[0].end_ms == 2600);
    CHECK(word_lyrics->words[1].offset == 4 && word_lyrics->words[1].length == 1);
    CHECK(word_lyrics->words[2].offset == 5 && word_lyrics->words[2].length == 5);
    CHECK(lyrics_word_progress(&word_lyrics->words[1], 1400) == 0.0f);
    CHECK(lyrics_word_progress(&word_lyrics->words[1], 1600) > 0.49f &&
          lyrics_word_progress(&word_lyrics->words[1], 1600) < 0.51f);
    CHECK(lyrics_word_progress(&word_lyrics->words[1], 1800) == 1.0f);
    CHECK((word_lyrics->lines[1].flags & LYRIC_LINE_BACKGROUND) != 0);
    CHECK((word_lyrics->lines[1].flags & LYRIC_LINE_OPPOSITE) != 0);
    CHECK(word_lyrics->words[word_lyrics->lines[1].word_start].end_ms == 8200);

    const char *elrc = "{\"syncedLyrics\":\"[00:02.00]<00:02.00>Hello <00:02.50>world\\n\"}";
    memset(word_lyrics, 0, sizeof(*word_lyrics));
    CHECK(lyrics_parse(elrc, strlen(elrc), &track, false, word_lyrics));
    CHECK(word_lyrics->state == LYRICS_SYNCED && word_lyrics->word_synced && word_lyrics->count == 1);
    CHECK(!strcmp(word_lyrics->text + word_lyrics->lines[0].text, "Hello world"));
    CHECK(word_lyrics->lines[0].word_count == 2);
    CHECK(word_lyrics->words[0].start_ms == 2000 && word_lyrics->words[0].end_ms == 2500);

    const char *upgrade_search = "[{\"trackName\":\"Song\",\"artistName\":\"Artist\",\"duration\":30.0,"
                                 "\"syncedLyrics\":\"[00:01.00] Line only\"},"
                                 "{\"trackName\":\"Song\",\"artistName\":\"Artist\",\"duration\":30.0,"
                                 "\"hasWordSync\":true,\"lyricsfile\":\"version: '1.0'\\nlines:\\n"
                                 "- text: Upgraded\\n  start_ms: 1000\\n  end_ms: 2000\\n  words:\\n"
                                 "  - text: Upgraded\\n    start_ms: 1000\\n    end_ms: 2000\\n\"}]";
    memset(word_lyrics, 0, sizeof(*word_lyrics));
    word_lyrics->state = LYRICS_SYNCED;
    word_lyrics->word_synced = false;
    CHECK(lyrics_parse(upgrade_search, strlen(upgrade_search), &track, true, word_lyrics));
    CHECK(word_lyrics->word_synced && !strcmp(word_lyrics->text + word_lyrics->lines[0].text, "Upgraded"));
    free(word_lyrics);
}

static TEST_NOINLINE void test_lyrics_scene(Canvas *canvas) {
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    view.authenticated = true;
    CHECK(playback_parse(PLAYER_FIXTURE, &view.playback));
    copy_utf8(view.playback.uri, sizeof(view.playback.uri), "spotify:track:0123456789abcdefghijkl");
    copy_utf8(view.playback.artist, sizeof(view.playback.artist), "Björk");
    view.playback.playing = false;
    view.playback.position_ms = 4000;
    const char *json = "{\"syncedLyrics\":\"[00:01.00] A lyric line long enough to wrap in the sidebar"
                       "\\n[00:04.00] Second line\\n[00:06.47] Third line\"}";
    CHECK(lyrics_parse(json, strlen(json), &view.playback, false, &view.lyrics));
    scene_layout(&scene, &view, 1280, 800);
    scene_activate(&scene, &view, HIT_LYRICS);
    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, canvas);
    CHECK(scene.panel == PANEL_LYRICS && scene.lyric_active == 1);
    CHECK(scene.lyric_y[1] - scene.lyric_y[0] > scene.lyric_y[2] - scene.lyric_y[1]);

    Worker *worker = &app_state.workers[LANE_PLAYER];
    platform_lock();
    worker->running = true;
    app_state.view.authenticated = true;
    app_state.view.playback = view.playback;
    platform_unlock();
    Rect line = scene.hits[HIT_LYRIC_FIRST + 2].rect;
    CHECK(scene_hit(&scene, line.x + 1, line.y + 1) == HIT_LYRIC_FIRST + 2);
    scene_press(&scene, &view, line.x + 1, line.y + 1, platform_milliseconds());
    scene_release(&scene, &view, line.x + 1, line.y + 1);
    CHECK(worker->count == 1 && worker->jobs[worker->head].action == ACTION_SEEK);
    {
        View *snapshot = malloc(sizeof(*snapshot));
        CHECK(snapshot != NULL);
        app_snapshot_into(snapshot);
        CHECK(worker->jobs[worker->head].value == 6470 && snapshot->playback.position_ms == 6470);
        view.playback.position_ms = snapshot->playback.position_ms;
        free(snapshot);
    }
    scene_activate(&scene, &view, HIT_LYRICS_FULLSCREEN);
    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, canvas);
    CHECK(scene.lyrics_fullscreen && scene.side_panel.w == 1280 && scene.lyric_active == 2);
    CHECK(!scene.hits[HIT_SEARCH].enabled && scene.hits[HIT_PLAY].enabled);
    CHECK(scene_key(&scene, &view, KEY_ESCAPE, false));
    CHECK(!scene.lyrics_fullscreen && scene.panel == PANEL_LYRICS);

    json = "{\"plainLyrics\":\"Text only\"}";
    CHECK(lyrics_parse(json, strlen(json), &view.playback, false, &view.lyrics));
    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, canvas);
    CHECK(scene.lyric_active == -1 && !scene.hits[HIT_LYRIC_FIRST].enabled);

    /* Word-synced lyrics render line by line: no continuous animation once the line transition settles. */
    const char *word_json = "{\"hasWordSync\":true,\"lyricsfile\":\"version: '1.0'\\nlines:\\n"
                            "- text: 'First word '\\n  start_ms: 4000\\n  end_ms: 6000\\n  words:\\n"
                            "  - text: 'First '\\n    start_ms: 4000\\n    end_ms: 5000\\n"
                            "  - text: 'word '\\n    start_ms: 5000\\n    end_ms: 6000\\n"
                            "- text: 'After break'\\n  start_ms: 12000\\n  end_ms: 14000\\n\"}";
    CHECK(lyrics_parse(word_json, strlen(word_json), &view.playback, false, &view.lyrics));
    view.playback.playing = true;
    view.playback.position_ms = 4500;
    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, canvas);
    CHECK(scene.lyric_active == 0);

    scene.lyric_transition_ms = 0;
    scene.panel_scroll.active = false;
    scene.lyric_animating = false;
    view.playback.position_ms = 4600;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(!scene.lyric_animating);

    /* Interlude dots render cleanly during a long gap (>= 3200ms). */
    view.playback.position_ms = 8000;
    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, canvas);
    CHECK(scene.lyric_animating);

    /* Pausing stops lyrics animation after scroll/transition settle. */
    view.playback.playing = false;
    scene.lyric_transition_ms = 0;
    scene.panel_scroll.active = false;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(!scene.lyric_animating);

    /* Fullscreen player bar auto-hide setting (issue #1627). */
    UiController ctrl;
    ui_controller_init(&ctrl, 1000);
    app_set_lyrics_hide_player_bar(false);
    platform_lock();
    app_state.view.authenticated = true;
    app_state.view.playback = view.playback;
    app_state.view.lyrics = view.lyrics;
    platform_unlock();
    ui_controller_layout(&ctrl, 1280, 800);
    scene_activate(&ctrl.scene, ctrl.snapshot, HIT_LYRICS);
    CHECK(ctrl.scene.panel == PANEL_LYRICS);
    CHECK(ui_controller_shortcut(&ctrl, 'f', false) == UI_SHORTCUT_HANDLED);
    ui_controller_layout(&ctrl, 1280, 800);
    CHECK(ctrl.scene.lyrics_fullscreen && ctrl.scene.side_panel.h == 800.0f &&
          ctrl.scene.player_bar_reveal == 1.0f);
    CHECK(ctrl.scene.hits[HIT_PLAY].enabled && ctrl.scene.hits[HIT_MUTE].enabled &&
          !ctrl.scene.hits[HIT_VOLUME].enabled);
    CHECK(!ctrl.scene.hits[HIT_SEEK].enabled && !ctrl.scene.hits[HIT_SHUFFLE].enabled &&
          !ctrl.scene.hits[HIT_QUEUE].enabled && !ctrl.scene.hits[HIT_PLAYER_SONG].enabled);
    CHECK(ui_controller_shortcut(&ctrl, 'F', false) == UI_SHORTCUT_HANDLED);
    CHECK(!ctrl.scene.lyrics_fullscreen);

    app_set_lyrics_hide_player_bar(true);
    ui_controller_layout(&ctrl, 1280, 800);
    ui_controller_motion(&ctrl, 400, 300, 2000, NULL);
    CHECK(ui_controller_shortcut(&ctrl, 'f', false) == UI_SHORTCUT_HANDLED);
    ui_controller_layout(&ctrl, 1280, 800);
    CHECK(ctrl.scene.lyrics_fullscreen && ctrl.scene.side_panel.h == 800.0f);

    /* Advance past the idle period and slide-out duration: header and controls both hide. */
    for (uint64_t t = 2050; t <= 4800; t += 50) {
        ui_controller_tick(&ctrl, t);
    }

    ui_controller_layout(&ctrl, 1280, 800);
    CHECK(ctrl.scene.player_bar_reveal == 0.0f);
    CHECK(!ctrl.scene.hits[HIT_PLAY].enabled);
    CHECK(!ctrl.scene.hits[HIT_PANEL_CLOSE].enabled && !ctrl.scene.hits[HIT_LYRICS_FULLSCREEN].enabled);
    CHECK(!ctrl.scene.hits[HIT_SCROLL_PANEL].enabled);
    CHECK(ui_controller_cursor(&ctrl) == UI_CURSOR_NONE);

    /* Keyboard shortcut Space still works while the controls are hidden. */
    worker->count = 0;
    CHECK(ui_controller_key(&ctrl, KEY_SPACE, false, 4850));
    CHECK(worker->count == 1);

    /* Moving the pointer anywhere reveals header and controls. */
    ui_controller_motion(&ctrl, 640, 300, 4900, NULL);
    for (uint64_t t = 4950; t <= 5200; t += 50) {
        ui_controller_tick(&ctrl, t);
    }

    ui_controller_layout(&ctrl, 1280, 800);
    CHECK(ctrl.scene.player_bar_reveal == 1.0f && ctrl.scene.hits[HIT_PLAY].enabled);
    CHECK(ctrl.scene.hits[HIT_PANEL_CLOSE].enabled && ctrl.scene.hits[HIT_LYRICS_FULLSCREEN].enabled);
    CHECK(ui_controller_cursor(&ctrl) != UI_CURSOR_NONE);

    /* The volume slider stays collapsed until the volume icon is hovered, then expands. */
    CHECK(ctrl.scene.lyrics_volume_open == 0.0f && !ctrl.scene.hits[HIT_VOLUME].enabled);
    float collapsed_w = ctrl.scene.lyrics_controls.w;
    Rect mute = ctrl.scene.hits[HIT_MUTE].rect;
    ui_controller_motion(&ctrl, mute.x + mute.w / 2, mute.y + mute.h / 2, 5210, NULL);
    for (uint64_t t = 5220; t <= 5420; t += 20) {
        ui_controller_tick(&ctrl, t);
    }

    ui_controller_layout(&ctrl, 1280, 800);
    CHECK(ctrl.scene.lyrics_volume_open == 1.0f && ctrl.scene.hits[HIT_VOLUME].enabled);
    CHECK(ctrl.scene.lyrics_controls.w > collapsed_w);

    /* Moving onto the slider keeps it open; leaving the pill collapses it. */
    Rect slider = ctrl.scene.hits[HIT_VOLUME].rect;
    ui_controller_motion(&ctrl, slider.x + slider.w / 2, slider.y + slider.h / 2, 5430, NULL);
    ui_controller_tick(&ctrl, 5450);
    CHECK(ctrl.scene.lyrics_volume_open == 1.0f);
    ui_controller_motion(&ctrl, 640, 300, 5460, NULL);
    for (uint64_t t = 5470; t <= 5700; t += 20) {
        ui_controller_tick(&ctrl, t);
    }

    ui_controller_layout(&ctrl, 1280, 800);
    CHECK(ctrl.scene.lyrics_volume_open == 0.0f && !ctrl.scene.hits[HIT_VOLUME].enabled);

    /* They hide again once the pointer stays idle. */
    for (uint64_t t = 5750; t <= 7900; t += 50) {
        ui_controller_tick(&ctrl, t);
    }

    CHECK(ctrl.scene.player_bar_reveal == 0.0f);

    /* Dragging volume keeps the controls visible while the pointer is elsewhere. */
    ui_controller_motion(&ctrl, 640, 300, 7950, NULL);
    ctrl.scene.dragging = HIT_VOLUME;
    ui_controller_motion(&ctrl, 640, 200, 8000, NULL);
    for (uint64_t t = 8050; t <= 10000; t += 50) {
        ui_controller_tick(&ctrl, t);
    }

    CHECK(ctrl.scene.player_bar_reveal == 1.0f);
    ctrl.scene.dragging = HIT_NONE;

    /* Leaving fullscreen immediately restores normal bar. */
    CHECK(ui_controller_key(&ctrl, KEY_ESCAPE, false, 10050));
    ui_controller_layout(&ctrl, 1280, 800);
    CHECK(!ctrl.scene.lyrics_fullscreen && ctrl.scene.player_bar_reveal == 1.0f &&
          ctrl.scene.player.y == 722.0f);
    app_set_lyrics_hide_player_bar(false);
    ui_controller_destroy(&ctrl);

    /* Friend Activity equalizer animation runs only while visible playing friends exist. */
    Scene eq_scene;
    scene_init(&eq_scene);
    View eq_view = view;
    eq_view.friends.state = FRIENDS_READY;
    eq_view.friends.connected = true;
    eq_view.friends.count = 1;
    eq_view.friends.items[0].is_playing = true;
    copy_utf8(eq_view.friends.items[0].user_name, sizeof(eq_view.friends.items[0].user_name), "Kamendolieva");
    copy_utf8(eq_view.friends.items[0].track_name, sizeof(eq_view.friends.items[0].track_name), "Margaret");
    eq_scene.panel = PANEL_FRIENDS;
    scene_layout(&eq_scene, &eq_view, 1280, 800);
    CHECK(eq_scene.eq_active && eq_scene.animating);
    float phase_before = eq_scene.eq_phase;
    CHECK(scene_tick(&eq_scene, eq_scene.last_ms + 32));
    CHECK(eq_scene.eq_phase > phase_before);
    scene_draw(&eq_scene, &eq_view, canvas);

    eq_view.friends.items[0].is_playing = false;
    scene_layout(&eq_scene, &eq_view, 1280, 800);
    CHECK(!eq_scene.eq_active);
    CHECK(!scene_tick(&eq_scene, eq_scene.last_ms + 64));

    /* Now-playing bars in track rows reuse the friend equalizer and only move while playing. */
    eq_scene.animating = false;
    scene_draw_equalizer(&eq_scene, canvas, 10, 10, 0, false);
    CHECK(!eq_scene.eq_active && !eq_scene.animating);
    scene_draw_equalizer(&eq_scene, canvas, 10, 10, 0, true);
    CHECK(eq_scene.eq_active && eq_scene.animating);
    phase_before = eq_scene.eq_phase;
    CHECK(scene_tick(&eq_scene, eq_scene.last_ms + 32));
    CHECK(eq_scene.eq_phase > phase_before);
    scene_layout(&eq_scene, &eq_view, 1280, 800);
    CHECK(!eq_scene.eq_active);

    copy_utf8(view.playback.uri, sizeof(view.playback.uri), "spotify:track:another");
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.lyric_state == LYRICS_IDLE);

    platform_lock();
    worker->running = false;
    worker->count = 0;
    platform_unlock();
    app_reset_session();
}

static TEST_NOINLINE void test_player_like_and_header_layout(void) {
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    view.authenticated = true;
    CHECK(playback_parse(PLAYER_FIXTURE, &view.playback));
    snprintf(view.playback.uri, sizeof(view.playback.uri), "spotify:track:0123456789abcdefghijkl");
    snprintf(view.playback.title, sizeof(view.playback.title), "Jóga");
    snprintf(view.playback.artist, sizeof(view.playback.artist), "Björk");
    ++view.playback_revision;

#ifdef _WIN32
    windows_load_font();
    HDC paint = CreateCompatibleDC(NULL);
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = 1280;
    info.bmiHeader.biHeight = -800;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *data = NULL;
    HBITMAP image = CreateDIBSection(paint, &info, DIB_RGB_COLORS, &data, NULL, 0);
    CHECK(paint && image && data);
    HGDIOBJ previous = SelectObject(paint, image);
    WindowsBuffer buffer = {.dc = paint, .pixels = data, .width = 1280, .height = 800};
    WindowsCanvas backend = {0};
    Canvas canvas;
    windows_canvas_begin(&backend, &buffer, 1.0f, &canvas);
#else
    linux_load_font();
    LinuxCanvas backend = {0};
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 800);
    cairo_t *paint = cairo_create(surface);
    Canvas canvas;
    linux_canvas_begin(&backend, paint, &canvas);
#endif

    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, &canvas);
    Rect short_like = scene.hits[HIT_PLAYER_LIKE].rect;
    CHECK(scene.hits[HIT_PLAYER_LIKE].enabled);
    CHECK(short_like.x > 77.0f && short_like.x < 130.0f);
    CHECK(scene_hit(&scene, short_like.x + 14, short_like.y + 14) == HIT_PLAYER_LIKE);

    snprintf(view.playback.title, sizeof(view.playback.title), "Hi");
    snprintf(view.playback.artist, sizeof(view.playback.artist), "A Much Longer Artist Name That Extends");
    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, &canvas);
    Rect artist_like = scene.hits[HIT_PLAYER_LIKE].rect;
    CHECK(artist_like.x > short_like.x && artist_like.x > 160.0f);

    snprintf(view.playback.title, sizeof(view.playback.title),
             "An Extremely Long Song Title That Truncates Cleanly At The Max Width");
    snprintf(view.playback.artist, sizeof(view.playback.artist), "Short");
    scene_layout(&scene, &view, 1000, 700);
    scene_draw(&scene, &view, &canvas);
    Rect clamped_like = scene.hits[HIT_PLAYER_LIKE].rect;
    CHECK(clamped_like.x + clamped_like.w <= scene.hits[HIT_SEEK].rect.x - 36.0f);

    scene.panel = PANEL_DEVICES;
    view.list.loaded = true;
    view.list.request.kind = BROWSE_SAVED_TRACKS;
    view.list.count = 1;
    view.list.rows_count = 1;
    view.list.rows[0] =
        (CatalogItem){.kind = ITEM_TRACK, .id = "0123456789abcdefghijkl", .title = "Song", .playable = true};
    view.queue.count = 1;
    view.queue.total = 1;
    view.queue.items[0] = view.list.rows[0];
    view.search_history_count = 1;
    view.search_history[0] = view.list.rows[0];
    scene.search_history_open = true;
    scene.home = false;
    scene.section = BROWSE_SAVED_TRACKS;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_ROW_LIKE_FIRST].rect.x ==
          scene.hits[HIT_ROW_FIRST].rect.x + scene.hits[HIT_ROW_FIRST].rect.w - 96.0f);
    CHECK(scene.hits[HIT_HISTORY_LIKE_FIRST].rect.x ==
          scene.hits[HIT_HISTORY_FIRST].rect.x + scene.hits[HIT_HISTORY_FIRST].rect.w - 60.0f);

    scene.panel = PANEL_QUEUE;
    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_QUEUE_LIKE_FIRST].rect.x == scene.side_panel.x + scene.side_panel.w - 76.0f);

    const float widths[] = {960, 1080, 1280, 1600};

    for (unsigned i = 0; i < sizeof(widths) / sizeof(widths[0]); ++i) {
        scene.panel = i % 2 ? PANEL_DEVICES : PANEL_NONE;
        scene_layout(&scene, &view, widths[i], 800);
        Rect fwd = scene.hits[HIT_FORWARD].rect;
        Rect th = scene.hits[HIT_TOP_HOME].rect;
        Rect prof = scene.hits[HIT_PROFILE].rect;
        CHECK(th.x >= fwd.x + fwd.w + 8.0f);
        CHECK(th.x + th.w < scene.search.x);
        CHECK(scene.search.x + scene.search.w <= prof.x - 8.0f);
    }

    view.playback.has_device = true;
    snprintf(view.engine_device_id, sizeof(view.engine_device_id), "local");
    snprintf(view.playback.device_id, sizeof(view.playback.device_id), "remote-phone");
    snprintf(view.playback.device, sizeof(view.playback.device), "Native Spotify Phone");
    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, &canvas);

    float phone_text_w = canvas.measure_bold(canvas.context, view.playback.device, 12.0f);
    Rect phone_badge = scene.hits[HIT_PLAYING_ON].rect;
    CHECK(scene.hits[HIT_PLAYING_ON].enabled);
    CHECK(phone_badge.w == ceilf(phone_text_w) + 47.0f);
    CHECK(phone_badge.w < 190.0f);

    scene_layout(&scene, &view, 1280, 800);
    CHECK(scene.hits[HIT_PLAYING_ON].rect.w == phone_badge.w);

    snprintf(view.playback.device, sizeof(view.playback.device), "TV");
    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, &canvas);

    float tv_text_w = canvas.measure_bold(canvas.context, view.playback.device, 12.0f);
    Rect tv_badge = scene.hits[HIT_PLAYING_ON].rect;
    CHECK(scene.hits[HIT_PLAYING_ON].enabled);
    CHECK(tv_badge.w == ceilf(tv_text_w) + 47.0f);
    CHECK(tv_badge.w < 80.0f);

    snprintf(view.playback.device, sizeof(view.playback.device),
             "Living Room Home Theater AVR-X3800H Surround");
    scene_layout(&scene, &view, 1280, 800);
    scene_draw(&scene, &view, &canvas);

    Rect long_badge = scene.hits[HIT_PLAYING_ON].rect;
    CHECK(scene.hits[HIT_PLAYING_ON].enabled);
    CHECK(long_badge.w == 230.0f);
    CHECK(long_badge.x >= scene.search.x + scene.search.w + 12.0f);

    test_lyrics_scene(&canvas);

#ifdef _WIN32
    windows_canvas_destroy(&backend);
    SelectObject(paint, previous);
    DeleteObject(image);
    DeleteDC(paint);
#else
    linux_canvas_end(&backend);
    linux_canvas_destroy(&backend);
    cairo_destroy(paint);
    cairo_surface_destroy(surface);
#endif
}

static TEST_NOINLINE void test_playlist_sorting_and_settings(void) {
    Scene scene;
    scene_init(&scene);
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);

    app_snapshot_into(view);
    CHECK(view->settings.search_radio);
    view->authenticated = true;
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.hits[HIT_MIX_BUILDER].enabled &&
          scene.hits[HIT_MIX_BUILDER].rect.y < scene.hits[HIT_LIBRARY_COLLAPSE].rect.y);
    CHECK(scene.hits[HIT_TRACKS].rect.y == 168.0f && scene.library_rows.y == 228.0f);
    CHECK(scene.hits[HIT_LIBRARY_SEARCH_TOGGLE].enabled && scene.hits[HIT_LIBRARY_SORT].enabled &&
          scene.hits[HIT_LIBRARY_BY_YOU].enabled && !scene.hits[HIT_LIBRARY_FILTER].enabled);

    scene_activate(&scene, view, HIT_PROFILE);
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.menu.open && scene.menu.count == 3 && !strcmp(scene.menu.labels[1], "Settings"));
    scene_activate(&scene, view, HIT_CTX_FIRST + 1);
    app_snapshot_into(view);
    view->authenticated = true;
    scene_layout(&scene, view, 1280, 800);
    CHECK(!scene.home && scene.section == BROWSE_SETTINGS);
    Rect toggle = scene.hits[HIT_SETTING_SEARCH_RADIO].rect;
    CHECK(scene_hit(&scene, toggle.x + 10, toggle.y + 10) == HIT_SETTING_SEARCH_RADIO);
    scene_activate(&scene, view, HIT_SETTING_SEARCH_RADIO);
    app_snapshot_into(view);
    CHECK(!view->settings.search_radio);
    app_initialize();
    app_snapshot_into(view);
    CHECK(!view->settings.search_radio);
    CHECK(app_set_search_radio(true));
    app_snapshot_into(view);
    CHECK(view->settings.search_radio);

    view->authenticated = true;
    scene_layout(&scene, view, 1280, 800);
    CHECK(view->settings.rec_provider == 0);
    CHECK(scene.hits[HIT_SETTING_SOURCE_AUTO].enabled && scene.hits[HIT_SETTING_SOURCE_BUILTIN].enabled);
    CHECK(scene.hits[HIT_SETTING_SOURCE_SPOTIFY].enabled == friends_available());
    CHECK(scene.hits[HIT_SETTING_SOURCE_AUTO].rect.y > toggle.y);
    CHECK(scene.hits[HIT_SETTING_SOURCE_AUTO].rect.y < scene.hits[HIT_SETTING_REGEN_MIXES].rect.y);
    CHECK(scene.hits[HIT_SETTING_REGEN_ALL].rect.y < scene.hits[HIT_SETTING_LYRICS_HIDE_BAR].rect.y);
    Rect builtin = scene.hits[HIT_SETTING_SOURCE_BUILTIN].rect;
    CHECK(scene_hit(&scene, builtin.x + builtin.w * 0.5f, builtin.y + builtin.h * 0.5f) ==
          HIT_SETTING_SOURCE_BUILTIN);
    scene_activate(&scene, view, HIT_SETTING_SOURCE_BUILTIN);
    app_snapshot_into(view);
    CHECK(view->settings.rec_provider == 1);
    app_initialize();
    app_snapshot_into(view);
    CHECK(view->settings.rec_provider == 1);
    CHECK(app_set_rec_provider(0) && !app_set_rec_provider(3));
    app_snapshot_into(view);
    CHECK(view->settings.rec_provider == 0);

    CatalogItem p1 = {.kind = ITEM_PLAYLIST, .id = "0123456789abcdefghij01", .title = "Playlist One"};
    CatalogItem p2 = {.kind = ITEM_PLAYLIST, .id = "0123456789abcdefghij02", .title = "Playlist Two"};
    CatalogItem p3 = {.kind = ITEM_PLAYLIST, .id = "0123456789abcdefghij03", .title = "Playlist Three"};
    Worker *player = &app_state.workers[LANE_PLAYER];
    platform_lock();
    player->running = true;
    app_state.view.authenticated = true;
    app_state.view.engine = ENGINE_READY;
    snprintf(app_state.view.engine_device_id, sizeof(app_state.view.engine_device_id), "fixture");
    app_state.playlists = calloc(8, sizeof(*app_state.playlists));
    CHECK(app_state.playlists != NULL);
    app_state.playlist_capacity = 8;
    app_state.playlists[0] = p1;
    app_state.playlists[1] = p2;
    app_state.playlists[2] = p3;
    app_state.view.playlists.count = 3;
    app_state.view.playlists.total = 3;
    app_state.view.playlists.loaded = true;
    app_sort_playlists_locked(app_state.playlists, 3);
    platform_unlock();

    app_snapshot_into(view);
    CHECK(!strcmp(list_row(&view->playlists, 0)->id, p1.id));
    CHECK(!strcmp(list_row(&view->playlists, 1)->id, p2.id));
    CHECK(!strcmp(list_row(&view->playlists, 2)->id, p3.id));

    platform_lock();
    app_state.view.list.loaded = true;
    app_state.view.list.request = (BrowseRequest){.kind = BROWSE_PLAYLIST_TRACKS};
    snprintf(app_state.view.list.request.id, sizeof(app_state.view.list.request.id), "%s", p3.id);
    app_sort_playlists_locked(app_state.playlists, 3);
    platform_unlock();
    app_snapshot_into(view);
    CHECK(!strcmp(list_row(&view->playlists, 0)->id, p1.id));

    CHECK(app_play_collection());
    app_snapshot_into(view);
    CHECK(!strcmp(list_row(&view->playlists, 0)->id, p3.id));
    CHECK(!strcmp(list_row(&view->playlists, 1)->id, p1.id));
    CHECK(!strcmp(list_row(&view->playlists, 2)->id, p2.id));

    platform_lock();
    snprintf(app_state.view.list.request.id, sizeof(app_state.view.list.request.id), "%s", p2.id);
    platform_unlock();
    CHECK(app_play_collection());
    app_snapshot_into(view);
    CHECK(!strcmp(list_row(&view->playlists, 0)->id, p2.id));
    CHECK(!strcmp(list_row(&view->playlists, 1)->id, p3.id));
    CHECK(!strcmp(list_row(&view->playlists, 2)->id, p1.id));

    platform_lock();
    app_state.playlists[0] = p1;
    app_state.playlists[1] = p2;
    app_state.playlists[2] = p3;
    app_sort_playlists_locked(app_state.playlists, 3);
    platform_unlock();
    app_snapshot_into(view);
    CHECK(!strcmp(list_row(&view->playlists, 0)->id, p2.id));
    CHECK(!strcmp(list_row(&view->playlists, 1)->id, p3.id));
    CHECK(!strcmp(list_row(&view->playlists, 2)->id, p1.id));

    CatalogItem song = {
        .kind = ITEM_TRACK, .id = "0123456789abcdefghij99", .title = "Search Song", .playable = true};
    platform_lock();
    app_state.view.playback.repeat = REPEAT_TRACK;
    app_state.view.list.request = (BrowseRequest){.kind = BROWSE_SEARCH};
    player->head = 0;
    player->count = 0;
    platform_unlock();

    CHECK(app_open_item(&song));
    platform_lock();
    CHECK(player->count == 1 && player->jobs[player->head].action == ACTION_PLAY_ITEM);
    CHECK(player->jobs[player->head].browse.kind == BROWSE_SEARCH);
    CHECK(!strcmp(app_state.search_radio_seed.id, song.id));
    CHECK(!strcmp(app_state.view.playback.uri, "spotify:track:0123456789abcdefghij99"));
    platform_unlock();

    app_action(ACTION_REPEAT);
    platform_lock();
    CHECK(player->count == 2 && player->jobs[(player->head + 1) % LANE_CAPACITY].action == ACTION_REPEAT);
    CHECK(player->jobs[(player->head + 1) % LANE_CAPACITY].value == REPEAT_OFF);
    CHECK(!strcmp(app_state.search_radio_seed.id, song.id));

    app_state.view.list.request = (BrowseRequest){.kind = BROWSE_ALBUM_TRACKS};
    snprintf(app_state.view.list.request.id, sizeof(app_state.view.list.request.id),
             "0123456789abcdefghij88");
    platform_unlock();
    CHECK(app_open_item(&song));
    platform_lock();
    CHECK(!app_state.search_radio_seed.id[0]);
    player->running = false;
    player->count = 0;
    free(app_state.playlists);
    app_state.playlists = NULL;
    app_state.playlist_capacity = 0;
    free(app_state.playlist_usage);
    app_state.playlist_usage = NULL;
    app_state.playlist_usage_count = 0;
    app_state.playlist_usage_capacity = 0;
    app_state.playlist_usage_clock = 0;
    platform_unlock();
    app_reset_session();
    free(view);
}

static TEST_NOINLINE void test_intro_session_restore_and_player_links(void) {
    uint32_t icon_pixels[64 * 64];
    canvas_brand_icon_pixels(64, icon_pixels);
    CHECK((icon_pixels[0] >> 24) == 0);
    bool has_purple = false;
    bool has_white = false;

    for (unsigned i = 0; i < 64 * 64; ++i) {
        uint32_t rgb = icon_pixels[i] & 0xffffffu;

        if (rgb == DARK_BRAND && (icon_pixels[i] >> 24) == 255) {
            has_purple = true;
        }

        if (rgb == 0xffffffu && (icon_pixels[i] >> 24) == 255) {
            has_white = true;
        }
    }

    CHECK(has_purple && has_white);

    UiController controller;
    ui_controller_init(&controller, 1000);
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);
    view->loading_intro = true;
    view->authenticated = true;
    scene_layout(&controller.scene, view, 1280, 800);
    CHECK(controller.scene.intro_screen && !controller.scene.login_screen && controller.scene.animating);
    CHECK(!controller.scene.hits[HIT_TOP_HOME].enabled && !controller.scene.hits[HIT_PLAY].enabled &&
          !controller.scene.hits[HIT_ACCOUNT].enabled);
    CHECK(!ui_controller_is_editing(&controller) && ui_controller_cursor(&controller) == UI_CURSOR_ARROW);

    platform_lock();
    app_state.view.loading_intro = true;
    app_state.startup_home_done = true;
    app_state.startup_library_done = false;
    app_sync_startup_intro_locked();
    CHECK(app_state.view.loading_intro);
    app_state.startup_library_done = true;
    app_sync_startup_intro_locked();
    CHECK(!app_state.view.loading_intro);
    platform_unlock();

    CatalogItem q1 = {.kind = ITEM_TRACK,
                      .id = "0123456789abcdefghij11",
                      .title = "Queued One",
                      .detail = "Artist Q1",
                      .duration_ms = 180000,
                      .duration_known = true,
                      .playable = true};
    CatalogItem q2 = {.kind = ITEM_TRACK,
                      .id = "0123456789abcdefghij12",
                      .title = "Queued Two",
                      .detail = "Artist Q2",
                      .duration_ms = 210000,
                      .duration_known = true,
                      .playable = true};

    platform_lock();
    app_state.view.authenticated = true;
    playback_reset(&app_state.view.playback);
    copy_utf8(app_state.view.playback.uri, sizeof(app_state.view.playback.uri),
              "spotify:track:0123456789abcdefghij00");
    copy_utf8(app_state.view.playback.context_uri, sizeof(app_state.view.playback.context_uri),
              "spotify:playlist:0123456789abcdefghij55");
    copy_utf8(app_state.view.playback.title, sizeof(app_state.view.playback.title), "Remembered Song");
    copy_utf8(app_state.view.playback.artist, sizeof(app_state.view.playback.artist), "Remembered Artist");
    copy_utf8(app_state.view.playback.artist_id, sizeof(app_state.view.playback.artist_id),
              "0123456789abcdefghij77");
    copy_utf8(app_state.view.playback.album, sizeof(app_state.view.playback.album), "Remembered Album");
    copy_utf8(app_state.view.playback.album_id, sizeof(app_state.view.playback.album_id),
              "0123456789abcdefghij88");
    copy_utf8(app_state.view.playback.artwork, sizeof(app_state.view.playback.artwork),
              "https://i.scdn.co/image/ab0123");
    app_state.view.playback.position_ms = 91000;
    app_state.view.playback.duration_ms = 240000;
    app_state.view.playback.position_known = true;
    app_state.view.playback.playing = true;
    app_state.view.playback.shuffle = true;
    app_state.view.playback.repeat = REPEAT_CONTEXT;
    app_state.view.playback.volume_percent = 42;
    app_state.view.playback_received_ms = platform_milliseconds();
    app_state.view.queue = (Queue){.count = 2, .received = 2};
    app_state.view.queue.items[0] = q1;
    app_state.view.queue.items[1] = q2;
    app_save_playback_locked(true);
    platform_unlock();

    app_reset_session();
    app_initialize();
    app_snapshot_into(view);
    CHECK(!strcmp(view->playback.uri, "spotify:track:0123456789abcdefghij00"));
    CHECK(!strcmp(view->playback.context_uri, "spotify:playlist:0123456789abcdefghij55"));
    CHECK(!strcmp(view->playback.title, "Remembered Song"));
    CHECK(!strcmp(view->playback.artist, "Remembered Artist"));
    CHECK(!strcmp(view->playback.artist_id, "0123456789abcdefghij77"));
    CHECK(!strcmp(view->playback.album, "Remembered Album"));
    CHECK(!strcmp(view->playback.album_id, "0123456789abcdefghij88"));
    CHECK(view->playback.position_ms >= 91000 && view->playback.position_ms <= 93000);
    CHECK(view->playback.duration_ms == 240000 && view->playback.position_known);
    CHECK(!view->playback.playing && view->playback.shuffle && view->playback.repeat == REPEAT_CONTEXT &&
          view->playback.volume_percent == 42);
    CHECK(view->queue.count == 2 && !strcmp(view->queue.items[0].id, q1.id) &&
          !strcmp(view->queue.items[1].id, q2.id));
    CHECK(app_state.restored_pending);

    controller.scene = (Scene){0};
    scene_init(&controller.scene);
    view->authenticated = true;
    scene_layout(&controller.scene, view, 1280, 800);
#ifndef _WIN32
    linux_load_font();
    LinuxCanvas backend = {0};
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 800);
    cairo_t *paint = cairo_create(surface);
    Canvas canvas;
    linux_canvas_begin(&backend, paint, &canvas);
    scene_draw(&controller.scene, view, &canvas);
    linux_canvas_end(&backend);
    cairo_destroy(paint);
    cairo_surface_destroy(surface);
    linux_canvas_destroy(&backend);
#endif
    Rect song_hit = controller.scene.hits[HIT_PLAYER_SONG].rect;
    Rect artist_hit = controller.scene.hits[HIT_PLAYER_ARTIST].rect;
    Rect like_hit = controller.scene.hits[HIT_PLAYER_LIKE].rect;
    CHECK(controller.scene.hits[HIT_PLAYER_SONG].enabled && controller.scene.hits[HIT_PLAYER_ARTIST].enabled);
    CHECK(song_hit.y + song_hit.h <= artist_hit.y);
    CHECK(song_hit.x + song_hit.w <= like_hit.x && artist_hit.x + artist_hit.w <= like_hit.x);

    CHECK(scene_hit(&controller.scene, song_hit.x + 6, song_hit.y + 6) == HIT_PLAYER_SONG);
    scene_hover(&controller.scene, HIT_PLAYER_SONG, 2000);
    CHECK(ui_controller_cursor(&controller) == UI_CURSOR_HAND);

    // A like button with no answer yet shows the not-allowed cursor and ignores activation.
    View *shown = controller.snapshot;
    controller.snapshot = view;
    view->playback_like_unknown = true;
    scene_hover(&controller.scene, HIT_PLAYER_LIKE, 2000);
    CHECK(ui_controller_cursor(&controller) == UI_CURSOR_NOT_ALLOWED);

    uint64_t tickets = app_state.like_ticket;
    scene_activate(&controller.scene, view, HIT_PLAYER_LIKE);
    CHECK(app_state.like_ticket == tickets);

    view->playback_like_unknown = false;
    CHECK(ui_controller_cursor(&controller) == UI_CURSOR_HAND);
    controller.snapshot = shown;

    CHECK(scene_hit(&controller.scene, artist_hit.x + 6, artist_hit.y + 6) == HIT_PLAYER_ARTIST);
    scene_hover(&controller.scene, HIT_PLAYER_ARTIST, 2000);
    CHECK(ui_controller_cursor(&controller) == UI_CURSOR_HAND);

    scene_activate(&controller.scene, view, HIT_PLAYER_ARTIST);
    wait_loaded();
    CHECK(!controller.scene.home && controller.scene.section == BROWSE_ARTIST_ALBUMS &&
          !strcmp(controller.scene.collection, "Remembered Artist"));

    scene_activate(&controller.scene, view, HIT_PLAYER_SONG);
    wait_loaded();
    CHECK(!controller.scene.home && controller.scene.section == BROWSE_ALBUM_TRACKS &&
          !strcmp(controller.scene.collection, "Remembered Album"));

    app_action(ACTION_DISCONNECT);
    wait_loaded();
    app_reset_session();
    ui_controller_destroy(&controller);
    free(view);
}

static TEST_NOINLINE void test_profile_people_partial_row_is_clickable(void) {
    Scene scene;
    scene_init(&scene);
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);
    scene.home = false;
    scene.section = BROWSE_PROFILE_FOLLOWERS;
    scene.content = (Rect){0, 54, 1000, 420};
    view->authenticated = true;
    view->profile_people = (ProfilePeopleView){.kind = PROFILE_PEOPLE_FOLLOWERS,
                                               .loaded = true,
                                               .has_artists = true,
                                               .has_friends = true,
                                               .total = 10,
                                               .filtered_total = 10};
    profile_people_scene_layout(&scene, view);

    Rect second = scene.hits[HIT_ROW_FIRST + 5].rect;
    CHECK(second.y < scene.content.y + scene.content.h &&
          second.y + second.h > scene.content.y + scene.content.h);
    CHECK(scene.hits[HIT_ROW_FIRST + 5].enabled);
    CHECK(scene_hit(&scene, second.x + second.w / 2, second.y + 10) == HIT_ROW_FIRST + 5);
    free(view);
}

static TEST_NOINLINE void test_profile_social_loading_and_revisit(void) {
    if (!friends_available()) {
        return;
    }

    Worker *friends = &app_state.workers[LANE_FRIENDS];
    wait_for_worker(friends);
    app_reset_session();

    platform_lock();
    friends->running = true;
    friends->head = 0;
    friends->count = 0;
    app_state.view.authenticated = true;
    app_state.view.friends.connected = true;
    app_state.view.profile.loaded = true;
    copy_utf8(app_state.view.profile.id, sizeof(app_state.view.profile.id), "listener");
    copy_utf8(app_state.view.profile.name, sizeof(app_state.view.profile.name), "Listener");
    platform_unlock();

    // Opening a profile starts one social request and one preview request; revisiting does not queue another.
    CHECK(app_profile_social_request("listener"));
    platform_lock();
    CHECK(friends->count == 2);
    Job social_job = friends->jobs[friends->head];
    Job preview_job = friends->jobs[(friends->head + 1) % LANE_CAPACITY];
    platform_unlock();
    CHECK(social_job.action == ACTION_PROFILE_SOCIAL && !strcmp(social_job.browse.query, "listener"));
    CHECK(preview_job.action == ACTION_PROFILE_PEOPLE && (preview_job.value & (1u << 31)) != 0 &&
          !strcmp(preview_job.browse.query, "listener"));
    CHECK(!app_profile_social_request("listener"));
    platform_lock();
    CHECK(friends->count == 2);
    friends->count = 0;
    friends->head = 0;
    platform_unlock();
    app_reset_session();

    uint64_t now = platform_milliseconds();
    BrowseRequest profile_request = {.kind = BROWSE_PROFILE_PLAYLISTS};
    BrowsePage page = {.limit = BROWSE_PAGE_SIZE};
    platform_lock();
    friends->running = true;
    friends->head = 0;
    friends->count = 0;
    app_state.view.authenticated = true;
    app_state.view.friends.connected = true;
    app_state.view.profile.loaded = true;
    copy_utf8(app_state.view.profile.id, sizeof(app_state.view.profile.id), "listener");
    copy_utf8(app_state.view.profile.name, sizeof(app_state.view.profile.name), "Listener");
    ProfileSocialCacheEntry *social = &app_state.profile_social_cache[0];
    social->used = true;
    social->fetched_ms = now;
    social->last_used = ++app_state.profile_cache_clock;
    social->followers_known = true;
    social->following_known = true;
    social->followers = 24;
    social->following = 26;
    copy_utf8(social->user, sizeof(social->user), "listener");
    copy_utf8(social->id, sizeof(social->id), "listener");
    copy_utf8(social->name, sizeof(social->name), "Listener");
    browse_cache_store(&app_state.browse_cache, &profile_request, &page, now);
    platform_unlock();

    View *snapshot = malloc(sizeof(*snapshot));
    CHECK(snapshot != NULL);
    CHECK(app_browse(BROWSE_PROFILE_PLAYLISTS, NULL));
    platform_lock();
    CHECK(friends->count == 1);
    Job cached_preview = friends->jobs[friends->head];
    friends->count = 0;
    friends->head = 0;
    platform_unlock();
    CHECK(cached_preview.action == ACTION_PROFILE_PEOPLE && (cached_preview.value & (1u << 31)) != 0);
    app_snapshot_into(snapshot);
    CHECK(snapshot->profile_social.loaded && !snapshot->profile_social.loading);
    CHECK(snapshot->profile_social.followers == 24 && snapshot->profile_social.following == 26);
    CHECK(!strcmp(snapshot->profile_social.user, "listener"));

    // A genuine 429 backoff survives switching to another profile and blocks the revisit.
    app_profile_social_failure("friend", "Spotify returned 429");
    CHECK(app_profile_social_backed_off("friend"));
    CHECK(strstr(app_state.view.profile_social.error, "rate limiting") != NULL);
    app_profile_social_failure("other", "Spotify returned 500");
    CHECK(app_profile_social_backed_off("friend"));
    CHECK(!app_profile_social_request("friend"));
    platform_lock();
    CHECK(friends->count == 0);
    platform_unlock();

    ProfilePerson *people = calloc(3, sizeof(*people));
    CHECK(people != NULL);
    snprintf(people[0].user, sizeof(people[0].user), "first");
    snprintf(people[0].name, sizeof(people[0].name), "First");
    people[0].kind = PROFILE_PERSON_PROFILE;
    snprintf(people[1].user, sizeof(people[1].user), "artist");
    snprintf(people[1].name, sizeof(people[1].name), "Artist");
    people[1].kind = PROFILE_PERSON_ARTIST;
    snprintf(people[2].user, sizeof(people[2].user), "third");
    snprintf(people[2].name, sizeof(people[2].name), "Third");
    people[2].kind = PROFILE_PERSON_PROFILE;

    now = platform_milliseconds();
    platform_lock();
    ProfilePeopleCacheEntry *list = &app_state.profile_people_cache[0];
    list->used = true;
    list->kind = PROFILE_PEOPLE_FOLLOWERS;
    list->filter = PROFILE_PEOPLE_FILTER_ALL;
    list->fetched_ms = now;
    list->last_used = ++app_state.profile_cache_clock;
    list->count = 3;
    list->people = people;
    copy_utf8(list->user, sizeof(list->user), "listener");
    copy_utf8(app_state.view.profile.id, sizeof(app_state.view.profile.id), "listener");
    platform_unlock();

    CHECK(app_profile_people_open(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    platform_lock();
    CHECK(friends->count == 0);
    platform_unlock();
    CHECK(app_profile_people_set_filter(PROFILE_PEOPLE_FILTER_ARTISTS));
    CHECK(app_profile_people_open(PROFILE_PEOPLE_FOLLOWING, "listener"));
    platform_lock();
    CHECK(friends->count == 1);
    platform_unlock();
    CHECK(app_profile_people_open(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    platform_lock();
    CHECK(friends->count == 1);
    friends->count = 0;
    friends->head = 0;
    platform_unlock();

    app_snapshot_into(snapshot);
    CHECK(snapshot->profile_people.kind == PROFILE_PEOPLE_FOLLOWERS);
    CHECK(snapshot->profile_people.loaded && !snapshot->profile_people.loading);
    CHECK(snapshot->profile_people.filter == PROFILE_PEOPLE_FILTER_ARTISTS);
    CHECK(snapshot->profile_people.total == 3 && snapshot->profile_people.filtered_total == 1);
    CHECK(snapshot->profile_people.rows_count == 1 &&
          !strcmp(snapshot->profile_people.rows[0].user, "artist"));
    CHECK(snapshot->profile_people.first == 0 && snapshot->list.count == 0);

    platform_lock();
    friends->running = false;
    friends->active = false;
    friends->count = 0;
    friends->head = 0;
    platform_unlock();
    free(snapshot);
    app_reset_session();
}

static TEST_NOINLINE void test_profile_social_retry(void) {
    app_reset_session();
    platform_lock();
    app_state.view.authenticated = true;
    app_state.view.friends.connected = true;
    app_state.view.list.request.kind = BROWSE_PROFILE_PLAYLISTS;
    copy_utf8(app_state.view.list.request.query, sizeof(app_state.view.list.request.query), "listener");
    app_state.next_profile_social_ms = 0;
    platform_unlock();

    uint64_t now = platform_milliseconds();
    uint64_t deadline = now + 30000;
    char user[64] = {0};

    CHECK(app_profile_social_retry_locked(now, &deadline, user));
    CHECK(!strcmp(user, "listener"));

    deadline = now + 30000;
    CHECK(!app_profile_social_retry_locked(now, &deadline, user));
    CHECK(deadline == app_state.next_profile_social_ms);

    platform_lock();
    app_state.view.profile_social.loaded = true;
    copy_utf8(app_state.view.profile_social.user, sizeof(app_state.view.profile_social.user), "listener");
    app_state.next_profile_social_ms = 0;
    platform_unlock();
    deadline = now + 30000;
    CHECK(!app_profile_social_retry_locked(now, &deadline, user));

    app_profile_social_failure("friend", "Spotify returned 429");
    platform_lock();
    copy_utf8(app_state.view.list.request.query, sizeof(app_state.view.list.request.query), "friend");
    app_state.view.profile_social = (ProfileSocialState){0};
    app_state.next_profile_social_ms = 0;
    platform_unlock();
    deadline = now + 30000;
    CHECK(!app_profile_social_retry_locked(now, &deadline, user));
    CHECK(deadline <= now + PROFILE_RETRY_LIMIT_MS + 1);

    uint64_t before = platform_milliseconds();
    app_profile_social_failure("slowuser", "Spotify returned 429 retry after 120s");
    uint64_t after = platform_milliseconds();
    platform_lock();
    copy_utf8(app_state.view.list.request.query, sizeof(app_state.view.list.request.query), "slowuser");
    app_state.view.profile_social = (ProfileSocialState){0};
    app_state.next_profile_social_ms = 0;
    platform_unlock();
    deadline = UINT64_MAX;
    CHECK(!app_profile_social_retry_locked(after, &deadline, user));
    CHECK(deadline >= before + 120000 && deadline <= after + 120000);
    app_reset_session();
}

static TEST_NOINLINE void test_profile_people_retry(void) {
    app_reset_session();
    platform_lock();
    app_state.view.authenticated = true;
    app_state.view.friends.connected = true;
    app_state.view.list.request.kind = BROWSE_PROFILE_FOLLOWERS;
    copy_utf8(app_state.view.list.request.query, sizeof(app_state.view.list.request.query), "listener");
    app_state.next_profile_people_ms = 0;
    platform_unlock();

    uint64_t now = platform_milliseconds();
    uint64_t deadline = now + 30000;
    int kind = 0;
    char user[64] = {0};

    CHECK(app_profile_people_retry_locked(now, &deadline, &kind, user));
    CHECK(kind == PROFILE_PEOPLE_FOLLOWERS && !strcmp(user, "listener"));

    deadline = now + 30000;
    CHECK(!app_profile_people_retry_locked(now, &deadline, &kind, user));
    CHECK(deadline == app_state.next_profile_people_ms);

    platform_lock();
    app_state.view.profile_people.kind = PROFILE_PEOPLE_FOLLOWERS;
    app_state.view.profile_people.loaded = true;
    copy_utf8(app_state.view.profile_people.user, sizeof(app_state.view.profile_people.user), "listener");
    app_state.next_profile_people_ms = 0;
    platform_unlock();
    deadline = now + 30000;
    CHECK(!app_profile_people_retry_locked(now, &deadline, &kind, user));

    platform_lock();
    app_state.view.profile_people.loaded = false;
    app_state.view.profile_people.retry_ms = now + PROFILE_RETRY_LIMIT_MS;
    platform_unlock();
    deadline = now + 30000;
    CHECK(!app_profile_people_retry_locked(now, &deadline, &kind, user));
    CHECK(deadline == app_state.view.profile_people.retry_ms);
    CHECK(app_profile_people_retry_locked(now + PROFILE_RETRY_LIMIT_MS + 1, &deadline, &kind, user));
    app_reset_session();
}

static TEST_NOINLINE void test_profile_people_backoff_retry(void) {
    if (!friends_available()) {
        return;
    }

    Worker *friends = &app_state.workers[LANE_FRIENDS];
    wait_for_worker(friends);
    app_reset_session();

    platform_lock();
    friends->running = true;
    friends->head = 0;
    friends->count = 0;
    app_state.view.authenticated = true;
    app_state.view.friends.connected = true;
    copy_utf8(app_state.view.profile.id, sizeof(app_state.view.profile.id), "listener");
    platform_unlock();

    // An ordinary open with no active backoff queues a bridge request immediately.
    CHECK(app_profile_people_open(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    platform_lock();
    CHECK(friends->count == 1);
    Job job = friends->jobs[friends->head];
    CHECK(job.action == ACTION_PROFILE_PEOPLE && job.browse.kind == BROWSE_PROFILE_FOLLOWERS);
    friends->count = 0;
    friends->head = 0;
    platform_unlock();

    uint64_t now = platform_milliseconds();
    ProfilePerson *people = calloc(2, sizeof(*people));
    CHECK(people != NULL);
    snprintf(people[0].user, sizeof(people[0].user), "first");
    snprintf(people[0].name, sizeof(people[0].name), "First");
    people[0].kind = PROFILE_PERSON_PROFILE;
    snprintf(people[1].user, sizeof(people[1].user), "artist");
    snprintf(people[1].name, sizeof(people[1].name), "Artist");
    people[1].kind = PROFILE_PERSON_ARTIST;

    platform_lock();
    ProfilePeopleCacheEntry *cached = &app_state.profile_people_cache[0];
    cached->used = true;
    cached->kind = PROFILE_PEOPLE_FOLLOWERS;
    // A zero fetch time is always stale, even on a fresh runner whose monotonic clock is
    // still below the cache TTL.
    cached->fetched_ms = now > PROFILE_CACHE_TTL_MS ? now - PROFILE_CACHE_TTL_MS : 0;
    cached->last_used = ++app_state.profile_cache_clock;
    cached->count = 2;
    cached->people = people;
    copy_utf8(cached->user, sizeof(cached->user), "listener");
    app_state.view.profile_people = (ProfilePeopleView){
        .kind = PROFILE_PEOPLE_FOLLOWERS,
        .loading = false,
        .loaded = false,
        .retry_ms = now + PROFILE_RETRY_LIMIT_MS};
    copy_utf8(app_state.view.profile_people.user, sizeof(app_state.view.profile_people.user), "listener");
    platform_unlock();

    // The 429 backoff shows the stale cached list and queues nothing.
    CHECK(app_profile_people_open(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    platform_lock();
    CHECK(friends->count == 0);
    CHECK(app_state.view.profile_people.loaded && !app_state.view.profile_people.loading);
    CHECK(app_state.view.profile_people.total == 2);
    CHECK(app_state.view.profile_people.retry_ms > now);
    platform_unlock();

    // Reopening during the same backoff still queues nothing.
    CHECK(app_profile_people_open(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    platform_lock();
    CHECK(friends->count == 0);
    platform_unlock();

    // Once the backoff expires an ordinary open queues immediately again.
    platform_lock();
    app_state.view.profile_people.retry_ms = platform_milliseconds();
    platform_unlock();
    CHECK(app_profile_people_open(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    platform_lock();
    CHECK(friends->count == 1);
    friends->running = false;
    friends->active = false;
    friends->count = 0;
    friends->head = 0;
    platform_unlock();
    app_reset_session();
}

static void arm_profile_previews_test(Worker *friends) {
    app_reset_session();
    platform_lock();
    friends->running = true;
    friends->head = 0;
    friends->count = 0;
    app_state.view.authenticated = true;
    app_state.view.friends.connected = true;
    platform_unlock();
}

static TEST_NOINLINE void test_profile_social_previews(void) {
    if (!friends_available()) {
        return;
    }

    const unsigned preview_flag = 1u << 31;
    Worker *friends = &app_state.workers[LANE_FRIENDS];
    wait_for_worker(friends);
    arm_profile_previews_test(friends);

    platform_lock();
    app_state.view.list.request.kind = BROWSE_ALBUM_TRACKS;
    copy_utf8(app_state.view.list.request.query, sizeof(app_state.view.list.request.query), "keep");
    app_state.view.profile_people.kind = PROFILE_PEOPLE_FOLLOWING;
    app_state.view.profile_people.loaded = true;
    app_state.view.profile_people.total = 3;
    app_state.view.profile_people.revision = 9;
    copy_utf8(app_state.view.profile_people.user, sizeof(app_state.view.profile_people.user), "keep");
    unsigned list_revision = app_state.view.list.revision;
    unsigned people_seq = app_state.profile_people_seq;
    platform_unlock();

    // (a) An empty cache queues one composite preview job without touching the active page.
    CHECK(app_profile_previews_request("listener"));
    CHECK(app_profile_preview_loading(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    CHECK(!app_profile_preview_loading(PROFILE_PEOPLE_FOLLOWERS, "other"));
    platform_lock();
    CHECK(friends->count == 1);
    Job job = friends->jobs[friends->head];
    CHECK(app_state.view.list.request.kind == BROWSE_ALBUM_TRACKS);
    CHECK(!app_state.view.list.loading && app_state.view.list.revision == list_revision);
    CHECK(!strcmp(app_state.view.list.request.query, "keep"));
    CHECK(app_state.view.profile_people.kind == PROFILE_PEOPLE_FOLLOWING);
    CHECK(app_state.view.profile_people.loaded && !app_state.view.profile_people.loading);
    CHECK(app_state.view.profile_people.total == 3 && app_state.view.profile_people.revision == 9);
    CHECK(!strcmp(app_state.view.profile_people.user, "keep"));
    CHECK(app_state.profile_people_seq == people_seq);
    friends->count = 0;
    friends->head = 0;
    platform_unlock();
    CHECK(job.action == ACTION_PROFILE_PEOPLE && job.browse.kind == BROWSE_PROFILE_FOLLOWERS);
    CHECK(!strcmp(job.browse.query, "listener") && (job.value & preview_flag) != 0);

    ProfileCounts counts = {.followers_known = true, .following_known = true, .followers = 1, .following = 1};
    app_profile_social_seed("listener", NULL, &counts);
    platform_lock();
    CHECK(friends->count == 1);
    Job seeded = friends->jobs[friends->head];
    friends->count = 0;
    friends->head = 0;
    platform_unlock();
    CHECK(seeded.action == ACTION_PROFILE_PEOPLE && (seeded.value & preview_flag) != 0 &&
          !strcmp(seeded.browse.query, "listener"));

    // (b) Two fresh cache entries queue nothing.
    arm_profile_previews_test(friends);
    uint64_t now = platform_milliseconds();
    platform_lock();

    for (unsigned i = 0; i < 2; ++i) {
        ProfilePerson *people = calloc(1, sizeof(*people));
        CHECK(people != NULL);
        snprintf(people[0].user, sizeof(people[0].user), "person%u", i + 1);
        ProfilePeopleCacheEntry *entry = &app_state.profile_people_cache[i];
        *entry = (ProfilePeopleCacheEntry){.used = true,
                                           .kind = i == 0 ? PROFILE_PEOPLE_FOLLOWERS : PROFILE_PEOPLE_FOLLOWING,
                                           .fetched_ms = now,
                                           .last_used = ++app_state.profile_cache_clock,
                                           .count = 1,
                                           .people = people};
        copy_utf8(entry->user, sizeof(entry->user), "listener");
    }

    platform_unlock();
    CHECK(app_profile_previews_request("listener"));
    platform_lock();
    CHECK(friends->count == 0);
    platform_unlock();

    // A cached result completing after Back cannot replace the newly opened profile.
    Job late = {.action = ACTION_PROFILE_PEOPLE,
                .session = app_state.view.session_revision,
                .value = app_state.profile_people_seq,
                .browse = {.kind = BROWSE_PROFILE_FOLLOWERS, .query = "listener"}};
    app_state.view.profile_people.kind = PROFILE_PEOPLE_FOLLOWERS;
    copy_utf8(app_state.view.profile_people.user, sizeof(app_state.view.profile_people.user), "listener");
    app_state.view.list.request.kind = BROWSE_PROFILE_PLAYLISTS;
    worker_run_profile(&late);
    CHECK(app_state.view.list.request.kind == BROWSE_PROFILE_PLAYLISTS);
    CHECK(app_state.view.profile_people.loaded);

    // (c) A fresh kind plus a backed-off kind queues nothing and reports only that kind backed off.
    arm_profile_previews_test(friends);
    ProfilePerson *follower = calloc(1, sizeof(*follower));
    CHECK(follower != NULL);
    snprintf(follower[0].user, sizeof(follower[0].user), "follower");
    now = platform_milliseconds();
    platform_lock();
    ProfilePeopleCacheEntry *fresh = &app_state.profile_people_cache[0];
    *fresh = (ProfilePeopleCacheEntry){.used = true,
                                       .kind = PROFILE_PEOPLE_FOLLOWERS,
                                       .fetched_ms = now,
                                       .last_used = ++app_state.profile_cache_clock,
                                       .count = 1,
                                       .people = follower};
    copy_utf8(fresh->user, sizeof(fresh->user), "listener");
    app_state.view.profile_people.kind = PROFILE_PEOPLE_FOLLOWING;
    app_state.view.profile_people.retry_ms = now + PROFILE_RETRY_LIMIT_MS;
    copy_utf8(app_state.view.profile_people.user, sizeof(app_state.view.profile_people.user), "listener");
    platform_unlock();
    CHECK(!app_profile_previews_backed_off(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    CHECK(app_profile_previews_backed_off(PROFILE_PEOPLE_FOLLOWING, "listener"));
    CHECK(app_profile_previews_request("listener"));
    platform_lock();
    CHECK(friends->count == 0);
    platform_unlock();

    // (d) The accessor reads bounded rows from either cache entry without a navigation.
    arm_profile_previews_test(friends);
    ProfilePerson *people = calloc(7, sizeof(*people));
    CHECK(people != NULL);

    for (unsigned i = 0; i < 7; ++i) {
        snprintf(people[i].user, sizeof(people[i].user), "person%u", i + 1);
        snprintf(people[i].name, sizeof(people[i].name), "Person %u", i + 1);
        people[i].kind = PROFILE_PERSON_PROFILE;
    }

    now = platform_milliseconds();
    platform_lock();
    ProfilePeopleCacheEntry *entry = &app_state.profile_people_cache[0];
    *entry = (ProfilePeopleCacheEntry){.used = true,
                                       .kind = PROFILE_PEOPLE_FOLLOWERS,
                                       .fetched_ms = now,
                                       .last_used = ++app_state.profile_cache_clock,
                                       .count = 7,
                                       .people = people};
    copy_utf8(entry->user, sizeof(entry->user), "listener");
    platform_unlock();

    ProfilePerson out[8] = {0};
    CHECK(app_profile_previews_people(PROFILE_PEOPLE_FOLLOWERS, "listener", out, 6) == 6);
    CHECK(!strcmp(out[0].user, "person1") && !strcmp(out[5].user, "person6"));
    CHECK(app_profile_previews_people(PROFILE_PEOPLE_FOLLOWERS, "listener", out, 3) == 3);
    CHECK(!strcmp(out[2].user, "person3"));
    CHECK(app_profile_previews_people(PROFILE_PEOPLE_FOLLOWERS, "listener", out, 8) == 7);
    CHECK(app_profile_previews_people(PROFILE_PEOPLE_FOLLOWING, "listener", out, 6) == 0);
    CHECK(app_profile_previews_people(PROFILE_PEOPLE_FOLLOWERS, "unknown", out, 6) == 0);
    CHECK(app_profile_previews_people(PROFILE_PEOPLE_FOLLOWERS, "listener", out, 0) == 0);

    // A preview trigger never supersedes a queued full list request or invalidates its sequence.
    arm_profile_previews_test(friends);
    CHECK(app_profile_people_open(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    CHECK(!app_profile_previews_request("listener"));
    platform_lock();
    CHECK(friends->count == 1);
    Job full = friends->jobs[friends->head];
    CHECK(full.action == ACTION_PROFILE_PEOPLE && (full.value & preview_flag) == 0);
    CHECK(app_state.view.profile_people.loading);
    friends->count = 0;
    friends->head = 0;
    platform_unlock();

    platform_lock();
    unsigned old_session = app_state.view.session_revision;
    platform_unlock();
    arm_profile_previews_test(friends);
    Job stale = {.action = ACTION_PROFILE_PEOPLE,
                 .browse = {.kind = BROWSE_PROFILE_FOLLOWERS},
                 .value = preview_flag,
                 .session = old_session};
    copy_utf8(stale.browse.query, sizeof(stale.browse.query), "listener");
    worker_run_profile(&stale);
    CHECK(!app_profile_previews_backed_off(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    CHECK(!app_profile_previews_backed_off(PROFILE_PEOPLE_FOLLOWING, "listener"));

    platform_lock();
    friends->running = false;
    friends->active = false;
    friends->count = 0;
    friends->head = 0;
    platform_unlock();
    app_reset_session();
}

static TEST_NOINLINE void test_profile_previews_dedup_and_submit_backoff(void) {
    if (!friends_available()) {
        return;
    }

    const unsigned preview_flag = 1u << 31;
    Worker *friends = &app_state.workers[LANE_FRIENDS];
    wait_for_worker(friends);
    arm_profile_previews_test(friends);
    unsigned capacity = friends->capacity;
    CHECK(app_lane_for(ACTION_PROFILE_PEOPLE) == LANE_FRIENDS);

    // Repeated layout requests for the same profile keep a single queued preview.
    CHECK(app_profile_previews_request("listener"));
    platform_lock();
    CHECK(friends->count == 1);
    Job first = friends->jobs[friends->head];
    platform_unlock();
    CHECK(first.action == ACTION_PROFILE_PEOPLE && (first.value & preview_flag) != 0);
    CHECK(!app_profile_previews_request("listener"));
    platform_lock();
    CHECK(friends->count == 1);
    platform_unlock();

    // A newer profile supersedes the older pending preview instead of being dropped.
    CHECK(app_profile_previews_request("other"));
    platform_lock();
    CHECK(friends->count == 1);
    Job replaced = friends->jobs[friends->head];
    platform_unlock();
    CHECK(replaced.action == ACTION_PROFILE_PEOPLE && (replaced.value & preview_flag) != 0);
    CHECK(!strcmp(replaced.browse.query, "other"));
    CHECK((replaced.value & ~preview_flag) != (first.value & ~preview_flag));

    // Failed scheduling records a short backoff and blocks repeated layout submissions.
    platform_lock();
    friends->count = 0;
    friends->head = 0;
    friends->capacity = 0;
    platform_unlock();
    CHECK(!app_profile_previews_request("listener"));
    platform_lock();
    friends->capacity = capacity;
    CHECK(friends->count == 0);
    platform_unlock();
    CHECK(app_profile_previews_backed_off(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    CHECK(app_profile_previews_backed_off(PROFILE_PEOPLE_FOLLOWING, "listener"));
    CHECK(!app_profile_previews_backed_off(PROFILE_PEOPLE_FOLLOWERS, "other"));
    CHECK(!app_profile_previews_request("listener"));
    platform_lock();
    CHECK(friends->count == 0);
    platform_unlock();

    arm_profile_previews_test(friends);
    CHECK(!app_profile_previews_backed_off(PROFILE_PEOPLE_FOLLOWERS, "listener"));
    platform_lock();
    friends->running = false;
    friends->active = false;
    friends->count = 0;
    friends->head = 0;
    platform_unlock();
    app_reset_session();
}

static TEST_NOINLINE void test_profile_fetch_session_guard(void) {
    if (!friends_available()) {
        return;
    }

    Worker *friends = &app_state.workers[LANE_FRIENDS];
    wait_for_worker(friends);
    app_reset_session();
    unsigned stale_session = app_state.view.session_revision;
    app_reset_session();

    platform_lock();
    friends->running = true;
    friends->head = 0;
    friends->count = 0;
    app_state.view.authenticated = true;
    app_state.view.friends.connected = true;
    app_state.view.profile.loaded = true;
    copy_utf8(app_state.view.profile.id, sizeof(app_state.view.profile.id), "listener");

    uint64_t now = platform_milliseconds();
    ProfileSocialCacheEntry *social = &app_state.profile_social_cache[0];
    *social = (ProfileSocialCacheEntry){.used = true,
                                        .fetched_ms = now,
                                        .last_used = ++app_state.profile_cache_clock,
                                        .followers_known = true,
                                        .following_known = true,
                                        .followers = 12,
                                        .following = 7};
    copy_utf8(social->user, sizeof(social->user), "friend");
    copy_utf8(social->id, sizeof(social->id), "friend");
    copy_utf8(social->name, sizeof(social->name), "Friend");
    platform_unlock();

    ProfileCounts counts = {.followers_known = true, .followers = 5};
    app_profile_social_seed_for_session("staleuser", NULL, &counts, stale_session);
    CHECK(!app_profile_social_request_for_session("friend", stale_session));
    app_profile_social_failure_for_session("friend", "Spotify returned 429", stale_session);
    CHECK(!app_profile_social_backed_off("friend"));
    platform_lock();
    CHECK(friends->count == 0);
    CHECK(app_state.view.profile_social.user[0] == 0);

    for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
        CHECK(!app_state.profile_social_cache[i].used ||
              strcmp(app_state.profile_social_cache[i].user, "staleuser") != 0);
    }

    platform_unlock();

    Spotify spotify = {0};
    BrowseRequest profile = {.kind = BROWSE_PROFILE_PLAYLISTS};
    copy_utf8(profile.query, sizeof(profile.query), "friend");
    Job stale_job = {.action = ACTION_BROWSE,
                     .browse = profile,
                     .session = stale_session,
                     .browse_seq = app_state.browse_seq};
    content_handle_browse(&spotify, &stale_job);
    platform_lock();
    CHECK(friends->count == 0);
    CHECK(app_state.view.viewed_profile.id[0] == 0);
    CHECK(app_state.view.profile_social.user[0] == 0);
    platform_unlock();

    platform_lock();
    friends->running = false;
    friends->active = false;
    friends->count = 0;
    friends->head = 0;
    platform_unlock();
    app_reset_session();
}

static TEST_NOINLINE void test_memory_bounds(void) {
    CHECK(LIST_LIMIT <= 1500);
    CHECK(LIKES_LIMIT <= 500);
    CHECK(PLAYLISTS_LIMIT <= 250);
    CHECK(PLAY_ORDER_LIMIT <= 128);
    CHECK(UP_NEXT_LIMIT <= 50);
    CHECK(TRACK_CACHE_SLOTS <= 1);
    CHECK(TRACK_CACHE_ITEM_LIMIT <= 150);
    CHECK(DETAIL_CACHE_LIMIT <= 2);
    CHECK(sizeof(CatalogItem) <= 1600);
    // NOTE: 24 bytes above the original bound held the sidebar, Home and playlist cache
    // timestamps; the profile follower/following snapshot window with signed Facebook avatar
    // URLs needs the rest, and the profile header/cache entries use the same 1024-byte URL bound.
    // The search best match is one more catalog item in the page and the view.
    CHECK(sizeof(AppState) <= 1660000);

    app_reset_session();

    BrowsePage *page = calloc(1, sizeof(*page));
    CHECK(page != NULL);

    BrowseRequest first = {.kind = BROWSE_ALBUM_TRACKS, .id = "memtestalbum0000000001"};
    page->count = BROWSE_PAGE_SIZE;
    page->limit = BROWSE_PAGE_SIZE;
    page->total = BROWSE_PAGE_SIZE * 30;
    page->has_next = true;

    platform_lock();

    for (unsigned i = 0; i < 30; ++i) {
        page->offset = i * BROWSE_PAGE_SIZE;
        CHECK(app_collection_store(&first, page, i > 0));
    }

    CHECK(app_state.collection_count == BROWSE_PAGE_SIZE * 30);
    CHECK(app_state.collection_capacity > 256);

    BrowseRequest second = {.kind = BROWSE_ALBUM_TRACKS, .id = "memtestalbum0000000002"};
    *page = (BrowsePage){.count = 5, .limit = 5, .total = 5};
    CHECK(app_collection_store(&second, page, false));
    CHECK(app_state.collection_count == 5);
    CHECK(app_state.collection_capacity == 64);

    *page = (BrowsePage){0};
    CHECK(app_collection_store(&second, page, false));
    CHECK(app_state.collection == NULL && app_state.collection_capacity == 0 &&
          app_state.collection_count == 0);

    app_state.likes = calloc(4, sizeof(*app_state.likes));
    CHECK(app_state.likes != NULL);
    app_state.likes_capacity = 4;
    app_state.likes_count = 4;

    Worker *content = &app_state.workers[LANE_CONTENT];
    content->running = true;
    app_state.view.authenticated = true;
    platform_unlock();

    CHECK(app_browse(BROWSE_PLAYLISTS, NULL));

    platform_lock();
    content->running = false;
    content->count = 0;
    CHECK(app_state.likes == NULL && app_state.likes_capacity == 0 && app_state.likes_count == 0);

    app_state.play_order = calloc(4, sizeof(*app_state.play_order));
    CHECK(app_state.play_order != NULL);
    app_state.play_order_capacity = 4;
    app_state.play_order_count = 4;

    app_state.order = calloc(4, sizeof(*app_state.order));
    CHECK(app_state.order != NULL);
    app_state.order_capacity = 4;

    app_state.playlists = calloc(4, sizeof(*app_state.playlists));
    CHECK(app_state.playlists != NULL);
    app_state.playlist_capacity = 4;
    app_state.view.playlists.count = 4;
    platform_unlock();

    free(page);
    app_reset_session();

    platform_lock();
    CHECK(app_state.collection == NULL && app_state.collection_capacity == 0 &&
          app_state.collection_count == 0);
    CHECK(app_state.order == NULL && app_state.order_capacity == 0);
    CHECK(app_state.likes == NULL && app_state.likes_capacity == 0 && app_state.likes_count == 0);
    CHECK(app_state.play_order == NULL && app_state.play_order_capacity == 0 &&
          app_state.play_order_count == 0);
    CHECK(app_state.playlists == NULL && app_state.playlist_capacity == 0);

    for (unsigned i = 0; i < TRACK_CACHE_SLOTS; ++i) {
        CHECK(app_state.track_cache[i].items == NULL);
    }

    platform_unlock();
}

static TEST_NOINLINE void test_native_text_editing(void) {
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    view.authenticated = true;
    scene_layout(&scene, &view, 1280, 800);
    scene.focus = HIT_SEARCH;

    CHECK(scene_input(&scene, "hello world", 11));
    CHECK(scene.search_input.cursor == 11 && scene.search_input.anchor == 11);
    CHECK(scene_key(&scene, &view, KEY_LEFT, false));
    CHECK(scene_key(&scene, &view, KEY_LEFT, false));
    CHECK(scene.search_input.cursor == 9);
    CHECK(scene_input(&scene, "X", 1));
    CHECK(!strcmp(scene.query, "hello worXld") && scene.search_input.cursor == 10);
    CHECK(scene_key(&scene, &view, KEY_DELETE, false));
    CHECK(!strcmp(scene.query, "hello worXd"));
    CHECK(scene_key(&scene, &view, KEY_BACKSPACE, false));
    CHECK(!strcmp(scene.query, "hello word") && scene.search_input.cursor == 9);
    CHECK(scene_key(&scene, &view, KEY_HOME, false) && scene.search_input.cursor == 0);
    CHECK(scene_key(&scene, &view, KEY_END, false) && scene.search_input.cursor == 10);

    CHECK(scene_key_mods(&scene, &view, KEY_LEFT, false, true));
    CHECK(scene.search_input.cursor == 6);
    CHECK(scene_key_mods(&scene, &view, KEY_LEFT, false, true));
    CHECK(scene.search_input.cursor == 0);
    CHECK(scene_key_mods(&scene, &view, KEY_RIGHT, false, true));
    CHECK(scene.search_input.cursor == 6);
    CHECK(scene_key(&scene, &view, KEY_END, false));
    CHECK(scene_key_mods(&scene, &view, KEY_BACKSPACE, false, true));
    CHECK(!strcmp(scene.query, "hello "));
    CHECK(scene_key(&scene, &view, KEY_HOME, false));
    CHECK(scene_key_mods(&scene, &view, KEY_DELETE, false, true));
    CHECK(!scene.query[0] && scene.search_input.cursor == 0);

    platform_lock();
    app_state.view.authenticated = true;
    platform_unlock();

    UiController controller;
    ui_controller_init(&controller, 1000);
    controller.scene.focus = HIT_SEARCH;
    ui_controller_layout(&controller, 1280, 800);
    CHECK(ui_controller_text(&controller, "Björk ♫", strlen("Björk ♫")));
    CHECK(ui_controller_key(&controller, KEY_LEFT, false, 1010));
    CHECK(ui_controller_key(&controller, KEY_LEFT, true, 1020));
    char copied[SEARCH_CAPACITY] = {0};
    CHECK(ui_controller_copy(&controller, copied, sizeof(copied), false) && !strcmp(copied, " "));
    CHECK(ui_controller_shortcut(&controller, 'a', true) == UI_SHORTCUT_HANDLED);
    CHECK(controller.scene.select_all);
    CHECK(ui_controller_key(&controller, KEY_LEFT, false, 1030));
    CHECK(controller.scene.search_input.cursor == 0 && !controller.scene.select_all);
    CHECK(ui_controller_shortcut(&controller, 'a', true) == UI_SHORTCUT_HANDLED);
    CHECK(ui_controller_key(&controller, KEY_RIGHT, false, 1040));
    CHECK(controller.scene.search_input.cursor == strlen("Björk ♫") && !controller.scene.select_all);
    CHECK(ui_controller_shortcut(&controller, 'c', true) == UI_SHORTCUT_COPY_SEARCH);
    CHECK(ui_controller_shortcut(&controller, 'a', true) == UI_SHORTCUT_HANDLED);
    CHECK(ui_controller_copy(&controller, copied, sizeof(copied), false) && !strcmp(copied, "Björk ♫"));
    CHECK(ui_controller_key(&controller, KEY_HOME, false, 1050));
    CHECK(ui_controller_key(&controller, KEY_RIGHT, true, 1060));
    CHECK(ui_controller_copy(&controller, copied, sizeof(copied), true) && !strcmp(copied, "B"));
    CHECK(!strcmp(controller.scene.query, "jörk ♫"));

    controller.scene.focus = HIT_LIST_FILTER;
    CHECK(ui_controller_text(&controller, "one two", 7));
    CHECK(ui_controller_key(&controller, KEY_LEFT, false, 1070));
    CHECK(ui_controller_key(&controller, KEY_DELETE, false, 1080));
    CHECK(!strcmp(controller.scene.list_filter, "one tw"));
    CHECK(ui_controller_shortcut(&controller, 'a', true) == UI_SHORTCUT_HANDLED);
    CHECK(ui_controller_copy(&controller, copied, sizeof(copied), true) && !strcmp(copied, "one tw"));
    CHECK(!controller.scene.list_filter[0]);

    controller.scene.focus = HIT_SEARCH;
    CHECK(ui_controller_text(&controller, "hi", 2));
    CHECK(ui_controller_shortcut(&controller, 'a', true) == UI_SHORTCUT_HANDLED);
    ui_controller_layout(&controller, 1280, 800);

    Canvas canvas;
#ifdef _WIN32
    WindowsCanvas backend = {0};
    HDC paint = CreateCompatibleDC(NULL);
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = 1280;
    info.bmiHeader.biHeight = -800;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *data = NULL;
    HBITMAP image = CreateDIBSection(paint, &info, DIB_RGB_COLORS, &data, NULL, 0);
    CHECK(paint && image && data);
    HGDIOBJ previous = SelectObject(paint, image);
    uint32_t *pixels = data;
    unsigned stride = 1280;
    WindowsBuffer buffer = {.dc = paint, .pixels = pixels, .width = 1280, .height = 800};
    windows_canvas_begin(&backend, &buffer, 1.0f, &canvas);
#else
    LinuxCanvas backend = {0};
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 800);
    cairo_t *paint = cairo_create(surface);
    linux_canvas_begin(&backend, paint, &canvas);
    uint32_t *pixels = (uint32_t *)cairo_image_surface_get_data(surface);
    unsigned stride = (unsigned)cairo_image_surface_get_stride(surface) / 4;
#endif

    scene_draw(&controller.scene, controller.snapshot, &canvas);
#ifdef _WIN32
    GdiFlush();
#else
    cairo_surface_flush(surface);
#endif
    Rect search_rect = controller.scene.search;
    float input_y = search_rect.y + 6.0f;
    float input_h = search_rect.h - 12.0f;
    unsigned sample_y = (unsigned)(input_y + (input_h - 18.0f) * 0.5f + 1.0f);
    unsigned text_x = (unsigned)(search_rect.x + 39.0f);
    unsigned empty_x = (unsigned)(search_rect.x + search_rect.w - 48.0f);
    CHECK((pixels[sample_y * stride + text_x] & 0xffffffu) == DARK_TEXT_SELECTION);
    CHECK((pixels[sample_y * stride + empty_x] & 0xffffffu) == DARK_TILE);

    CHECK(ui_controller_shortcut(&controller, 'u', true) == UI_SHORTCUT_HANDLED);
    controller.scene.select_all = true;
    scene_draw(&controller.scene, controller.snapshot, &canvas);
#ifdef _WIN32
    GdiFlush();
#else
    cairo_surface_flush(surface);
#endif
    CHECK((pixels[sample_y * stride + text_x] & 0xffffffu) == DARK_TILE);

#ifdef _WIN32
    windows_canvas_destroy(&backend);
    SelectObject(paint, previous);
    DeleteObject(image);
    DeleteDC(paint);
#else
    linux_canvas_end(&backend);
    linux_canvas_destroy(&backend);
    cairo_destroy(paint);
    cairo_surface_destroy(surface);
#endif

    ui_controller_destroy(&controller);
    app_reset_session();
}

static TEST_NOINLINE void test_home_see_all(void) {
    Scene scene;
    scene_init(&scene);
    View view = {.authenticated = true, .recent_count = 5};
    view.library[1].count = 5;
    view.library[2].count = 5;
    HitId recent = (HitId)(HIT_HOME_ALL_FIRST + 5);
    HitId playlists = (HitId)(HIT_HOME_ALL_FIRST + 6);
    HitId albums = (HitId)(HIT_HOME_ALL_FIRST + 7);
    HitId last = (HitId)(HIT_CARD_FIRST + 5 * HOME_SHELF_COLUMNS + BROWSE_PAGE_SIZE - 1);

    scene_layout(&scene, &view, 1280, 1800);
    CHECK(!scene.hits[recent].enabled && !scene.hits[playlists].enabled && !scene.hits[albums].enabled);

    view.recent_count = 6;
    view.library[1].count = 6;
    view.library[2].count = 6;
    scene_layout(&scene, &view, 1280, 1800);
    CHECK(scene.hits[recent].enabled && scene.hits[playlists].enabled && scene.hits[albums].enabled);
    Rect button = scene.hits[recent].rect;
    CHECK(scene_hit(&scene, button.x + 8, button.y + 8) == recent);

    view.recent_count = BROWSE_PAGE_SIZE;
    scene_activate(&scene, &view, recent);
    scene_layout(&scene, &view, 1280, 1800);
    Rect card = scene.hits[last].rect;
    CHECK(card.h > card.w);
    Rect grid = scene.hits[HIT_CATEGORY_GRID].rect;
    Rect toggle = scene.hits[HIT_CATEGORY_LIST].rect;
    CHECK(grid.x + grid.w <= toggle.x);
    CHECK(scene_hit(&scene, grid.x + 12, grid.y + 12) == HIT_CATEGORY_GRID);
    CHECK(scene_hit(&scene, toggle.x + 12, toggle.y + 12) == HIT_CATEGORY_LIST);

    scene_activate(&scene, &view, HIT_CATEGORY_LIST);
    scene_layout(&scene, &view, 1280, 1800);
    Rect row = scene.hits[last].rect;
    CHECK(row.w > card.w && row.h == 64);
    CHECK(scene.hits[last].enabled && scene_hit(&scene, row.x + 10, row.y + 10) == last);
    CHECK(scene_home_item(&view, last - HIT_CARD_FIRST) == &view.recent[BROWSE_PAGE_SIZE - 1]);
    CHECK(!scene.hits[playlists].enabled && !scene.hits[HIT_HOME_QUICK_FIRST].enabled);

    scene_activate(&scene, &view, HIT_BACK);
    copy_utf8(view.library[2].items[0].owner_id, sizeof(view.library[2].items[0].owner_id), "spotify");
    copy_utf8(view.library[2].items[0].title, sizeof(view.library[2].items[0].title), "Release Radar");
    scene_layout(&scene, &view, 1280, 1800);
    CHECK(!scene.hits[last].enabled && !scene.hits[playlists].enabled);
    CHECK(scene.hits[recent].enabled);

    view.daily_mix_count = 6;
    view.discover_mix_count = 12;
    scene_layout(&scene, &view, 1280, 1800);
    CHECK(scene.hits[HIT_HOME_ALL_FIRST + 1].enabled && scene.hits[HIT_HOME_ALL_FIRST + 2].enabled);

    scene_activate(&scene, &view, (HitId)(HIT_HOME_ALL_FIRST + 2));
    scene_layout(&scene, &view, 1280, 1800);
    CHECK(!scene.category_list);
    CHECK(scene.hits[HIT_CARD_FIRST + 2 * HOME_SHELF_COLUMNS + 11].enabled);

    scene_activate(&scene, &view, HIT_CATEGORY_LIST);
    scene_layout(&scene, &view, 1280, 1800);
    scene_activate(&scene, &view, HIT_CATEGORY_GRID);
    scene_layout(&scene, &view, 1280, 1800);
    CHECK(scene.hits[HIT_CARD_FIRST + 2 * HOME_SHELF_COLUMNS + 11].rect.h > 64);
    CHECK(!scene.hits[HIT_CARD_FIRST + HOME_SHELF_COLUMNS].enabled);
}

static TEST_NOINLINE void test_compact_library_and_home(void) {
    Scene scene;
    scene_init(&scene);
    View view = {.authenticated = true, .recent_count = 8};
    const unsigned widths[] = {960, 1080, 1280, 1600};

    for (unsigned i = 0; i < sizeof(widths) / sizeof(widths[0]); ++i) {
        scene_layout(&scene, &view, widths[i], 800);
        Rect playlists = scene.hits[HIT_PLAYLISTS].rect;
        Rect albums = scene.hits[HIT_ALBUMS].rect;
        Rect artists = scene.hits[HIT_ARTISTS].rect;

        CHECK(playlists.x + playlists.w < albums.x && albums.x + albums.w < artists.x);
        CHECK(artists.w >= 48 && artists.x + artists.w <= scene.sidebar.w - 10);
        CHECK(scene_hit(&scene, artists.x + artists.w - 1, artists.y + 10) == HIT_ARTISTS);

        unsigned first = HIT_CARD_FIRST + 5 * HOME_SHELF_COLUMNS;
        Rect left = scene.hits[first].rect;
        Rect right = left;

        for (unsigned j = 1; j < HOME_SHELF_COLUMNS && scene.hits[first + j].enabled; ++j) {
            right = scene.hits[first + j].rect;
        }

        CHECK(left.x + 8 == scene.hits[HIT_HOME_QUICK_FIRST].rect.x);
        CHECK(fabsf(right.x + right.w - 8 - (scene.content.x + scene.content.w - 24)) < 1);
    }
}

static TEST_NOINLINE void test_announcement_layout(void) {
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    view.authenticated = true;
    view.announcement = (Announcement){.key = "test:1", .dismissible = true};
    scene_layout(&scene, &view, 960, 640);

    Rect banner = scene.announcement;
    Rect close = scene.hits[HIT_DISMISS_ANNOUNCEMENT].rect;
    CHECK(banner.y == scene.header.h && banner.y + banner.h < scene.content.y);
    CHECK(scene_hit(&scene, close.x + 18, close.y + 18) == HIT_DISMISS_ANNOUNCEMENT);

    view.announcement.dismissible = false;
    scene_layout(&scene, &view, 960, 640);
    CHECK(!scene.hits[HIT_DISMISS_ANNOUNCEMENT].enabled);

    view.announcement = (Announcement){0};
    scene_layout(&scene, &view, 960, 640);
    CHECK(scene.content.y == scene.header.h);
}

static TEST_NOINLINE void test_status_notice(void) {
    Scene scene;
    scene_init(&scene);
    View view = app_snapshot();
    view.authenticated = true;
    copy_utf8(view.status, sizeof(view.status), "Saved to your library");
    scene_layout(&scene, &view, 960, 640);

    Rect notice = scene.hits[HIT_DISMISS_STATUS].rect;
    CHECK(fabsf((notice.x + notice.w * 0.5f) - 960.0f * 0.5f) < 0.5f);
    CHECK(scene_hit(&scene, notice.x + 10, notice.y + 10) == HIT_DISMISS_STATUS);
    CHECK(scene_hit(&scene, notice.x + notice.w - 20, notice.y + 18) == HIT_DISMISS_STATUS);

    app_set_status(view.session_revision, "Newer message");
    scene_activate(&scene, &view, HIT_DISMISS_STATUS);
    app_snapshot_into(&view);
    CHECK(!strcmp(view.status, "Newer message"));

    scene_activate(&scene, &view, HIT_DISMISS_STATUS);
    app_snapshot_into(&view);
    CHECK(!view.status[0]);
    view.authenticated = true;
    scene_layout(&scene, &view, 960, 640);
    CHECK(!scene.hits[HIT_DISMISS_STATUS].enabled);
}

static TEST_NOINLINE void test_rejected_song_search(void) {
    platform_lock();
    bool authenticated = app_state.view.authenticated;
    app_state.view.authenticated = true;
    app_state.shutting_down = true;
    platform_unlock();

    CHECK(!app_rec_seed_search("example", SEARCH_SONGS));

    platform_lock();
    CHECK(!app_state.view.rec_seed_browser.loading);
    CHECK(app_state.view.rec_seed_browser.error[0]);
    app_state.shutting_down = false;
    app_state.view.authenticated = authenticated;
    platform_unlock();

    CHECK(app_rec_seed_search("", SEARCH_SONGS));
}

static TEST_NOINLINE void test_mix_builder_scene(void) {
    Scene scene;
    scene_init(&scene);
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);

    view->authenticated = true;
    view->recent_count = 3;
    view->recent[0] = (CatalogItem){.kind = ITEM_TRACK,
                                    .id = "seedtrack0000000000001",
                                    .title = "Track One",
                                    .detail = "Artist One",
                                    .playable = true};
    view->recent[1] = (CatalogItem){.kind = ITEM_TRACK,
                                    .id = "seedtrack0000000000002",
                                    .title = "Track Two",
                                    .detail = "Artist Two",
                                    .playable = true};

    view->recent[2] =
        (CatalogItem){.kind = ITEM_TRACK, .id = "seedtrack0000000000003", .title = "Track Three"};

    scene_layout(&scene, view, 1280, 800);

    Rect mix_btn = scene.hits[HIT_MIX_BUILDER].rect;
    CHECK(scene.hits[HIT_MIX_BUILDER].enabled);
    CHECK(mix_btn.y + mix_btn.h < scene.hits[HIT_LIBRARY_COLLAPSE].rect.y);
    CHECK(scene_hit(&scene, mix_btn.x + 12, mix_btn.y + 12) == HIT_MIX_BUILDER);

    scene.library_collapsed = true;
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.hits[HIT_MIX_BUILDER].enabled);
    CHECK(scene.hits[HIT_MIX_BUILDER].rect.y + scene.hits[HIT_MIX_BUILDER].rect.h <
          scene.hits[HIT_LIBRARY_COLLAPSE].rect.y);
    scene.library_collapsed = false;
    scene_layout(&scene, view, 1280, 800);

    scene_activate(&scene, view, HIT_MIX_BUILDER);
    scene_layout(&scene, view, 1280, 800);
    CHECK(!scene.home && scene.section == BROWSE_MIX_BUILDER);
    CHECK(scene.hits[HIT_BUILDER_SEARCH].enabled);
    CHECK(scene.hits[HIT_BUILDER_TAB_SONGS].enabled);
    CHECK(scene.hits[HIT_BUILDER_TAB_PLAYLISTS].enabled);
    CHECK(scene.hits[HIT_BUILDER_TAB_ALBUMS].enabled);
    CHECK(scene.hits[HIT_BUILDER_RESULT_FIRST].enabled);

    Rect result = scene.hits[HIT_BUILDER_RESULT_FIRST].rect;
    float button_x = result.x + result.w - 50;
    float button_y = result.y + result.h / 2;
    CHECK(scene_hit(&scene, button_x, button_y) == HIT_BUILDER_RESULT_FIRST);
    scene_press(&scene, view, button_x, button_y, 100);
    CHECK(scene.pressed == HIT_BUILDER_RESULT_FIRST);
    scene_release(&scene, view, button_x, button_y);
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.hits[HIT_BUILDER_RESULT_FIRST].rect.y == result.y);
    CHECK(scene.pressed == HIT_NONE);
    CHECK(scene.builder_draft.seed_count == 1);
    CHECK(rec_engine_has_seed(&scene.builder_draft, "seedtrack0000000000001"));
    CHECK(scene.hits[HIT_BUILDER_REMOVE_SEED_FIRST].enabled);

    scene_activate(&scene, view, HIT_BUILDER_RESULT_FIRST + 1);
    scene_layout(&scene, view, 1280, 800);
    scene_activate(&scene, view, HIT_BUILDER_RESULT_FIRST + 2);
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.builder_draft.seed_count == 3);
    CHECK(scene.hits[HIT_BUILDER_RESULT_FIRST].rect.y == result.y);

    scene_activate(&scene, view, HIT_BUILDER_RESULT_FIRST + 2);
    scene_layout(&scene, view, 1280, 800);
    scene_activate(&scene, view, HIT_BUILDER_RESULT_FIRST + 1);
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.builder_draft.seed_count == 1);
    CHECK(scene.hits[HIT_BUILDER_RESULT_FIRST].rect.y == result.y);

    for (unsigned i = 1; i < REC_SEED_LIMIT; ++i) {
        CatalogItem extra = {.kind = ITEM_TRACK};
        snprintf(extra.id, sizeof(extra.id), "%022u", i);
        CHECK(rec_engine_toggle_seed(&scene.builder_draft, &extra));
    }

    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.hits[HIT_BUILDER_RESULT_FIRST].enabled);
    CHECK(!scene.hits[HIT_BUILDER_RESULT_FIRST + 1].enabled);
    scene.builder_draft.seed_count = 1;
    scene_layout(&scene, view, 1280, 800);

    scene_activate(&scene, view, HIT_BUILDER_REMOVE_SEED_FIRST);
    CHECK(scene.builder_draft.seed_count == 0);

    scene_activate(&scene, view, HIT_BUILDER_TAB_PLAYLISTS);
    CHECK(scene.builder_search_filter == SEARCH_PLAYLISTS);

    UiController ctl;
    ui_controller_init(&ctl, 1);
    ctl.scene = scene;
    Rect sb = ctl.scene.hits[HIT_BUILDER_SEARCH].rect;
    scene_press(&ctl.scene, view, sb.x + 20.0f, sb.y + sb.h * 0.5f, 50);
    CHECK(ctl.scene.focus == HIT_BUILDER_SEARCH);
    CHECK(ui_controller_is_editing(&ctl));
    CHECK(ui_controller_text(&ctl, "radiohead", 9));
    CHECK(!strcmp(ctl.scene.builder_search, "radiohead"));
    scene = ctl.scene;
    ui_controller_destroy(&ctl);

    scene_layout(&scene, view, 1280, 800);
    Rect disc = scene.hits[HIT_BUILDER_SLIDER_DISCOVERY].rect;
    scene_press(&scene, view, disc.x + disc.w * 0.8f, disc.y + disc.h * 0.5f, 100);
    CHECK(scene.dragging == HIT_BUILDER_SLIDER_DISCOVERY);
    CHECK(scene.builder_draft.discovery >= 75 && scene.builder_draft.discovery <= 85);
    scene_release(&scene, view, disc.x + disc.w * 0.8f, disc.y + disc.h * 0.5f);
    CHECK(scene.dragging == HIT_NONE);

    scene_activate(&scene, view, HIT_BACK);
    CHECK(scene.home);

    platform_lock();
    app_state.view.rec_preview.ready = true;
    app_state.view.rec_preview.count = 2;

    if (!app_state.rec_preview_tracks) {
        app_state.rec_preview_tracks = calloc(REC_RESULT_LIMIT, sizeof(*app_state.rec_preview_tracks));
    }

    CHECK(app_state.rec_preview_tracks != NULL);
    snprintf(app_state.rec_preview_tracks[0].id, 23, "seedtrack0000000000001");
    snprintf(app_state.rec_preview_tracks[0].title, 96, "Track One");
    snprintf(app_state.rec_preview_tracks[0].detail, 96, "Artist One");
    app_state.rec_preview_tracks[0].playable = true;
    snprintf(app_state.rec_preview_tracks[1].id, 23, "seedtrack0000000000002");
    snprintf(app_state.rec_preview_tracks[1].title, 96, "Track Two");
    snprintf(app_state.rec_preview_tracks[1].detail, 96, "Artist Two");
    app_state.rec_preview_tracks[1].playable = true;
    platform_unlock();

    CHECK(app_rec_pin_home("Sound Lab · Track One"));
    app_snapshot_into(view);
    view->authenticated = true;
    CHECK(view->custom_home_count == 1);
    CHECK(view->custom_home[0].kind == ITEM_PLAYLIST);
    CHECK(!strcmp(view->custom_home[0].title, "Sound Lab · Track One"));

    scene_layout(&scene, view, 1280, 800);
    CHECK(scene_home_item(view, 0) != NULL);
    CHECK(scene.home_headings[0] > -9000.0f);

    scene_activate(&scene, view, (HitId)(HIT_CARD_FIRST));
    app_snapshot_into(view);
    CHECK(!scene.home && scene.section == BROWSE_SONG_RADIO);
    CHECK(view->list.loaded && view->list.count == 2);

    CHECK(
        app_custom_mix_remove_track(view->list.request.id, view->list.request.title, view->list.rows[0].id));
    app_snapshot_into(view);
    CHECK(view->list.count == 1);

    CHECK(app_remove_custom_mix_by_id(view->list.request.id, view->list.request.title));
    app_snapshot_into(view);
    CHECK(view->custom_home_count == 0);

    platform_lock();
    if (!app_state.playlists) {
        app_state.playlists = calloc(PLAYLISTS_LIMIT, sizeof(*app_state.playlists));
    }
    CHECK(app_state.playlists != NULL);
    snprintf(app_state.playlists[0].title, 256, "Late Night Jazz");
    snprintf(app_state.playlists[1].title, 256, "Morning Metal");
    app_state.view.playlists.count = 2;
    platform_unlock();

    app_library_filter("jazz");
    app_snapshot_into(view);
    CHECK(view->playlists.count == 1);
    CHECK(!strcmp(view->playlists.rows[0].title, "Late Night Jazz"));
    app_library_filter("");
    app_snapshot_into(view);
    CHECK(view->playlists.count == 2);

    free(view);
}

#ifndef _WIN32
typedef struct {
    unsigned paste_calls;
    unsigned copy_calls;
    char copied[64];
} TestKeyCbState;

static void test_key_paste_cb(void *ctx) {
    TestKeyCbState *state = ctx;
    ++state->paste_calls;
}

static void test_key_copy_cb(void *ctx, const char *utf8) {
    TestKeyCbState *state = ctx;
    ++state->copy_calls;
    snprintf(state->copied, sizeof(state->copied), "%s", utf8 ? utf8 : "");
}

static TEST_NOINLINE void test_linux_wayland_backend(void) {
    CHECK(linux_backend_choice(NULL, "wayland-0", true) == LINUX_BACKEND_AUTO);
    CHECK(linux_backend_choice(NULL, "", true) == LINUX_BACKEND_X11_ONLY);
    CHECK(linux_backend_choice(NULL, NULL, true) == LINUX_BACKEND_X11_ONLY);
    CHECK(linux_backend_choice(NULL, "wayland-0", false) == LINUX_BACKEND_X11_ONLY);
    CHECK(linux_backend_choice("x11", "wayland-0", true) == LINUX_BACKEND_X11_ONLY);
    CHECK(linux_backend_choice("X11", "wayland-0", true) == LINUX_BACKEND_X11_ONLY);
    CHECK(linux_backend_choice("wayland", NULL, true) == LINUX_BACKEND_WAYLAND_ONLY);
    CHECK(linux_backend_choice("Wayland", NULL, false) == LINUX_BACKEND_X11_ONLY);

    SceneKey mapped = KEY_TAB;
    CHECK(linux_keysym_mapped(0xfe20u, &mapped) && mapped == KEY_TAB);
    CHECK(linux_keysym_mapped(0xff8du, &mapped) && mapped == KEY_ENTER);
    CHECK(linux_keysym_mapped(0xff1bu, &mapped) && mapped == KEY_ESCAPE);
    CHECK(linux_keysym_mapped(0x0020u, &mapped) && mapped == KEY_SPACE);
    CHECK(!linux_keysym_mapped('a', &mapped));

    int zoom = 99;
    CHECK(linux_keysym_zoom('=', &zoom) && zoom == 1);
    CHECK(linux_keysym_zoom('-', &zoom) && zoom == -1);
    CHECK(linux_keysym_zoom('0', &zoom) && zoom == 0);
    CHECK(!linux_keysym_zoom('q', &zoom));

    UiController key_ctl;
    ui_controller_init(&key_ctl, 1000);
    ui_controller_layout(&key_ctl, 1280, 800);
    bool space_down = false;
    TestKeyCbState cb_state = {0};
    LinuxKeyCallbacks key_cbs = {.paste = test_key_paste_cb, .copy = test_key_copy_cb};

    CHECK(linux_dispatch_main_key(&key_ctl, 'b', false, false, false, false, &space_down, "b", 1, 1010,
                                  &key_cbs, &cb_state));
    CHECK(linux_dispatch_main_key(&key_ctl, 'a', true, false, false, false, &space_down, NULL, 0, 1020,
                                  &key_cbs, &cb_state));
    CHECK(linux_dispatch_main_key(&key_ctl, 'c', true, false, false, false, &space_down, NULL, 0, 1030,
                                  &key_cbs, &cb_state));
    CHECK(cb_state.copy_calls == 1 && !strcmp(cb_state.copied, "b"));
    CHECK(linux_dispatch_main_key(&key_ctl, 'v', true, false, false, false, &space_down, NULL, 0, 1040,
                                  &key_cbs, &cb_state));
    CHECK(cb_state.paste_calls == 1);
    int initial_zoom = ui_controller_zoom_percent(&key_ctl);
    CHECK(linux_dispatch_main_key(&key_ctl, '=', true, false, false, false, &space_down, NULL, 0, 1050,
                                  &key_cbs, &cb_state));
    CHECK(ui_controller_zoom_percent(&key_ctl) > initial_zoom);
    CHECK(linux_dispatch_main_key(&key_ctl, '0', true, false, false, false, &space_down, NULL, 0, 1060,
                                  &key_cbs, &cb_state));
    CHECK(ui_controller_zoom_percent(&key_ctl) == 100);
    ui_controller_destroy(&key_ctl);

#ifdef HAVE_WAYLAND
    CHECK(linux_wl_physical_dimension(1280, 120) == 1280);
    CHECK(linux_wl_physical_dimension(1280, 150) == 1600);
    CHECK(linux_wl_physical_dimension(1280, 180) == 1920);
    CHECK(linux_wl_physical_dimension(1001, 150) == 1251);
    CHECK(linux_wl_physical_dimension(0, 180) == 1);
    CHECK(fabsf(linux_wl_display_scale(180, 2) - 1.5f) < 0.001f);
    CHECK(fabsf(linux_wl_display_scale(0, 2) - 2.0f) < 0.001f);
    CHECK(fabsf(linux_wl_display_scale(0, 0) - 1.0f) < 0.001f);

    CHECK(linux_wl_csd_hit_test(1280, 800, false, 2, 2) == WL_CSD_HIT_TOP_LEFT);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 1278, 2) == WL_CSD_HIT_TOP_RIGHT);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 2, 798) == WL_CSD_HIT_BOTTOM_LEFT);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 1278, 798) == WL_CSD_HIT_BOTTOM_RIGHT);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 2, 400) == WL_CSD_HIT_LEFT);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 1278, 400) == WL_CSD_HIT_RIGHT);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 640, 2) == WL_CSD_HIT_TOP);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 640, 798) == WL_CSD_HIT_BOTTOM);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 200, 18) == WL_CSD_HIT_TITLE);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 1260, 18) == WL_CSD_HIT_CLOSE);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 1218, 18) == WL_CSD_HIT_MAXIMIZE);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 1176, 18) == WL_CSD_HIT_MINIMIZE);
    CHECK(linux_wl_csd_hit_test(1280, 800, false, 640, 100) == WL_CSD_HIT_NONE);
    CHECK(linux_wl_csd_hit_test(1280, 800, true, 2, 2) == WL_CSD_HIT_TITLE);
    CHECK(linux_wl_csd_hit_test(1280, 800, true, 1260, 2) == WL_CSD_HIT_CLOSE);
    CHECK(linux_wl_csd_hit_test(1280, 800, true, 2, 400) == WL_CSD_HIT_NONE);

    CHECK(linux_wl_csd_cursor(WL_CSD_HIT_CLOSE) == WL_CURSOR_POINTER);
    CHECK(linux_wl_csd_cursor(WL_CSD_HIT_TOP_LEFT) == WL_CURSOR_NW_RESIZE);
    CHECK(linux_wl_csd_resize_edge(WL_CSD_HIT_BOTTOM_RIGHT) == XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT);
    CHECK(linux_wl_csd_resize_edge(WL_CSD_HIT_TITLE) == XDG_TOPLEVEL_RESIZE_EDGE_NONE);

    WlApp *app = calloc(1, sizeof(*app));
    CHECK(app != NULL);
    app->main.csd = true;
    app->main.focused = true;
    app->main.csd_hot = WL_CSD_HIT_CLOSE;
    app->main.scale.logical_w = 1280;
    app->main.scale.logical_h = 800;
    app->main.scale.phys_w = 1920;
    app->main.scale.phys_h = 1200;
    app->main.scale.fractional_scale_120 = 180;
    CHECK(linux_wl_csd_height(app) == WL_CSD_HEIGHT);

    float sx = 0.0f;
    float sy = 0.0f;
    linux_wl_surface_to_scene(app, 100.0f, (float)WL_CSD_HEIGHT + 50.0f, &sx, &sy);
    CHECK(fabsf(sx - 100.0f) < 0.01f && fabsf(sy - 50.0f) < 0.01f);

    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 640, 72);
    cairo_t *paint = cairo_create(surface);
    linux_wl_csd_draw(app, paint, 640.0f, 1.5f);
    cairo_destroy(paint);
    cairo_surface_destroy(surface);
    linux_canvas_destroy(&app->backend);
    free(app);
#endif
}
#endif

static void test_song_credits_dialog(void) {
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);
    view->authenticated = true;
    view->list.loaded = true;
    view->list.request.kind = BROWSE_SAVED_TRACKS;
    view->list.count = 1;
    view->list.rows_count = 1;
    view->list.rows[0] = (CatalogItem){
        .kind = ITEM_TRACK,
        .id = "4cOdK2wGLETKBW3PvgPWqT",
        .title = "Never Gonna Give You Up",
        .detail = "Rick Astley",
        .artist_id = "0gxyHStUsqpMadRV0Di1Qt",
        .album_id = "5Z9iiGl2FcIfa3BMiv6OIw",
        .album_title = "Whenever You Need Somebody",
        .playable = true,
    };

    Scene scene;
    scene_init(&scene);
    scene.home = false;
    scene.section = BROWSE_SAVED_TRACKS;
    scene_layout(&scene, view, 1280, 800);

    Rect row = scene.hits[HIT_ROW_FIRST].rect;
    CHECK(row.w > 0 && row.h > 0);
    scene_context_press(&scene, view, row.x + 80, row.y + row.h / 2);
    CHECK(scene.menu.open);

    unsigned credits_idx = scene.menu.count;
    bool has_link = false;

    for (unsigned i = 0; i < scene.menu.count; ++i) {
        if (scene.menu.actions[i] == CTX_CREDITS) {
            credits_idx = i;
        }

        if (scene.menu.actions[i] == CTX_LINK) {
            has_link = true;
        }
    }

    CHECK(credits_idx < scene.menu.count);
    CHECK(has_link);

    scene_layout(&scene, view, 1280, 800);
    scene_activate(&scene, view, (HitId)(HIT_CTX_FIRST + credits_idx));
    CHECK(!scene.menu.open);
    CHECK(scene.credits_open);

    // Needs-login state exposes the Continue with Spotify action inside the modal.
    view->credits = (TrackCredits){
        .state = CREDITS_NEEDS_LOGIN,
        .revision = 1,
        .available = true,
        .track_id = "4cOdK2wGLETKBW3PvgPWqT",
        .track_title = "Never Gonna Give You Up",
        .track_artist = "Rick Astley",
    };
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.credits_panel.w >= 300.0f && scene.credits_panel.h >= 280.0f);
    CHECK(scene.hits[HIT_CREDITS_CLOSE].enabled);
    CHECK(scene.hits[HIT_CREDITS_ACTION].enabled);

    // Compact ready credits size the modal to fit without excess empty space.
    view->credits = (TrackCredits){
        .state = CREDITS_READY,
        .revision = 2,
        .available = true,
        .track_id = "4cOdK2wGLETKBW3PvgPWqT",
        .track_title = "Never Gonna Give You Up",
        .track_artist = "Rick Astley",
        .role_count = 2,
        .source_count = 1,
    };
    snprintf(view->credits.roles[0].title, sizeof(view->credits.roles[0].title), "Performed by");
    view->credits.roles[0].artist_count = 1;
    snprintf(view->credits.roles[0].artists[0].name, sizeof(view->credits.roles[0].artists[0].name),
             "Rick Astley");
    snprintf(view->credits.roles[1].title, sizeof(view->credits.roles[1].title), "Written by");
    view->credits.roles[1].artist_count = 1;
    snprintf(view->credits.roles[1].artists[0].name, sizeof(view->credits.roles[1].artists[0].name),
             "Mike Stock");
    snprintf(view->credits.roles[1].artists[0].subroles, sizeof(view->credits.roles[1].artists[0].subroles),
             "Author, Composer");
    snprintf(view->credits.sources[0], sizeof(view->credits.sources[0]), "BMG Rights Management");
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.credits_panel.h < 380.0f);
    CHECK(!scene.hits[HIT_CREDITS_SCROLL].enabled);

    // Ready state with many roles scrolls independently and supports clickable credited artists.
    view->credits = (TrackCredits){
        .state = CREDITS_READY,
        .revision = 3,
        .available = true,
        .track_id = "4cOdK2wGLETKBW3PvgPWqT",
        .track_title = "Never Gonna Give You Up",
        .track_artist = "Rick Astley",
        .role_count = 3,
        .source_count = 1,
    };
    snprintf(view->credits.roles[0].title, sizeof(view->credits.roles[0].title), "Performed by");
    view->credits.roles[0].artist_count = 1;
    snprintf(view->credits.roles[0].artists[0].name, sizeof(view->credits.roles[0].artists[0].name),
             "Rick Astley");
    snprintf(view->credits.roles[0].artists[0].artist_id, sizeof(view->credits.roles[0].artists[0].artist_id),
             "0gxyHStUsqpMadRV0Di1Qt");
    snprintf(view->credits.roles[1].title, sizeof(view->credits.roles[1].title), "Written by");
    view->credits.roles[1].artist_count = 8;

    for (unsigned i = 0; i < 8; ++i) {
        snprintf(view->credits.roles[1].artists[i].name, sizeof(view->credits.roles[1].artists[i].name),
                 "Writer %u", i + 1);
        snprintf(view->credits.roles[1].artists[i].subroles,
                 sizeof(view->credits.roles[1].artists[i].subroles), "Composer");
    }

    snprintf(view->credits.roles[2].title, sizeof(view->credits.roles[2].title), "Produced by");
    view->credits.roles[2].artist_count = 6;

    for (unsigned i = 0; i < 6; ++i) {
        snprintf(view->credits.roles[2].artists[i].name, sizeof(view->credits.roles[2].artists[i].name),
                 "Producer %u", i + 1);
    }

    snprintf(view->credits.sources[0], sizeof(view->credits.sources[0]), "BMG Rights Management");
    scene_layout(&scene, view, 1280, 640);
    CHECK(scene.credits_scroll.extent > scene.credits_scroll.viewport);
    CHECK(scene.hits[HIT_CREDITS_SCROLL].enabled);
    CHECK(scene.hits[HIT_CREDITS_ARTIST_FIRST].enabled);
    CHECK(!scene.hits[HIT_CREDITS_ARTIST_FIRST + 1].enabled);

    float main_before = scene.main_scroll.offset;
    scene_wheel(&scene, view, 3.0f, 3, false);
    CHECK(scene.credits_scroll.offset > 0.0f);
    CHECK(scene.main_scroll.offset == main_before);

    // Escape closes the modal.
    CHECK(scene_key(&scene, view, KEY_ESCAPE, false));
    CHECK(!scene.credits_open);

    // Clicking outside the modal closes it too.
    scene_context_press(&scene, view, row.x + 80, row.y + row.h / 2);
    scene_layout(&scene, view, 1280, 640);
    scene_activate(&scene, view, (HitId)(HIT_CTX_FIRST + credits_idx));
    CHECK(scene.credits_open);
    scene_layout(&scene, view, 1280, 640);
    scene_press(&scene, view, 4.0f, 4.0f, 100);
    CHECK(!scene.credits_open);

    // Clicking a linked credited artist closes the modal and opens that artist page.
    scene_context_press(&scene, view, row.x + 80, row.y + row.h / 2);
    scene_layout(&scene, view, 1280, 640);
    scene_activate(&scene, view, (HitId)(HIT_CTX_FIRST + credits_idx));
    scene_layout(&scene, view, 1280, 640);
    Rect artist_hit = scene.hits[HIT_CREDITS_ARTIST_FIRST].rect;
    CHECK(scene_hit(&scene, artist_hit.x + 4.0f, artist_hit.y + 4.0f) == HIT_CREDITS_ARTIST_FIRST);
    scene_activate(&scene, view, HIT_CREDITS_ARTIST_FIRST);
    CHECK(!scene.credits_open);
    CHECK(scene.section == BROWSE_ARTIST_ALBUMS);

    // Settings refresh buttons animate while home_refresh_mask is active and settle when done.
    scene.home = false;
    scene.section = BROWSE_SETTINGS;
    view->home_refresh_mask = HOME_CACHE_MIXES;
    scene_layout(&scene, view, 1280, 800);
    CHECK(scene.home_refreshing);
    CHECK(scene.animating);
    CHECK(scene_tick(&scene, scene.last_ms + 40));
    CHECK(scene.home_refresh_spin > 0.01f);

    view->home_refresh_mask = 0;
    scene_layout(&scene, view, 1280, 800);
    CHECK(!scene.home_refreshing);

    for (unsigned i = 0; i < 60 && scene.home_refresh_spin > 0.0f; ++i) {
        scene_tick(&scene, scene.last_ms + 40);
    }

    CHECK(scene.home_refresh_spin == 0.0f);

    free(view);
}

int main(void) {
    CHECK(test_storage_init());

    char saved[PLATFORM_PATH_CAPACITY];
    CHECK(app_data_file_path("session-playback.json", saved));
    CHECK(!platform_file_exists(saved));

    test_queue_sections();
    CHECK(platform_init());
    app_initialize();
    test_no_session();
    test_loading_placeholders();
    test_layout();
    test_input_and_activation();
    test_animation();
    test_content_geometry();
    test_player_drag();
    test_login_screen();
    test_search_and_library_geometry();
    test_collection_clicks_do_not_play();
    test_home_scrolling_and_panels();
    test_theme_contrast();
    test_label_alignment();
    test_lyrics_parser();
    test_player_like_and_header_layout();
    test_intro_session_restore_and_player_links();
    test_controller_and_raster();
    test_profile_people_partial_row_is_clickable();
    test_profile_social_loading_and_revisit();
    test_profile_social_retry();
    test_profile_people_retry();
    test_profile_people_backoff_retry();
    test_profile_social_previews();
    test_profile_previews_dedup_and_submit_backoff();
    test_profile_fetch_session_guard();
    test_memory_bounds();
    test_native_text_editing();
    test_song_credits_dialog();

#ifndef _WIN32
    test_linux_wayland_backend();
    test_rendering();
#else
    test_windows_frame_pixels();
    test_native_text_compositor();
#endif

    test_play_pause_burst();
    test_space_toggles_playback();
    test_sidebar_resize_and_collapse();
    test_recent_search_popup();
    test_wheel_settings();
    test_view_zoom();
    test_artist_likes();
    test_optimistic_likes();
    test_playlist_add_feedback();
    test_like_status_before_scan();
    test_playlist_open_fills_missing_cover();
    test_create_menu();
    test_chat_button_follows_connection();
    test_playlist_sort_filter_and_play();
    test_devices_panel_and_badge();
    test_app_managed_queue();
    test_playlist_queue_and_cache();
    test_song_radio_and_art_play();
    test_playlist_sorting_and_settings();
    test_home_see_all();
    test_compact_library_and_home();
    test_announcement_layout();
    test_status_notice();
    test_rejected_song_search();
    test_mix_builder_scene();
    printf("PASS: %u interaction checks (native scene layout, hit testing, input, animation settling, "
           "deferred commands)\n",
           checks);
    return 0;
}
