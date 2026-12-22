#include "scene_layout_internal.h"
#include "collection_scene.h"
#include "home_scene.h"
#include "jam_ui.h"
#include "panel_scene.h"
#include "platform.h"
#include "search_scene.h"
#include "settings_scene.h"
#include "builder_scene.h"
#include "profile_people_scene.h"
#include "profile_scene.h"
#include "profile_top_scene.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static unsigned utf8_codepoints(const char *text) {
    unsigned count = 0;

    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if ((*p & 0xc0u) != 0x80u) {
            ++count;
        }
    }

    return count;
}

static bool playing_on_visible(const View *view) {
    return view->authenticated && view->playback.has_device && view->playback.device[0] &&
           strcmp(view->playback.device_id, view->engine_device_id) != 0;
}

static Rect playing_on_rect(const Scene *scene, const View *view, float right, float left, float center_y) {
    if (!playing_on_visible(view)) {
        return (Rect){0};
    }

    float text_w = scene->playing_on_text_measured &&
                           strcmp(scene->playing_on_measured_device, view->playback.device) == 0
                       ? scene->playing_on_text_w
                       : (float)utf8_codepoints(view->playback.device) * 6.5f;
    float width = ceilf(text_w) + 47.0f;

    if (width < 56.0f) {
        width = 56.0f;
    }

    if (width > 230.0f) {
        width = 230.0f;
    }

    if (right - left - width - 12.0f < 46.0f + 220.0f) {
        return (Rect){0};
    }

    return (Rect){right - width, center_y - 15.0f, width, 30.0f};
}

static void layout_header(Scene *scene, const View *view) {
    float width = scene->width;
    float rail = scene->sidebar.w;
    float header_h = 38.0f;
    float center_y = scene->header.h * 0.5f;
    float header_y = center_y - header_h * 0.5f;
    float home_gap = 8.0f;
    float min_left = rail + 97.0f;
    Rect avatar = {width - scene->caption_width - 40.0f, center_y - 16.0f, 32, 32};
    Rect friends = {avatar.x - 40.0f, center_y - 16.0f, 32, 32};
    bool chat_shown = friends_available() && view->friends.connected;
    Rect chat = {friends.x - 40.0f, center_y - 16.0f, 32, 32};
    float max_right = (chat_shown ? chat.x : friends.x) - 12.0f;
    Rect playing_on = playing_on_rect(scene, view, max_right, min_left, center_y);

    if (playing_on.w > 0) {
        max_right = playing_on.x - 12.0f;
    }

    float available = max_right - min_left;
    float search_w = 380.0f;

    if (header_h + home_gap + search_w > available) {
        search_w = available - header_h - home_gap;
    }

    if (search_w < 140.0f) {
        search_w = 140.0f;
    }

    float search_x = (float)(int)(rail + (width - rail - scene->caption_width - search_w) * 0.5f + 0.5f);

    if (search_x - home_gap - header_h < min_left) {
        search_x = min_left + header_h + home_gap;
    }

    if (search_x + search_w > max_right) {
        search_x = max_right - search_w;
    }

    Rect top_home = {search_x - home_gap - header_h, header_y, header_h, header_h};
    scene->search = (Rect){search_x, header_y, search_w, header_h};

    scene_set_hit(scene, HIT_TOP_HOME, top_home, true);
    scene_set_hit(scene, HIT_BACK, (Rect){rail + 21, 11, 28, 28}, scene->history_index > 0);
    scene_set_hit(scene, HIT_FORWARD, (Rect){rail + 57, 11, 28, 28},
                  scene->history_index + 1 < scene->history_count);
    scene_set_hit(scene, HIT_SEARCH, scene->search, true);
    scene_set_hit(
        scene, HIT_SEARCH_CLEAR,
        (Rect){scene->search.x + scene->search.w - 30, scene->search.y + (scene->search.h - 24) / 2, 24, 24},
        scene->query[0] != 0);
    scene_set_hit(scene, HIT_FRIENDS, friends, true);
    scene_set_hit(scene, HIT_CHAT, chat, chat_shown);
    scene_set_hit(scene, HIT_PROFILE, avatar, true);
    scene_set_hit(scene, HIT_PLAYING_ON, playing_on, playing_on.w > 0);
}

