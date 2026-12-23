#include "scene_layout_internal.h"
#include "credits_dialog.h"
#include "share_dialog.h"

#include <string.h>

void scene_set_hit(Scene *scene, HitId id, Rect rect, bool enabled) {
    scene->hits[id] = (Hit){rect, enabled};
}

static const int zoom_steps[] = {50, 67, 75, 80, 90, 100, 110, 125, 150, 175, 200, 250, 300};

#define ZOOM_STEP_COUNT ((int)(sizeof(zoom_steps) / sizeof(zoom_steps[0])))

float scene_view_scale(float width, float height, float display_scale, int zoom_percent) {
    if (display_scale <= 0) {
        display_scale = 1.0f;
    }

    if (zoom_percent < zoom_steps[0] || zoom_percent > zoom_steps[ZOOM_STEP_COUNT - 1]) {
        zoom_percent = SCENE_ZOOM_DEFAULT;
    }

    float scale = display_scale * (float)zoom_percent / 100.0f;

    if (scale <= display_scale) {
        return scale;
    }

    // Zooming in must leave the layout its minimum logical viewport. The fit
    // never pulls the scale below the unzoomed display scale.
    float fit = width / SCENE_MIN_VIEW_WIDTH;
    float vertical = height / SCENE_MIN_VIEW_HEIGHT;

    if (vertical < fit) {
        fit = vertical;
    }

    if (scale > fit) {
        scale = fit > display_scale ? fit : display_scale;
    }

    return scale;
}

int scene_zoom_step(int zoom_percent, int direction) {
    if (direction == 0) {
        return SCENE_ZOOM_DEFAULT;
    }

    int current = 0;

    while (current < ZOOM_STEP_COUNT - 1 && zoom_steps[current] < zoom_percent) {
        ++current;
    }

    if (zoom_steps[current] != zoom_percent) {
        // An unknown stored value snaps to the nearest step in the wanted direction.
        if (direction < 0 && current > 0) {
            --current;
        }

        return zoom_steps[current];
    }

    if (direction > 0 && current < ZOOM_STEP_COUNT - 1) {
        ++current;
    }

    if (direction < 0 && current > 0) {
        --current;
    }

    return zoom_steps[current];
}

unsigned scene_columns(float width) {
    return width >= 850 ? 5 : width >= 660 ? 4 : 3;
}

bool scene_contains(Rect rect, float x, float y) {
    return rect.w > 0 && rect.h > 0 && x >= rect.x && x < rect.x + rect.w && y >= rect.y &&
           y < rect.y + rect.h;
}

float scene_player_text_limit(const Scene *scene, bool has_like) {
    float max_width = scene->width < 1000 ? 142.0f : 215.0f;

    if (!has_like) {
        return max_width;
    }

    float seek_w = scene->width >= 1200 ? 400.0f : scene->width >= 1000 ? 352.0f : 260.0f;
    float seek_x = (scene->width - seek_w) * 0.5f;
    float available = seek_x - 70.0f - 77.0f;

    if (available < 0.0f) {
        available = 0.0f;
    }

    return max_width < available ? max_width : available;
}

Rect scene_player_like_rect(const Scene *scene, float text_width) {
    float limit = scene_player_text_limit(scene, true);
    float used = text_width < limit ? text_width : limit;

    if (used < 0.0f) {
        used = 0.0f;
    }

    return (Rect){77.0f + used + 4.0f, scene->player.y + 24.0f, 28.0f, 28.0f};
}

