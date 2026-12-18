#include "app_name.h"
#include "scene_internal.h"
#include "artwork_cache.h"
#include "collection_scene.h"
#include "dark_palette.h"
#include "skeleton.h"
#include "home_scene.h"
#include "panel_scene.h"
#include "platform.h"
#include "search_scene.h"
#include "settings_scene.h"
#include "builder_scene.h"

#include <stdio.h>
#include <string.h>

#define BLACK 0x000000u
#define PANEL DARK_BODY
#define WHITE DARK_TEXT
#define MUTED DARK_MUTED

static void text(Canvas *canvas, const char *value, Rect rect, float size, bool bold, Color color) {
    canvas->text(canvas->context, value, rect, size,
                 (bold ? TEXT_BOLD : 0) | (rect.h <= size * 2 ? TEXT_VCENTER : 0), color);
}

static void line(Canvas *canvas, float x, float y, float width, Color color) {
    canvas->box(canvas->context, (Rect){x, y, width, 1}, 0, color);
}

static void equalizer(Canvas *canvas, float x, float y) {
    canvas->box(canvas->context, (Rect){x, y + 6, 2.5f, 8}, 1, DARK_ACCENT);
    canvas->box(canvas->context, (Rect){x + 4.5f, y + 1, 2.5f, 13}, 1, DARK_ACCENT);
    canvas->box(canvas->context, (Rect){x + 9, y + 4, 2.5f, 10}, 1, DARK_ACCENT);
}

static void pill(Scene *scene, Canvas *canvas, HitId id, const char *label, bool selected) {
    Rect rect = scene->hits[id].rect;
    Color background = selected ? WHITE : color_mix(DARK_TILE, DARK_HOVER, scene->hover[id]);

    canvas->box(canvas->context, rect, rect.h / 2, background);
    canvas->text(canvas->context, label, rect, 12, TEXT_CENTER | TEXT_VCENTER, selected ? BLACK : WHITE);
}

static void button(Scene *scene, Canvas *canvas, HitId id, const char *label, Icon icon, bool filled,
                   Color base_bg, float icon_size, bool muted_rest) {
    Hit hit = scene->hits[id];

    if (hit.rect.w <= 0) {
        return;
    }

    float hover = scene->hover[id];
    bool active = (id == HIT_QUEUE && scene->panel == PANEL_QUEUE) ||
                  (id == HIT_DEVICES && scene->panel == PANEL_DEVICES) ||
                  (id == HIT_FRIENDS && scene->panel == PANEL_FRIENDS) ||
                  (id == HIT_LYRICS && scene->panel == PANEL_LYRICS) ||
                  (id == HIT_MINI_PLAYER && scene->mini_player_open);
    Color rest = muted_rest ? color_mix(MUTED, WHITE, hover) : WHITE;
    Color foreground = active ? DARK_ACCENT : (hit.enabled ? rest : DARK_DISABLED);

    if (filled) {
        canvas->box(canvas->context, hit.rect, hit.rect.h / 2, color_mix(WHITE, DARK_ACCENT_HOVER, hover));
        foreground = BLACK;
    }

    if (!filled && hover > .01f) {
        canvas->box(canvas->context, hit.rect, hit.rect.h / 2, color_mix(base_bg, DARK_HOVER, hover));
    }

    if (label) {
        canvas->text(canvas->context, label, hit.rect, 14, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                     foreground);
    }

    if (!label) {
        canvas_icon(canvas, icon,
                    (Rect){hit.rect.x + (hit.rect.w - icon_size) / 2,
                           hit.rect.y + (hit.rect.h - icon_size) / 2, icon_size, icon_size},
                    foreground);
    }

    if (active && base_bg == DARK_CHROME) {
        canvas->ellipse(canvas->context,
                        (Rect){hit.rect.x + (hit.rect.w - 4) / 2, hit.rect.y + hit.rect.h - 1, 4, 4}, true, 1,
                        DARK_ACCENT);
    }
}

static unsigned input_utf8_next(const char *value, unsigned pos, unsigned len) {
    if (pos >= len) {
        return len;
    }

    ++pos;

    while (pos < len && ((unsigned char)value[pos] & 0xc0) == 0x80) {
        ++pos;
    }

    return pos;
}

static float measure_prefix(Canvas *canvas, const char *value, unsigned bytes) {
    if (!bytes || !canvas->measure) {
        return 0.0f;
    }

    char scratch[SEARCH_CAPACITY];

    if (bytes >= sizeof(scratch)) {
        bytes = sizeof(scratch) - 1;
    }

    memcpy(scratch, value, bytes);
    scratch[bytes] = 0;
    return canvas->measure(canvas->context, scratch, 13);
}

static unsigned input_hit_pos(Canvas *canvas, Rect rect, const char *value, unsigned len,
                              const InputState *state, float click_x) {
    if (!len || !canvas->measure) {
        return len;
    }

    float target_x = click_x - rect.x + state->scroll_x;

    if (target_x <= 0.0f) {
        return 0;
    }

    unsigned pos = 0;
    float prev_w = 0.0f;

    while (pos < len) {
        unsigned next = input_utf8_next(value, pos, len);
        float next_w = measure_prefix(canvas, value, next);

        if (target_x <= (prev_w + next_w) * 0.5f) {
            return pos;
        }

        pos = next;
        prev_w = next_w;
    }

    return len;
}

void scene_draw_input_text(Scene *scene, Canvas *canvas, Rect rect, const char *value,
                           const char *placeholder, HitId id, bool focused) {
    InputState *state = id == HIT_CLIENT_ID         ? &scene->client_id_input
                        : id == HIT_LIST_FILTER     ? &scene->filter_input
                        : id == HIT_LIBRARY_FILTER  ? &scene->library_filter_input
                        : id == HIT_PLAYLIST_RENAME ? &scene->playlist_rename_input
                        : id == HIT_BUILDER_SEARCH  ? &scene->builder_search_input
                        : id == HIT_ADD_SONG_SEARCH ? &scene->add_song_input
                                                    : &scene->search_input;
    unsigned len = (unsigned)strlen(value);

    if (state->cursor > len) {
        state->cursor = len;
    }

    if (state->anchor > len) {
        state->anchor = len;
    }

    if (focused && scene->select_all && len > 0 && state->cursor == state->anchor) {
        state->anchor = 0;
        state->cursor = len;
    }

    if (focused && scene->input_click_pending) {
        scene->input_click_pending = false;
        unsigned best = input_hit_pos(canvas, rect, value, len, state, scene->input_click_x);
        state->cursor = best;
        state->anchor = best;
        scene->select_all = false;
    }

    if (focused && scene->input_drag_pending) {
        scene->input_drag_pending = false;
        unsigned best = input_hit_pos(canvas, rect, value, len, state, scene->input_click_x);
        state->cursor = best;
        unsigned s = state->cursor < state->anchor ? state->cursor : state->anchor;
        unsigned e = state->cursor < state->anchor ? state->anchor : state->cursor;
        scene->select_all = len > 0 && s == 0 && e == len;
    }

    unsigned start = state->cursor < state->anchor ? state->cursor : state->anchor;
    unsigned end = state->cursor < state->anchor ? state->anchor : state->cursor;
    float visible_w = rect.w > 2.0f ? rect.w - 2.0f : 0.0f;
    float total_w = value[0] && canvas->measure ? canvas->measure(canvas->context, value, 13) : 0.0f;
    float cursor_x = focused ? measure_prefix(canvas, value, state->cursor) : 0.0f;

    if (!focused || total_w <= visible_w) {
        state->scroll_x = 0.0f;
    } else {
        if (cursor_x - state->scroll_x > visible_w) {
            state->scroll_x = cursor_x - visible_w;
        }

        if (cursor_x < state->scroll_x) {
            state->scroll_x = cursor_x;
        }

        float max_scroll = total_w - visible_w;

        if (state->scroll_x > max_scroll) {
            state->scroll_x = max_scroll;
        }

        if (state->scroll_x < 0.0f) {
            state->scroll_x = 0.0f;
        }
    }

    bool clipped = canvas->clip != NULL && canvas->unclip != NULL;

    if (clipped) {
        canvas->clip(canvas->context, rect, 0);
    }

    if (focused && start < end && canvas->measure) {
        float x0 = measure_prefix(canvas, value, start) - state->scroll_x;
        float x1 = measure_prefix(canvas, value, end) - state->scroll_x;

        if (x0 < 0.0f) {
            x0 = 0.0f;
        }

        if (x1 > rect.w) {
            x1 = rect.w;
        }

        if (x1 > x0) {
            float sel_h = rect.h < 18.0f ? rect.h : 18.0f;
            canvas->box(canvas->context,
                        (Rect){rect.x + x0, rect.y + (rect.h - sel_h) * 0.5f, x1 - x0, sel_h}, 3,
                        DARK_TEXT_SELECTION);
        }
    }

    if (!value[0]) {
        canvas->text(canvas->context, placeholder, rect, 13, TEXT_INPUT | TEXT_VCENTER, MUTED);
    } else {
        Rect text_rect =
            total_w + 8.0f > rect.w ? (Rect){rect.x - state->scroll_x, rect.y, total_w + 8.0f, rect.h} : rect;
        canvas->text(canvas->context, value, text_rect, 13, TEXT_INPUT | TEXT_VCENTER, WHITE);
    }

    if (focused && start == end && canvas->measure) {
        float caret_x = rect.x + cursor_x - state->scroll_x;

        if (caret_x > rect.x + visible_w) {
            caret_x = rect.x + visible_w;
        }

        if (caret_x < rect.x) {
            caret_x = rect.x;
        }

        canvas->box(canvas->context, (Rect){caret_x, rect.y + (rect.h - 14.0f) * 0.5f, 1, 14}, 0, WHITE);
    }

    if (clipped) {
        canvas->unclip(canvas->context);
    }
}