void scene_layout_playing_on(Scene *scene, const View *view, float measured) {
    bool changed = !scene->playing_on_text_measured ||
                   strcmp(scene->playing_on_measured_device, view->playback.device) != 0 ||
                   fabsf(scene->playing_on_text_w - measured) > 0.25f;

    scene->playing_on_text_w = measured;
    scene->playing_on_text_measured = true;
    copy_utf8(scene->playing_on_measured_device, sizeof(scene->playing_on_measured_device),
              view->playback.device);

    if (!changed) {
        return;
    }

    layout_header(scene, view);
    scene_layout_search_history(scene, view);
}

static float clamp_width(float value, float minimum, float maximum) {
    if (value > maximum) {
        value = maximum;
    }

    return value < minimum ? minimum : value;
}

static float library_width(const Scene *scene, float width) {
    if (scene->library_collapsed) {
        return LIBRARY_COLLAPSED_WIDTH;
    }

    float preferred = scene->library_width > 0 ? scene->library_width : width < 1080 ? 190 : 223;
    return clamp_width(preferred, LIBRARY_MIN_WIDTH, scene_library_max(width));
}

static float panel_width(const Scene *scene, float width, float rail) {
    float preferred = scene->panel_width > 0 ? scene->panel_width : width < 1080 ? 266 : 320;
    return clamp_width(preferred, PANEL_MIN_WIDTH, scene_panel_max(width, rail));
}

void scene_layout_notice(Scene *scene, float measured) {
    scene->notice_text_width = measured;
    float available = scene->width - 48;
    float width = measured + 56;
    float height = 38;

    if (width > available) {
        width = available;
        height = 58;
    }

    Rect notice = {(scene->width - width) * 0.5f, scene->content.y + scene->content.h - height - 16, width,
                   height};
    scene_set_hit(scene, HIT_DISMISS_STATUS, notice, true);
}

