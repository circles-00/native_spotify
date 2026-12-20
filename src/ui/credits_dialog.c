#include "credits_dialog.h"

#include "dark_palette.h"
#include "platform.h"
#include "scene_internal.h"
#include "scene_layout_internal.h"
#include "skeleton.h"

#include <stdio.h>
#include <string.h>

#define CREDITS_HEADER_H 120.0f
#define CREDITS_BODY_PAD 22.0f
#define CREDITS_ROLE_HEAD_H 22.0f
#define CREDITS_ROLE_GAP 12.0f
#define CREDITS_ARTIST_H 20.0f
#define CREDITS_ARTIST_SUB_H 36.0f
#define CREDITS_SOURCE_TOP_GAP 12.0f
#define CREDITS_SOURCE_LINE_H 19.0f

static Rect body_rect(Rect panel, bool reserve_scrollbar) {
    float top = panel.y + CREDITS_HEADER_H;
    float height = panel.h - CREDITS_HEADER_H - 18.0f;

    if (height < 0.0f) {
        height = 0.0f;
    }

    float right_gap = reserve_scrollbar ? 10.0f : 0.0f;
    return (Rect){panel.x + CREDITS_BODY_PAD, top, panel.w - CREDITS_BODY_PAD * 2.0f - right_gap, height};
}

Rect credits_dialog_scroll_track(const Scene *scene) {
    Rect body = body_rect(scene->credits_panel, true);
    return (Rect){scene->credits_panel.x + scene->credits_panel.w - 10.0f, body.y, 4.0f, body.h};
}

static float artist_row_height(const CreditArtist *artist) {
    return artist->subroles[0] ? CREDITS_ARTIST_SUB_H : CREDITS_ARTIST_H;
}

static float ready_content_height(const TrackCredits *credits) {
    if (!credits->role_count && !credits->source_count) {
        return 36.0f;
    }

    float y = 4.0f;

    for (unsigned r = 0; r < credits->role_count; ++r) {
        if (r > 0) {
            y += CREDITS_ROLE_GAP;
        }

        y += CREDITS_ROLE_HEAD_H;

        for (unsigned a = 0; a < credits->roles[r].artist_count; ++a) {
            y += artist_row_height(&credits->roles[r].artists[a]);
        }
    }

    if (credits->source_count > 0) {
        y += CREDITS_SOURCE_TOP_GAP + 12.0f + 22.0f + (float)credits->source_count * CREDITS_SOURCE_LINE_H;
    }

    return y + 4.0f;
}

static float desired_panel_height(const TrackCredits *credits) {
    float bottom_pad = 18.0f;

    if (credits->state == CREDITS_LOADING) {
        return CREDITS_HEADER_H + (credits->signing_in ? 150.0f : 230.0f) + bottom_pad;
    }

    if (credits->state == CREDITS_NEEDS_LOGIN) {
        return CREDITS_HEADER_H + (credits->track_artist[0] ? 236.0f : 188.0f) + bottom_pad;
    }

    if (credits->state == CREDITS_ERROR) {
        return CREDITS_HEADER_H + 164.0f + bottom_pad;
    }

    if (credits->state == CREDITS_READY) {
        return CREDITS_HEADER_H + ready_content_height(credits) + bottom_pad;
    }

    return CREDITS_HEADER_H + 80.0f + bottom_pad;
}

const CreditArtist *credits_dialog_artist_at(const TrackCredits *credits, unsigned flat_index) {
    if (!credits) {
        return NULL;
    }

    unsigned cursor = 0;

    for (unsigned r = 0; r < credits->role_count; ++r) {
        for (unsigned a = 0; a < credits->roles[r].artist_count; ++a) {
            if (cursor == flat_index) {
                return &credits->roles[r].artists[a];
            }

            ++cursor;
        }
    }

    return NULL;
}

void credits_dialog_open(Scene *scene, const CatalogItem *track) {
    if (!scene || !track || track->kind != ITEM_TRACK || !spotify_id_valid(track->id)) {
        return;
    }

    scene->credits_open = true;
    scene->credits_scroll = (Scroll){0};
    scene->credits_revision = 0;
    memset(scene->credits_artist_w, 0, sizeof(scene->credits_artist_w));
    app_credits_open(track);
}

void credits_dialog_close(Scene *scene) {
    if (!scene || !scene->credits_open) {
        return;
    }

    scene->credits_open = false;
    scene->credits_scroll = (Scroll){0};
    app_credits_close();
}

