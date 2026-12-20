#include "scene_draw_internal.h"
#include "dark_palette.h"
#include "scene_internal.h"
#include <string.h>

void scene_draw_text(Canvas *canvas, const char *value, Rect rect, float size, bool bold, Color color) {
    canvas->text(canvas->context, value, rect, size,
                 (bold ? TEXT_BOLD : 0) | (rect.h <= size * 2 ? TEXT_VCENTER : 0), color);
}

void scene_draw_line(Canvas *canvas, float x, float y, float width, Color color) {
    canvas->box(canvas->context, (Rect){x, y, width, 1}, 0, color);
}

void scene_draw_equalizer(Canvas *canvas, float x, float y) {
    canvas->box(canvas->context, (Rect){x, y + 6, 2.5f, 8}, 1, DARK_ACCENT);
    canvas->box(canvas->context, (Rect){x + 4.5f, y + 1, 2.5f, 13}, 1, DARK_ACCENT);
    canvas->box(canvas->context, (Rect){x + 9, y + 4, 2.5f, 10}, 1, DARK_ACCENT);
}

void scene_draw_pill(const Scene *scene, Canvas *canvas, HitId id, const char *label, bool selected) {
    Rect rect = scene->hits[id].rect;
    Color background = selected ? DARK_TEXT : color_mix(DARK_TILE, DARK_HOVER, scene->hover[id]);

    canvas->box(canvas->context, rect, rect.h / 2, background);
    canvas->text(canvas->context, label, rect, 12, TEXT_CENTER | TEXT_VCENTER,
                 selected ? DARK_BLACK : DARK_TEXT);
}

void scene_draw_button(const Scene *scene, Canvas *canvas, HitId id, const char *label, Icon icon,
                       bool filled, Color base_bg, float icon_size, bool muted_rest) {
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
    Color rest = muted_rest ? color_mix(DARK_MUTED, DARK_TEXT, hover) : DARK_TEXT;
    Color foreground = active ? DARK_ACCENT : (hit.enabled ? rest : DARK_DISABLED);

    if (filled) {
        canvas->box(canvas->context, hit.rect, hit.rect.h / 2,
                    color_mix(DARK_TEXT, DARK_ACCENT_HOVER, hover));
        foreground = DARK_BLACK;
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
    InputState *state = id == HIT_CLIENT_ID               ? &scene->client_id_input
                        : id == HIT_LIST_FILTER           ? &scene->filter_input
                        : id == HIT_LIBRARY_FILTER        ? &scene->library_filter_input
                        : id == HIT_PLAYLIST_RENAME       ? &scene->playlist_rename_input
                        : id == HIT_BUILDER_SEARCH        ? &scene->builder_search_input
                        : id == HIT_ADD_SONG_SEARCH       ? &scene->add_song_input
                        : id == HIT_CHAT_INPUT            ? &scene->chat_input
                        : id == HIT_CHAT_RECIPIENT_SEARCH ? &scene->chat_recipient_input
                        : id == HIT_SHARE_SEARCH          ? &scene->share_input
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
        canvas->text(canvas->context, placeholder, rect, 13, TEXT_INPUT | TEXT_VCENTER, DARK_MUTED);
    } else {
        Rect text_rect =
            total_w + 8.0f > rect.w ? (Rect){rect.x - state->scroll_x, rect.y, total_w + 8.0f, rect.h} : rect;
        canvas->text(canvas->context, value, text_rect, 13, TEXT_INPUT | TEXT_VCENTER, DARK_TEXT);
    }

    if (focused && start == end && canvas->measure) {
        float caret_x = rect.x + cursor_x - state->scroll_x;

        if (caret_x > rect.x + visible_w) {
            caret_x = rect.x + visible_w;
        }

        if (caret_x < rect.x) {
            caret_x = rect.x;
        }

        canvas->box(canvas->context, (Rect){caret_x, rect.y + (rect.h - 14.0f) * 0.5f, 1, 14}, 0, DARK_TEXT);
    }

    if (clipped) {
        canvas->unclip(canvas->context);
    }
}

void scene_draw_song_heart(const Scene *scene, Canvas *canvas, HitId id, bool liked) {
    Rect rect = scene->hits[id].rect;

    if (!scene->hits[id].enabled) {
        return;
    }

    canvas_icon(canvas, liked ? ICON_HEART : ICON_HEART_OUTLINE,
                (Rect){rect.x + (rect.w - 18) / 2, rect.y + (rect.h - 18) / 2, 18, 18},
                liked ? DARK_ACCENT : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[id]));
}