void scene_player_update_text_hits(Scene *scene, const View *view, float title_w, float artist_w) {
    bool has_like =
        !strncmp(view->playback.uri, "spotify:track:", 14) && spotify_id_valid(view->playback.uri + 14);
    float limit = scene_player_text_limit(scene, has_like);
    float song_w = title_w < limit ? title_w : limit;
    float art_w = artist_w < limit ? artist_w : limit;

    if (song_w < 0.0f) {
        song_w = 0.0f;
    }

    if (art_w < 0.0f) {
        art_w = 0.0f;
    }

    bool active_track = view->playback.title[0] != 0;
    bool has_song = active_track && (spotify_id_valid(view->playback.album_id) || view->playback.album[0]);
    bool has_artist =
        active_track && (spotify_id_valid(view->playback.artist_id) || view->playback.artist[0]);

    scene_set_hit(scene, HIT_PLAYER_SONG, (Rect){77.0f, scene->player.y + 20.0f, song_w, 19.0f}, has_song);
    scene_set_hit(scene, HIT_PLAYER_ARTIST, (Rect){77.0f, scene->player.y + 39.0f, art_w, 18.0f}, has_artist);

    if (has_like) {
        float measured = title_w > artist_w ? title_w : artist_w;
        scene_set_hit(scene, HIT_PLAYER_LIKE, scene_player_like_rect(scene, measured), true);
    } else {
        scene_set_hit(scene, HIT_PLAYER_LIKE, (Rect){0}, false);
    }
}

Rect scene_song_art(const Scene *scene, HitId id) {
    Rect row = scene->hits[id].rect;

    if (id == HIT_SEARCH_TOP) {
        return (Rect){row.x + 20, row.y + 20, 88, 88};
    }

    if (id >= HIT_POPULAR_FIRST && id <= HIT_POPULAR_LAST) {
        return (Rect){row.x + 52, row.y + 6, 36, 36};
    }

    if (id >= HIT_QUEUE_ROW_FIRST && id <= HIT_QUEUE_ROW_LAST) {
        unsigned slot = (unsigned)(id - HIT_QUEUE_ROW_FIRST);
        float sub = scene->panel_scroll.offset - scene->panel_first * QUEUE_ROW_HEIGHT;
        return (Rect){scene->side_panel.x + 19,
                      scene->side_panel.y + scene_queue_top(scene) + slot * QUEUE_ROW_HEIGHT + 5 - sub, 32, 32};
    }

    if (id >= HIT_HISTORY_FIRST && id <= HIT_HISTORY_LAST) {
        return (Rect){row.x + 8, row.y + 6, 38, 38};
    }

    if (id >= HIT_ROW_FIRST && id <= HIT_ROW_LAST) {
        if (scene->section == BROWSE_SEARCH) {
            return (Rect){row.x + 8, row.y + 7, 44, 44};
        }

        if (scene->section == BROWSE_ALBUM_TRACKS) {
            return (Rect){row.x + 52, row.y + 6, 36, 36};
        }

        return (Rect){row.x + 48, row.y + 8, 40, 40};
    }

    return (Rect){0};
}

static bool setup_hit(int id) {
    return id == HIT_SETUP_KEY || id == HIT_SETUP_PASTE || id == HIT_SETUP_FORGET || id == HIT_CLOSE_SETUP;
}

static bool hit_contains(const Scene *scene, HitId id, float x, float y) {
    const Hit *hit = &scene->hits[id];

    return hit->enabled && scene_contains(hit->rect, x, y);
}

static HitId hit_range(const Scene *scene, int first, int last, float x, float y) {
    for (int i = last; i >= first; i -= 1) {
        if (hit_contains(scene, (HitId)i, x, y)) {
            return (HitId)i;
        }
    }

    return HIT_NONE;
}

