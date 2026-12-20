#include "lyrics_scene.h"
#include "dark_palette.h"
#include "platform.h"

#include <math.h>
#include <string.h>

static const float LYRICS_PI = 3.14159265f;

static float clamp01(float value) {
    return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

static float ease_out_cubic(float t) {
    float inv = 1.0f - clamp01(t);
    return 1.0f - inv * inv * inv;
}

static float measure_text(Canvas *canvas, const char *text, float size, bool bold) {
    if (!text || !text[0]) {
        return 0.0f;
    }

    if (bold && canvas->measure_bold) {
        return canvas->measure_bold(canvas->context, text, size);
    }

    if (canvas->measure) {
        return canvas->measure(canvas->context, text, size) * (bold ? 1.07f : 1.0f);
    }

    return (float)strlen(text) * size * (bold ? 0.56f : 0.50f);
}

static bool find_interlude(const Lyrics *lyrics, int active, unsigned pos_ms, unsigned duration_ms,
                           unsigned *gap_start, unsigned *gap_end) {
    if (!lyrics || lyrics->state != LYRICS_SYNCED || lyrics->count == 0) {
        return false;
    }

    if (active < 0) {
        unsigned first = lyrics->lines[0].time_ms;

        if (first >= 3200 && pos_ms < first) {
            *gap_start = 0;
            *gap_end = first;
            return true;
        }

        return false;
    }

    if ((unsigned)(active + 1) >= lyrics->count) {
        return false;
    }

    unsigned end = lyrics_line_end(lyrics, (unsigned)active, duration_ms);
    unsigned next = lyrics->lines[active + 1].time_ms;

    if (next > end && next - end >= 3200 && pos_ms >= end + 250 && pos_ms < next) {
        *gap_start = end + 250;
        *gap_end = next;
        return true;
    }

    return false;
}

void lyrics_scene_reset(Scene *scene) {
    scene->lyrics_follow = true;
    scene->lyric_active = -2;
    scene->lyric_prev_active = -2;
    scene->lyric_transition_ms = 0;
    scene->lyric_animating = false;
    scene->lyric_layout_width = 0;
    scene->panel_scroll = (Scroll){0};
}

Rect lyrics_scene_scroll_track(const Scene *scene) {
    return (Rect){scene->side_panel.x + scene->side_panel.w - 10, scene->lyric_list.y, 4,
                  scene->lyric_list.h};
}

void lyrics_scene_layout(Scene *scene, const View *view) {
    const Lyrics *lyrics = &view->lyrics;
    LyricsState state = lyrics_match(lyrics, &view->playback) ? lyrics->state : LYRICS_IDLE;
    Rect panel = scene->side_panel;
    const float width = scene->lyrics_fullscreen && panel.w > 1064 ? 1000 : panel.w - 36;
    float top_pad = scene->lyrics_fullscreen ? 116.0f : 104.0f;
    float bottom_pad = scene->lyrics_fullscreen ? 40.0f : 37.0f;
    scene->lyric_list =
        (Rect){panel.x + (panel.w - width) / 2, panel.y + top_pad, width, panel.h - top_pad - bottom_pad};
    float header_offset = scene_lyrics_header_offset(scene);
    bool header_shown = header_offset > -50.0f;
    scene->hits[HIT_LYRICS_FULLSCREEN] =
        (Hit){{panel.x + panel.w - 70, panel.y + 11 + header_offset, 26, 26}, header_shown};
    scene->hits[HIT_PANEL_CLOSE].rect.y += header_offset;
    scene->hits[HIT_PANEL_CLOSE].enabled = scene->hits[HIT_PANEL_CLOSE].enabled && header_shown;

    if (strcmp(scene->lyric_uri, view->playback.uri) || state != scene->lyric_state) {
        copy_utf8(scene->lyric_uri, sizeof(scene->lyric_uri), view->playback.uri);
        scene->lyric_state = state;
        lyrics_scene_reset(scene);

        if (scene->pressed >= HIT_LYRIC_FIRST && scene->pressed <= HIT_LYRIC_LAST) {
            scene->pressed = HIT_NONE;
        }
    }

    if ((state != LYRICS_SYNCED && state != LYRICS_PLAIN) || scene->lyric_layout_width != width ||
        scene->lyric_list.h <= 0) {
        return;
    }

    uint64_t now = platform_milliseconds();
    Scroll *scroll = &scene->panel_scroll;
    float follow_y = scene->lyric_list.h * .33f;
    float tail = scene->lyrics_fullscreen ? 120.0f : 36.0f;
    scroll_layout(scroll, scene->lyric_y[lyrics->count] + tail, scene->lyric_list.h);
    int active = view->playback.position_known ? lyrics_active_line(lyrics, view->playback.position_ms) : -1;

    if (active != scene->lyric_active) {
        bool animate_change = scene->lyric_active != -2 && !scene->mini_lyrics;

        if (animate_change) {
            scene->lyric_prev_active = scene->lyric_active;
            scene->lyric_transition_ms = now;
        } else {
            scene->lyric_prev_active = -2;
            scene->lyric_transition_ms = 0;
        }

        if (scene->lyrics_follow && state == LYRICS_SYNCED) {
            scroll_to_duration(scroll, active < 0 ? 0 : scene->lyric_y[active] - follow_y, now,
                               animate_change ? 460 : 0);
            scene->animating = scene->animating || scroll->active;
        }

        scene->lyric_active = active;
    }

    bool transition_active = scene->lyric_transition_ms > 0 && now >= scene->lyric_transition_ms &&
                             now - scene->lyric_transition_ms < 280;
    unsigned gap_s = 0, gap_e = 0;
    bool interlude_active = state == LYRICS_SYNCED && view->playback.playing &&
                            view->playback.position_known && !scene->mini_lyrics &&
                            find_interlude(lyrics, active, view->playback.position_ms,
                                           view->playback.duration_ms, &gap_s, &gap_e);
    if (transition_active || interlude_active) {
        scene->lyric_animating = true;

        if (!scene->animating) {
            scene->last_ms = now;
        }

        scene->animating = true;
    }

    if (state == LYRICS_SYNCED && !scene->lyrics_follow) {
        float follow_bottom = 32.0f;

        if (scene->lyrics_fullscreen && scene->lyrics_hide_bar_enabled) {
            follow_bottom = 32.0f + 78.0f * scene->player_bar_reveal;
        }

        scene->hits[HIT_LYRICS_FOLLOW] =
            (Hit){{panel.x + panel.w - 140, panel.y + panel.h - follow_bottom, 122, 25}, true};
    }

    Rect thumb = scroll_thumb(scroll, lyrics_scene_scroll_track(scene));
    scene->hits[HIT_SCROLL_PANEL] = (Hit){thumb, thumb.h > 0 && header_shown};

    if (state != LYRICS_SYNCED || !playback_can_seek(&view->playback)) {
        return;
    }

    for (unsigned i = 0; i < lyrics->count; ++i) {
        float top = scene->lyric_y[i] - scroll->offset;
        float end = scene->lyric_y[i + 1] - scroll->offset;
        top = top < 0 ? 0 : top;
        end = end > scene->lyric_list.h ? scene->lyric_list.h : end;

        if (end > top && lyrics->lines[i].time_ms < view->playback.duration_ms &&
            lyrics->text[lyrics->lines[i].text]) {
            scene->hits[HIT_LYRIC_FIRST + i] =
                (Hit){{scene->lyric_list.x, scene->lyric_list.y + top, width, end - top}, true};
        }
    }
}

static void wrap(Canvas *canvas, const char *text, Rect box, float size, bool bold, bool right_align,
                 Color color, float *y) {
    float advance = size * 1.35f;
    char part[LYRICS_TEXT_LIMIT];

    do {
        size_t length = strlen(text);
        size_t take = length;

        if (measure_text(canvas, text, size, bold) > box.w) {
            size_t fit = 0, space = 0;

            for (size_t end = 1; end <= length; ++end) {
                if (((unsigned char)text[end] & 0xc0) == 0x80) {
                    continue;
                }

                memcpy(part, text, end);
                part[end] = 0;

                if (fit && measure_text(canvas, part, size, bold) > box.w) {
                    break;
                }

                fit = end;

                if (text[end] == ' ' || text[end] == '\t') {
                    space = end;
                }
            }

            take = fit == length ? fit : space ? space : fit;
        }

        if (color && take) {
            memcpy(part, text, take);
            part[take] = 0;
            float line_x = box.x;

            if (right_align) {
                float w = measure_text(canvas, part, size, bold);

                if (w < box.w) {
                    line_x = box.x + box.w - w;
                }
            }

            canvas->text(canvas->context, part, (Rect){line_x, box.y + *y, box.w, advance}, size,
                         bold ? TEXT_BOLD : 0, color);
        }

        *y += advance;
        text += take;

        while (*text == ' ' || *text == '\t') {
            ++text;
        }
    } while (*text);
}

static void draw_interlude_dots(Canvas *canvas, float x, float y, float dot_size, unsigned pos_ms,
                                unsigned gap_start, unsigned gap_end, Color bg_ref) {
    if (gap_end <= gap_start) {
        return;
    }

    float overall = clamp01((float)(pos_ms - gap_start) / (float)(gap_end - gap_start));
    float spacing = dot_size * 1.9f;

    for (unsigned d = 0; d < 3; ++d) {
        float seg = clamp01(overall * 3.0f - (float)d);
        float pulse = sinf(seg * LYRICS_PI);
        float bounce = -dot_size * 0.35f * pulse;
        float radius_boost = dot_size * 0.18f * pulse;
        float size = dot_size + radius_boost;
        Color dot_color = color_mix(color_mix(bg_ref, DARK_MUTED, 0.38f),
                                    color_mix(DARK_ACCENT_HOVER, DARK_TEXT, 0.45f), ease_out_cubic(seg));
        Rect dot = {x + d * spacing - radius_boost * 0.5f, y + bounce - radius_boost * 0.5f, size, size};
        canvas->ellipse(canvas->context, dot, true, 0, dot_color);
    }
}

void lyrics_scene_draw(Scene *scene, const View *view, Canvas *canvas, bool show_controls) {
    Rect panel = scene->side_panel;
    Rect list = scene->lyric_list;
    const Lyrics *lyrics = &view->lyrics;
    bool synced = scene->lyric_state == LYRICS_SYNCED;
    bool has_lyrics = synced || scene->lyric_state == LYRICS_PLAIN;
    float size = scene->lyrics_fullscreen ? (synced ? 46 : 32) : (synced ? 22 : 17);
    float gap = synced ? size * .52f : size * .24f;
    Color bg_top = scene->lyrics_fullscreen ? DARK_ACCENT_TINT_HOVER : DARK_ACCENT_TINT;
    Color bg_ref = bg_top;

    canvas->gradient(canvas->context, panel, 0, bg_top, DARK_BODY);

    if (!scene->lyrics_fullscreen) {
        canvas->box(canvas->context, (Rect){panel.x, panel.y, 1, panel.h}, 0, DARK_BORDER);
    }

    if (!scene->mini_lyrics) {
        float label_y = panel.y + 11 + scene_lyrics_header_offset(scene);
        canvas->text(canvas->context, "Lyrics", (Rect){panel.x + 18, label_y, panel.w - 100, 26}, 15,
                     TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
    }

    float header_x = list.x;
    float header_w = list.w;

    if (scene->lyrics_fullscreen && !scene->mini_lyrics && lyrics_track(&view->playback)) {
        Rect art = {list.x, panel.y + 48, 46, 46};
        canvas_cover(canvas, view->playback.artwork, art, 8, ICON_SONG);
        header_x += 58.0f;
        header_w -= 58.0f;
    }

    canvas->text(canvas->context, lyrics_track(&view->playback) ? view->playback.title : "Now playing",
                 (Rect){header_x, panel.y + 46, header_w, 27}, 19, TEXT_BOLD, DARK_TEXT);
    canvas->text(canvas->context, view->playback.artist, (Rect){header_x, panel.y + 75, header_w, 20}, 13, 0,
                 DARK_MUTED);

    const HitId buttons[] = {HIT_LYRICS_FULLSCREEN, HIT_PANEL_CLOSE};
    const Icon icons[] = {scene->lyrics_fullscreen ? ICON_COLLAPSE : ICON_EXPAND, ICON_CLOSE};

    for (unsigned i = 0; !scene->mini_lyrics && i < 2; ++i) {
        HitId id = buttons[i];
        Rect button = scene->hits[id].rect;

        if (scene->hover[id] > .01f) {
            canvas->box(canvas->context, button, button.h * 0.5f,
                        color_mix(bg_top, DARK_HOVER, scene->hover[id]));
        }

        canvas_icon(canvas, icons[i], (Rect){button.x + 4, button.y + 4, 18, 18},
                    color_mix(DARK_MUTED, DARK_TEXT, scene->focus == id ? 1 : scene->hover[id]));
    }

    if (has_lyrics && list.h > 0 && list.w > 0) {
        if (scene->lyric_layout_width != list.w) {
            float y = (synced && !scene->mini_lyrics && lyrics->count > 0 && lyrics->lines[0].time_ms >= 3200)
                          ? (scene->lyrics_fullscreen ? 36.0f : 22.0f)
                          : 0.0f;

            for (unsigned i = 0; i < lyrics->count; ++i) {
                scene->lyric_y[i] = y;
                const LyricLine *entry = &lyrics->lines[i];
                float line_size = (entry->flags & LYRIC_LINE_BACKGROUND) ? size * 0.78f : size;
                const char *text = lyrics->text + entry->text;
                wrap(canvas, text, list, line_size, synced, false, 0, &y);
                y += gap;
            }

            scene->lyric_y[lyrics->count] = y;
            scene->lyric_layout_width = list.w;
            scene->lyric_active = -2;
            lyrics_scene_layout(scene, view);
        }

        uint64_t now = platform_milliseconds();
        float trans = scene->lyric_transition_ms > 0 && now >= scene->lyric_transition_ms
                          ? ease_out_cubic((float)(now - scene->lyric_transition_ms) / 260.0f)
                          : 1.0f;
        unsigned pos_ms = view->playback.position_known ? view->playback.position_ms : 0;

        canvas->clip(canvas->context, list, 0);

        unsigned gap_start = 0, gap_end = 0;
        bool has_interlude = synced && !scene->mini_lyrics && view->playback.position_known &&
                             find_interlude(lyrics, scene->lyric_active, pos_ms, view->playback.duration_ms,
                                            &gap_start, &gap_end);

        if (has_interlude && scene->lyric_active < 0) {
            float dot_size = scene->lyrics_fullscreen ? 11.0f : 7.0f;
            float dot_y = list.y + 8.0f - scene->panel_scroll.offset;

            if (dot_y + dot_size > list.y && dot_y < list.y + list.h) {
                draw_interlude_dots(canvas, list.x + 2.0f, dot_y, dot_size, pos_ms, gap_start, gap_end,
                                    bg_ref);
            }
        }

        for (unsigned i = 0; i < lyrics->count; ++i) {
            float top = scene->lyric_y[i] - scene->panel_scroll.offset;

            if (top >= list.h || scene->lyric_y[i + 1] <= scene->panel_scroll.offset) {
                continue;
            }

            const LyricLine *entry = &lyrics->lines[i];
            HitId hit = (HitId)(HIT_LYRIC_FIRST + i);
            bool current = synced && (int)i == scene->lyric_active;
            bool was_current = synced && (int)i == scene->lyric_prev_active && trans < 1.0f;
            bool hover = scene->hits[hit].enabled && (scene->hot == hit || scene->focus == hit);
            bool background = (entry->flags & LYRIC_LINE_BACKGROUND) != 0;
            bool right_align = scene->lyrics_fullscreen && (entry->flags & LYRIC_LINE_OPPOSITE) != 0;
            float line_size = background ? size * 0.78f : size;
            const char *line_text = lyrics->text + entry->text;

            Color base_color = DARK_TEXT;

            if (synced) {
                if (current) {
                    Color from = color_mix(bg_ref, DARK_MUTED, 0.78f);
                    base_color = color_mix(from, DARK_TEXT, trans);
                    top += (1.0f - trans) * (scene->lyrics_fullscreen ? 3.0f : 1.5f);
                } else if (hover) {
                    base_color = DARK_ACCENT_HOVER;
                } else if (scene->lyric_active >= 0 && (int)i < scene->lyric_active) {
                    Color past = color_mix(bg_ref, DARK_MUTED, 0.44f);
                    base_color = was_current ? color_mix(DARK_TEXT, past, trans) : past;
                } else {
                    int ref_active = scene->lyric_active < 0 ? -1 : scene->lyric_active;
                    unsigned dist = (unsigned)((int)i - ref_active);
                    float vis = dist <= 1 ? 0.78f : dist == 2 ? 0.62f : dist == 3 ? 0.50f : 0.40f;
                    Color upcoming = color_mix(bg_ref, DARK_MUTED, vis);
                    base_color = was_current ? color_mix(DARK_TEXT, upcoming, trans) : upcoming;
                }
            }

            wrap(canvas, current && !*line_text ? "…" : line_text, list, line_size, synced, right_align,
                 base_color, &top);

            if (has_interlude && (int)i == scene->lyric_active) {
                float dot_size = scene->lyrics_fullscreen ? 11.0f : 7.0f;
                float dot_y = list.y + scene->lyric_y[i + 1] - scene->panel_scroll.offset - gap * 0.65f;

                if (dot_y + dot_size > list.y && dot_y < list.y + list.h) {
                    draw_interlude_dots(canvas, list.x + 2.0f, dot_y, dot_size, pos_ms, gap_start, gap_end,
                                        bg_ref);
                }
            }
        }

        canvas->unclip(canvas->context);
    } else if (!has_lyrics) {
        const char *message = !lyrics_track(&view->playback)              ? "Play a song to see its lyrics."
                              : scene->lyric_state == LYRICS_INSTRUMENTAL ? "This track is instrumental."
                              : scene->lyric_state == LYRICS_MISSING      ? "No lyrics found for this song."
                              : scene->lyric_state == LYRICS_ERROR ? "Couldn't load lyrics. Reopen to retry."
                                                                   : "Looking up lyrics…";
        float y = 8;
        wrap(canvas, message, list, 16, false, false, DARK_TEXT, &y);
    }

    Hit follow = scene->hits[HIT_LYRICS_FOLLOW];

    if (follow.enabled && show_controls) {
        canvas->box(canvas->context, follow.rect, 12,
                    color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_LYRICS_FOLLOW]));
        canvas->text(canvas->context, "Follow playback", follow.rect, 11,
                     TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_TEXT);
    }
}