void credits_dialog_layout(Scene *scene, const View *view, float width, float height) {
    if (!scene->credits_open) {
        return;
    }

    const TrackCredits *credits = &view->credits;

    if (scene->credits_revision != credits->revision) {
        scene->credits_revision = credits->revision;
        memset(scene->credits_artist_w, 0, sizeof(scene->credits_artist_w));
    }

    float panel_w = width - 48.0f;

    if (panel_w > 460.0f) {
        panel_w = 460.0f;
    }

    if (panel_w < 300.0f) {
        panel_w = 300.0f;
    }

    float max_h = height - 64.0f;

    if (max_h > 496.0f) {
        max_h = 496.0f;
    }

    if (max_h < 220.0f) {
        max_h = 220.0f;
    }

    float panel_h = desired_panel_height(credits);

    if (panel_h > max_h) {
        panel_h = max_h;
    }

    if (panel_h < 196.0f) {
        panel_h = 196.0f;
    }

    Rect panel = {(width - panel_w) * 0.5f, (height - panel_h) * 0.5f, panel_w, panel_h};
    scene->credits_panel = panel;
    scene_set_hit(scene, HIT_CREDITS_CLOSE, (Rect){panel.x + panel.w - 40.0f, panel.y + 16.0f, 26.0f, 26.0f},
                  true);

    Rect body = body_rect(panel, false);

    if (credits->state == CREDITS_LOADING) {
        scene->credits_scroll = (Scroll){0};

        if (credits->signing_in) {
            Rect card = {body.x, body.y + 6.0f, body.w, 138.0f};
            scene_set_hit(scene, HIT_CREDITS_ACTION,
                          (Rect){card.x + 16.0f, card.y + card.h - 48.0f, card.w - 32.0f, 34.0f}, true);
        }

        return;
    }

    if (credits->state == CREDITS_NEEDS_LOGIN) {
        scene->credits_scroll = (Scroll){0};
        float card_y = credits->track_artist[0] ? body.y + 52.0f : body.y + 6.0f;
        Rect card = {body.x, card_y, body.w, 178.0f};
        scene_set_hit(scene, HIT_CREDITS_ACTION,
                      (Rect){card.x + 16.0f, card.y + card.h - 50.0f, card.w - 32.0f, 36.0f},
                      credits->available);
        return;
    }

    if (credits->state == CREDITS_ERROR) {
        scene->credits_scroll = (Scroll){0};
        Rect card = {body.x, body.y + 6.0f, body.w, 152.0f};
        scene_set_hit(scene, HIT_CREDITS_ACTION,
                      (Rect){card.x + 16.0f, card.y + card.h - 48.0f, card.w - 32.0f, 34.0f},
                      credits->available);
        return;
    }

    if (credits->state != CREDITS_READY) {
        scene->credits_scroll = (Scroll){0};
        return;
    }

    float extent = ready_content_height(credits);
    bool scrollable = extent > body.h + 0.5f;

    if (scrollable) {
        body = body_rect(panel, true);
    }

    scroll_layout(&scene->credits_scroll, extent, body.h);

    Rect track = credits_dialog_scroll_track(scene);
    Rect thumb = scroll_thumb(&scene->credits_scroll, track);
    scene_set_hit(scene, HIT_CREDITS_SCROLL, thumb, thumb.h > 0.0f);

    float y = body.y + 4.0f - scene->credits_scroll.offset;
    unsigned flat = 0;

    for (unsigned r = 0; r < credits->role_count; ++r) {
        if (r > 0) {
            y += CREDITS_ROLE_GAP;
        }

        y += CREDITS_ROLE_HEAD_H;

        for (unsigned a = 0; a < credits->roles[r].artist_count; ++a) {
            const CreditArtist *artist = &credits->roles[r].artists[a];
            float row_h = artist_row_height(artist);

            if (flat < CREDITS_HIT_LIMIT && spotify_id_valid(artist->artist_id)) {
                float line_top = y > body.y ? y : body.y;
                float line_end = y + 20.0f < body.y + body.h ? y + 20.0f : body.y + body.h;

                if (line_end > line_top) {
                    float w = scene->credits_artist_w[flat] > 0.0f ? scene->credits_artist_w[flat]
                                                                   : (float)strlen(artist->name) * 7.2f;

                    if (w > body.w) {
                        w = body.w;
                    }

                    if (w < 24.0f) {
                        w = 24.0f;
                    }

                    scene_set_hit(scene, (HitId)(HIT_CREDITS_ARTIST_FIRST + flat),
                                  (Rect){body.x, line_top, w, line_end - line_top}, true);
                }
            }

            y += row_h;
            ++flat;
        }
    }
}