HitId scene_hit(const Scene *scene, float x, float y) {
    if (scene->create_mode != CREATE_CLOSED) {
        return hit_range(scene, HIT_CREATE_PLAYLIST, HIT_CREATE_CLOSE, x, y);
    }

    if (scene->credits_open) {
        return credits_dialog_hit(scene, x, y);
    }

    if (scene->share_open) {
        return share_dialog_hit(scene, x, y);
    }

    if (scene->playlist_picker_open) {
        if (hit_contains(scene, HIT_PICKER_CLOSE, x, y)) {
            return HIT_PICKER_CLOSE;
        }

        return hit_range(scene, HIT_PICKER_ROW_FIRST, HIT_PICKER_ROW_LAST, x, y);
    }

    if (scene->add_song_open) {
        if (hit_contains(scene, HIT_ADD_SONG_CLOSE, x, y)) {
            return HIT_ADD_SONG_CLOSE;
        }

        if (hit_contains(scene, HIT_ADD_SONG_SEARCH, x, y)) {
            return HIT_ADD_SONG_SEARCH;
        }

        return hit_range(scene, HIT_ADD_SONG_ROW_FIRST, HIT_ADD_SONG_ROW_LAST, x, y);
    }

    if (scene->confirm_remove_open) {
        if (hit_contains(scene, HIT_CONFIRM_REMOVE, x, y)) {
            return HIT_CONFIRM_REMOVE;
        }

        if (hit_contains(scene, HIT_CONFIRM_CANCEL, x, y)) {
            return HIT_CONFIRM_CANCEL;
        }

        return HIT_NONE;
    }

    if (scene->menu.open) {
        return hit_range(scene, HIT_CTX_FIRST, HIT_CTX_LAST, x, y);
    }

    if (scene->search_history_open && !scene->setup_popup &&
        scene_contains(scene->search_history_panel, x, y)) {
        for (int i = HIT_HISTORY_REMOVE_LAST; i >= HIT_HISTORY_FIRST; i -= 1) {
            if (y >= scene->search_history_panel.y + 34 &&
                y < scene->search_history_panel.y + 34 + scene->search_history_scroll.viewport &&
                hit_contains(scene, i, x, y)) {
                return (HitId)i;
            }
        }

        return HIT_NONE;
    }

    // NOTE: Hover uses the same widened grab zone as a press, so the thin thumb is easy to reach.
    HitId bar = scene->setup_popup ? HIT_NONE : scene_scrollbar_zone(scene, x, y);
    bool resizing =
        hit_contains(scene, HIT_LIBRARY_RESIZE, x, y) || hit_contains(scene, HIT_PANEL_RESIZE, x, y);
    bool bar_overlaid = bar == HIT_SCROLL_PANEL && scene->lyrics_fullscreen &&
                        scene->lyrics_hide_bar_enabled && scene->player_bar_reveal >= 0.05f &&
                        scene_contains(scene->lyrics_controls, x, y);

    if (bar != HIT_NONE && !resizing && !bar_overlaid) {
        return bar;
    }

    for (int i = HIT_HISTORY_FIRST - 1; i > 0; i -= 1) {
        bool home_result = (i >= HIT_HOME_QUICK_FIRST && i <= HIT_HOME_ALL_LAST) ||
                           (i >= HIT_CARD_FIRST && i <= HIT_CARD_LAST);

        if (((scene->home && home_result) || i == HIT_CATEGORY_GRID || i == HIT_CATEGORY_LIST) &&
            !scene_contains(scene->content, x, y)) {
            continue;
        }

        if (i >= HIT_LIBRARY_FIRST && i <= HIT_LIBRARY_LAST && !scene_contains(scene->library_rows, x, y)) {
            continue;
        }

        bool over_player_overlay = scene->lyrics_fullscreen && scene->lyrics_hide_bar_enabled &&
                                   scene->player_bar_reveal >= 0.05f &&
                                   scene_contains(scene->lyrics_controls, x, y);

        if (scene->panel != PANEL_NONE && !scene->setup_popup && !over_player_overlay &&
            scene_contains(scene->side_panel, x, y) && i != HIT_DISMISS_STATUS && i != HIT_PANEL_CLOSE &&
            i != HIT_PANEL_QUEUE && (i < HIT_PANEL_JAM || i > HIT_JAM_REMOVE_LAST) &&
            i != HIT_PANEL_PREVIOUS && i != HIT_PANEL_PLAY && i != HIT_PANEL_NEXT &&
            i != HIT_SCROLL_PANEL && i != HIT_TRANSFER && i != HIT_QUEUE_CLEAR && i != HIT_PANEL_RESIZE &&
            (i < HIT_DEVICE_FIRST || i > HIT_DEVICE_LAST) &&
            (i < HIT_QUEUE_ROW_FIRST || i > HIT_QUEUE_LIKE_LAST) &&
            (i < HIT_LYRICS_FULLSCREEN || i > HIT_LYRIC_LAST) &&
            (i < HIT_PANEL_RECENT_TAB || i > HIT_PANEL_RECENT_LAST) &&
            (i < HIT_FRIENDS_CONNECT || i > HIT_CHAT_SHARE_LAST)) {
            continue;
        }

        if (over_player_overlay && (i == HIT_LYRICS_FOLLOW || (i >= HIT_LYRIC_FIRST && i <= HIT_LYRIC_LAST) ||
                                    i == HIT_SCROLL_PANEL)) {
            continue;
        }

        bool search_result = (i >= HIT_SEARCH_TOP && i <= HIT_SEARCH_PLAYLIST_LAST) ||
                             (i >= HIT_ROW_FIRST && i <= HIT_ROW_LAST) ||
                             (i >= HIT_ROW_LIKE_FIRST && i <= HIT_ROW_LIKE_LAST) || i == HIT_TOP_LIKE;

        if (!scene->home && scene->section == BROWSE_SEARCH && search_result &&
            (y < scene->content.y + 64 || y >= scene->content.y + scene->content.h || x < scene->content.x ||
             x >= scene->content.x + scene->content.w)) {
            continue;
        }

        bool content_control = (i >= HIT_ROW_FIRST && i <= HIT_ROW_LAST) ||
                               (i >= HIT_ROW_LIKE_FIRST && i <= HIT_POPULAR_LIKE_LAST) ||
                               (i >= HIT_PROFILE_FOLLOWERS && i <= HIT_PROFILE_SHOW_ALL_FOLLOWING) ||
                               i == HIT_ARTIST_LIKES || i == HIT_SETTING_SEARCH_RADIO ||
                               i == HIT_SETTING_LYRICS_HIDE_BAR ||
                               (i >= HIT_SETTING_REGEN_MIXES && i <= HIT_SETTING_SOURCE_SPOTIFY) ||
                               (i >= HIT_PLAYLIST_EDIT && i <= HIT_PLAYLIST_ADD_SONG) ||
                               (i >= HIT_ROW_REMOVE_FIRST && i <= HIT_ROW_REMOVE_LAST) ||
                               (i >= HIT_BUILDER_SEARCH && i <= HIT_BUILDER_PREVIEW_REMOVE_LAST);

        if (!scene->home && scene->section != BROWSE_SEARCH && content_control &&
            (y < scene->content.y || y >= scene->content.y + scene->content.h || x < scene->content.x ||
             x >= scene->content.x + scene->content.w)) {
            continue;
        }

        if (!scene->home && scene->section == BROWSE_PROFILE_PLAYLISTS && !scene->profile_playlists_full &&
            content_control && scene->main_scroll.offset > scene->sticky_offset &&
            y < scene->content.y + 58.0f) {
            continue;
        }

        if (scene->setup_popup && !setup_hit(i)) {
            continue;
        }

        if (hit_contains(scene, i, x, y)) {
            return (HitId)i;
        }
    }

    return HIT_NONE;
}