static void header(Scene *scene, const View *view, Canvas *canvas) {
    for (unsigned i = 0; i < 2; ++i) {
        HitId id = i ? HIT_FORWARD : HIT_BACK;
        Rect rect = scene->hits[id].rect;
        canvas->box(canvas->context, rect, rect.h / 2, color_mix(DARK_CHROME, DARK_HOVER, scene->hover[id]));
        canvas_icon(canvas, i ? ICON_CHEVRON_RIGHT : ICON_CHEVRON_LEFT,
                    (Rect){rect.x + 6, rect.y + 6, 16, 16}, scene->hits[id].enabled ? WHITE : DARK_DISABLED);
    }

    Rect top_home = scene->hits[HIT_TOP_HOME].rect;

    if (top_home.w > 0) {
        canvas->box(canvas->context, top_home, top_home.h / 2,
                    color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_TOP_HOME]));
        canvas_icon(canvas, ICON_HOME,
                    (Rect){top_home.x + (top_home.w - 18) / 2, top_home.y + (top_home.h - 18) / 2, 18, 18},
                    scene->home ? WHITE : color_mix(MUTED, WHITE, scene->hover[HIT_TOP_HOME]));
    }

    bool search_focused = scene->focus == HIT_SEARCH;
    Color search_fill = color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_SEARCH]);
    float radius = scene->search.h * 0.5f;

    if (search_focused) {
        Rect outline = scene->search;
        canvas->box(canvas->context, outline, radius, DARK_ACCENT);
        canvas->box(canvas->context, (Rect){outline.x + 1, outline.y + 1, outline.w - 2, outline.h - 2},
                    radius - 1, search_fill);
    } else {
        canvas->box(canvas->context, scene->search, radius, search_fill);
    }

    float icon_size = 17;
    canvas_icon(canvas, ICON_SEARCH,
                (Rect){scene->search.x + 13, scene->search.y + (scene->search.h - icon_size) / 2, icon_size,
                       icon_size},
                search_focused ? WHITE : color_mix(MUTED, WHITE, scene->hover[HIT_SEARCH]));

    Rect input = {scene->search.x + 38, scene->search.y + 6, scene->search.w - (scene->query[0] ? 70 : 52),
                  scene->search.h - 12};
    scene_draw_input_text(scene, canvas, input, scene->query, "Search", HIT_SEARCH, search_focused);

    if (scene->query[0]) {
        Rect clear = scene->hits[HIT_SEARCH_CLEAR].rect;

        if (scene->hover[HIT_SEARCH_CLEAR] > .01f) {
            canvas->box(canvas->context, clear, clear.h / 2,
                        color_mix(search_fill, DARK_HOVER, scene->hover[HIT_SEARCH_CLEAR]));
        }

        canvas_icon(canvas, ICON_CLOSE,
                    (Rect){clear.x + (clear.w - 12) / 2, clear.y + (clear.h - 12) / 2, 12, 12},
                    color_mix(MUTED, WHITE, scene->hover[HIT_SEARCH_CLEAR]));
    }

    Rect badge = scene->hits[HIT_PLAYING_ON].rect;

    if (scene->hits[HIT_PLAYING_ON].enabled) {
        float hover = scene->hover[HIT_PLAYING_ON];
        canvas->box(canvas->context, badge, badge.h / 2,
                    color_mix(DARK_ACCENT_TINT_HOVER, DARK_ART_TINT, hover));
        canvas->box(canvas->context, (Rect){badge.x + 1, badge.y + 1, badge.w - 2, badge.h - 2},
                    badge.h / 2 - 1, color_mix(DARK_ACCENT_TINT, DARK_ACCENT_TINT_HOVER, hover));
        canvas_icon(canvas, ICON_SPEAKER, (Rect){badge.x + 11, badge.y + 7, 16, 16}, DARK_ACCENT);

        canvas->text(canvas->context, view->playback.device,
                     (Rect){badge.x + 33, badge.y, badge.w - 44, badge.h}, 12, TEXT_BOLD | TEXT_VCENTER,
                     DARK_ACCENT);
    }

    Rect friends = scene->hits[HIT_FRIENDS].rect;
    bool friends_active = scene->panel == PANEL_FRIENDS;

    if (friends_active || scene->hover[HIT_FRIENDS] > .01f) {
        canvas->box(canvas->context, friends, friends.w / 2,
                    friends_active ? DARK_TILE : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_FRIENDS]));
    }

    canvas_icon(canvas, ICON_FRIENDS, (Rect){friends.x + 7, friends.y + 7, 18, 18},
                friends_active ? DARK_ACCENT : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_FRIENDS]));

    Rect avatar = scene->hits[HIT_PROFILE].rect;
    canvas->box(canvas->context, avatar, avatar.w / 2,
                color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_PROFILE]));
    Rect inner = {avatar.x + 3, avatar.y + 3, avatar.w - 6, avatar.h - 6};
    if (!canvas_artwork(canvas, view->profile.artwork, inner, inner.w / 2)) {
        canvas_icon(canvas, ICON_USER, (Rect){inner.x + 6, inner.y + 6, inner.w - 12, inner.h - 12}, WHITE);
    }
}

static bool playlist_playing(const View *view, const CatalogItem *item) {
    return item->id[0] && !strncmp(view->playback.context_uri, "spotify:playlist:", 17) &&
           !strcmp(item->id, view->playback.context_uri + 17);
}

static bool playlist_open(const Scene *scene, const View *view, const CatalogItem *item) {
    return !scene->home &&
           (scene->section == BROWSE_PLAYLIST_TRACKS || scene->section == BROWSE_ALBUM_TRACKS) &&
           item->id[0] && !strcmp(item->id, view->list.request.id);
}

static void collapsed_library(Scene *scene, const View *view, Canvas *canvas) {
    Rect builder = scene->hits[HIT_MIX_BUILDER].rect;
    bool builder_active = !scene->home && scene->section == BROWSE_MIX_BUILDER;
    float builder_hover = scene->hover[HIT_MIX_BUILDER];

    if (builder_active || builder_hover > .01f) {
        canvas->box(canvas->context, builder, 6,
                    color_mix(builder_active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, builder_hover));
    }

    canvas_icon(canvas, ICON_MIX_BUILDER, (Rect){builder.x + (builder.w - 19) / 2, builder.y + 7, 19, 19},
                builder_active ? DARK_ACCENT : color_mix(MUTED, WHITE, builder_hover));
    canvas->box(canvas->context, (Rect){14, 49, scene->sidebar.w - 28, 1}, 0, DARK_BORDER);

    Rect toggle = scene->hits[HIT_LIBRARY_COLLAPSE].rect;

    if (scene->hover[HIT_LIBRARY_COLLAPSE] > .01f) {
        canvas->box(canvas->context, toggle, 6,
                    color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_LIBRARY_COLLAPSE]));
    }

    canvas_icon(canvas, ICON_LIBRARY, (Rect){toggle.x + (toggle.w - 19) / 2, toggle.y + 6, 19, 19},
                color_mix(MUTED, WHITE, scene->hover[HIT_LIBRARY_COLLAPSE]));

    Rect liked = scene->hits[HIT_TRACKS].rect;
    bool liked_active = !scene->home && scene->section == BROWSE_SAVED_TRACKS;

    if (liked_active || scene->hover[HIT_TRACKS] > .01f) {
        canvas->box(
            canvas->context, liked, 6,
            color_mix(liked_active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, scene->hover[HIT_TRACKS]));
    }

    canvas_cover(canvas, NULL, (Rect){liked.x + (liked.w - 39) / 2, liked.y + 7, 39, 39}, 6, ICON_HEART);
    canvas->clip(canvas->context, scene->library_rows, 0);

    for (unsigned i = 0; i < 24; ++i) {
        HitId id = (HitId)(HIT_LIBRARY_FIRST + i);
        Rect row = scene->hits[id].rect;
        const CatalogItem *item = row.h > 0 ? list_row(&view->playlists, scene->library_first + i) : NULL;

        if (!item) {
            continue;
        }

        bool active = playlist_open(scene, view, item);

        if (active || scene->hover[id] > .01f) {
            canvas->box(canvas->context, row, 6,
                        color_mix(active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, scene->hover[id]));
        }

        Rect cover = {row.x + (row.w - 39) / 2, row.y + 7, 39, 39};
        canvas_cover(canvas, item->artwork, cover, 6, ICON_PLAYLIST);

        if (playlist_playing(view, item)) {
            canvas->box(canvas->context, (Rect){cover.x + cover.w - 15, cover.y + cover.h - 15, 18, 18}, 9,
                        DARK_CHROME);
            canvas_icon(canvas, ICON_VOLUME, (Rect){cover.x + cover.w - 13, cover.y + cover.h - 13, 14, 14},
                        DARK_ACCENT);
        }
    }

    canvas->unclip(canvas->context);
}

static void resize_edge(Scene *scene, Canvas *canvas, HitId id, float x) {
    float hover = scene->dragging == id ? 1 : scene->hover[id];

    if (!scene->hits[id].enabled || hover <= .01f) {
        return;
    }

    Rect handle = scene->hits[id].rect;
    canvas->box(canvas->context, (Rect){x - 1, handle.y, 2, handle.h}, 1,
                color_mix(DARK_BORDER, DARK_OUTLINE, hover));
}

