#include "scene_layout_internal.h"
#include "dark_palette.h"
#include "skeleton.h"
#include "collection_scene.h"
#include "home_scene.h"
#include "panel_scene.h"
#include "platform.h"
#include "search_scene.h"
#include "settings_scene.h"
#include "builder_scene.h"

#include <stdio.h>
#include <string.h>

void scene_set_hit(Scene *scene, HitId id, Rect rect, bool enabled) {
    scene->hits[id] = (Hit){rect, enabled};
}

float scene_view_scale(float width, float height, float minimum) {
    float scale = width / 1280.0f;
    float vertical = height / 800.0f;

    if (scale > vertical) {
        scale = vertical;
    }

    if (scale > 1.5f) {
        scale = 1.5f;
    }

    return scale > minimum ? scale : minimum;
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
                      scene->side_panel.y + QUEUE_LIST_TOP + slot * QUEUE_ROW_HEIGHT + 5 - sub, 32, 32};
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

HitId scene_hit(const Scene *scene, float x, float y) {
    if (scene->playlist_picker_open) {
        if (scene->hits[HIT_PICKER_CLOSE].enabled &&
            scene_contains(scene->hits[HIT_PICKER_CLOSE].rect, x, y)) {
            return HIT_PICKER_CLOSE;
        }

        for (int i = HIT_PICKER_ROW_LAST; i >= HIT_PICKER_ROW_FIRST; --i) {
            if (scene->hits[i].enabled && scene_contains(scene->hits[i].rect, x, y)) {
                return (HitId)i;
            }
        }

        return HIT_NONE;
    }

    if (scene->add_song_open) {
        if (scene->hits[HIT_ADD_SONG_CLOSE].enabled &&
            scene_contains(scene->hits[HIT_ADD_SONG_CLOSE].rect, x, y)) {
            return HIT_ADD_SONG_CLOSE;
        }

        if (scene->hits[HIT_ADD_SONG_SEARCH].enabled &&
            scene_contains(scene->hits[HIT_ADD_SONG_SEARCH].rect, x, y)) {
            return HIT_ADD_SONG_SEARCH;
        }

        for (int i = HIT_ADD_SONG_ROW_LAST; i >= HIT_ADD_SONG_ROW_FIRST; --i) {
            if (scene->hits[i].enabled && scene_contains(scene->hits[i].rect, x, y)) {
                return (HitId)i;
            }
        }

        return HIT_NONE;
    }

    if (scene->confirm_remove_open) {
        if (scene->hits[HIT_CONFIRM_REMOVE].enabled &&
            scene_contains(scene->hits[HIT_CONFIRM_REMOVE].rect, x, y)) {
            return HIT_CONFIRM_REMOVE;
        }

        if (scene->hits[HIT_CONFIRM_CANCEL].enabled &&
            scene_contains(scene->hits[HIT_CONFIRM_CANCEL].rect, x, y)) {
            return HIT_CONFIRM_CANCEL;
        }

        return HIT_NONE;
    }

    if (scene->menu.open) {
        for (int i = HIT_CTX_LAST; i >= HIT_CTX_FIRST; --i) {
            if (scene->hits[i].enabled && scene_contains(scene->hits[i].rect, x, y)) {
                return (HitId)i;
            }
        }

        return HIT_NONE;
    }

    if (scene->search_history_open && !scene->setup_popup &&
        scene_contains(scene->search_history_panel, x, y)) {
        for (int i = HIT_HISTORY_REMOVE_LAST; i >= HIT_HISTORY_FIRST; --i) {
            if (y >= scene->search_history_panel.y + 34 &&
                y < scene->search_history_panel.y + 34 + scene->search_history_scroll.viewport &&
                scene->hits[i].enabled && scene_contains(scene->hits[i].rect, x, y)) {
                return (HitId)i;
            }
        }

        return HIT_NONE;
    }

    for (int i = HIT_HISTORY_FIRST - 1; i > 0; --i) {
        bool home_result = (i >= HIT_HOME_QUICK_FIRST && i <= HIT_HOME_PLAYLISTS) ||
                           (i >= HIT_CARD_FIRST && i <= HIT_CARD_LAST);

        if (scene->home && home_result && !scene_contains(scene->content, x, y)) {
            continue;
        }

        if (i >= HIT_LIBRARY_FIRST && i <= HIT_LIBRARY_LAST && !scene_contains(scene->library_rows, x, y)) {
            continue;
        }

        if (scene->panel != PANEL_NONE && !scene->setup_popup && scene_contains(scene->side_panel, x, y) &&
            i != HIT_PANEL_CLOSE && i != HIT_PANEL_QUEUE && i != HIT_PANEL_PREVIOUS && i != HIT_PANEL_PLAY &&
            i != HIT_PANEL_NEXT && i != HIT_SCROLL_PANEL && i != HIT_TRANSFER && i != HIT_QUEUE_CLEAR &&
            i != HIT_PANEL_RESIZE && (i < HIT_DEVICE_FIRST || i > HIT_DEVICE_LAST) &&
            (i < HIT_QUEUE_ROW_FIRST || i > HIT_QUEUE_LIKE_LAST) &&
            (i < HIT_LYRICS_FULLSCREEN || i > HIT_LYRIC_LAST) &&
            (i < HIT_PANEL_RECENT_TAB || i > HIT_PANEL_RECENT_LAST) &&
            (i < HIT_FRIENDS_CONNECT || i > HIT_FRIEND_CONTEXT_LAST)) {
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
                               i == HIT_ARTIST_LIKES || i == HIT_SETTING_SEARCH_RADIO ||
                               (i >= HIT_SETTING_REGEN_MIXES && i <= HIT_SETTING_FRIENDS) ||
                               (i >= HIT_PLAYLIST_EDIT && i <= HIT_PLAYLIST_ADD_SONG) ||
                               (i >= HIT_ROW_REMOVE_FIRST && i <= HIT_ROW_REMOVE_LAST) ||
                               (i >= HIT_BUILDER_SEARCH && i <= HIT_BUILDER_PREVIEW_REMOVE_LAST);

        if (!scene->home && scene->section != BROWSE_SEARCH && content_control &&
            (y < scene->content.y || y >= scene->content.y + scene->content.h || x < scene->content.x ||
             x >= scene->content.x + scene->content.w)) {
            continue;
        }

        if (scene->setup_popup && !setup_hit(i)) {
            continue;
        }

        if (scene->hits[i].enabled && scene_contains(scene->hits[i].rect, x, y)) {
            return (HitId)i;
        }
    }

    return HIT_NONE;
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