bool scene_header_draggable(const Scene *scene, float x, float y) {
    if (!scene_contains(scene->header, x, y) || scene->create_mode == CREATE_MENU) {
        return false;
    }

    // NOTE: Any enabled control wins, so a new header button is never swallowed by window dragging.
    if (scene_hit(scene, x, y) != HIT_NONE) {
        return false;
    }

    // NOTE: These keep their area even while disabled or covered by a dialog.
    static const HitId controls[] = {
        HIT_MIX_BUILDER, HIT_LIBRARY_COLLAPSE, HIT_REFRESH, HIT_PLAYLISTS, HIT_ALBUMS,
        HIT_ARTISTS,     HIT_TRACKS,           HIT_BACK,    HIT_FORWARD,   HIT_TOP_HOME,
        HIT_SEARCH,      HIT_PLAYING_ON,       HIT_FRIENDS, HIT_PROFILE,
    };

    for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); ++i) {
        if (scene_contains(scene->hits[controls[i]].rect, x, y)) {
            return false;
        }
    }

    return true;
}

bool scene_resize_hit(HitId id) {
    return id == HIT_LIBRARY_RESIZE || id == HIT_PANEL_RESIZE;
}

float scene_library_max(float width) {
    float maximum = width * .35f;
    return maximum < LIBRARY_MAX_WIDTH ? maximum : LIBRARY_MAX_WIDTH;
}