static void sidebar(Scene *scene, const View *view, Canvas *canvas) {
    Rect bounds = scene->sidebar;
    bool collapsed = scene->library_collapsed;

    canvas->box(canvas->context, bounds, 0, DARK_CHROME);

    if (collapsed) {
        collapsed_library(scene, view, canvas);
        return;
    }

    Rect builder = scene->hits[HIT_MIX_BUILDER].rect;
    bool builder_active = !scene->home && scene->section == BROWSE_MIX_BUILDER;
    float builder_hover = scene->hover[HIT_MIX_BUILDER];

    if (builder_active || builder_hover > .01f) {
        canvas->box(canvas->context, builder, 6,
                    color_mix(builder_active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, builder_hover));
    }

    canvas_icon(canvas, ICON_MIX_BUILDER, (Rect){17, builder.y + 8, 18, 18},
                builder_active ? DARK_ACCENT : color_mix(MUTED, WHITE, builder_hover));
    text(canvas, "Mixtape", (Rect){44, builder.y + 6, bounds.w - 58, 22}, 13, true, WHITE);
    canvas->box(canvas->context, (Rect){14, 49, bounds.w - 28, 1}, 0, DARK_BORDER);

    Rect toggle = scene->hits[HIT_LIBRARY_COLLAPSE].rect;
    float toggle_hover = scene->hover[HIT_LIBRARY_COLLAPSE];

    if (toggle_hover > .01f) {
        canvas->box(canvas->context, toggle, 6, color_mix(DARK_CHROME, DARK_HOVER, toggle_hover));
    }

    canvas_icon(canvas, ICON_LIBRARY, (Rect){17, toggle.y + 6, 17, 17}, color_mix(MUTED, WHITE, toggle_hover));
    text(canvas, "Library", (Rect){44, toggle.y + 3, bounds.w - 118, 22}, 13, true, WHITE);

    Rect search_toggle = scene->hits[HIT_LIBRARY_SEARCH_TOGGLE].rect;
    float search_toggle_hover = scene->hover[HIT_LIBRARY_SEARCH_TOGGLE];
    bool search_open = scene->hits[HIT_LIBRARY_FILTER].enabled;

    if (search_toggle_hover > .01f || search_open) {
        canvas->box(canvas->context, search_toggle, 6,
                    color_mix(search_open ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, search_toggle_hover));
    }

    canvas_icon(canvas, ICON_SEARCH,
                (Rect){search_toggle.x + (search_toggle.w - 15) * 0.5f,
                       search_toggle.y + (search_toggle.h - 15) * 0.5f, 15, 15},
                search_open ? DARK_ACCENT : color_mix(MUTED, WHITE, search_toggle_hover));

    Rect refresh_btn = scene->hits[HIT_REFRESH].rect;
    float refresh_hover = scene->hover[HIT_REFRESH];

    if (refresh_hover > .01f) {
        canvas->box(canvas->context, refresh_btn, 6, color_mix(DARK_CHROME, DARK_HOVER, refresh_hover));
    }

    Color refresh_color = scene->refresh_spin > 0.0f
                              ? DARK_ACCENT
                              : color_mix(MUTED, WHITE, refresh_hover);
    canvas_refresh_icon(canvas,
                        (Rect){refresh_btn.x + (refresh_btn.w - 16) * 0.5f,
                               refresh_btn.y + (refresh_btn.h - 16) * 0.5f, 16, 16},
                        scene->refresh_spin, refresh_color);

    pill(scene, canvas, HIT_PLAYLISTS, "Playlists", scene->home || scene->section == BROWSE_PLAYLISTS);
    pill(scene, canvas, HIT_ALBUMS, "Albums", !scene->home && scene->section == BROWSE_SAVED_ALBUMS);
    pill(scene, canvas, HIT_ARTISTS, "Artists", !scene->home && scene->section == BROWSE_FOLLOWED_ARTISTS);

    if (search_open) {
        Rect lib_search = scene->hits[HIT_LIBRARY_FILTER].rect;
        bool lib_focused = scene->focus == HIT_LIBRARY_FILTER;
        canvas->box(canvas->context, lib_search, lib_search.h * 0.5f,
                    lib_focused ? DARK_ACCENT
                                : color_mix(DARK_BORDER, DARK_OUTLINE, scene->hover[HIT_LIBRARY_FILTER]));
        canvas->box(canvas->context,
                    (Rect){lib_search.x + 1, lib_search.y + 1, lib_search.w - 2, lib_search.h - 2},
                    lib_search.h * 0.5f - 1, DARK_BODY);
        canvas_icon(canvas, ICON_SEARCH, (Rect){lib_search.x + 9, lib_search.y + 7, 14, 14},
                    lib_focused ? WHITE : MUTED);
        scene_draw_input_text(
            scene, canvas,
            (Rect){lib_search.x + 28, lib_search.y, lib_search.w - 54, lib_search.h},
            scene->library_filter, "Filter library", HIT_LIBRARY_FILTER, lib_focused);

        if (scene->hits[HIT_LIBRARY_FILTER_CLEAR].enabled) {
            Rect clr = scene->hits[HIT_LIBRARY_FILTER_CLEAR].rect;
            canvas_icon(canvas, ICON_CLOSE, (Rect){clr.x + 4, clr.y + 4, 12, 12},
                        color_mix(MUTED, WHITE, scene->hover[HIT_LIBRARY_FILTER_CLEAR]));
        }
    } else {
        Rect sort_rect = scene->hits[HIT_LIBRARY_SORT].rect;
        float sort_hover = scene->hover[HIT_LIBRARY_SORT];
        canvas->box(canvas->context, sort_rect, sort_rect.h * 0.5f,
                    color_mix(DARK_TILE, DARK_HOVER, sort_hover));
        canvas_icon(canvas, ICON_CHEVRON_DOWN, (Rect){sort_rect.x + 9, sort_rect.y + 9, 10, 10},
                    color_mix(MUTED, WHITE, sort_hover));
        const char *sort_label = view->library_sort == LIBRARY_SORT_ALPHA     ? "A–Z"
                                 : view->library_sort == LIBRARY_SORT_CREATOR ? "Creator"
                                                                              : "Recently played";
        canvas->text(canvas->context, sort_label,
                     (Rect){sort_rect.x + 23, sort_rect.y, sort_rect.w - 30, sort_rect.h}, 11.5f,
                     TEXT_VCENTER, color_mix(DARK_TEXT, WHITE, sort_hover));

        pill(scene, canvas, HIT_LIBRARY_BY_YOU, "By You", view->library_by_you);
    }

    Rect liked = scene->hits[HIT_TRACKS].rect;
    bool liked_active = !scene->home && scene->section == BROWSE_SAVED_TRACKS;

    if (liked_active || scene->hover[HIT_TRACKS] > .01f) {
        canvas->box(
            canvas->context, liked, 6,
            color_mix(liked_active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, scene->hover[HIT_TRACKS]));
    }

    canvas_cover(canvas, NULL, (Rect){liked.x + 7, liked.y + 7, 39, 39}, 6, ICON_HEART);
    text(canvas, "Liked Songs", (Rect){liked.x + 56, liked.y + 9, liked.w - 58, 20}, 13, false,
         liked_active ? DARK_ACCENT : WHITE);
    char saved[48];

    if (view->library_loaded[0]) {
        unsigned total = view->library[0].total;
        snprintf(saved, sizeof(saved), "Playlist · %u %s", total, total == 1 ? "song" : "songs");
    } else {
        snprintf(saved, sizeof(saved), "Playlist · Saved tracks");
    }

    text(canvas, saved, (Rect){liked.x + 56, liked.y + 27, liked.w - 58, 18}, 12, false, MUTED);

    if (view->playlists.count) {
        canvas->clip(canvas->context, scene->library_rows, 0);

        for (unsigned i = 0; i < 24; ++i) {
            HitId id = (HitId)(HIT_LIBRARY_FIRST + i);
            Rect row = scene->hits[id].rect;

            if (row.h <= 0) {
                continue;
            }

            const CatalogItem *item = list_row(&view->playlists, scene->library_first + i);

            if (!item) {
                continue;
            }

            bool playing_context = playlist_playing(view, item);
            bool active = playlist_open(scene, view, item);

            if (active || scene->hover[id] > .01f) {
                canvas->box(canvas->context, row, 6,
                            color_mix(active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, scene->hover[id]));
            }

            canvas_cover(canvas, item->artwork, (Rect){row.x + 7, row.y + 7, 39, 39}, 6, ICON_PLAYLIST);
            text(canvas, item->title, (Rect){row.x + 56, row.y + 9, row.w - (playing_context ? 80 : 58), 20},
                 13, false, active || playing_context ? DARK_ACCENT : WHITE);
            float detail_width = row.w - (playing_context ? 80 : 58);
            char detail[320];
            snprintf(detail, sizeof(detail), "Playlist%s%s", item->detail[0] ? " · " : "", item->detail);
            bool compact = item->detail[0] && canvas->measure &&
                           canvas->measure(canvas->context, detail, 12) > detail_width;
            text(canvas, compact ? item->detail : detail, (Rect){row.x + 56, row.y + 27, detail_width, 18},
                 12, false, MUTED);

            if (playing_context) {
                canvas_icon(canvas, ICON_VOLUME, (Rect){row.x + row.w - 20, row.y + 19, 14, 14}, DARK_ACCENT);
            }
        }

        canvas->unclip(canvas->context);
        return;
    }

    if (view->playlists.loading || (!view->playlists.loaded && !scene->library_filter[0])) {
        for (unsigned i = 0; i < 6; ++i) {
            Rect row = {11, scene->library_rows.y + i * LIBRARY_ROW_HEIGHT, bounds.w - 22,
                        LIBRARY_ROW_HEIGHT};
            skeleton_row(canvas, row, 7, 39, 56);
        }

        return;
    }

    const char *empty =
        scene->library_filter[0] ? "No matching playlists" : "Your playlists will appear here.";
    text(canvas, empty, (Rect){18, scene->library_rows.y + 14, bounds.w - 36, 52}, 12, false, MUTED);
}

static void card(Scene *scene, Canvas *canvas, HitId id, const char *title, const char *subtitle,
                 Icon fallback, const char *url) {
    Rect rect = scene->hits[id].rect;

    if (rect.w <= 0 || rect.y + rect.h <= scene->content.y || rect.y >= scene->content.y + scene->content.h) {
        return;
    }

    float hover = scene->hover[id];
    canvas->box(canvas->context, rect, 8, color_mix(DARK_TILE, DARK_HOVER, hover));

    Rect cover = {rect.x + 12, rect.y + 12, rect.w - 24, rect.w - 24};
    canvas_cover(canvas, url, cover, fallback == ICON_USER ? cover.w / 2 : 6, fallback);
    text(canvas, title, (Rect){rect.x + 12, cover.y + cover.h + 10, rect.w - 24, 22}, 14, true, WHITE);
    text(canvas, subtitle, (Rect){rect.x + 12, cover.y + cover.h + 34, rect.w - 24, 36}, 12, false, MUTED);
}

static void sort_arrow(Canvas *canvas, float x, float cy, bool descending, Color color) {
    Point up[] = {{x, cy + 2.5f}, {x + 7, cy + 2.5f}, {x + 3.5f, cy - 2.5f}};
    Point down[] = {{x, cy - 2.5f}, {x + 7, cy - 2.5f}, {x + 3.5f, cy + 2.5f}};
    canvas->path(canvas->context, descending ? down : up, 3, true, true, 1, color);
}

static void sort_header(Scene *scene, const View *view, Canvas *canvas, HitId id, const char *label, Rect rect,
                        bool sortable) {
    ListSort sort = (ListSort)(id - HIT_SORT_INDEX);
    bool active = sortable && sort != LIST_SORT_NONE && view->list.sort == sort;
    Color color = active ? WHITE : color_mix(MUTED, WHITE, sortable ? scene->hover[id] : 0);
    text(canvas, label, rect, 12, false, color);

    if (!active || !canvas->measure) {
        return;
    }

    float width = canvas->measure(canvas->context, label, 12);
    sort_arrow(canvas, rect.x + width + 6, rect.y + rect.h / 2, view->list.sort_descending, DARK_ACCENT);
}

static void list_filter(Scene *scene, Canvas *canvas) {
    Rect box = scene->hits[HIT_LIST_FILTER].rect;

    if (!scene->hits[HIT_LIST_FILTER].enabled) {
        return;
    }

    bool focused = scene->focus == HIT_LIST_FILTER;
    Color fill = color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_LIST_FILTER]);

    if (focused) {
        canvas->box(canvas->context, box, 4, DARK_ACCENT);
        canvas->box(canvas->context, (Rect){box.x + 1, box.y + 1, box.w - 2, box.h - 2}, 3, fill);
    } else {
        canvas->box(canvas->context, box, 4, fill);
    }

    canvas_icon(canvas, ICON_SEARCH, (Rect){box.x + 9, box.y + 8, 16, 16}, focused ? WHITE : MUTED);
    const char *placeholder = scene->section == BROWSE_SAVED_TRACKS ? "Search in Liked Songs"
                              : scene->section == BROWSE_SONG_RADIO ? "Search in radio"
                                                                    : "Search in playlist";
    float inset = scene->list_filter[0] ? 66 : 42;
    scene_draw_input_text(scene, canvas, (Rect){box.x + 32, box.y + 4, box.w - inset, box.h - 8},
                          scene->list_filter, box.w < 200 ? "Search" : placeholder, HIT_LIST_FILTER, focused);

    Rect clear = scene->hits[HIT_LIST_FILTER_CLEAR].rect;

    if (scene->hits[HIT_LIST_FILTER_CLEAR].enabled) {
        canvas_icon(canvas, ICON_CLOSE, (Rect){clear.x + 6, clear.y + 6, 12, 12},
                    color_mix(MUTED, WHITE, scene->hover[HIT_LIST_FILTER_CLEAR]));
    }
}