static void draw_loading_skeleton(Canvas *canvas, Rect body) {
    float y = body.y + 8.0f;

    for (unsigned i = 0; i < 3; ++i) {
        if (y + 68.0f > body.y + body.h) {
            break;
        }

        skeleton_block(canvas, (Rect){body.x, y, body.w * (i == 0 ? 0.34f : 0.28f), 12.0f}, 4.0f);
        skeleton_block(canvas, (Rect){body.x, y + 22.0f, body.w * (i == 1 ? 0.62f : 0.48f), 10.0f}, 4.0f);
        skeleton_block(canvas, (Rect){body.x, y + 40.0f, body.w * (i == 2 ? 0.44f : 0.56f), 10.0f}, 4.0f);
        y += 74.0f;
    }
}

void credits_dialog_draw(Scene *scene, const View *view, Canvas *canvas) {
    if (!scene->credits_open) {
        return;
    }

    const TrackCredits *credits = &view->credits;
    Rect panel = scene->credits_panel;

    canvas->box(canvas->context, (Rect){0, 0, scene->width, scene->height}, 0, DARK_SCRIM);
    canvas->box(canvas->context, panel, 12, DARK_BORDER);
    canvas->box(canvas->context, (Rect){panel.x + 1, panel.y + 1, panel.w - 2, panel.h - 2}, 11, DARK_TILE);

    canvas->text(canvas->context, "Credits", (Rect){panel.x + 22, panel.y + 16, panel.w - 72, 26}, 18,
                 TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);

    Rect close = scene->hits[HIT_CREDITS_CLOSE].rect;
    canvas_icon(canvas, ICON_CLOSE, (Rect){close.x + 6, close.y + 6, 14, 14},
                color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_CREDITS_CLOSE]));

    Rect art = {panel.x + 22, panel.y + 56, 44, 44};
    canvas_cover(canvas, credits->track_artwork, art, 6, ICON_SONG);

    const char *title = credits->track_title[0] ? credits->track_title : "Song";
    canvas->text(canvas->context, title, (Rect){art.x + 56, art.y + 2, panel.w - 102, 22}, 14,
                 TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);

    if (credits->track_artist[0]) {
        canvas->text(canvas->context, credits->track_artist,
                     (Rect){art.x + 56, art.y + 24, panel.w - 102, 18}, 12, TEXT_VCENTER, DARK_MUTED);
    }

    canvas->box(canvas->context, (Rect){panel.x + 22, panel.y + 110, panel.w - 44, 1}, 0, DARK_BORDER);

    Rect body = body_rect(panel, scene->hits[HIT_CREDITS_SCROLL].enabled);

    if (credits->state == CREDITS_LOADING) {
        if (credits->signing_in) {
            Rect card = {body.x, body.y + 6.0f, body.w, 138.0f};
            canvas->box(canvas->context, card, 8, DARK_CHROME);
            canvas->text(canvas->context, "Waiting for Spotify sign-in…",
                         (Rect){card.x + 16, card.y + 16, card.w - 32, 22}, 14, TEXT_BOLD, DARK_TEXT);
            canvas->text(canvas->context, "Complete the sign-in in your browser to load song credits.",
                         (Rect){card.x + 16, card.y + 44, card.w - 32, 36}, 12, 0, DARK_MUTED);

            Rect btn = scene->hits[HIT_CREDITS_ACTION].rect;
            canvas->box(canvas->context, btn, btn.h * 0.5f,
                        color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, scene->hover[HIT_CREDITS_ACTION]));
            canvas->text(canvas->context, "Cancel", btn, 12.5f, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                         DARK_TEXT);
        } else {
            draw_loading_skeleton(canvas, body);
        }

        return;
    }

    if (credits->state == CREDITS_NEEDS_LOGIN) {
        if (credits->track_artist[0]) {
            canvas->text(canvas->context, "Performed by", (Rect){body.x, body.y + 4, body.w, 20}, 13,
                         TEXT_BOLD, DARK_TEXT);
            canvas->text(canvas->context, credits->track_artist, (Rect){body.x, body.y + 24, body.w, 20}, 13,
                         0, DARK_TEXT);
        }

        float card_y = credits->track_artist[0] ? body.y + 52.0f : body.y + 6.0f;
        Rect card = {body.x, card_y, body.w, 178.0f};
        canvas->box(canvas->context, card, 8, DARK_CHROME);
        canvas->text(canvas->context, "Sign in to load full song credits",
                     (Rect){card.x + 16, card.y + 16, card.w - 32, 22}, 14, TEXT_BOLD, DARK_TEXT);
        canvas->text(canvas->context,
                     "Writer, producer, and source credits use the same Spotify connection as Listening "
                     "Activity and Spotify radio.",
                     (Rect){card.x + 16, card.y + 44, card.w - 32, 66}, 12, 0, DARK_MUTED);

        Rect btn = scene->hits[HIT_CREDITS_ACTION].rect;
        canvas->box(canvas->context, btn, btn.h * 0.5f,
                    color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, scene->hover[HIT_CREDITS_ACTION]));
        canvas->text(canvas->context, "Continue with Spotify", btn, 13,
                     TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_BODY);
        return;
    }

    if (credits->state == CREDITS_ERROR) {
        Rect card = {body.x, body.y + 6.0f, body.w, 152.0f};
        canvas->box(canvas->context, card, 8, DARK_CHROME);
        canvas->text(canvas->context, "Song credits unavailable",
                     (Rect){card.x + 16, card.y + 16, card.w - 32, 22}, 14, TEXT_BOLD, DARK_TEXT);
        canvas->text(canvas->context,
                     credits->error[0] ? credits->error : "Could not load song credits right now.",
                     (Rect){card.x + 16, card.y + 44, card.w - 32, 48}, 12, 0, DARK_MUTED);

        if (scene->hits[HIT_CREDITS_ACTION].enabled) {
            Rect btn = scene->hits[HIT_CREDITS_ACTION].rect;
            canvas->box(canvas->context, btn, btn.h * 0.5f,
                        color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, scene->hover[HIT_CREDITS_ACTION]));
            canvas->text(canvas->context, "Try again", btn, 12.5f, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                         DARK_TEXT);
        }

        return;
    }

    if (credits->state != CREDITS_READY) {
        return;
    }

    if (!credits->role_count && !credits->source_count) {
        canvas->text(canvas->context, "No credits available for this song.",
                     (Rect){body.x, body.y + 8, body.w, 24}, 13, 0, DARK_MUTED);
        return;
    }

    canvas->clip(canvas->context, body, 0);
    float y = body.y + 4.0f - scene->credits_scroll.offset;
    unsigned flat = 0;

    for (unsigned r = 0; r < credits->role_count; ++r) {
        if (r > 0) {
            y += CREDITS_ROLE_GAP;
        }

        if (y + CREDITS_ROLE_HEAD_H > body.y && y < body.y + body.h) {
            canvas->text(canvas->context, credits->roles[r].title,
                         (Rect){body.x, y, body.w, CREDITS_ROLE_HEAD_H}, 13, TEXT_BOLD | TEXT_VCENTER,
                         DARK_TEXT);
        }

        y += CREDITS_ROLE_HEAD_H;

        for (unsigned a = 0; a < credits->roles[r].artist_count; ++a) {
            const CreditArtist *artist = &credits->roles[r].artists[a];
            float row_h = artist_row_height(artist);

            if (y + row_h > body.y && y < body.y + body.h) {
                bool linked = flat < CREDITS_HIT_LIMIT && spotify_id_valid(artist->artist_id);
                float hover = linked ? scene->hover[HIT_CREDITS_ARTIST_FIRST + flat] : 0.0f;

                if (linked && canvas->measure) {
                    scene->credits_artist_w[flat] = canvas->measure(canvas->context, artist->name, 13.0f);
                }

                Color ink = linked ? color_mix(DARK_TEXT, DARK_ACCENT_HOVER, hover) : DARK_TEXT;
                canvas->text(canvas->context, artist->name, (Rect){body.x, y, body.w, 20.0f}, 13,
                             TEXT_VCENTER, ink);

                if (linked && hover > 0.01f) {
                    float uw = scene->credits_artist_w[flat] > 0.0f ? scene->credits_artist_w[flat]
                                                                    : (float)strlen(artist->name) * 7.2f;

                    if (uw > body.w) {
                        uw = body.w;
                    }

                    canvas->box(canvas->context, (Rect){body.x, y + 18.5f, uw, 1.0f}, 0, ink);
                }

                if (artist->subroles[0]) {
                    canvas->text(canvas->context, artist->subroles, (Rect){body.x, y + 18.0f, body.w, 16.0f},
                                 11.5f, TEXT_VCENTER, DARK_MUTED);
                }
            }

            y += row_h;
            ++flat;
        }
    }

    if (credits->source_count > 0) {
        y += CREDITS_SOURCE_TOP_GAP;

        if (y + 1.0f > body.y && y < body.y + body.h) {
            canvas->box(canvas->context, (Rect){body.x, y, body.w, 1.0f}, 0, DARK_BORDER);
        }

        y += 12.0f;

        if (y + 22.0f > body.y && y < body.y + body.h) {
            canvas->text(canvas->context, "Source", (Rect){body.x, y, body.w, 22.0f}, 12.5f,
                         TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
        }

        y += 22.0f;

        for (unsigned s = 0; s < credits->source_count; ++s) {
            if (y + CREDITS_SOURCE_LINE_H > body.y && y < body.y + body.h) {
                canvas->text(canvas->context, credits->sources[s],
                             (Rect){body.x, y, body.w, CREDITS_SOURCE_LINE_H}, 12, TEXT_VCENTER, DARK_MUTED);
            }

            y += CREDITS_SOURCE_LINE_H;
        }
    }

    canvas->unclip(canvas->context);

    if (scene->hits[HIT_CREDITS_SCROLL].enabled) {
        Rect thumb = scene->hits[HIT_CREDITS_SCROLL].rect;
        bool active = scene->dragging == HIT_CREDITS_SCROLL || scene->hot == HIT_CREDITS_SCROLL;
        Color color =
            active ? DARK_MUTED : color_mix(DARK_TRACK, DARK_OUTLINE, scene->hover[HIT_CREDITS_SCROLL]);
        canvas->box(canvas->context, thumb, thumb.w * 0.5f, color);
    }
}