float scene_panel_max(float width, float rail) {
    float room = width >= 1080 ? width - rail - CONTENT_MIN_WIDTH : width - rail;
    return room < PANEL_MAX_WIDTH ? room : PANEL_MAX_WIDTH;
}

void scene_save_layout(const Scene *scene) {
    app_set_layout(scene->library_width, scene->library_collapsed, scene->panel_width);
}

float scene_chrome_reveal(const Scene *scene) {
    float t = scene->player_bar_reveal;

    if (t < 0.0f) {
        t = 0.0f;
    }

    if (t > 1.0f) {
        t = 1.0f;
    }

    return t * t * (3.0f - 2.0f * t);
}

float scene_lyrics_header_offset(const Scene *scene) {
    if (!scene->lyrics_fullscreen || !scene->lyrics_hide_bar_enabled || scene->mini_lyrics) {
        return 0.0f;
    }

    return -56.0f * (1.0f - scene_chrome_reveal(scene));
}

bool scene_lyrics_volume_wanted(const Scene *scene) {
    if (!scene->lyrics_fullscreen) {
        return false;
    }

    if (scene->dragging == HIT_VOLUME || scene->hot == HIT_MUTE || scene->hot == HIT_VOLUME) {
        return true;
    }

    if (scene->keyboard_focus && (scene->focus == HIT_MUTE || scene->focus == HIT_VOLUME)) {
        return true;
    }

    if (scene->lyrics_volume_open <= 0.0f || !scene->pointer_inside) {
        return false;
    }

    Rect pill = scene->lyrics_controls;
    float zone_x = scene->hits[HIT_MUTE].rect.x;
    Rect zone = {zone_x, pill.y, pill.x + pill.w - zone_x, pill.h};

    return scene_contains(zone, scene->pointer_x, scene->pointer_y);
}

void scene_layout_lyrics_controls(Scene *scene, const View *view, float width) {
    float open = scene->lyrics_volume_open;
    float eased = open * open * (3.0f - 2.0f * open);
    const float pill_w = 196.0f + 104.0f * eased;
    const float pill_h = 56.0f;
    Rect pill = {(width - pill_w) / 2.0f, scene->player.y + 11.0f, pill_w, pill_h};
    float cy = pill.y + pill_h / 2.0f;

    scene->lyrics_controls = pill;

    scene_set_hit(scene, HIT_PREVIOUS, (Rect){pill.x + 20.0f, cy - 14.0f, 28, 28},
                  playback_can_command(&view->playback, "previous"));
    scene_set_hit(scene, HIT_PLAY, (Rect){pill.x + 58.0f, cy - 16.0f, 32, 32}, !view->playback_preparing);
    scene_set_hit(scene, HIT_NEXT, (Rect){pill.x + 100.0f, cy - 14.0f, 28, 28},
                  playback_can_command(&view->playback, "next"));
    scene_set_hit(scene, HIT_MUTE, (Rect){pill.x + 150.0f, cy - 14.0f, 26, 28},
                  playback_can_volume(&view->playback));
    scene_set_hit(scene, HIT_VOLUME, (Rect){pill.x + 182.0f, cy - 8.0f, 98, 16},
                  playback_can_volume(&view->playback) && open > 0.6f);

    const HitId unused[] = {HIT_SHUFFLE,     HIT_REPEAT,       HIT_SEEK,        HIT_QUEUE,
                            HIT_DEVICES,     HIT_LYRICS,       HIT_MINI_PLAYER, HIT_PLAYER_LIKE,
                            HIT_PLAYER_SONG, HIT_PLAYER_ARTIST};

    for (unsigned i = 0; i < sizeof(unused) / sizeof(unused[0]); ++i) {
        scene->hits[unused[i]].enabled = false;
    }
}