static void content(Scene *scene, const View *view, Canvas *canvas) {
    Rect bounds = scene->content;
    float x = bounds.x + 24;
    float y = bounds.y - scene->main_scroll.offset;
    bool grid = scene->section == BROWSE_SAVED_ALBUMS || scene->section == BROWSE_PLAYLISTS ||
                scene->section == BROWSE_FOLLOWED_ARTISTS;
    bool loaded = view->list.loaded;
    const char *title = browse_label(scene->section);

    if (scene->section == BROWSE_SAVED_TRACKS) {
        title = "Liked Songs";
    }

    if ((scene->section == BROWSE_ALBUM_TRACKS || scene->section == BROWSE_PLAYLIST_TRACKS ||
         scene->section == BROWSE_ARTIST_ALBUMS || scene->section == BROWSE_ARTIST_LIKES ||
         scene->section == BROWSE_SONG_RADIO) &&
        scene->collection[0]) {
        title = scene->collection;
    }

    if (grid) {
        text(canvas, title, (Rect){x, y + 36, bounds.w - 48, 48}, 32, true, WHITE);
    }

    if (!grid) {
        bool liked = scene->section == BROWSE_SAVED_TRACKS;
        Color tint = liked ? DARK_LIKED_HEADER : DARK_ART_TINT;

        if (scene->collection_artwork[0] &&
            (scene->section == BROWSE_ALBUM_TRACKS || scene->section == BROWSE_PLAYLIST_TRACKS ||
             scene->section == BROWSE_SONG_RADIO)) {
            artwork_color(scene->collection_artwork, &tint);
        }

        Color mid = color_mix(tint, PANEL, .82f);
        canvas->gradient(canvas->context, (Rect){bounds.x, y, bounds.w, 184}, 0, tint, mid);
        canvas->gradient(canvas->context, (Rect){bounds.x, y + 184, bounds.w, 52}, 0, mid, PANEL);

        Rect cover = {x, y + 20, 156, 156};
        const char *cover_url =
            (scene->section == BROWSE_ALBUM_TRACKS || scene->section == BROWSE_PLAYLIST_TRACKS ||
             scene->section == BROWSE_ARTIST_LIKES || scene->section == BROWSE_SONG_RADIO)
                ? scene->collection_artwork
                : NULL;
        canvas_cover(canvas, cover_url, cover, 6, liked ? ICON_HEART : ICON_PLAYLIST);

        const char *kind_label = scene->section == BROWSE_QUEUE          ? "Queue"
                                 : scene->section == BROWSE_SONG_RADIO   ? "Mix"
                                 : scene->section == BROWSE_SAVED_TRACKS ? "Your library"
                                                                         : "Playlist";
        float meta_x = x + 180;
        float meta_w = bounds.w - 204;
        text(canvas, kind_label, (Rect){meta_x, y + 48, meta_w, 20}, 13, true, WHITE);

        if (scene->section == BROWSE_PLAYLIST_TRACKS && scene->playlist_editing &&
            scene->hits[HIT_PLAYLIST_RENAME].enabled) {
            Rect rename = scene->hits[HIT_PLAYLIST_RENAME].rect;
            canvas->box(canvas->context, rename, 8, DARK_ACCENT);
            canvas->box(canvas->context, (Rect){rename.x + 1, rename.y + 1, rename.w - 2, rename.h - 2}, 7,
                        DARK_BODY);
            scene_draw_input_text(scene, canvas, (Rect){rename.x + 12, rename.y, rename.w - 24, rename.h},
                                  scene->playlist_rename, "Playlist name", HIT_PLAYLIST_RENAME,
                                  scene->focus == HIT_PLAYLIST_RENAME);
        } else {
            text(canvas, title, (Rect){meta_x, y + 72, meta_w, 56},
                 strlen(title) > 26 || meta_w < 420 ? 30 : 42, true, WHITE);
        }

        char summary[384];
        unsigned total = loaded ? view->list.total : 0;
        char duration[64] = {0};

        if (loaded && view->list.duration_known && view->list.duration_ms > 0) {
            collection_duration_label(view->list.duration_ms, duration, sizeof(duration));
        }

        const char *progress = scene->section != BROWSE_ARTIST_LIKES || view->artist_likes_ready ? ""
                               : view->artist_likes_failed ? " · Incomplete; refresh to retry"
                                                          : " · Loading liked songs…";
        snprintf(summary, sizeof(summary), "%u %s%s%s%s", total,
                 scene->section == BROWSE_QUEUE ? "up next"
                 : total == 1                   ? "song"
                                                : "songs",
                 duration[0] ? ", " : "", duration, progress);

        if (scene->section == BROWSE_SEARCH && loaded) {
            snprintf(summary, sizeof(summary), "Results for %s", view->list.request.query);
        }

        if (loaded) {
            text(canvas, summary, (Rect){meta_x, y + 142, meta_w, 22}, 13, false, DARK_TEXT);
        } else if (view->list.loading) {
            skeleton_block(canvas, (Rect){meta_x, y + 149, meta_w * .38f, 10}, 4);
        }

        Rect play = scene->hits[HIT_OPEN].rect;
        Color play_fill = scene->hits[HIT_OPEN].enabled
                              ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, scene->hover[HIT_OPEN])
                              : DARK_TILE;
        canvas->box(canvas->context, play, play.h / 2, play_fill);
        canvas_icon(canvas, ICON_PLAY, (Rect){play.x + 13, play.y + 13, 18, 18}, BLACK);
        if (scene->hits[HIT_LINK].enabled) {
            button(scene, canvas, HIT_LINK, NULL, ICON_LINK, false, PANEL, 20, true);
        }

        if (scene->hits[HIT_PLAYLIST_MORE].enabled) {
            button(scene, canvas, HIT_PLAYLIST_MORE, NULL, ICON_MORE, false, PANEL, 20, true);
        }

        if (scene->hits[HIT_PLAYLIST_ADD_SONG].enabled) {
            Rect r = scene->hits[HIT_PLAYLIST_ADD_SONG].rect;
            canvas->box(canvas->context, r, r.h * 0.5f,
                        color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_PLAYLIST_ADD_SONG]));
            if (r.w == r.h) {
                canvas_icon(canvas, ICON_PLUS, (Rect){r.x + 7, r.y + 7, 18, 18}, WHITE);
            } else {
                canvas_icon(canvas, ICON_PLUS, (Rect){r.x + 11, r.y + 9, 14, 14}, WHITE);
                canvas->text(canvas->context, "Add songs", (Rect){r.x + 29, r.y, r.w - 35, r.h}, 12,
                             TEXT_BOLD | TEXT_VCENTER, WHITE);
            }
        }

        if (scene->hits[HIT_PLAYLIST_EDIT].enabled) {
            Rect r = scene->hits[HIT_PLAYLIST_EDIT].rect;
            canvas->box(canvas->context, r, r.h * 0.5f,
                        color_mix(DARK_BRAND, DARK_BRAND_HOVER, scene->hover[HIT_PLAYLIST_EDIT]));
            canvas->text(canvas->context, "Save", r, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, WHITE);
        }

        list_filter(scene, canvas);

        bool sortable = scene->hits[HIT_SORT_TITLE].enabled;
        const char *middle = scene->section == BROWSE_SEARCH ? "Artist / album" : "Album";
        sort_header(scene, view, canvas, HIT_SORT_INDEX, "#", (Rect){x + 6, y + 254, 24, 20}, sortable);
        sort_header(scene, view, canvas, HIT_SORT_TITLE, "Title", (Rect){x + 40, y + 254, 110, 20}, sortable);
        sort_header(scene, view, canvas, HIT_SORT_ALBUM, middle, (Rect){x + bounds.w * .53f, y + 254, 110, 20},
                    sortable);

        bool by_duration = sortable && view->list.sort == LIST_SORT_DURATION;
        Color clock = by_duration ? WHITE : color_mix(MUTED, WHITE, scene->hover[HIT_SORT_DURATION]);
        canvas_icon(canvas, ICON_CLOCK, (Rect){bounds.x + bounds.w - 66, y + 256, 16, 16}, clock);

        if (by_duration) {
            sort_arrow(canvas, bounds.x + bounds.w - 84, y + 264, view->list.sort_descending, DARK_ACCENT);
        }

        line(canvas, x, y + 277, bounds.w - 48, DARK_BORDER);
    }

    unsigned count = loaded ? view->list.count : 0;

    for (unsigned slot = 0; slot < ROW_SLOTS; ++slot) {
        HitId id = (HitId)(HIT_ROW_FIRST + slot);
        Rect row = scene->hits[id].rect;
        unsigned index = scene->first_row + slot;
        const CatalogItem *item = list_row(&view->list, index);

        if (row.w <= 0 || row.y + row.h <= bounds.y || row.y >= bounds.y + bounds.h) {
            continue;
        }

        if (!item) {
            if (view->list.loading && index >= view->list.count) {
                if (grid) {
                    skeleton_card(canvas, row, scene->section == BROWSE_FOLLOWED_ARTISTS);
                } else {
                    skeleton_row(canvas, row, 48, 40, 100);
                }
            }

            continue;
        }

        if (grid) {
            card(scene, canvas, id, item->title, item->kind == ITEM_ARTIST ? "Artist" : item->detail,
                 item->kind == ITEM_ARTIST     ? ICON_USER
                 : item->kind == ITEM_PLAYLIST ? ICON_PLAYLIST
                                               : ICON_ALBUM,
                 item->artwork);
            continue;
        }

        bool selected = (int)index == view->list.selected;
        float hover = scene->hover[id];

        if (selected || hover > .01f) {
            canvas->box(canvas->context, row, 6,
                        color_mix(selected ? DARK_SELECTED : DARK_BODY, DARK_HOVER, hover));
        }

        bool playing = view->playback.uri[0] && strlen(view->playback.uri) > 22 &&
                       !strcmp(view->playback.uri + strlen(view->playback.uri) - 22, item->id);

        if (playing) {
            equalizer(canvas, row.x + 15, row.y + 21);
        } else {
            char number[16];
            snprintf(number, sizeof(number), "%u", index + 1);
            text(canvas, number, (Rect){row.x + 14, row.y + 17, 28, 22}, 14, false, MUTED);
        }

        Rect cover = scene_song_art(scene, id);
        canvas_cover(canvas, item->artwork[0] ? item->artwork : scene->collection_artwork, cover, 4,
                     ICON_SONG);
        canvas_song_play(canvas, cover, 4, hover, item_can_play(item));

        float middle_x = x + bounds.w * .53f;
        float title_w = middle_x - row.x - 116;
        bool has_subtitle = item->detail[0] || !item->playable || item->explicit_content;
        float title_y = row.y + (has_subtitle ? 7 : 17);
        Color title_color = !item->playable ? DARK_DISABLED : playing ? DARK_ACCENT : WHITE;
        text(canvas, item->title, (Rect){row.x + 100, title_y, title_w, 22}, 14, false, title_color);

        float sub_x = row.x + 100;
        float sub_w = title_w;

        if (item->explicit_content) {
            canvas->box(canvas->context, (Rect){sub_x, row.y + 33, 13, 13}, 2, DARK_MUTED);
            canvas->text(canvas->context, "E", (Rect){sub_x, row.y + 33, 13, 13}, 9,
                         TEXT_CENTER | TEXT_VCENTER | TEXT_BOLD, PANEL);
            sub_x += 19;
            sub_w -= 19;
        }

        const char *artist_text = item->detail[0] ? item->detail : (item->playable ? "" : "Unavailable");
        text(canvas, artist_text, (Rect){sub_x, row.y + 29, sub_w, 20}, 12, false,
             color_mix(MUTED, WHITE, hover * .45f));

        HitId rm_id = (HitId)(HIT_ROW_REMOVE_FIRST + slot);
        float controls_width = scene->hits[rm_id].enabled ? 142 : 103;
        text(canvas, item->album_title,
             (Rect){middle_x, row.y + 17, row.x + row.w - controls_width - middle_x, 22}, 13, false,
             color_mix(MUTED, WHITE, hover * .45f));

        if (item->duration_known) {
            char dur[24];
            snprintf(dur, sizeof(dur), "%u:%02u", item->duration_ms / 60000, item->duration_ms / 1000 % 60);
            text(canvas, dur, (Rect){bounds.x + bounds.w - 72, row.y + 17, 44, 22}, 13, false, MUTED);
        }

        if (scene->hits[rm_id].enabled) {
            float rm_hov = scene->hover[rm_id];
            float row_show = hover > rm_hov ? hover : rm_hov;

            if (row_show > 0.01f) {
                Rect rm = scene->hits[rm_id].rect;
                Color bg = color_mix(DARK_TILE, 0xdc2626u, rm_hov);
                canvas->box(canvas->context, rm, rm.h * 0.5f, bg);
                canvas_icon(canvas, ICON_CLOSE, (Rect){rm.x + 6.0f, rm.y + 6.0f, 12.0f, 12.0f},
                            color_mix(MUTED, WHITE, rm_hov));
            }
        }
    }

    if (!count && !view->list.loading && view->list.filter[0]) {
        char message[SEARCH_CAPACITY + 32];
        snprintf(message, sizeof(message), "No songs match \"%s\".", view->list.filter);
        text(canvas, message, (Rect){x + 12, y + 318, bounds.w - 72, 32}, 16, true, WHITE);
        return;
    }

    if (!count && !view->list.loading) {
        float empty_y = bounds.y + (grid ? 150 : 318);
        const char *empty = scene->section == BROWSE_SAVED_TRACKS       ? "No liked songs yet"
                            : scene->section == BROWSE_SAVED_ALBUMS     ? "No saved albums yet"
                            : scene->section == BROWSE_FOLLOWED_ARTISTS ? "No followed artists yet"
                            : scene->section == BROWSE_PLAYLISTS        ? "No playlists yet"
                            : scene->section == BROWSE_PLAYLIST_TRACKS  ? "This playlist is empty"
                            : scene->section == BROWSE_QUEUE            ? "Your queue is empty"
                                                                        : "No songs found";
        text(canvas, empty, (Rect){x, empty_y, bounds.w - 48, 32}, 20, true, WHITE);

        if (scene->section == BROWSE_SAVED_TRACKS) {
            text(canvas, "Select the heart beside a song to save it here.",
                 (Rect){x, empty_y + 36, bounds.w - 48, 40}, 13, false, MUTED);
        }
    }
}

