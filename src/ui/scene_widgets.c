#include "scene_draw_internal.h"
#include "dark_palette.h"
#include "scene_internal.h"
#include "platform.h"
#include <math.h>
#include <string.h>

void scene_draw_text(Canvas *canvas, const char *value, Rect rect, float size, bool bold, Color color) {
    canvas->text(canvas->context, value, rect, size,
                 (bold ? TEXT_BOLD : 0) | (rect.h <= size * 2 ? TEXT_VCENTER : 0), color);
}

void scene_draw_line(Canvas *canvas, float x, float y, float width, Color color) {
    canvas->box(canvas->context, (Rect){x, y, width, 1}, 0, color);
}

static float equalizer_bar(float phase, float f1, float f2, float offset) {
    float wave = 0.5f + 0.32f * sinf(phase * f1 + offset) + 0.18f * sinf(phase * f2 + offset * 1.7f);

    if (wave < 0.0f) {
        wave = 0.0f;
    }

    if (wave > 1.0f) {
        wave = 1.0f;
    }

    return 3.0f + 10.0f * wave;
}

void scene_draw_equalizer(Scene *scene, Canvas *canvas, float x, float y, unsigned seed, bool moving) {
    float h0 = 8.0f;
    float h1 = 13.0f;
    float h2 = 10.0f;

    if (moving) {
        float base = (float)(seed % 17) * 0.91f;
        h0 = equalizer_bar(scene->eq_phase, 5.2f, 9.7f, base + 0.4f);
        h1 = equalizer_bar(scene->eq_phase, 6.4f, 11.1f, base + 2.3f);
        h2 = equalizer_bar(scene->eq_phase, 4.7f, 8.9f, base + 4.1f);

        // NOTE: Bars only keep the frame clock running while they are on screen and playing.
        scene->eq_active = true;
        scene_damage_union(&scene->eq_damage, (Rect){x - 2.0f, y - 2.0f, 16.0f, 19.0f});

        if (!scene->animating) {
            scene->last_ms = platform_milliseconds();
        }

        scene->animating = true;
    }

    float bottom = y + 13.0f;

    canvas->box(canvas->context, (Rect){x, bottom - h0, 2.5f, h0}, 1.0f, DARK_ACCENT);
    canvas->box(canvas->context, (Rect){x + 4.5f, bottom - h1, 2.5f, h1}, 1.0f, DARK_ACCENT);
    canvas->box(canvas->context, (Rect){x + 9.0f, bottom - h2, 2.5f, h2}, 1.0f, DARK_ACCENT);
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
                        : id == HIT_CREATE_NAME           ? &scene->create_input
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

void scene_draw_song_heart(const Scene *scene, Canvas *canvas, HitId id, SongHeart heart, float size) {
    Rect rect = scene->hits[id].rect;

    if (!scene->hits[id].enabled) {
        return;
    }

    Rect icon = {rect.x + (rect.w - size) / 2, rect.y + (rect.h - size) / 2, size, size};

    // Until the answer arrives the outline stays dimmed and does not react to hover.
    if (heart.unknown) {
        canvas_icon(canvas, ICON_HEART_OUTLINE, icon, DARK_DISABLED);
        return;
    }

    canvas_icon(canvas, heart.liked ? ICON_HEART : ICON_HEART_OUTLINE, icon,
                heart.liked ? DARK_ACCENT : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[id]));
}

void scene_draw_like_tooltip(const Scene *scene, const View *view, Canvas *canvas) {
    HitId id = scene->hot;

    if (id == HIT_NONE || id >= HIT_COUNT || !scene->hits[id].enabled ||
        !scene_song_heart_unknown(scene, view, id)) {
        return;
    }

    const char *text = "Loading liked songs…";
    float text_width = canvas->measure ? canvas->measure(canvas->context, text, 12)
                                       : (float)strlen(text) * 6.0f;
    float width = text_width + 24;
    float height = 30;
    Rect target = scene->hits[id].rect;
    float x = target.x + (target.w - width) * 0.5f;
    float y = target.y - height - 8;

    if (y < 8) {
        y = target.y + target.h + 8;
    }

    if (x < 8) {
        x = 8;
    }

    if (x + width > scene->width - 8) {
        x = scene->width - width - 8;
    }

    if (y + height > scene->height - 8) {
        y = scene->height - height - 8;
    }

    Rect box = {x, y, width, height};
    canvas->box(canvas->context, (Rect){box.x - 1, box.y - 1, box.w + 2, box.h + 2}, box.h * 0.5f + 1,
                DARK_BORDER);
    canvas->box(canvas->context, box, box.h * 0.5f, DARK_SHEET);
    canvas->text(canvas->context, text, box, 12, TEXT_CENTER | TEXT_VCENTER, DARK_TEXT);
}