void credits_dialog_activate(Scene *scene, const View *view, HitId id) {
    if (!scene->credits_open) {
        return;
    }

    if (id == HIT_CREDITS_CLOSE) {
        credits_dialog_close(scene);
        return;
    }

    if (id == HIT_CREDITS_ACTION) {
        const TrackCredits *credits = &view->credits;

        if (credits->state == CREDITS_LOADING && credits->signing_in) {
            app_credits_cancel_login();
        } else if (credits->state == CREDITS_NEEDS_LOGIN) {
            app_credits_login();
        } else if (credits->state == CREDITS_ERROR) {
            app_credits_retry();
        }

        return;
    }

    if (id >= HIT_CREDITS_ARTIST_FIRST && id <= HIT_CREDITS_ARTIST_LAST) {
        unsigned flat = (unsigned)(id - HIT_CREDITS_ARTIST_FIRST);
        const CreditArtist *artist = credits_dialog_artist_at(&view->credits, flat);
        CatalogItem item = {0};

        if (artist && credits_artist_item(artist, &item)) {
            credits_dialog_close(scene);
            scene_open_collection(scene, &item);
        }
    }
}

HitId credits_dialog_hit(const Scene *scene, float x, float y) {
    if (!scene->credits_open) {
        return HIT_NONE;
    }

    if (scene->hits[HIT_CREDITS_CLOSE].enabled && scene_contains(scene->hits[HIT_CREDITS_CLOSE].rect, x, y)) {
        return HIT_CREDITS_CLOSE;
    }

    if (scene->hits[HIT_CREDITS_ACTION].enabled &&
        scene_contains(scene->hits[HIT_CREDITS_ACTION].rect, x, y)) {
        return HIT_CREDITS_ACTION;
    }

    if (scene->hits[HIT_CREDITS_SCROLL].enabled &&
        scene_contains(scene->hits[HIT_CREDITS_SCROLL].rect, x, y)) {
        return HIT_CREDITS_SCROLL;
    }

    for (int i = HIT_CREDITS_ARTIST_LAST; i >= HIT_CREDITS_ARTIST_FIRST; --i) {
        if (scene->hits[i].enabled && scene_contains(scene->hits[i].rect, x, y)) {
            return (HitId)i;
        }
    }

    return HIT_NONE;
}

void credits_dialog_wheel(Scene *scene, float notches, unsigned lines, bool page) {
    if (!scene->credits_open || scene->credits_scroll.extent <= scene->credits_scroll.viewport) {
        return;
    }

    uint64_t now = scene->last_ms ? scene->last_ms : platform_milliseconds();
    bool smooth = scene->last_ms != 0;
    float distance = notches * (page ? scene->credits_scroll.viewport : (float)lines * 28.0f);
    float target =
        (scene->credits_scroll.active ? scene->credits_scroll.target : scene->credits_scroll.offset) +
        distance;
    scroll_to(&scene->credits_scroll, target, now, smooth);

    if (scene->credits_scroll.active) {
        scene->last_ms = now;
        scene->animating = true;
    }
}