static void player(Scene *scene, const View *view, Canvas *canvas) {
    float y = scene->player.y;
    const char *title = view->playback.title[0] ? view->playback.title : "Nothing playing";
    const char *artist = view->playback.title[0] ? view->playback.artist : "Choose a song";
    float title_x = 77.0f;

    if (view->playback.title[0] && canvas->measure) {
        float title_w = canvas->measure(canvas->context, title, 13);
        float artist_w = canvas->measure(canvas->context, artist, 12);
        float measured = title_w > artist_w ? title_w : artist_w;

        scene->player_title_w = title_w;
        scene->player_artist_w = artist_w;
        scene->player_text_w = measured;
        scene->player_text_measured = true;
        copy_utf8(scene->player_measured_title, sizeof(scene->player_measured_title), title);
        copy_utf8(scene->player_measured_artist, sizeof(scene->player_measured_artist), artist);
        scene_player_update_text_hits(scene, view, title_w, artist_w);
    }

    bool has_like = scene->hits[HIT_PLAYER_LIKE].enabled;
    float title_width = scene_player_text_limit(scene, has_like);

    canvas->box(canvas->context, scene->player, 0, DARK_CHROME);
    line(canvas, 0, y, scene->width, DARK_BORDER);
    canvas_cover(canvas, view->playback.artwork, (Rect){18, y + 14, 49, 49}, 6, ICON_SONG);

    bool song_hot = scene->hits[HIT_PLAYER_SONG].enabled && scene->hover[HIT_PLAYER_SONG] > .05f;
    bool artist_hot = scene->hits[HIT_PLAYER_ARTIST].enabled && scene->hover[HIT_PLAYER_ARTIST] > .05f;
    Color song_color = WHITE;
    Color artist_color = scene->hits[HIT_PLAYER_ARTIST].enabled
                             ? color_mix(MUTED, WHITE, scene->hover[HIT_PLAYER_ARTIST])
                             : MUTED;
    text(canvas, title, (Rect){title_x, y + 21, title_width, 20}, 13, false, song_color);

    if (song_hot && scene->hits[HIT_PLAYER_SONG].rect.w > 0.0f) {
        line(canvas, title_x, y + 38.0f, scene->hits[HIT_PLAYER_SONG].rect.w, song_color);
    }

    text(canvas, artist, (Rect){title_x, y + 39, title_width, 18}, 12, false, artist_color);

    if (artist_hot && scene->hits[HIT_PLAYER_ARTIST].rect.w > 0.0f) {
        line(canvas, title_x, y + 54.0f, scene->hits[HIT_PLAYER_ARTIST].rect.w, artist_color);
    }

    button(scene, canvas, HIT_PREVIOUS, NULL, ICON_PREVIOUS, false, DARK_CHROME, 18, true);

    if (view->playback_preparing) {
        Rect play_r = scene->hits[HIT_PLAY].rect;
        canvas->box(canvas->context, play_r, play_r.h * 0.5f, WHITE);
        canvas_spinner(canvas, (Rect){play_r.x + 7, play_r.y + 7, 18, 18}, scene->play_spin, DARK_BODY);
    } else {
        button(scene, canvas, HIT_PLAY, NULL, view->playback.playing ? ICON_PAUSE : ICON_PLAY, true,
               DARK_CHROME, 18, false);
    }

    button(scene, canvas, HIT_NEXT, NULL, ICON_NEXT, false, DARK_CHROME, 18, true);
    button(scene, canvas, HIT_MUTE, NULL, scene->draft.volume == 0 && scene->hits[HIT_MUTE].enabled ? ICON_MUTE : ICON_VOLUME,
           false, DARK_CHROME, 17, true);
    button(scene, canvas, HIT_QUEUE, NULL, ICON_QUEUE, false, DARK_CHROME, 18, true);
    button(scene, canvas, HIT_DEVICES, NULL, ICON_SPEAKER, false, DARK_CHROME, 18, true);
    button(scene, canvas, HIT_LYRICS, NULL, ICON_LYRICS, false, DARK_CHROME, 18, true);

    button(scene, canvas, HIT_MINI_PLAYER, NULL, ICON_MINI_PLAYER, false, DARK_CHROME, 18, true);

    Rect shuffle = scene->hits[HIT_SHUFFLE].rect;
    Color shuffle_color =
        !scene->hits[HIT_SHUFFLE].enabled
            ? DARK_DISABLED
            : (view->playback.shuffle ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, scene->hover[HIT_SHUFFLE])
                                      : color_mix(MUTED, WHITE, scene->hover[HIT_SHUFFLE]));
    canvas_icon(canvas, ICON_SHUFFLE, (Rect){shuffle.x + 5, shuffle.y + 5, 18, 18}, shuffle_color);

    if (view->playback.shuffle) {
        canvas->ellipse(canvas->context, (Rect){shuffle.x + 12, shuffle.y + 25, 4, 4}, true, 1, DARK_ACCENT);
    }

    Rect repeat = scene->hits[HIT_REPEAT].rect;
    bool repeat_on = view->playback.repeat != REPEAT_OFF;
    Color repeat_color =
        !scene->hits[HIT_REPEAT].enabled
            ? DARK_DISABLED
            : (repeat_on ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, scene->hover[HIT_REPEAT])
                         : color_mix(MUTED, WHITE, scene->hover[HIT_REPEAT]));
    canvas_icon(canvas, ICON_REPEAT, (Rect){repeat.x + 5, repeat.y + 5, 18, 18}, repeat_color);

    if (repeat_on) {
        canvas->ellipse(canvas->context, (Rect){repeat.x + 12, repeat.y + 25, 4, 4}, true, 1, DARK_ACCENT);
    }

    if (view->playback.repeat == REPEAT_TRACK) {
        canvas->text(canvas->context, "1", (Rect){repeat.x + 9, repeat.y + 7, 10, 14}, 8,
                     TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_ACCENT);
    }

    Rect seek = scene->hits[HIT_SEEK].rect;
    unsigned fraction =
        scene->dragging == HIT_SEEK ? scene->draft.seek
        : view->playback.duration_ms
            ? (unsigned)((uint64_t)view->playback.position_ms * 1000 / view->playback.duration_ms)
            : 0;

    if (fraction > 1000) {
        fraction = 1000;
    }

    bool hot_seek = scene->hot == HIT_SEEK || scene->dragging == HIT_SEEK;
    float seek_fill = seek.w * fraction / 1000;
    canvas->box(canvas->context, (Rect){seek.x, seek.y + 5, seek.w, 4}, 2, DARK_TRACK);
    canvas->box(canvas->context, (Rect){seek.x, seek.y + 5, seek_fill, 4}, 2,
                hot_seek ? DARK_ACCENT_HOVER : WHITE);

    if (hot_seek && scene->hits[HIT_SEEK].enabled) {
        float knob = 8;
        canvas->ellipse(canvas->context,
                        (Rect){seek.x + seek_fill - knob / 2, seek.y + 7 - knob / 2, knob, knob}, true, 1,
                        WHITE);
    }

    char position[24];
    unsigned milliseconds = scene->dragging == HIT_SEEK
                                ? (unsigned)((uint64_t)view->playback.duration_ms * scene->draft.seek / 1000)
                                : view->playback.position_ms;
    snprintf(position, sizeof(position), "%u:%02u", milliseconds / 60000, milliseconds / 1000 % 60);
    canvas->text(canvas->context, position, (Rect){seek.x - 40, seek.y, 36, 14}, 11,
                 TEXT_CENTER | TEXT_VCENTER, MUTED);
    snprintf(position, sizeof(position), "%u:%02u", view->playback.duration_ms / 60000,
             view->playback.duration_ms / 1000 % 60);
    canvas->text(canvas->context, position, (Rect){seek.x + seek.w + 6, seek.y, 40, 14}, 11, TEXT_VCENTER,
                 MUTED);

    Rect volume = scene->hits[HIT_VOLUME].rect;
    bool hot_volume = scene->hot == HIT_VOLUME || scene->dragging == HIT_VOLUME;
    float vol_fill = volume.w * scene->draft.volume / 100;
    canvas->box(canvas->context, (Rect){volume.x, volume.y + 6, volume.w, 4}, 2, DARK_TRACK);
    canvas->box(canvas->context, (Rect){volume.x, volume.y + 6, vol_fill, 4}, 2,
                hot_volume ? DARK_ACCENT_HOVER : WHITE);

    if (hot_volume && scene->hits[HIT_VOLUME].enabled) {
        float knob = 8;
        canvas->ellipse(canvas->context,
                        (Rect){volume.x + vol_fill - knob / 2, volume.y + 8 - knob / 2, knob, knob}, true, 1,
                        WHITE);
    }
}