void scene_layout(Scene *scene, const View *view, float width, float height) {
    if (scene->session_revision != view->session_revision) {
        scene->session_revision = view->session_revision;
        scene->query[0] = 0;
        scene->library_filter[0] = 0;
        scene->library_filter_input = (InputState){0};
        scene->playlist_editing = false;
        scene->confirm_remove_open = false;
        scene->playlist_picker_open = false;
        scene->add_song_open = false;
        scene->add_song_due = 0;
        scene->credits_open = false;
        scene->share_open = false;
        if (scene->create_mode != CREATE_CLOSED) {
            scene->focus = HIT_NONE;
            scene->create_mode = CREATE_CLOSED;
            scene->create_name[0] = 0;
            scene->create_input = (InputState){0};
            scene->invite_copied = false;
        }

        scene->credits_scroll = (Scroll){0};
        scene->home_scroll = 0;
        scene->home_page = 0;
        scene->search_scroll = 0;
        scene->main_scroll = (Scroll){0};
        scene->library_scroll = (Scroll){0};
        scene->panel_scroll = (Scroll){0};
        scene->popular_expanded = false;
        scene->popular_selected = 0;

        if (scene->panel == PANEL_MESSAGES) {
            app_chat_visible(false);
        }

        platform_wipe(scene->chat_draft, sizeof(scene->chat_draft));
        scene->chat_input = (InputState){0};
        scene->panel = PANEL_NONE;
        scene->lyrics_fullscreen = false;
        scene->player_bar_reveal = 1.0f;
        scene->player_bar_hide_at = 0;
        scene->eq_active = false;
        scene->lyric_animating = false;
        scene->panel_recent = false;
        scene->search_due = 0;
        scene->search_history_open = false;
        scene->library_first = 0;
        scene->home = true;
        scene->history_count = 0;
        scene->history_index = 0;
        scene->setup_popup = false;
        scene->menu.open = false;
        scene->pressed = HIT_NONE;
        scene->dragging = HIT_NONE;
        scene->collection_artwork[0] = 0;
        scene->pending_browse = false;
        scene->retain_content = false;
        scene->entrance = 1;
        scene->player_text_w = 0;
        scene->player_title_w = 0;
        scene->player_artist_w = 0;
        scene->player_text_measured = false;
        scene->player_measured_title[0] = 0;
        scene->player_measured_artist[0] = 0;
        scene->playing_on_text_w = 0;
        scene->playing_on_text_measured = false;
        scene->playing_on_measured_device[0] = 0;
    }

    if (scene->width != width || scene->height != height) {
        scene->retain_content = false;
        scene->entrance = 1;
    }

    if (!scene->layout_restored) {
        scene->layout_restored = true;
        scene->library_width = view->settings.library_width;
        scene->library_collapsed = view->settings.library_collapsed;
        scene->panel_width = view->settings.panel_width;
    }

    scene->width = width;
    scene->height = height;
    scene->lyrics_hide_bar_enabled = view->settings.lyrics_hide_player_bar;
    scene->eq_active = false;
    scene->lyric_animating = false;

    if (!scene->lyrics_fullscreen) {
        scene->lyrics_volume_open = 0.0f;
    }

    if (!scene->lyrics_fullscreen || !scene->lyrics_hide_bar_enabled) {
        scene->player_bar_reveal = 1.0f;
        scene->player_bar_hide_at = 0;
    }

    const bool docked = width >= 1080;
    float rail = library_width(scene, width);
    float panel = panel_width(scene, width, rail);
    float library_top = scene->library_collapsed ? 154 : 228;

    // While in a Jam a bar under the player names it, as Spotify's Connect bar does.
    float jam_bar = jam_ui_visible(view) && !scene->lyrics_fullscreen ? JAM_BAR_HEIGHT : 0.0f;
    scene->jam_bar = (Rect){0, height - jam_bar, width, jam_bar};
    height -= jam_bar;

    scene->sidebar = (Rect){0, 0, rail, height - 78};
    scene->library_rows = (Rect){0, library_top, rail, height - 85 - library_top};
    scene->header = (Rect){0, 0, width, 54};
    scene->content = (Rect){rail, scene->header.h, width - rail, height - 78 - scene->header.h};
    scene->side_panel = (Rect){width - panel, scene->header.h, panel, scene->content.h};

    if (scene->lyrics_fullscreen) {
        scene->side_panel = (Rect){0, 0, width, height};
    }

    if (scene->panel != PANEL_NONE && docked) {
        scene->content.w -= panel;
    }

    scene->announcement = (Rect){0};

    if (view->announcement.key[0] && !scene->lyrics_fullscreen) {
        float text_width = scene->content.w - 96;
        float lines = ceilf(utf8_codepoints(view->announcement.message) * 8.0f / fmaxf(1, text_width));
        float banner_height = 36 + 18 * fminf(5, fmaxf(1, lines));
        scene->announcement = (Rect){rail + 8, scene->content.y, scene->content.w - 16, banner_height};
        scene->content.y += banner_height + 6;
        scene->content.h -= banner_height + 6;
    }

    float bar_y = height - 78.0f * scene_chrome_reveal(scene);
    scene->player = (Rect){0, bar_y, width, 78};

    bool was_login = scene->login_screen;
    scene->intro_screen = view->loading_intro;
    scene->play_preparing = view->playback_preparing;

    if (!scene->play_preparing) {
        scene->play_spin = 0.0f;
    }

    if (view->playlists.loading) {
        scene->refreshing = true;
    } else if (scene->refreshing && !view->list.loading) {
        scene->refreshing = false;
    }

    if (scene->refreshing && scene->refresh_spin == 0.0f) {
        scene->refresh_spin = 0.01f;
    }

    scene->home_refreshing =
        !scene->home && scene->section == BROWSE_SETTINGS && view->home_refresh_mask != 0;

    if (scene->home_refreshing) {
        if (scene->home_refresh_spin == 0.0f) {
            scene->home_refresh_spin = 0.01f;
        }

        if (!scene->animating) {
            scene->last_ms = platform_milliseconds();
        }

        scene->animating = true;
    }

    scene->login_screen = !scene->intro_screen && !view->authenticated;

    if (was_login && !scene->login_screen && !scene->intro_screen) {
        scene->focus = HIT_NONE;
    }

    if (scene->setup_revision != view->setup_revision) {
        scene->setup_revision = view->setup_revision;
        scene->setup_popup = true;
    }

    if (scene->pending_browse && !view->list.loading) {
        if (view->list.loaded) {
            scene->section = view->list.request.kind;
            snprintf(scene->collection, sizeof(scene->collection), "%s", view->list.request.title);
            snprintf(scene->collection_artwork, sizeof(scene->collection_artwork), "%s",
                     view->list.request.artwork);
        }

        scene->pending_browse = false;

        if (scene->entrance < 1) {
            scene->last_ms = platform_milliseconds();
            scene->animating = true;
        }
    }

    if (scene->dragging == HIT_NONE) {
        player_draft_sync(&scene->draft, &view->playback, view->playback_revision);
    }

    memset(scene->hits, 0, sizeof(scene->hits));

    if (scene->intro_screen) {
        scene->last_ms = platform_milliseconds();
        scene->animating = true;
        return;
    }

    if (scene->login_screen) {
        if (!scene->client_id_synced && view->settings.client_id[0]) {
            snprintf(scene->client_id, sizeof(scene->client_id), "%s", view->settings.client_id);
            scene->client_id_synced = true;
        }

        scene->login_panel = (Rect){width / 2 - 260, height / 2 - 268, 520, 536};
        Rect panel = scene->login_panel;

        if (!was_login) {
            scene->redirect_copied = false;
        }

        if (!was_login || (scene->focus != HIT_CLIENT_ID && scene->focus != HIT_ACCOUNT &&
                           scene->focus != HIT_DEV_DASHBOARD && scene->focus != HIT_DEV_GUIDE &&
                           scene->focus != HIT_COPY_REDIRECT)) {
            scene->focus = client_id_valid(scene->client_id) ? HIT_ACCOUNT : HIT_CLIENT_ID;
        }

        scene_set_hit(scene, HIT_COPY_REDIRECT, (Rect){panel.x + panel.w - 120, panel.y + 196, 80, 26}, true);

        scene_set_hit(scene, HIT_DEV_DASHBOARD, (Rect){panel.x + 40, panel.y + 230, 212, 34}, true);
        scene_set_hit(scene, HIT_DEV_GUIDE, (Rect){panel.x + 268, panel.y + 230, 212, 34}, true);
        scene_set_hit(scene, HIT_CLIENT_ID, (Rect){panel.x + 40, panel.y + 306, 440, 40}, !view->connecting);
        scene_set_hit(scene, HIT_ACCOUNT, (Rect){width / 2 - 160, panel.y + 370, 320, 48}, !view->connecting);
        return;
    }

    jam_ui_refresh(scene, view);
    layout_header(scene, view);

    if (scene->announcement.w > 0 && view->announcement.dismissible) {
        Rect banner = scene->announcement;
        Rect close = {banner.x + banner.w - 42, banner.y + banner.h / 2 - 18, 36, 36};
        scene_set_hit(scene, HIT_DISMISS_ANNOUNCEMENT, close, true);
    }

    bool expanded = !scene->library_collapsed;
    float create_width = rail >= 208 ? 88 : 76;
    scene_set_hit(scene, HIT_CREATE, (Rect){rail - create_width - 10, 11, create_width, 32}, expanded);
    scene_set_hit(scene, HIT_MIX_BUILDER, (Rect){11, 10, expanded ? rail - create_width - 24 : rail - 22, 34},
                  true);
    scene_set_hit(scene, HIT_LIBRARY_COLLAPSE, (Rect){11, 56, expanded ? rail - 80 : rail - 22, 30}, true);
    scene_set_hit(scene, HIT_LIBRARY_SEARCH_TOGGLE, (Rect){rail - 66, 59, 27, 24}, expanded);

    float chips_width = rail - 22;

    if (chips_width > 210) {
        chips_width = 210;
    }

    float gap = rail >= 220 ? 6 : 4;
    float chip = (chips_width - 2 * gap) / 3;
    scene_set_hit(scene, HIT_PLAYLISTS, (Rect){11, 95, chip + 4, 28}, expanded);
    scene_set_hit(scene, HIT_ALBUMS, (Rect){15 + chip + gap, 95, chip, 28}, expanded);
    scene_set_hit(scene, HIT_ARTISTS, (Rect){15 + 2 * (chip + gap), 95, chip - 4, 28}, expanded);

    bool show_lib_search = expanded && (scene->library_search_open || scene->library_filter[0] != 0);
    scene_set_hit(scene, HIT_LIBRARY_FILTER, (Rect){12, 131, rail - 24, 28}, show_lib_search);
    scene_set_hit(scene, HIT_LIBRARY_FILTER_CLEAR, (Rect){rail - 36, 135, 20, 20}, show_lib_search);

    float sort_w = 122;
    float by_you_w = 60;

    if (rail - 24 < sort_w + by_you_w + 6) {
        sort_w = (rail - 30) * 0.67f;
        by_you_w = (rail - 30) - sort_w;
    }

    scene_set_hit(scene, HIT_LIBRARY_SORT, (Rect){12, 131, sort_w, 28}, expanded && !show_lib_search);
    scene_set_hit(scene, HIT_LIBRARY_BY_YOU, (Rect){12 + sort_w + 6, 131, by_you_w, 28},
                  expanded && !show_lib_search);
    scene_set_hit(scene, HIT_TRACKS, (Rect){11, expanded ? 168 : 96, rail - 22, LIBRARY_ROW_HEIGHT}, true);
    scene_set_hit(scene, HIT_LIBRARY_RESIZE,
                  (Rect){rail, scene->header.h, 6, scene->player.y - scene->header.h}, true);
    float py = scene->player.y;
    scene_set_hit(scene, HIT_QUEUE, (Rect){width - 227, py + 24, 26, 28}, true);
    scene_set_hit(scene, HIT_JAM_BAR, scene->jam_bar, scene->jam_bar.h > 0);
    scene_set_hit(scene, HIT_DEVICES, (Rect){width - 195, py + 24, 26, 28}, true);
    scene_set_hit(scene, HIT_LYRICS, (Rect){width - 259, py + 24, 26, 28}, true);

    scroll_layout(&scene->library_scroll, view->playlists.count * LIBRARY_ROW_HEIGHT, scene->library_rows.h);
    scene->library_first = (unsigned)(scene->library_scroll.offset / LIBRARY_ROW_HEIGHT);

    if (scene->library_first > view->playlists.count) {
        scene->library_first = view->playlists.count;
    }

    float library_sub = scene->library_scroll.offset - scene->library_first * LIBRARY_ROW_HEIGHT;

    for (unsigned i = 0; i < 24 && scene->library_first + i < view->playlists.count; ++i) {
        Rect row = {11, scene->library_rows.y + i * LIBRARY_ROW_HEIGHT - library_sub, rail - 22,
                    LIBRARY_ROW_HEIGHT};

        if (row.y + row.h > scene->library_rows.y && row.y < scene->library_rows.y + scene->library_rows.h) {
            scene_set_hit(scene, (HitId)(HIT_LIBRARY_FIRST + i), row, true);
        }
    }

    Rect library_thumb = scroll_thumb(&scene->library_scroll,
                                      (Rect){rail - 5, scene->library_rows.y, 4, scene->library_rows.h});
    scene_set_hit(scene, HIT_SCROLL_LIBRARY, library_thumb, library_thumb.h > 0);
    app_library_viewport(scene->library_first);

    if (scene->home) {
        home_scene_layout(scene, view);
    }

    if (!scene->home && scene->section == BROWSE_SEARCH) {
        search_scene_layout(scene, view);
        app_viewport(scene->first_row);
    }

    if (!scene->home && collection_page(scene->section) && !profile_page(scene->section)) {
        collection_scene_layout(scene, view);
    }

    if (!scene->home && profile_people_page(scene->section)) {
        profile_people_scene_layout(scene, view);
    }

    if (!scene->home && profile_page(scene->section)) {
        profile_scene_layout(scene, view);
    }

    if (!scene->home && profile_top_page(scene->section)) {
        profile_top_scene_layout(scene, view);
    }

    if (!scene->home && scene->section == BROWSE_SETTINGS) {
        scene->main_origin = 0;
        scene->main_row_height = 0;
        scene->main_columns = 0;
        settings_scene_layout(scene, view);
    }

    scene->builder_loading = false;

    if (!scene->home && scene->section == BROWSE_MIX_BUILDER) {
        scene->main_origin = 0;
        scene->main_row_height = 0;
        scene->main_columns = 0;
        builder_scene_layout(scene, view);
    }

    if (!scene->home && scene->section != BROWSE_SEARCH && scene->section != BROWSE_SETTINGS &&
        scene->section != BROWSE_MIX_BUILDER && !collection_page(scene->section) &&
        !profile_people_page(scene->section) && !profile_page(scene->section) &&
        !profile_top_page(scene->section)) {
        scene_layout_main_list(scene, view);
    }

    float main_top = scene->content.y + (!scene->home && scene->section == BROWSE_SEARCH ? 68 : 8);
    float main_track_h = scene->content.y + scene->content.h - 8 - main_top;
    Rect main_thumb = scroll_thumb(
        &scene->main_scroll, (Rect){scene->content.x + scene->content.w - 10, main_top, 6, main_track_h});
    scene_set_hit(scene, HIT_SCROLL_MAIN, main_thumb, main_thumb.h > 0);

    float seek_w = width >= 1200 ? 400 : width >= 1000 ? 352 : 260;

    // Jam guests may be limited to adding songs, or to leaving the volume alone.
    bool steer = jam_can_control(&view->jam, ACTION_NEXT);
    bool loud = jam_can_control(&view->jam, ACTION_VOLUME);
    scene_set_hit(scene, HIT_REFRESH, (Rect){rail - 35, 59, 27, 24}, !scene->library_collapsed);
    scene_set_hit(scene, HIT_PREVIOUS, (Rect){width / 2 - 52, py + 18, 28, 28},
                  steer && playback_can_command(&view->playback, "previous"));
    scene_set_hit(scene, HIT_PLAY, (Rect){width / 2 - 16, py + 16, 32, 32},
                  steer && !view->playback_preparing);
    scene_set_hit(scene, HIT_SHUFFLE, (Rect){width / 2 - 87, py + 18, 28, 28},
                  steer && view->playback.has_device && !view->playback.restricted);
    scene_set_hit(scene, HIT_REPEAT, (Rect){width / 2 + 60, py + 18, 28, 28},
                  steer && view->playback.has_device && !view->playback.restricted);
    scene_set_hit(scene, HIT_NEXT, (Rect){width / 2 + 22, py + 18, 28, 28},
                  steer && playback_can_command(&view->playback, "next"));
    scene_set_hit(scene, HIT_SEEK, (Rect){(width - seek_w) / 2, py + 52, seek_w, 14},
                  steer && playback_can_seek(&view->playback));
    scene_set_hit(scene, HIT_MUTE, (Rect){width - 162, py + 24, 26, 28},
                  loud && playback_can_volume(&view->playback));
    scene_set_hit(scene, HIT_VOLUME, (Rect){width - 128, py + 30, 82, 16},
                  loud && playback_can_volume(&view->playback));

    scene_set_hit(scene, HIT_MINI_PLAYER, (Rect){width - 38, py + 24, 26, 28}, true);

    panel_scene_layout(scene, view);
    scene_set_hit(scene, HIT_PANEL_RESIZE,
                  (Rect){scene->side_panel.x - 2, scene->side_panel.y, 6, scene->side_panel.h},
                  scene->panel != PANEL_NONE);
    scene_layout_song_hearts(scene, view);
    scene_layout_search_history(scene, view);

    const char *title = view->playback.title[0] ? view->playback.title : "Nothing playing";
    const char *artist = view->playback.title[0] ? view->playback.artist : "Choose a song";
    float title_w = scene->player_title_w;
    float artist_w = scene->player_artist_w;

    if (!scene->player_text_measured || strcmp(scene->player_measured_title, title) ||
        strcmp(scene->player_measured_artist, artist)) {
        title_w = (float)utf8_codepoints(title) * 7.0f;
        artist_w = (float)utf8_codepoints(artist) * 6.0f;
    }

    scene_player_update_text_hits(scene, view, title_w, artist_w);

    if (scene->lyrics_fullscreen) {
        scene_layout_lyrics_controls(scene, view, width);
    }

    if (scene->lyrics_fullscreen) {
        bool bar_hidden = scene->lyrics_hide_bar_enabled && scene->player_bar_reveal < 0.05f;

        for (int i = HIT_NONE + 1; i < HIT_COUNT; ++i) {
            bool is_lyrics_hit = i == HIT_PANEL_CLOSE || i == HIT_SCROLL_PANEL ||
                                 (i >= HIT_LYRICS_FULLSCREEN && i <= HIT_LYRIC_LAST);

            if (is_lyrics_hit) {
                continue;
            }

            if (bar_hidden || scene->hits[i].rect.y < scene->player.y) {
                scene->hits[i].enabled = false;
            }
        }
    }

    if (view->status[0] && !scene->lyrics_fullscreen) {
        float measured =
            scene->notice_text_width > 0 ? scene->notice_text_width : utf8_codepoints(view->status) * 7.0f;
        scene_layout_notice(scene, measured);
    }

    scene_layout_popups(scene, view, width, height);
}