static void setup(Scene *scene, const View *view, Canvas *canvas) {
    if (!scene->setup_popup) {
        return;
    }

    static const char *steps[] = {
        [ENGINE_OFF] = "Log in to Spotify first.",
        [ENGINE_NEEDS_KEY] =
            "Spotify plays music on this computer through Spotify Soloist, its official "
            "background player. Create your free Soloist key (Premium account), copy it, then "
            "press Paste key. You only do this once.",
        [ENGINE_DOWNLOADING] = "Downloading Spotify Soloist from Spotify…",
        [ENGINE_STARTING] = "Starting Spotify Soloist…",
        [ENGINE_PAIRING] = "",
        [ENGINE_READY] = "Ready. Music now plays on this computer.",
        [ENGINE_FAILED] = "",
    };
    Rect panel = scene->setup_panel;
    bool instructions = view->engine == ENGINE_NEEDS_KEY;
    const char *message =
        !instructions && view->engine_message[0] ? view->engine_message : steps[view->engine];

    canvas->box(canvas->context, (Rect){panel.x - 4, panel.y - 4, panel.w + 8, panel.h + 8}, 16, DARK_BODY);
    canvas->box(canvas->context, panel, 14, DARK_SHEET);
    canvas_icon(canvas, ICON_DEVICE, (Rect){panel.x + 32, panel.y + 30, 28, 28}, DARK_ACCENT);
    text(canvas, "Play on this computer", (Rect){panel.x + 72, panel.y + 28, panel.w - 130, 32}, 20, true,
         WHITE);
    button(scene, canvas, HIT_CLOSE_SETUP, NULL, ICON_CLOSE, false, DARK_SHEET, 18, true);
    text(canvas, message, (Rect){panel.x + 32, panel.y + 84, panel.w - 64, 96}, 14, false, MUTED);

    if (instructions && view->engine_message[0]) {
        text(canvas, view->engine_message, (Rect){panel.x + 32, panel.y + 188, panel.w - 64, 48}, 13, false,
             DARK_ERROR);
    }

    Rect key = scene->hits[HIT_SETUP_KEY].rect;
    canvas->box(canvas->context, key, key.h / 2,
                color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, scene->hover[HIT_SETUP_KEY]));
    canvas->text(canvas->context, "Get your key", key, 14, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, WHITE);
    button(scene, canvas, HIT_SETUP_PASTE, "Paste key", ICON_LINK, true, DARK_SHEET, 18, false);

    if (scene->hits[HIT_SETUP_FORGET].enabled) {
        canvas->text(canvas->context, "Remove key", scene->hits[HIT_SETUP_FORGET].rect, 12,
                     TEXT_CENTER | TEXT_VCENTER, color_mix(MUTED, WHITE, scene->hover[HIT_SETUP_FORGET]));
    }
}

static void centered_text(Canvas *canvas, const char *value, Rect rect, float size, bool bold, Color color) {
    canvas->text(canvas->context, value, rect, size,
                 TEXT_CENTER | (bold ? TEXT_BOLD : 0) | (rect.h <= size * 2 ? TEXT_VCENTER : 0), color);
}

static void intro(Scene *scene, const View *view, Canvas *canvas) {
    float cx = scene->width * 0.5f;
    float cy = scene->height * 0.5f;
    canvas->box(canvas->context, (Rect){cx - 180, cy - 150, 360, 290}, 20,
                color_mix(PANEL, DARK_TILE, 0.35f));
    canvas_brand_logo(canvas, (Rect){cx - 46, cy - 114, 92, 92});
    centered_text(canvas, NATIVE_APP_NAME, (Rect){cx - 160, cy - 4, 320, 36}, 26, true, WHITE);
    centered_text(canvas, view->authenticated ? "Loading your music…" : "Connecting to Spotify…",
                  (Rect){cx - 160, cy + 36, 320, 24}, 13, false, MUTED);

    Rect track = {cx - 96, cy + 82, 192, 4};
    canvas->box(canvas->context, track, 2, DARK_TILE);
    float phase = (float)(platform_milliseconds() % 1300) / 1300.0f;
    float pill_w = 64.0f;
    float pill_x = track.x - pill_w * 0.5f + phase * (track.w + pill_w * 0.5f);
    float left = pill_x < track.x ? track.x : pill_x;
    float right = pill_x + pill_w > track.x + track.w ? track.x + track.w : pill_x + pill_w;

    if (right > left) {
        canvas->box(canvas->context, (Rect){left, track.y, right - left, track.h}, 2, DARK_ACCENT);
    }
}

static void login(Scene *scene, const View *view, Canvas *canvas) {
    Rect panel = scene->login_panel;
    canvas->gradient(canvas->context, panel, 16, DARK_TILE, PANEL);
    canvas->clip(canvas->context, panel, 16);
    canvas_brand_logo(canvas, (Rect){panel.x + panel.w / 2 - 24, panel.y + 24, 48, 48});
    centered_text(canvas, NATIVE_APP_NAME, (Rect){panel.x + 40, panel.y + 78, panel.w - 80, 22}, 14, true,
                  MUTED);
    centered_text(canvas, "Log in to Spotify", (Rect){panel.x + 32, panel.y + 108, panel.w - 64, 40}, 28,
                  true, WHITE);

    text(canvas, "1. Create an app in the Spotify Developer Dashboard.",
         (Rect){panel.x + 40, panel.y + 152, panel.w - 80, 22}, 13, false, MUTED);
    text(canvas, "2. Add this redirect URI in the app settings.",
         (Rect){panel.x + 40, panel.y + 176, panel.w - 80, 22}, 13, false, MUTED);
    text(canvas, REDIRECT_URI, (Rect){panel.x + 58, panel.y + 198, panel.w - 98, 22}, 13, true, WHITE);

    const HitId link_ids[] = {HIT_DEV_DASHBOARD, HIT_DEV_GUIDE};
    const char *link_labels[] = {"Developer Dashboard", "Setup guide"};

    for (unsigned i = 0; i < 2; ++i) {
        Rect link = scene->hits[link_ids[i]].rect;
        float hover = scene->hover[link_ids[i]];
        canvas->box(canvas->context, link, link.h / 2, color_mix(DARK_HOVER, DARK_CONTROL, hover));
        canvas_icon(canvas, ICON_EXTERNAL_LINK, (Rect){link.x + 14, link.y + 10, 14, 14},
                    color_mix(MUTED, WHITE, hover));
        canvas->text(canvas->context, link_labels[i], (Rect){link.x + 34, link.y, link.w - 44, link.h}, 12,
                     TEXT_BOLD | TEXT_VCENTER, WHITE);
    }

    text(canvas, "3. Paste your Spotify Client ID", (Rect){panel.x + 40, panel.y + 282, panel.w - 80, 20}, 13,
         true, WHITE);
    Rect field = scene->hits[HIT_CLIENT_ID].rect;
    bool focused = scene->focus == HIT_CLIENT_ID;
    Color fill = color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_CLIENT_ID]);

    if (focused) {
        canvas->box(canvas->context, field, 8, DARK_ACCENT);
        canvas->box(canvas->context, (Rect){field.x + 1, field.y + 1, field.w - 2, field.h - 2}, 7, fill);
    } else {
        canvas->box(canvas->context, field, 8, DARK_BORDER);
        canvas->box(canvas->context, (Rect){field.x + 1, field.y + 1, field.w - 2, field.h - 2}, 7, fill);
    }

    scene_draw_input_text(scene, canvas, (Rect){field.x + 12, field.y + 4, field.w - 24, field.h - 8},
                          scene->client_id, "32-character Client ID", HIT_CLIENT_ID, focused);

    button(scene, canvas, HIT_ACCOUNT, view->connecting ? "Check your browser…" : "Continue with Spotify",
           ICON_LINK, true, PANEL, 18, false);
    centered_text(canvas,
                  view->connecting ? "Approve Spotify access in your browser, then return here."
                                   : "Your Client ID is saved on this device.",
                  (Rect){panel.x + 40, panel.y + 430, panel.w - 80, 22}, 12, view->connecting,
                  view->connecting ? WHITE : MUTED);

    if (view->status[0] && strcmp(view->status, SIGN_IN_PROMPT)) {
        centered_text(canvas, view->status, (Rect){panel.x + 40, panel.y + 458, panel.w - 80, 56}, 12, false,
                      view->connecting ? MUTED : DARK_ERROR);
    }

    canvas->unclip(canvas->context);
}

static void song_heart(Scene *scene, Canvas *canvas, HitId id, bool liked) {
    Rect rect = scene->hits[id].rect;

    if (!scene->hits[id].enabled) {
        return;
    }

    canvas_icon(canvas, liked ? ICON_HEART : ICON_HEART_OUTLINE,
                (Rect){rect.x + (rect.w - 18) / 2, rect.y + (rect.h - 18) / 2, 18, 18},
                liked ? DARK_ACCENT : color_mix(MUTED, WHITE, scene->hover[id]));
}

static void list_hearts(Scene *scene, const View *view, Canvas *canvas, HitId first, HitId last) {
    for (HitId id = first; id <= last; ++id) {
        HitId parent = id == HIT_TOP_LIKE ? HIT_SEARCH_TOP
                     : id <= HIT_ROW_LIKE_LAST ? HIT_ROW_FIRST + id - HIT_ROW_LIKE_FIRST
                                              : HIT_POPULAR_FIRST + id - HIT_POPULAR_LIKE_FIRST;

        if (scene->hot != id && scene->focus != id && scene->hot != parent && scene->hover[parent] <= .01f) {
            continue;
        }

        const CatalogItem *item = scene_like_item(scene, view, id);

        if (item) {
            song_heart(scene, canvas, id, item->liked);
        }
    }
}

static void search_history(Scene *scene, const View *view, Canvas *canvas) {
    Rect panel = scene->search_history_panel;

    if (!scene->search_history_open || panel.w <= 0) {
        return;
    }

    canvas->box(canvas->context, panel, 8, DARK_TILE);
    text(canvas, "Recent searches", (Rect){panel.x + 14, panel.y + 7, panel.w - 28, 22}, 13, true, WHITE);

    if (!view->search_history_count) {
        text(canvas, "No recent searches", (Rect){panel.x + 14, panel.y + 34, panel.w - 28, 28}, 12, false,
             MUTED);
        return;
    }

    Rect list = {panel.x + 5, panel.y + 34, panel.w - 10, scene->search_history_scroll.viewport};
    canvas->clip(canvas->context, list, 0);

    for (unsigned i = 0; i < view->search_history_count && i < DESKTOP_SEARCH_HISTORY_LIMIT; ++i) {
        HitId id = (HitId)(HIT_HISTORY_FIRST + i);
        HitId like = (HitId)(HIT_HISTORY_LIKE_FIRST + i);
        HitId remove = (HitId)(HIT_HISTORY_REMOVE_FIRST + i);
        Rect row = scene->hits[id].rect;

        if (row.w <= 0) {
            continue;
        }

        const CatalogItem *item = &view->search_history[i];
        bool active = scene->hot == id || scene->hot == like || scene->hot == remove || scene->focus == id;

        if (active) {
            canvas->box(canvas->context, row, 5, DARK_HOVER);
        }

        Rect art = scene_song_art(scene, id);
        canvas_cover(canvas, item->artwork, art, 4, ICON_SONG);
        canvas_song_play(canvas, art, 4, scene->hover[id], item_can_play(item));
        text(canvas, item->title, (Rect){row.x + 56, row.y + 5, row.w - 122, 21}, 13, true, WHITE);
        text(canvas, item->detail, (Rect){row.x + 56, row.y + 26, row.w - 122, 18}, 12, false, MUTED);
        Rect clear = scene->hits[remove].rect;

        if (clear.w > 0) {
            canvas_icon(canvas, ICON_CLOSE, (Rect){clear.x + 6, clear.y + 6, 14, 14},
                        color_mix(MUTED, WHITE, scene->hover[remove]));
        }

        if (active || scene->focus == like) {
            song_heart(scene, canvas, like, item->liked);
        }
    }

    canvas->unclip(canvas->context);
    Rect thumb = scroll_thumb(&scene->search_history_scroll, (Rect){panel.x + panel.w - 6, list.y, 3, list.h});

    if (thumb.h > 0) {
        canvas->box(canvas->context, thumb, 2, DARK_MUTED);
    }
}

static void confirm_remove_dialog(const Scene *scene, Canvas *canvas) {
    if (!scene->confirm_remove_open) {
        return;
    }

    canvas->box(canvas->context, (Rect){0, 0, scene->width, scene->height}, 0, 0xa8000000u);
    Rect panel = scene->confirm_panel;
    canvas->box(canvas->context, panel, 12, DARK_BORDER);
    canvas->box(canvas->context, (Rect){panel.x + 1, panel.y + 1, panel.w - 2, panel.h - 2}, 11, DARK_TILE);

    const char *heading = "Remove playlist?";
    const char *action_label = "Remove";
    char body[256];
    const char *label_name = scene->confirm_remove_title[0] ? scene->confirm_remove_title : "This item";

    switch (scene->confirm_kind) {
    case CONFIRM_HOME_MIX_REMOVE:
        heading = "Remove Mixtape?";
        snprintf(body, sizeof(body), "\"%s\" will be removed from your Home screen.", label_name);
        break;
    case CONFIRM_PLAYLIST_TRACK_REMOVE:
        heading = "Remove from playlist?";
        snprintf(body, sizeof(body), "\"%s\" will be removed from this playlist.", label_name);
        break;
    case CONFIRM_MIX_TRACK_REMOVE:
        heading = "Remove from Mixtape?";
        snprintf(body, sizeof(body), "\"%s\" will be removed from this Mixtape.", label_name);
        break;
    case CONFIRM_DISCONNECT:
        heading = "Sign out?";
        action_label = "Sign out";
        snprintf(body, sizeof(body), "You will be disconnected from your Spotify account.");
        break;
    case CONFIRM_FRIENDS_DISCONNECT:
        heading = "Disconnect Listening activity?";
        action_label = "Disconnect";
        snprintf(body, sizeof(body),
                 "You will need to sign in again to view your friends' listening activity.");
        break;
    case CONFIRM_PLAYLIST_REMOVE:
    default:
        heading = "Remove playlist?";
        snprintf(body, sizeof(body), "\"%s\" will be removed from your library and profile.", label_name);
        break;
    }

    text(canvas, heading, (Rect){panel.x + 24, panel.y + 22, panel.w - 48, 28}, 18, true, WHITE);
    text(canvas, body, (Rect){panel.x + 24, panel.y + 60, panel.w - 48, 44}, 13, false, MUTED);

    Rect cancel = scene->hits[HIT_CONFIRM_CANCEL].rect;
    canvas->box(canvas->context, cancel, cancel.h * 0.5f,
                color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_CONFIRM_CANCEL]));
    canvas->text(canvas->context, "Cancel", cancel, 12.5f, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, WHITE);

    Rect remove = scene->hits[HIT_CONFIRM_REMOVE].rect;
    canvas->box(canvas->context, remove, remove.h * 0.5f,
                color_mix(0xd63649u, 0xe84a5eu, scene->hover[HIT_CONFIRM_REMOVE]));
    canvas->text(canvas->context, action_label, remove, 12.5f, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, WHITE);
}

static void playlist_picker_dialog(const Scene *scene, const View *view, Canvas *canvas) {
    if (!scene->playlist_picker_open) {
        return;
    }

    canvas->box(canvas->context, (Rect){0, 0, scene->width, scene->height}, 0, 0xa8000000u);
    Rect panel = scene->picker_panel;
    canvas->box(canvas->context, panel, 12, DARK_BORDER);
    canvas->box(canvas->context, (Rect){panel.x + 1, panel.y + 1, panel.w - 2, panel.h - 2}, 11, DARK_TILE);

    text(canvas, "Add to playlist", (Rect){panel.x + 20, panel.y + 16, panel.w - 64, 24}, 16, true, WHITE);
    text(canvas, scene->playlist_picker_track.title, (Rect){panel.x + 20, panel.y + 42, panel.w - 40, 18},
         12, false, MUTED);

    Rect close = scene->hits[HIT_PICKER_CLOSE].rect;
    canvas_icon(canvas, ICON_CLOSE, (Rect){close.x + 6, close.y + 6, 14, 14},
                color_mix(MUTED, WHITE, scene->hover[HIT_PICKER_CLOSE]));

    unsigned rows = view->library[2].count < 8 ? view->library[2].count : 8;

    if (!rows) {
        text(canvas, "No playlists loaded yet.", (Rect){panel.x + 20, panel.y + 78, panel.w - 40, 20}, 13,
             false, MUTED);
        return;
    }

    for (unsigned i = 0; i < rows; ++i) {
        HitId id = (HitId)(HIT_PICKER_ROW_FIRST + i);
        Rect r = scene->hits[id].rect;
        const CatalogItem *pl = &view->library[2].items[i];

        if (scene->hover[id] > 0.01f) {
            canvas->box(canvas->context, r, 8, color_mix(DARK_TILE, DARK_HOVER, scene->hover[id]));
        }

        Rect art = {r.x + 8, r.y + 5, 30, 30};
        canvas_cover(canvas, pl->artwork, art, 4, ICON_PLAYLIST);
        canvas->text(canvas->context, pl->title, (Rect){r.x + 48, r.y, r.w - 80, r.h}, 13, TEXT_VCENTER,
                     WHITE);
        canvas_icon(canvas, ICON_PLUS, (Rect){r.x + r.w - 26, r.y + 13, 14, 14},
                    color_mix(MUTED, DARK_ACCENT, scene->hover[id]));
    }
}

static void picker_action(Canvas *canvas, Rect button, Color background, bool active, bool pressed,
                          SongAddState state, bool enabled) {
    bool picked = state == SONG_ADD_DONE;
    Color border = DARK_OUTLINE;
    Color fill = background;
    Color ink = DARK_TEXT;

    if (picked) {
        border = active ? DARK_ACCENT_HOVER : DARK_ACCENT;
        fill = color_mix(background, DARK_ACCENT, pressed ? .18f : active ? .13f : .06f);
        ink = DARK_ACCENT_HOVER;
    } else if (!enabled) {
        border = DARK_CONTROL;
        ink = state == SONG_ADD_PENDING ? DARK_MUTED : DARK_DISABLED;
    } else if (active) {
        fill = pressed ? DARK_MUTED : DARK_TEXT;
        border = fill;
        ink = DARK_BODY;
    }

    canvas->box(canvas->context, button, button.h / 2, border);

    if (fill != border) {
        Rect inside = {button.x + 1, button.y + 1, button.w - 2, button.h - 2};
        canvas->box(canvas->context, inside, inside.h / 2, fill);
    }

    if (state == SONG_ADD_PENDING || state == SONG_ADD_FAILED) {
        const char *caption = state == SONG_ADD_PENDING ? "Adding…" : "Retry";
        canvas->text(canvas->context, caption, button, 12, TEXT_CENTER | TEXT_BOLD | TEXT_VCENTER, ink);
        return;
    }

    float inset = picked ? 10 : 17;
    Rect icon = {button.x + inset, button.y + 8, 14, 14};
    Rect label = {icon.x + 18, button.y, button.w - inset - 22, button.h};
    canvas_icon(canvas, picked ? ICON_CHECK : ICON_PLUS, icon, ink);
    canvas->text(canvas->context, picked ? "Added" : "Add", label, 12, TEXT_BOLD | TEXT_VCENTER, ink);
}

void scene_draw_picker_row(const Scene *scene, Canvas *canvas, HitId id, const RecSeedItem *item,
                           SongAddState state) {
    Hit hit = scene->hits[id];
    Rect row = hit.rect;
    bool focused = scene->keyboard_focus && scene->focus == id;
    bool active = hit.enabled && (scene->keyboard_focus ? focused : scene->hot == id);
    bool pressed = scene->pressed == id && scene->hot == id;
    float hover = hit.enabled && !scene->keyboard_focus ? scene->hover[id] : 0;
    Color background = color_mix(DARK_TILE, DARK_HOVER, focused ? 1 : hover);

    if (pressed) {
        background = DARK_SELECTED;
    }

    if (background != DARK_TILE) {
        canvas->box(canvas->context, row, 8, background);
    }

    float middle = row.y + row.h / 2;
    float side = row.h - 12;
    Rect art = {row.x + 8, middle - side / 2, side, side};
    Icon fallback = item->kind == ITEM_PLAYLIST ? ICON_PLAYLIST
                    : item->kind == ITEM_ALBUM  ? ICON_ALBUM
                                                : ICON_SONG;
    canvas_cover(canvas, item->artwork, art, 5, fallback);

    bool song = item->kind == ITEM_TRACK;
    float action_width = song ? 80 : 20;
    Rect action = {row.x + row.w - 10 - action_width, middle - 15, action_width, 30};
    float left = art.x + side + 12;
    float width = action.x - left - 12;
    Rect title = {left, item->detail[0] ? middle - 19 : middle - 10, width, 20};
    canvas->text(canvas->context, item->title, title, 14, TEXT_VCENTER, DARK_TEXT);

    if (item->detail[0]) {
        Rect detail = {left, middle + 1, width, 18};
        canvas->text(canvas->context, item->detail, detail, 12, TEXT_VCENTER, DARK_MUTED);
    }

    if (song) {
        picker_action(canvas, action, background, active, pressed, state, hit.enabled);
    } else {
        canvas_icon(canvas, ICON_CHEVRON_RIGHT, (Rect){action.x + 2, middle - 8, 16, 16},
                    active ? DARK_TEXT : DARK_MUTED);
    }
}

static void add_song_dialog(Scene *scene, const View *view, Canvas *canvas) {
    if (!scene->add_song_open) {
        return;
    }

    canvas->box(canvas->context, (Rect){0, 0, scene->width, scene->height}, 0, 0xa8000000u);
    Rect panel = scene->add_song_panel;
    canvas->box(canvas->context, panel, 12, DARK_BORDER);
    canvas->box(canvas->context, (Rect){panel.x + 1, panel.y + 1, panel.w - 2, panel.h - 2}, 11, DARK_TILE);

    text(canvas, "Add songs to playlist", (Rect){panel.x + 20, panel.y + 16, panel.w - 64, 24}, 16, true,
         WHITE);
    text(canvas, scene->add_song_playlist_title, (Rect){panel.x + 20, panel.y + 40, panel.w - 40, 18}, 12,
         false, MUTED);

    Rect close = scene->hits[HIT_ADD_SONG_CLOSE].rect;
    canvas_icon(canvas, ICON_CLOSE, (Rect){close.x + 6, close.y + 6, 14, 14},
                color_mix(MUTED, WHITE, scene->hover[HIT_ADD_SONG_CLOSE]));

    Rect search = scene->hits[HIT_ADD_SONG_SEARCH].rect;
    bool focused = scene->focus == HIT_ADD_SONG_SEARCH;
    canvas->box(canvas->context, search, search.h * 0.5f, focused ? DARK_ACCENT : DARK_BORDER);
    canvas->box(canvas->context, (Rect){search.x + 1, search.y + 1, search.w - 2, search.h - 2},
                search.h * 0.5f - 1, DARK_CHROME);
    canvas_icon(canvas, ICON_SEARCH, (Rect){search.x + 12, search.y + 10, 16, 16}, focused ? WHITE : MUTED);
    scene_draw_input_text(scene, canvas, (Rect){search.x + 34, search.y, search.w - 46, search.h},
                          scene->add_song_query, "Search for a song", HIT_ADD_SONG_SEARCH, focused);

    if (scene->add_song_due || (scene->add_song_query[0] && view->rec_seed_browser.loading)) {
        for (unsigned i = 0; i < 4; ++i) {
            skeleton_row(canvas, scene->hits[HIT_ADD_SONG_ROW_FIRST + i].rect, 8, 36, 54);
        }

        return;
    }

    if (!scene->add_song_count) {
        const char *message = !scene->add_song_query[0]         ? "Search for a song to add to this playlist."
                              : view->rec_seed_browser.error[0] ? view->rec_seed_browser.error
                                                                : "No songs found. Try another search.";
        text(canvas, message, (Rect){panel.x + 22, panel.y + 120, panel.w - 44, 48}, 13, false, MUTED);
        return;
    }

    for (unsigned i = 0; i < scene->add_song_count; ++i) {
        HitId id = (HitId)(HIT_ADD_SONG_ROW_FIRST + i);
        scene_draw_picker_row(scene, canvas, id, &scene->add_song_items[i], scene->add_song_states[i]);
    }
}

void scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    const char *priority_art[DESKTOP_SEARCH_HISTORY_LIMIT + 1];
    unsigned priority_count = 0;

    if (view->playback.artwork[0]) {
        priority_art[priority_count++] = view->playback.artwork;
    }

    if (scene->search_history_open && scene->search_history_panel.w > 0) {
        for (unsigned i = 0; i < view->search_history_count && i < DESKTOP_SEARCH_HISTORY_LIMIT; ++i) {
            if (scene->hits[HIT_HISTORY_FIRST + i].rect.w > 0 && view->search_history[i].artwork[0]) {
                priority_art[priority_count++] = view->search_history[i].artwork;
            }
        }
    }

    artwork_begin_frame(priority_art, priority_count);
    artwork_pin(view->profile.artwork);

    if (!scene->home) {
        if (collection_page(scene->section)) {
            artwork_pin(view->details.item.artwork);
            artwork_pin(view->details.artist.artwork);

            for (unsigned i = 0; i < view->details.popular_count; ++i) {
                artwork_pin(view->details.popular[i].artwork);
            }

            if (scene->section == BROWSE_PROFILE_PLAYLISTS) {
                artwork_pin(view->viewed_profile.artwork);
            }
        } else if (scene->section != BROWSE_SEARCH && scene->section != BROWSE_SETTINGS &&
                   scene->section != BROWSE_MIX_BUILDER) {
            artwork_pin(scene->collection_artwork);
        }

        if (scene->section == BROWSE_MIX_BUILDER) {
            RecSeedItem seed_items[12];
            unsigned seed_count = app_rec_seed_items(seed_items, 12);

            for (unsigned i = 0; i < seed_count; ++i) {
                if (scene->hits[HIT_BUILDER_RESULT_FIRST + i].enabled) {
                    artwork_pin(seed_items[i].artwork);
                }
            }

            if (view->rec_preview.ready) {
                RecPreviewTrack preview_tracks[REC_RESULT_LIMIT];
                unsigned count = app_rec_preview_tracks(preview_tracks, REC_RESULT_LIMIT);

                for (unsigned i = 0; i < count && i < REC_RESULT_LIMIT; ++i) {
                    if (scene->hits[HIT_BUILDER_PREVIEW_FIRST + i].enabled) {
                        artwork_pin(preview_tracks[i].artwork);
                    }
                }
            }
        }
    }

    if (scene->panel == PANEL_QUEUE && scene->panel_recent) {
        for (unsigned i = 0; i < view->recent_count; ++i) {
            artwork_pin(view->recent[i].artwork);
        }
    } else if (scene->panel == PANEL_QUEUE) {
        for (unsigned i = 0; i < QUEUE_VISIBLE_SLOTS; ++i) {
            const CatalogItem *item = queue_row(&view->queue, scene->panel_first + i);

            if (item) {
                artwork_pin(item->artwork);
            }
        }
    }

    if (!scene->home && scene->section == BROWSE_SEARCH && scene->search_filter == SEARCH_ALL) {
        for (unsigned i = 0; i < view->search_artist_count; ++i) {
            artwork_pin(view->search_artists[i].artwork);
        }

        for (unsigned i = 0; i < view->search_album_count; ++i) {
            artwork_pin(view->search_albums[i].artwork);
        }

        for (unsigned i = 0; i < view->search_playlist_count; ++i) {
            artwork_pin(view->search_playlists[i].artwork);
        }
    }

    for (unsigned i = 0; scene->home && i < HOME_SHELF_COUNT * HOME_SHELF_COLUMNS; ++i) {
        const CatalogItem *item = scene_home_item(view, i);

        if (item && scene->hits[HIT_CARD_FIRST + i].enabled) {
            artwork_pin(item->artwork);
        }
    }

    for (unsigned i = 1; scene->home && i <= HIT_HOME_QUICK_LAST - HIT_HOME_QUICK_FIRST; ++i) {
        const CatalogItem *item = scene_home_quick_item(view, i);

        if (item && scene->hits[HIT_HOME_QUICK_FIRST + i].enabled) {
            artwork_pin(item->artwork);
        }
    }

    for (unsigned i = 0; i < 24; ++i) {
        const CatalogItem *item = list_row(&view->playlists, scene->library_first + i);

        if (item && scene->hits[HIT_LIBRARY_FIRST + i].enabled) {
            artwork_pin(item->artwork);
        }
    }

    for (unsigned slot = 0; slot < ROW_SLOTS; ++slot) {
        const CatalogItem *item = list_row(&view->list, scene->first_row + slot);

        if (scene->hits[HIT_ROW_FIRST + slot].rect.w > 0 && item) {
            artwork_pin(item->artwork);
        }
    }

    canvas->box(canvas->context, (Rect){0, 0, scene->width, scene->height}, 0, PANEL);

    if (scene->intro_screen) {
        intro(scene, view, canvas);
        return;
    }

    if (scene->login_screen) {
        login(scene, view, canvas);
        return;
    }

    if (scene->lyrics_fullscreen) {
        player(scene, view, canvas);
        song_heart(scene, canvas, HIT_PLAYER_LIKE, view->playback_liked);
        panel_scene_draw(scene, view, canvas);
        scene_scrollbars(scene, canvas);
            setup(scene, view, canvas);
        return;
    }

    sidebar(scene, view, canvas);
    header(scene, view, canvas);
    canvas->clip(canvas->context, scene->content, 0);

    if (scene->home) {
        home_scene_draw(scene, view, canvas);
    }

    if (!scene->home && scene->section == BROWSE_SEARCH) {
        search_scene_draw(scene, view, canvas);
    }

    if (!scene->home && collection_page(scene->section)) {
        collection_scene_draw(scene, view, canvas);
    }

    if (!scene->home && scene->section == BROWSE_SETTINGS) {
        settings_scene_draw(scene, view, canvas);
    }

    if (!scene->home && scene->section == BROWSE_MIX_BUILDER) {
        builder_scene_draw(scene, view, canvas);
    }

    if (!scene->home && scene->section != BROWSE_SEARCH && scene->section != BROWSE_SETTINGS &&
        scene->section != BROWSE_MIX_BUILDER && !collection_page(scene->section)) {
        content(scene, view, canvas);
    }

    if (!scene->home && scene->section != BROWSE_SETTINGS && scene->section != BROWSE_MIX_BUILDER) {
        list_hearts(scene, view, canvas, HIT_TOP_LIKE, HIT_POPULAR_LIKE_LAST);
    }

    if (view->status[0]) {
        if (canvas->measure) {
            scene_layout_notice(scene, canvas->measure(canvas->context, view->status, 13));
        }

        Rect notice = scene->hits[HIT_DISMISS_STATUS].rect;
        float hover = scene->hover[HIT_DISMISS_STATUS];
        canvas->box(canvas->context, notice, 10, DARK_CONTROL);
        canvas->box(canvas->context, (Rect){notice.x + 1, notice.y + 1, notice.w - 2, notice.h - 2}, 9,
                    color_mix(DARK_TILE, DARK_HOVER, hover));

        Rect message = {notice.x + 14, notice.y + 10, notice.w - 54, notice.h - 20};
        canvas->text(canvas->context, view->status, message, 13, notice.h > 38 ? 0 : TEXT_VCENTER, DARK_TEXT);
        canvas_icon(canvas, ICON_CLOSE, (Rect){notice.x + notice.w - 28, notice.y + notice.h / 2 - 8, 16, 16},
                    color_mix(MUTED, WHITE, hover));
    }

    canvas->unclip(canvas->context);
    player(scene, view, canvas);
    song_heart(scene, canvas, HIT_PLAYER_LIKE, view->playback_liked);
    panel_scene_draw(scene, view, canvas);
    resize_edge(scene, canvas, HIT_LIBRARY_RESIZE, scene->sidebar.x + scene->sidebar.w);
    resize_edge(scene, canvas, HIT_PANEL_RESIZE, scene->side_panel.x);
    search_history(scene, view, canvas);
    scene_scrollbars(scene, canvas);
    setup(scene, view, canvas);

    if (scene->menu.open) {
        Rect r = scene->menu.rect;
        canvas->box(canvas->context, (Rect){r.x - 2, r.y - 2, r.w + 4, r.h + 4}, 10, DARK_BODY);
        canvas->box(canvas->context, r, 8, DARK_TILE);

        for (unsigned i = 0; i < scene->menu.count && i < 6; ++i) {
            HitId id = (HitId)(HIT_CTX_FIRST + i);
            Rect row = scene->hits[id].rect;
            canvas->box(canvas->context, row, 4, color_mix(DARK_TILE, DARK_HOVER, scene->hover[id]));
            static const Icon icons[] = {
                [CTX_PLAY] = ICON_PLAY,    [CTX_QUEUE] = ICON_QUEUE,  [CTX_DEQUEUE] = ICON_CLOSE,       [CTX_RADIO] = ICON_RADIO,
                [CTX_ALBUM] = ICON_ALBUM,
                [CTX_ARTIST] = ICON_USER,
                [CTX_LINK] = ICON_EXTERNAL_LINK,
                [CTX_PROFILE] = ICON_USER,
                [CTX_SETTINGS] = ICON_SETTINGS,
                [CTX_LOGOUT] = ICON_LOGOUT,
                [CTX_ADD_TO_PLAYLIST] = ICON_PLUS,
                [CTX_REMOVE_FROM_PLAYLIST] = ICON_CLOSE,
                [CTX_PLAYLIST_EDIT] = ICON_SETTINGS,
                [CTX_PLAYLIST_PRIVACY] = ICON_USER,
                [CTX_PLAYLIST_REMOVE] = ICON_CLOSE,
                [CTX_REMOVE_HOME_MIX] = ICON_CLOSE};
            ContextAction action = scene->menu.actions[i];
            Icon icon = icons[action];

            if (action == CTX_LOGOUT && !view->authenticated) {
                icon = ICON_LOGIN;
            }

            if (action == CTX_PLAY && !item_can_play(&scene->menu.item)) {
                icon = scene->menu.item.kind == ITEM_ALBUM    ? ICON_ALBUM
                       : scene->menu.item.kind == ITEM_ARTIST ? ICON_USER
                                                              : ICON_PLAYLIST;
            }

            bool danger = action == CTX_PLAYLIST_REMOVE || action == CTX_REMOVE_FROM_PLAYLIST ||
                          action == CTX_REMOVE_HOME_MIX;
            canvas_icon(canvas, icon, (Rect){row.x + 10, row.y + (row.h - 18) / 2, 18, 18},
                        danger ? DARK_ERROR : color_mix(MUTED, WHITE, scene->hover[id]));
            canvas->text(canvas->context, scene->menu.labels[i],
                         (Rect){row.x + 38, row.y, row.w - 48, row.h}, 13, TEXT_VCENTER,
                         danger ? DARK_ERROR : WHITE);
        }
    }

    confirm_remove_dialog(scene, canvas);
    playlist_picker_dialog(scene, view, canvas);
    add_song_dialog(scene, view, canvas);
}
