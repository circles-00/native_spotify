#include "builder_scene.h"
#include "scene_internal.h"
#include "dark_palette.h"
#include "platform.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define BUILDER_RESULT_SLOTS 8
#define BUILDER_PURPLE_TINT 0x241a3au
#define BUILDER_PURPLE_TINT_HOVER 0x31234eu

static void label(Canvas *canvas, const char *value, Rect rect, float size, bool bold, Color color) {
    canvas->text(canvas->context, value, rect, size, bold ? TEXT_BOLD : 0, color);
}

static bool rect_visible(const Scene *scene, Rect r) {
    return r.y + r.h > scene->content.y && r.y < scene->content.y + scene->content.h;
}

static void set_hit(Scene *scene, HitId id, Rect rect, bool enabled) {
    scene->hits[id] = (Hit){rect, enabled && rect_visible(scene, rect)};
}

void builder_scene_ensure_draft(Scene *scene, const View *view) {
    (void)view;

    if (!scene->builder_initialized) {
        scene->builder_initialized = true;
        rec_engine_default(&scene->builder_draft);
        scene->builder_draft.sources = REC_SOURCE_RECENT | REC_SOURCE_LIKED | REC_SOURCE_SEEDS;
        scene->builder_draft.discovery = 55;
        scene->builder_draft.diversity = 65;
        scene->builder_draft.track_limit = 25;
        scene->builder_search_filter = SEARCH_SONGS;
    }

    if (scene->builder_search_filter != SEARCH_SONGS && scene->builder_search_filter != SEARCH_PLAYLISTS &&
        scene->builder_search_filter != SEARCH_ALBUMS) {
        scene->builder_search_filter = SEARCH_SONGS;
    }
}

void builder_scene_search_changed(Scene *scene) {
    if (!scene->builder_search[0]) {
        scene->builder_search_due = 0;
        app_rec_seed_search("", scene->builder_search_filter);
        return;
    }

    scene->builder_search_due = platform_milliseconds() + 260;
}

void builder_scene_search_submit(Scene *scene) {
    scene->builder_search_due = 0;
    app_rec_seed_search(scene->builder_search, scene->builder_search_filter);
}

void builder_scene_tick(Scene *scene, uint64_t now) {
    if (scene->builder_search_due && now >= scene->builder_search_due) {
        scene->builder_search_due = 0;
        app_rec_seed_search(scene->builder_search, scene->builder_search_filter);
    }
}

/* Collects visible seed browser items: either live search/drilled results or local library defaults. */
static unsigned collect_browser_items(const Scene *scene, const View *view, RecSeedItem *out, unsigned limit) {
    if (view->rec_seed_browser.drilled || scene->builder_search[0]) {
        return app_rec_seed_items(out, limit);
    }

    unsigned count = 0;

    if (scene->builder_search_filter == SEARCH_SONGS) {
        for (unsigned i = 0; i < view->recent_count && count < limit; ++i) {
            const CatalogItem *src = &view->recent[i];

            if (!spotify_id_valid(src->id)) {
                continue;
            }

            RecSeedItem *dst = &out[count++];
            memset(dst, 0, sizeof(*dst));
            dst->kind = ITEM_TRACK;
            snprintf(dst->id, sizeof(dst->id), "%s", src->id);
            snprintf(dst->title, sizeof(dst->title), "%s", src->title);
            snprintf(dst->detail, sizeof(dst->detail), "%s", src->detail);
            snprintf(dst->artwork, sizeof(dst->artwork), "%.*s", (int)(sizeof(dst->artwork) - 1),
                     src->artwork);
            snprintf(dst->release_date, sizeof(dst->release_date), "%s", src->release_date);
            dst->duration_ms = src->duration_ms;
            dst->playable = src->playable;
        }
    } else if (scene->builder_search_filter == SEARCH_PLAYLISTS) {
        const BrowsePage *pl = &view->library[2];

        for (unsigned i = 0; i < pl->count && count < limit; ++i) {
            const CatalogItem *src = &pl->items[i];

            if (!spotify_id_valid(src->id)) {
                continue;
            }

            RecSeedItem *dst = &out[count++];
            memset(dst, 0, sizeof(*dst));
            dst->kind = ITEM_PLAYLIST;
            snprintf(dst->id, sizeof(dst->id), "%s", src->id);
            snprintf(dst->title, sizeof(dst->title), "%s", src->title);
            snprintf(dst->detail, sizeof(dst->detail), "%s", src->detail[0] ? src->detail : "Playlist");
            snprintf(dst->artwork, sizeof(dst->artwork), "%.*s", (int)(sizeof(dst->artwork) - 1),
                     src->artwork);
        }
    } else if (scene->builder_search_filter == SEARCH_ALBUMS) {
        const BrowsePage *al = &view->library[1];

        for (unsigned i = 0; i < al->count && count < limit; ++i) {
            const CatalogItem *src = &al->items[i];

            if (!spotify_id_valid(src->id)) {
                continue;
            }

            RecSeedItem *dst = &out[count++];
            memset(dst, 0, sizeof(*dst));
            dst->kind = ITEM_ALBUM;
            snprintf(dst->id, sizeof(dst->id), "%s", src->id);
            snprintf(dst->title, sizeof(dst->title), "%s", src->title);
            snprintf(dst->detail, sizeof(dst->detail), "%s", src->detail[0] ? src->detail : "Album");
            snprintf(dst->artwork, sizeof(dst->artwork), "%.*s", (int)(sizeof(dst->artwork) - 1),
                     src->artwork);
        }
    }

    return count;
}

typedef struct {
    bool two_col;
    float left_x, left_w;
    float right_x, right_w;
    float y_seeds, h_seeds;
    float y_browser, h_browser;
    float y_tune, h_tune;
    float y_preview, h_preview;
    float total_height;
    unsigned browser_rows;
} LabMetrics;

static LabMetrics compute_metrics(const Scene *scene, const View *view, unsigned browser_count) {
    LabMetrics m;
    memset(&m, 0, sizeof(m));

    float pad = 28.0f;
    float inner_w = scene->content.w - pad * 2.0f;

    if (inner_w < 320.0f) {
        inner_w = 320.0f;
    }

    if (inner_w > 1220.0f) {
        inner_w = 1220.0f;
    }

    float start_x = scene->content.x + pad;
    m.two_col = inner_w >= 860.0f;

    if (m.two_col) {
        float gutter = 24.0f;
        m.left_w = (inner_w - gutter) * 0.52f;
        m.right_w = inner_w - gutter - m.left_w;
        m.left_x = start_x;
        m.right_x = start_x + m.left_w + gutter;
    } else {
        m.left_w = inner_w;
        m.right_w = inner_w;
        m.left_x = start_x;
        m.right_x = start_x;
    }

    /* Card 1: Selected Seeds Tray. */
    m.y_seeds = 90.0f;

    if (scene->builder_draft.seed_count == 0) {
        m.h_seeds = 86.0f;
    } else {
        unsigned rows = (scene->builder_draft.seed_count + 1) / 2;
        m.h_seeds = 54.0f + (float)rows * 42.0f + 10.0f;
    }

    /* Card 2: Seed Search & Browser. */
    m.y_browser = m.y_seeds + m.h_seeds + 18.0f;
    m.browser_rows = browser_count < BUILDER_RESULT_SLOTS ? browser_count : BUILDER_RESULT_SLOTS;
    float header_h = view->rec_seed_browser.drilled ? 142.0f : 106.0f;
    float list_h = m.browser_rows > 0 ? (float)m.browser_rows * 54.0f + 6.0f : 64.0f;
    m.h_browser = header_h + list_h + 14.0f;

    /* Card 3: Tune & Generate (+ optional collapsible Advanced section). */
    m.y_tune = m.y_browser + m.h_browser + 18.0f;
    m.h_tune = scene->builder_advanced_open ? 526.0f : 284.0f;

    float left_end = m.y_tune + m.h_tune;

    /* Right Column (or stacked below): Mix Preview. */
    m.y_preview = m.two_col ? m.y_seeds : left_end + 20.0f;
    bool has_preview = !view->rec_preview.loading && view->rec_preview.ready && view->rec_preview.count > 0;
    float preview_list_h = view->rec_preview.loading ? 420.0f
                           : has_preview             ? (float)view->rec_preview.count * 54.0f + 16.0f
                                                     : 180.0f;
    m.h_preview = (has_preview ? 118.0f : 76.0f) + preview_list_h;

    float right_end = m.y_preview + m.h_preview;
    float max_end = left_end > right_end ? left_end : right_end;
    m.total_height = max_end + 32.0f;
    return m;
}

void builder_scene_layout(Scene *scene, const View *view) {
    builder_scene_ensure_draft(scene, view);
    scene->builder_loading = view->rec_preview.loading;
    RecSeedItem items[BUILDER_RESULT_SLOTS];
    unsigned item_count = collect_browser_items(scene, view, items, BUILDER_RESULT_SLOTS);
    LabMetrics m = compute_metrics(scene, view, item_count);

    scroll_layout(&scene->main_scroll, m.total_height, scene->content.h);
    float y0 = scene->content.y - scene->main_scroll.offset;

    /* Selected seed removable chips (2 columns). */
    if (scene->builder_draft.seed_count > 0) {
        float chip_w = (m.left_w - 36.0f - 10.0f) * 0.5f;

        for (unsigned i = 0; i < scene->builder_draft.seed_count && i < REC_SEED_LIMIT; ++i) {
            unsigned row = i / 2;
            unsigned col = i % 2;
            Rect r = {m.left_x + 18.0f + (float)col * (chip_w + 10.0f),
                      y0 + m.y_seeds + 50.0f + (float)row * 42.0f, chip_w, 34.0f};
            set_hit(scene, (HitId)(HIT_BUILDER_REMOVE_SEED_FIRST + i), r, true);
        }
    }

    /* Seed Search Bar + Filter Tabs + Back button. */
    float by = y0 + m.y_browser;
    Rect search_r = {m.left_x + 18.0f, by + 18.0f, m.left_w - 36.0f, 38.0f};
    set_hit(scene, HIT_BUILDER_SEARCH, search_r, true);
    set_hit(scene, HIT_BUILDER_SEARCH_CLEAR,
            (Rect){search_r.x + search_r.w - 30.0f, search_r.y + 7.0f, 24.0f, 24.0f},
            scene->builder_search[0] != 0);

    float tab_y = by + 66.0f;
    set_hit(scene, HIT_BUILDER_TAB_SONGS, (Rect){m.left_x + 18.0f, tab_y, 72.0f, 28.0f}, true);
    set_hit(scene, HIT_BUILDER_TAB_PLAYLISTS, (Rect){m.left_x + 98.0f, tab_y, 82.0f, 28.0f}, true);
    set_hit(scene, HIT_BUILDER_TAB_ALBUMS, (Rect){m.left_x + 188.0f, tab_y, 76.0f, 28.0f}, true);

    float rows_top = by + 106.0f;

    if (view->rec_seed_browser.drilled) {
        set_hit(scene, HIT_BUILDER_SEED_BACK, (Rect){m.left_x + 18.0f, by + 104.0f, 74.0f, 28.0f}, true);
        rows_top = by + 142.0f;
    }

    for (unsigned i = 0; i < m.browser_rows && i < BUILDER_RESULT_SLOTS; ++i) {
        Rect row = {m.left_x + 12.0f, rows_top + (float)i * 54.0f, m.left_w - 24.0f, 50.0f};
        set_hit(scene, (HitId)(HIT_BUILDER_RESULT_FIRST + i), row, true);
    }

    /* Tuning Sliders, collapsible Advanced controls, & Generate button. */
    float ty = y0 + m.y_tune;
    float slider_w = m.left_w - 40.0f;
    set_hit(scene, HIT_BUILDER_SLIDER_DISCOVERY, (Rect){m.left_x + 20.0f, ty + 46.0f, slider_w, 22.0f}, true);
    set_hit(scene, HIT_BUILDER_SLIDER_DIVERSITY, (Rect){m.left_x + 20.0f, ty + 132.0f, slider_w, 22.0f}, true);
    set_hit(scene, HIT_BUILDER_ADVANCED_TOGGLE, (Rect){m.left_x + 20.0f, ty + 184.0f, 126.0f, 28.0f}, true);

    float gen_y = ty + 226.0f;

    if (scene->builder_advanced_open) {
        set_hit(scene, HIT_BUILDER_SLIDER_POPULARITY, (Rect){m.left_x + 20.0f, ty + 252.0f, slider_w, 22.0f},
                true);
        set_hit(scene, HIT_BUILDER_SLIDER_ERA, (Rect){m.left_x + 20.0f, ty + 338.0f, slider_w, 22.0f}, true);

        float row_y = ty + 392.0f;

        for (unsigned i = 0; i < 4; ++i) {
            set_hit(scene, (HitId)(HIT_BUILDER_LEN_FIRST + i),
                    (Rect){m.left_x + 92.0f + (float)i * 54.0f, row_y, 46.0f, 26.0f}, true);
        }

        float tog_y = ty + 430.0f;
        set_hit(scene, HIT_BUILDER_TOGGLE_SKIP_RECENT, (Rect){m.left_x + 20.0f, tog_y, 146.0f, 26.0f}, true);
        set_hit(scene, HIT_BUILDER_TOGGLE_EXPLICIT, (Rect){m.left_x + 174.0f, tog_y, 114.0f, 26.0f}, true);
        gen_y = ty + 470.0f;
    }

    set_hit(scene, HIT_BUILDER_GENERATE, (Rect){m.left_x + 20.0f, gen_y, 168.0f, 40.0f},
            view->authenticated && !view->rec_preview.loading);

    /* Right Column: Play Mix + Save/Open/Reconnect Playlist + Pin to Home + Preview rows. */
    float py = y0 + m.y_preview;
    bool has_preview = !view->rec_preview.loading && view->rec_preview.ready && view->rec_preview.count > 0;
    bool need_reconnect = view->rec_preview.playlist_permission_required;
    bool has_saved = spotify_id_valid(view->rec_preview.saved_playlist_id);
    set_hit(scene, HIT_BUILDER_PLAY, (Rect){m.right_x + m.right_w - 134.0f, py + 18.0f, 114.0f, 36.0f},
            view->authenticated && has_preview);
    set_hit(scene, HIT_BUILDER_SAVE_PLAYLIST, (Rect){m.right_x + 20.0f, py + 66.0f, 122.0f, 30.0f},
            view->authenticated && has_preview && !need_reconnect && !has_saved &&
                !view->rec_preview.saving_playlist);
    set_hit(scene, HIT_BUILDER_RECONNECT, (Rect){m.right_x + 20.0f, py + 66.0f, 152.0f, 30.0f},
            view->authenticated && has_preview && need_reconnect);
    set_hit(scene, HIT_BUILDER_OPEN_PLAYLIST, (Rect){m.right_x + 20.0f, py + 66.0f, 132.0f, 30.0f},
            view->authenticated && has_preview && !need_reconnect && has_saved);
    float pin_x = m.right_x + (need_reconnect ? 180.0f : has_saved ? 160.0f : 150.0f);
    set_hit(scene, HIT_BUILDER_PIN_HOME, (Rect){pin_x, py + 66.0f, 116.0f, 30.0f}, has_preview);

    if (has_preview) {
        float list_y = py + 114.0f;

        for (unsigned i = 0; i < view->rec_preview.count && i < REC_RESULT_LIMIT; ++i) {
            Rect row = {m.right_x + 12.0f, list_y + (float)i * 54.0f, m.right_w - 24.0f, 50.0f};
            set_hit(scene, (HitId)(HIT_BUILDER_PREVIEW_FIRST + i), row, view->authenticated);
            Rect heart = {row.x + row.w - 114.0f, row.y + 12.0f, 26.0f, 26.0f};
            set_hit(scene, (HitId)(HIT_BUILDER_PREVIEW_LIKE_FIRST + i), heart, view->authenticated);
            Rect rem = {row.x + row.w - 84.0f, row.y + 12.0f, 26.0f, 26.0f};
            set_hit(scene, (HitId)(HIT_BUILDER_PREVIEW_REMOVE_FIRST + i), rem, true);
        }
    }
}

static void draw_slider(Scene *scene, Canvas *canvas, HitId id, const char *title, const char *badge,
                        const char *left_label, const char *right_label, unsigned value) {
    Rect track = scene->hits[id].rect;
    float hover = scene->dragging == id ? 1.0f : scene->hover[id];

    label(canvas, title, (Rect){track.x, track.y - 26.0f, track.w * 0.55f, 20.0f}, 14, true, DARK_TEXT);

    float val_w = canvas->measure ? canvas->measure(canvas->context, badge, 12.5f) + 6.0f : 180.0f;
    label(canvas, badge, (Rect){track.x + track.w - val_w, track.y - 25.0f, val_w, 20.0f}, 12.5f, true,
          DARK_PROGRESS);

    float bar_y = track.y + (track.h - 6.0f) * 0.5f;
    Rect rail = {track.x, bar_y, track.w, 6.0f};
    canvas->box(canvas->context, rail, 3.0f, DARK_BORDER);

    float frac = (float)value / 100.0f;
    float fill_w = rail.w * frac;

    if (fill_w > 0.0f) {
        Color fill = color_mix(DARK_BRAND, DARK_PROGRESS, hover * 0.8f + 0.2f);
        canvas->box(canvas->context, (Rect){rail.x, rail.y, fill_w, rail.h}, 3.0f, fill);
    }

    float knob_d = hover > 0.05f ? 16.0f : 14.0f;
    float knob_x = rail.x + fill_w - knob_d * 0.5f;

    if (knob_x < rail.x) {
        knob_x = rail.x;
    }

    if (knob_x + knob_d > rail.x + rail.w) {
        knob_x = rail.x + rail.w - knob_d;
    }

    canvas->ellipse(canvas->context,
                    (Rect){knob_x, track.y + (track.h - knob_d) * 0.5f, knob_d, knob_d}, true, 0, DARK_TEXT);

    label(canvas, left_label, (Rect){track.x, track.y + 24.0f, 180.0f, 16.0f}, 11.5f, false, DARK_MUTED);
    float rw = canvas->measure ? canvas->measure(canvas->context, right_label, 11.5f) + 4.0f : 100.0f;
    label(canvas, right_label, (Rect){track.x + track.w - rw, track.y + 24.0f, rw, 16.0f}, 11.5f, false,
          DARK_MUTED);
}

static void draw_tab(Scene *scene, Canvas *canvas, HitId id, const char *text_label, bool active) {
    Rect r = scene->hits[id].rect;
    float hover = scene->hover[id];
    Color bg = active ? DARK_TEXT : color_mix(DARK_CHROME, DARK_HOVER, hover);
    Color fg = active ? DARK_BODY : DARK_TEXT;
    canvas->box(canvas->context, r, r.h * 0.5f, bg);
    canvas->text(canvas->context, text_label, r, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, fg);
}

static void format_duration(unsigned ms, char *out, size_t capacity) {
    unsigned total_s = ms / 1000u;
    snprintf(out, capacity, "%u:%02u", total_s / 60u, total_s % 60u);
}

void builder_scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    builder_scene_ensure_draft(scene, view);
    scene->builder_loading = view->rec_preview.loading;
    RecSeedItem items[BUILDER_RESULT_SLOTS];
    unsigned item_count = collect_browser_items(scene, view, items, BUILDER_RESULT_SLOTS);
    LabMetrics m = compute_metrics(scene, view, item_count);
    const RecEngine *draft = &scene->builder_draft;

    float y0 = scene->content.y - scene->main_scroll.offset;

    /* Page Header. */
    Rect badge = {m.left_x, y0 + 20.0f, 44.0f, 44.0f};
    canvas->box(canvas->context, badge, 12.0f, BUILDER_PURPLE_TINT);
    canvas_icon(canvas, ICON_MIX_BUILDER, (Rect){badge.x + 11.0f, badge.y + 11.0f, 22.0f, 22.0f},
                DARK_PROGRESS);
    label(canvas, "Mixtape", (Rect){m.left_x + 58.0f, y0 + 18.0f, 300.0f, 30.0f}, 26, true, DARK_TEXT);
    label(canvas, "Pick a few tracks. Get a custom mix.",
          (Rect){m.left_x + 58.0f, y0 + 50.0f, m.left_w + m.right_w - 58.0f, 20.0f}, 13, false, DARK_MUTED);

    /* Card 1: Selected Seeds Tray. */
    Rect seeds_card = {m.left_x, y0 + m.y_seeds, m.left_w, m.h_seeds};
    canvas->box(canvas->context, seeds_card, 12.0f, DARK_TILE);
    label(canvas, "Selected Seeds", (Rect){seeds_card.x + 18.0f, seeds_card.y + 16.0f, 180.0f, 20.0f}, 14,
          true, DARK_TEXT);

    char count_badge[16];
    snprintf(count_badge, sizeof(count_badge), "%u / %u", draft->seed_count, REC_SEED_LIMIT);
    Rect pill_r = {seeds_card.x + seeds_card.w - 64.0f, seeds_card.y + 14.0f, 46.0f, 24.0f};
    canvas->box(canvas->context, pill_r, 12.0f,
                draft->seed_count > 0 ? BUILDER_PURPLE_TINT : DARK_CHROME);
    canvas->text(canvas->context, count_badge, pill_r, 11.5f, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                 draft->seed_count > 0 ? DARK_PROGRESS : DARK_MUTED);

    if (draft->seed_count == 0) {
        label(canvas, "Pick tracks below to start.",
              (Rect){seeds_card.x + 18.0f, seeds_card.y + 48.0f, seeds_card.w - 36.0f, 20.0f}, 12.5f, false,
              DARK_MUTED);
    } else {
        for (unsigned i = 0; i < draft->seed_count && i < REC_SEED_LIMIT; ++i) {
            HitId id = (HitId)(HIT_BUILDER_REMOVE_SEED_FIRST + i);
            Rect r = scene->hits[id].rect;
            float hover = scene->hover[id];
            canvas->box(canvas->context, r, 8.0f,
                        color_mix(BUILDER_PURPLE_TINT, BUILDER_PURPLE_TINT_HOVER, hover));

            const char *title = draft->seeds[i].title[0] ? draft->seeds[i].title : draft->seeds[i].detail;
            canvas->text(canvas->context, title, (Rect){r.x + 12.0f, r.y, r.w - 36.0f, r.h}, 12.5f,
                         TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
            canvas_icon(canvas, ICON_CLOSE, (Rect){r.x + r.w - 22.0f, r.y + 11.0f, 12.0f, 12.0f},
                        color_mix(DARK_MUTED, DARK_TEXT, hover));
        }
    }

    /* Card 2: Seed Search & Playlist/Album Browser. */
    Rect browser_card = {m.left_x, y0 + m.y_browser, m.left_w, m.h_browser};
    canvas->box(canvas->context, browser_card, 12.0f, DARK_TILE);

    Rect search_r = scene->hits[HIT_BUILDER_SEARCH].rect;
    bool focused = scene->focus == HIT_BUILDER_SEARCH;
    canvas->box(canvas->context, search_r, search_r.h * 0.5f, focused ? DARK_PROGRESS : DARK_BORDER);
    canvas->box(canvas->context,
                (Rect){search_r.x + 1.0f, search_r.y + 1.0f, search_r.w - 2.0f, search_r.h - 2.0f},
                search_r.h * 0.5f - 1.0f, DARK_CHROME);
    canvas_icon(canvas, ICON_SEARCH, (Rect){search_r.x + 13.0f, search_r.y + 11.0f, 16.0f, 16.0f},
                focused ? DARK_TEXT : DARK_MUTED);

    const char *placeholder = scene->builder_search_filter == SEARCH_PLAYLISTS
                                  ? "Search playlists to pick songs from..."
                                  : scene->builder_search_filter == SEARCH_ALBUMS
                                        ? "Search albums to pick songs from..."
                                        : "Search songs to add as seeds...";
    Rect text_r = {search_r.x + 36.0f, search_r.y, search_r.w - 68.0f, search_r.h};
    scene_draw_input_text(scene, canvas, text_r, scene->builder_search, placeholder, HIT_BUILDER_SEARCH,
                          focused);

    if (scene->builder_search[0]) {
        Rect clr = scene->hits[HIT_BUILDER_SEARCH_CLEAR].rect;
        canvas_icon(canvas, ICON_CLOSE, (Rect){clr.x + 6.0f, clr.y + 6.0f, 12.0f, 12.0f},
                    color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_BUILDER_SEARCH_CLEAR]));
    }

    draw_tab(scene, canvas, HIT_BUILDER_TAB_SONGS, "Songs", scene->builder_search_filter == SEARCH_SONGS);
    draw_tab(scene, canvas, HIT_BUILDER_TAB_PLAYLISTS, "Playlists",
             scene->builder_search_filter == SEARCH_PLAYLISTS);
    draw_tab(scene, canvas, HIT_BUILDER_TAB_ALBUMS, "Albums", scene->builder_search_filter == SEARCH_ALBUMS);

    /* Drilled-in breadcrumb when inside a Playlist or Album. */
    if (view->rec_seed_browser.drilled) {
        Rect back_r = scene->hits[HIT_BUILDER_SEED_BACK].rect;
        canvas->box(canvas->context, back_r, back_r.h * 0.5f,
                    color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_SEED_BACK]));
        canvas_icon(canvas, ICON_CHEVRON_LEFT, (Rect){back_r.x + 8.0f, back_r.y + 7.0f, 14.0f, 14.0f},
                    DARK_TEXT);
        canvas->text(canvas->context, "Back", (Rect){back_r.x + 24.0f, back_r.y, back_r.w - 28.0f, back_r.h},
                     12, TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
        canvas->text(canvas, view->rec_seed_browser.container_title,
                     (Rect){back_r.x + back_r.w + 12.0f, back_r.y,
                            browser_card.w - back_r.w - 48.0f, back_r.h},
                     13, TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
    }

    if (view->rec_seed_browser.loading) {
        label(canvas, "Searching...",
              (Rect){browser_card.x + 18.0f, browser_card.y + (view->rec_seed_browser.drilled ? 152.0f : 116.0f),
                     browser_card.w - 36.0f, 22.0f},
              13, false, DARK_MUTED);
    } else if (view->rec_seed_browser.error[0]) {
        label(canvas, view->rec_seed_browser.error,
              (Rect){browser_card.x + 18.0f, browser_card.y + (view->rec_seed_browser.drilled ? 152.0f : 116.0f),
                     browser_card.w - 36.0f, 22.0f},
              12.5f, false, DARK_ERROR);
    } else if (m.browser_rows == 0) {
        const char *empty_msg = scene->builder_search[0]
                                    ? "No matches found. Try a different search."
                                    : "Type above to search Spotify songs, playlists, or albums.";
        label(canvas, empty_msg,
              (Rect){browser_card.x + 18.0f, browser_card.y + (view->rec_seed_browser.drilled ? 152.0f : 116.0f),
                     browser_card.w - 36.0f, 22.0f},
              12.5f, false, DARK_MUTED);
    } else {
        for (unsigned i = 0; i < m.browser_rows && i < BUILDER_RESULT_SLOTS; ++i) {
            HitId rid = (HitId)(HIT_BUILDER_RESULT_FIRST + i);
            Rect row = scene->hits[rid].rect;

            if (row.h <= 0 || !rect_visible(scene, row)) {
                continue;
            }

            const RecSeedItem *item = &items[i];
            bool is_track = item->kind == ITEM_TRACK;
            bool picked = is_track && rec_engine_has_seed(draft, item->id);
            float hover = scene->hover[rid];

            if (picked || hover > 0.01f) {
                Color bg = picked ? color_mix(BUILDER_PURPLE_TINT, BUILDER_PURPLE_TINT_HOVER, hover)
                                  : color_mix(DARK_TILE, DARK_HOVER, hover);
                canvas->box(canvas->context, row, 8.0f, bg);
            }

            Rect art = {row.x + 8.0f, row.y + 6.0f, 38.0f, 38.0f};

            if (!canvas_artwork(canvas, item->artwork, art, 6.0f)) {
                canvas->box(canvas->context, art, 6.0f, DARK_CHROME);
                canvas_icon(canvas,
                            item->kind == ITEM_PLAYLIST ? ICON_PLAYLIST : ICON_ALBUM,
                            (Rect){art.x + 10.0f, art.y + 10.0f, 18.0f, 18.0f}, DARK_MUTED);
            }

            float text_x = row.x + 56.0f;
            float text_w = row.w - (is_track ? 146.0f : 94.0f);

            if (text_w < 80.0f) {
                text_w = 80.0f;
            }

            label(canvas, item->title, (Rect){text_x, row.y + 7.0f, text_w, 18.0f}, 13, false, DARK_TEXT);
            label(canvas, item->detail, (Rect){text_x, row.y + 27.0f, text_w, 16.0f}, 12, false, DARK_MUTED);

            if (is_track) {
                Rect btn = {row.x + row.w - 86.0f, row.y + 11.0f, 76.0f, 28.0f};

                if (picked) {
                    Color pill_bg = color_mix(DARK_BRAND, 0xd63649u, hover);
                    canvas->box(canvas->context, btn, 14.0f, pill_bg);

                    if (hover > 0.2f) {
                        canvas_icon(canvas, ICON_CLOSE,
                                    (Rect){btn.x + (btn.w - 12.0f) * 0.5f, btn.y + 8.0f, 12.0f, 12.0f},
                                    DARK_TEXT);
                    } else {
                        canvas->text(canvas->context, "Seeded", btn, 11.5f,
                                     TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_TEXT);
                    }
                } else {
                    canvas->box(canvas->context, btn, 14.0f, color_mix(DARK_CHROME, DARK_BORDER, hover));
                    canvas->text(canvas->context, "+ Seed", btn, 11.5f,
                                 TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_TEXT);
                }
            } else {
                canvas_icon(canvas, ICON_CHEVRON_RIGHT,
                            (Rect){row.x + row.w - 28.0f, row.y + 17.0f, 16.0f, 16.0f},
                            color_mix(DARK_MUTED, DARK_TEXT, hover));
            }
        }
    }

    /* Card 3: Tune & Generate. */
    Rect tune_card = {m.left_x, y0 + m.y_tune, m.left_w, m.h_tune};
    canvas->box(canvas->context, tune_card, 12.0f, DARK_TILE);

    const char *disc_badge = draft->discovery < 35   ? "Mostly artists you know"
                             : draft->discovery < 70 ? "Mix of known & new"
                                                     : "Mostly new artists";
    draw_slider(scene, canvas, HIT_BUILDER_SLIDER_DISCOVERY, "Discovery", disc_badge, "Artists you know",
                "New artists", draft->discovery);

    unsigned max_art = rec_max_per_artist(draft->diversity);
    char div_badge[32];

    if (max_art == 1) {
        snprintf(div_badge, sizeof(div_badge), "1 song per artist");
    } else {
        snprintf(div_badge, sizeof(div_badge), "Up to %u per artist", max_art);
    }

    draw_slider(scene, canvas, HIT_BUILDER_SLIDER_DIVERSITY, "Songs per Artist", div_badge,
                "Repeat artists more", "Every song a new artist", draft->diversity);

    /* Collapsible Advanced toggle pill. */
    Rect adv_r = scene->hits[HIT_BUILDER_ADVANCED_TOGGLE].rect;
    canvas->box(canvas->context, adv_r, adv_r.h * 0.5f,
                scene->builder_advanced_open
                    ? color_mix(BUILDER_PURPLE_TINT, BUILDER_PURPLE_TINT_HOVER,
                                scene->hover[HIT_BUILDER_ADVANCED_TOGGLE])
                    : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_ADVANCED_TOGGLE]));
    canvas->text(canvas->context, scene->builder_advanced_open ? "Advanced ▾" : "Advanced ▸", adv_r, 12,
                 TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                 scene->builder_advanced_open ? DARK_PROGRESS : DARK_MUTED);

    if (scene->builder_advanced_open) {
        const char *pop_badge = draft->popularity < 35   ? "Deep cuts"
                                : draft->popularity < 70 ? "Balanced"
                                                         : "Mainstream hits";
        draw_slider(scene, canvas, HIT_BUILDER_SLIDER_POPULARITY, "Popularity", pop_badge, "Underground",
                    "Mainstream hits", draft->popularity);

        const char *era_badge = draft->era_weight < 20   ? "Any era"
                                : draft->era_weight < 65 ? "Similar era"
                                                         : "Strict era match";
        draw_slider(scene, canvas, HIT_BUILDER_SLIDER_ERA, "Era Match", era_badge, "Any decade",
                    "Same era as seeds", draft->era_weight);

        static const unsigned lengths[4] = {15, 25, 40, 50};
        label(canvas, "Length:", (Rect){tune_card.x + 20.0f, tune_card.y + 396.0f, 68.0f, 18.0f}, 12, true,
              DARK_MUTED);

        for (unsigned i = 0; i < 4; ++i) {
            HitId lid = (HitId)(HIT_BUILDER_LEN_FIRST + i);
            Rect lr = scene->hits[lid].rect;
            bool active = draft->track_limit == lengths[i];
            canvas->box(canvas->context, lr, lr.h * 0.5f,
                        active ? DARK_BRAND : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[lid]));
            char num[8];
            snprintf(num, sizeof(num), "%u", lengths[i]);
            canvas->text(canvas->context, num, lr, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_TEXT);
        }

        Rect skip_r = scene->hits[HIT_BUILDER_TOGGLE_SKIP_RECENT].rect;
        bool skip_on = draft->skip_recent;
        canvas->box(canvas->context, skip_r, skip_r.h * 0.5f,
                    skip_on ? color_mix(BUILDER_PURPLE_TINT, BUILDER_PURPLE_TINT_HOVER,
                                        scene->hover[HIT_BUILDER_TOGGLE_SKIP_RECENT])
                            : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_TOGGLE_SKIP_RECENT]));
        canvas->ellipse(canvas->context, (Rect){skip_r.x + 9.0f, skip_r.y + 8.0f, 10.0f, 10.0f}, true, 0,
                        skip_on ? DARK_PROGRESS : 0x555d68u);
        canvas->text(canvas->context, "Skip recently played",
                     (Rect){skip_r.x + 25.0f, skip_r.y, skip_r.w - 30.0f, skip_r.h}, 11.5f,
                     TEXT_BOLD | TEXT_VCENTER, skip_on ? DARK_TEXT : DARK_MUTED);

        Rect clean_r = scene->hits[HIT_BUILDER_TOGGLE_EXPLICIT].rect;
        bool clean_on = !draft->allow_explicit;
        canvas->box(canvas->context, clean_r, clean_r.h * 0.5f,
                    clean_on ? color_mix(BUILDER_PURPLE_TINT, BUILDER_PURPLE_TINT_HOVER,
                                         scene->hover[HIT_BUILDER_TOGGLE_EXPLICIT])
                             : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_TOGGLE_EXPLICIT]));
        canvas->ellipse(canvas->context, (Rect){clean_r.x + 9.0f, clean_r.y + 8.0f, 10.0f, 10.0f}, true, 0,
                        clean_on ? DARK_PROGRESS : 0x555d68u);
        canvas->text(canvas->context, "Clean only",
                     (Rect){clean_r.x + 25.0f, clean_r.y, clean_r.w - 30.0f, clean_r.h}, 11.5f,
                     TEXT_BOLD | TEXT_VCENTER, clean_on ? DARK_TEXT : DARK_MUTED);
    }

    Rect gen_btn = scene->hits[HIT_BUILDER_GENERATE].rect;
    Color gen_bg = view->rec_preview.loading
                       ? DARK_CHROME
                       : color_mix(DARK_BRAND, DARK_PROGRESS, scene->hover[HIT_BUILDER_GENERATE]);
    canvas->box(canvas->context, gen_btn, gen_btn.h * 0.5f, gen_bg);
    canvas->text(canvas->context, view->rec_preview.loading ? "Generating..." : "Generate Mix", gen_btn, 13,
                 TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                 view->rec_preview.loading ? DARK_MUTED : DARK_TEXT);

    if (view->rec_preview.error[0]) {
        label(canvas, view->rec_preview.error,
              (Rect){gen_btn.x + gen_btn.w + 16.0f, gen_btn.y + 10.0f,
                     tune_card.w - gen_btn.w - 56.0f, 20.0f},
              12, false, DARK_ERROR);
    }

    /* Right Column: Mix Preview Card. */
    Rect preview_card = {m.right_x, y0 + m.y_preview, m.right_w, m.h_preview};
    canvas->box(canvas->context, preview_card, 12.0f, DARK_TILE);

    label(canvas, "Mix Preview", (Rect){preview_card.x + 20.0f, preview_card.y + 16.0f, 180.0f, 22.0f}, 16,
          true, DARK_TEXT);

    bool has_preview = !view->rec_preview.loading && view->rec_preview.ready && view->rec_preview.count > 0;

    if (view->rec_preview.loading) {
        label(canvas, "Crafting your mixtape...",
              (Rect){preview_card.x + 20.0f, preview_card.y + 40.0f, preview_card.w - 164.0f, 18.0f}, 12,
              false, DARK_PROGRESS);
    } else if (has_preview) {
        char stats[96];
        snprintf(stats, sizeof(stats), "%u tracks · %u artists", view->rec_preview.count,
                 view->rec_preview.unique_artists);
        label(canvas, stats, (Rect){preview_card.x + 20.0f, preview_card.y + 40.0f, 220.0f, 18.0f}, 12,
              false, DARK_MUTED);
    } else {
        label(canvas, "Your generated mix will appear here.",
              (Rect){preview_card.x + 20.0f, preview_card.y + 40.0f, preview_card.w - 164.0f, 18.0f}, 12,
              false, DARK_MUTED);
    }

    Rect play_btn = scene->hits[HIT_BUILDER_PLAY].rect;
    bool can_play = scene->hits[HIT_BUILDER_PLAY].enabled;
    canvas->box(canvas->context, play_btn, play_btn.h * 0.5f,
                can_play ? color_mix(DARK_TEXT, 0xffffffu, scene->hover[HIT_BUILDER_PLAY]) : DARK_CHROME);
    canvas_icon(canvas, ICON_PLAY, (Rect){play_btn.x + 16.0f, play_btn.y + 10.0f, 15.0f, 15.0f},
                can_play ? DARK_BODY : 0x555d68u);
    canvas->text(canvas->context, "Play Mix",
                 (Rect){play_btn.x + 36.0f, play_btn.y, play_btn.w - 42.0f, play_btn.h}, 12.5f,
                 TEXT_BOLD | TEXT_VCENTER, can_play ? DARK_BODY : 0x555d68u);

    if (has_preview) {
        if (view->rec_preview.playlist_permission_required) {
            Rect recon = scene->hits[HIT_BUILDER_RECONNECT].rect;
            canvas->box(canvas->context, recon, recon.h * 0.5f,
                        color_mix(DARK_BRAND, DARK_PROGRESS, scene->hover[HIT_BUILDER_RECONNECT]));
            canvas_icon(canvas, ICON_LOGIN, (Rect){recon.x + 12.0f, recon.y + 8.0f, 14.0f, 14.0f}, DARK_TEXT);
            canvas->text(canvas->context, "Reconnect Spotify",
                         (Rect){recon.x + 30.0f, recon.y, recon.w - 36.0f, recon.h}, 11.5f,
                         TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
        } else if (spotify_id_valid(view->rec_preview.saved_playlist_id)) {
            Rect open_pl = scene->hits[HIT_BUILDER_OPEN_PLAYLIST].rect;
            canvas->box(canvas->context, open_pl, open_pl.h * 0.5f,
                        color_mix(DARK_BRAND, DARK_PROGRESS, scene->hover[HIT_BUILDER_OPEN_PLAYLIST]));
            canvas_icon(canvas, ICON_PLAYLIST, (Rect){open_pl.x + 12.0f, open_pl.y + 8.0f, 14.0f, 14.0f},
                        DARK_TEXT);
            canvas->text(canvas->context, "Open Playlist",
                         (Rect){open_pl.x + 30.0f, open_pl.y, open_pl.w - 36.0f, open_pl.h}, 11.5f,
                         TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
        } else {
            Rect save_pl = scene->hits[HIT_BUILDER_SAVE_PLAYLIST].rect;
            canvas->box(canvas->context, save_pl, save_pl.h * 0.5f,
                        color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_SAVE_PLAYLIST]));
            canvas_icon(canvas, ICON_PLUS, (Rect){save_pl.x + 11.0f, save_pl.y + 8.0f, 14.0f, 14.0f},
                        DARK_TEXT);
            canvas->text(canvas->context, view->rec_preview.saving_playlist ? "Saving..." : "Save Playlist",
                         (Rect){save_pl.x + 28.0f, save_pl.y, save_pl.w - 34.0f, save_pl.h}, 11.5f,
                         TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
        }

        Rect pin_r = scene->hits[HIT_BUILDER_PIN_HOME].rect;
        bool pinned = view->rec_preview.pinned_home;
        Color pin_bg = pinned
                           ? color_mix(BUILDER_PURPLE_TINT, BUILDER_PURPLE_TINT_HOVER,
                                       scene->hover[HIT_BUILDER_PIN_HOME])
                           : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_PIN_HOME]);
        canvas->box(canvas->context, pin_r, pin_r.h * 0.5f, pin_bg);
        canvas_icon(canvas, pinned ? ICON_CHECK : ICON_HOME,
                    (Rect){pin_r.x + 11.0f, pin_r.y + 8.0f, 14.0f, 14.0f},
                    pinned ? DARK_PROGRESS : DARK_TEXT);
        canvas->text(canvas->context, pinned ? "On Home" : "Pin to Home",
                     (Rect){pin_r.x + 29.0f, pin_r.y, pin_r.w - 35.0f, pin_r.h}, 11.5f,
                     TEXT_BOLD | TEXT_VCENTER, pinned ? DARK_PROGRESS : DARK_TEXT);

        if (view->rec_preview.save_notice[0] || view->rec_preview.error[0]) {
            float nx = pin_r.x + pin_r.w + 12.0f;
            float nw = preview_card.x + preview_card.w - 20.0f - nx;

            if (nw > 60.0f) {
                bool is_err = view->rec_preview.error[0] != 0;
                canvas->text(canvas->context,
                             is_err ? view->rec_preview.error : view->rec_preview.save_notice,
                             (Rect){nx, pin_r.y, nw, pin_r.h}, 11.5f, TEXT_VCENTER,
                             is_err ? DARK_ERROR : DARK_PROGRESS);
            }
        }
    }

    canvas->box(canvas->context,
                (Rect){preview_card.x + 20.0f, preview_card.y + (has_preview ? 106.0f : 66.0f),
                       preview_card.w - 40.0f, 1.0f},
                0, DARK_BORDER);

    if (view->rec_preview.loading) {
        scene->animating = true;
        uint64_t now = platform_milliseconds();
        float phase = (float)(now % 62831u) * 0.0065f;

        /* Clean 5-bar purple waveform loader. */
        float wave_cx = preview_card.x + preview_card.w * 0.5f;
        float wave_cy = preview_card.y + 112.0f;

        for (unsigned i = 0; i < 5; ++i) {
            float s = 0.5f + 0.5f * sinf(phase - (float)i * 0.65f);
            float bh = 10.0f + s * 24.0f;
            float bx = wave_cx - 26.0f + (float)i * 12.0f;
            Color bar_col = color_mix(DARK_BRAND, DARK_PROGRESS, s);
            canvas->box(canvas->context, (Rect){bx, wave_cy - bh * 0.5f, 5.0f, bh}, 2.5f, bar_col);
        }

        canvas->text(canvas->context, "Building your mixtape...",
                     (Rect){preview_card.x + 24.0f, preview_card.y + 140.0f, preview_card.w - 48.0f, 20.0f},
                     14, TEXT_BOLD | TEXT_CENTER, DARK_TEXT);
        canvas->text(canvas->context, "Matching playlists, era & artist variety",
                     (Rect){preview_card.x + 24.0f, preview_card.y + 162.0f, preview_card.w - 48.0f, 18.0f},
                     12, TEXT_CENTER, DARK_MUTED);

        /* Subtle shimmering skeleton rows below the waveform. */
        for (unsigned i = 0; i < 5; ++i) {
            float ry = preview_card.y + 198.0f + (float)i * 54.0f;
            float pulse = 0.5f + 0.5f * sinf(phase * 0.7f - (float)i * 0.45f);
            Color sk = color_mix(DARK_CHROME, DARK_HOVER, pulse * 0.75f);
            float title_w = (preview_card.w - 160.0f) * (i % 2 == 0 ? 0.62f : 0.48f);

            if (title_w < 80.0f) {
                title_w = 80.0f;
            }

            canvas->box(canvas->context, (Rect){preview_card.x + 24.0f, ry + 6.0f, 38.0f, 38.0f}, 6.0f, sk);
            canvas->box(canvas->context, (Rect){preview_card.x + 74.0f, ry + 11.0f, title_w, 12.0f}, 6.0f,
                        sk);
            canvas->box(canvas->context, (Rect){preview_card.x + 74.0f, ry + 30.0f, title_w * 0.6f, 10.0f},
                        5.0f, sk);
        }

        return;
    }

    if (!has_preview) {
        Rect icon_box = {preview_card.x + (preview_card.w - 48.0f) * 0.5f, preview_card.y + 112.0f, 48.0f,
                         48.0f};
        canvas->box(canvas->context, icon_box, 14.0f, DARK_CHROME);
        canvas_icon(canvas, ICON_MIX_BUILDER,
                    (Rect){icon_box.x + 12.0f, icon_box.y + 12.0f, 24.0f, 24.0f}, DARK_MUTED);
        canvas->text(canvas->context, "Generate a mix to see tracks here.",
                     (Rect){preview_card.x + 24.0f, preview_card.y + 174.0f, preview_card.w - 48.0f, 20.0f},
                     13, TEXT_CENTER, DARK_MUTED);
        return;
    }

    RecPreviewTrack tracks[REC_RESULT_LIMIT];
    unsigned track_count = app_rec_preview_tracks(tracks, REC_RESULT_LIMIT);

    for (unsigned i = 0; i < track_count && i < view->rec_preview.count; ++i) {
        HitId rid = (HitId)(HIT_BUILDER_PREVIEW_FIRST + i);
        HitId lid = (HitId)(HIT_BUILDER_PREVIEW_LIKE_FIRST + i);
        HitId xid = (HitId)(HIT_BUILDER_PREVIEW_REMOVE_FIRST + i);
        Rect row = scene->hits[rid].rect;

        if (row.h <= 0 || !rect_visible(scene, row)) {
            continue;
        }

        const RecPreviewTrack *track = &tracks[i];
        float hover = scene->hover[rid] > scene->hover[lid] ? scene->hover[rid] : scene->hover[lid];

        if (scene->hover[xid] > hover) {
            hover = scene->hover[xid];
        }

        if (hover > 0.01f) {
            canvas->box(canvas->context, row, 8.0f, color_mix(DARK_TILE, DARK_HOVER, hover));
        }

        char idx[8];
        snprintf(idx, sizeof(idx), "%u", i + 1);
        canvas->text(canvas->context, idx, (Rect){row.x + 6.0f, row.y, 24.0f, row.h}, 12,
                     TEXT_CENTER | TEXT_VCENTER, DARK_MUTED);

        Rect art = {row.x + 36.0f, row.y + 6.0f, 38.0f, 38.0f};

        if (!canvas_artwork(canvas, track->artwork, art, 5.0f)) {
            canvas->box(canvas->context, art, 5.0f, DARK_CHROME);
            canvas_icon(canvas, ICON_ALBUM, (Rect){art.x + 10.0f, art.y + 10.0f, 18.0f, 18.0f}, DARK_MUTED);
        }

        canvas_song_play(canvas, art, 5.0f, hover, track->playable);

        bool playing = view->playback.uri[0] && track->id[0] && strstr(view->playback.uri, track->id) != NULL;
        float text_x = row.x + 84.0f;
        float text_w = row.w - 212.0f;

        if (text_w < 60.0f) {
            text_w = 60.0f;
        }

        label(canvas, track->title, (Rect){text_x, row.y + 7.0f, text_w, 18.0f}, 13, false,
              playing ? DARK_PROGRESS : DARK_TEXT);
        label(canvas, track->detail, (Rect){text_x, row.y + 27.0f, text_w, 16.0f}, 12, false, DARK_MUTED);

        Rect heart = scene->hits[lid].rect;
        canvas_icon(canvas, track->liked ? ICON_HEART : ICON_HEART_OUTLINE,
                    (Rect){heart.x + 5.0f, heart.y + 5.0f, 16.0f, 16.0f},
                    track->liked ? DARK_PROGRESS : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[lid]));

        Rect rem_r = scene->hits[xid].rect;

        if (hover > 0.05f || scene->hover[xid] > 0.05f) {
            if (scene->hover[xid] > 0.05f) {
                canvas->box(canvas->context, rem_r, rem_r.h * 0.5f,
                            color_mix(DARK_TILE, 0x3f1b24u, scene->hover[xid]));
            }

            canvas_icon(canvas, ICON_CLOSE, (Rect){rem_r.x + 7.0f, rem_r.y + 7.0f, 12.0f, 12.0f},
                        color_mix(DARK_MUTED, DARK_ERROR, scene->hover[xid]));
        }

        char dur[16];
        format_duration(track->duration_ms, dur, sizeof(dur));
        canvas->text(canvas->context, dur, (Rect){row.x + row.w - 54.0f, row.y, 46.0f, row.h}, 12,
                     TEXT_CENTER | TEXT_VCENTER, DARK_MUTED);
    }
}

bool builder_scene_drag_slider(Scene *scene, HitId slider, float x) {
    if (slider != HIT_BUILDER_SLIDER_DISCOVERY && slider != HIT_BUILDER_SLIDER_DIVERSITY &&
        slider != HIT_BUILDER_SLIDER_POPULARITY && slider != HIT_BUILDER_SLIDER_ERA) {
        return false;
    }

    Rect r = scene->hits[slider].rect;

    if (r.w <= 1.0f) {
        return false;
    }

    float frac = (x - r.x) / r.w;

    if (frac < 0.0f) {
        frac = 0.0f;
    }

    if (frac > 1.0f) {
        frac = 1.0f;
    }

    unsigned val = (unsigned)(frac * 100.0f + 0.5f);

    if (slider == HIT_BUILDER_SLIDER_DISCOVERY) {
        scene->builder_draft.discovery = val;
    } else if (slider == HIT_BUILDER_SLIDER_DIVERSITY) {
        scene->builder_draft.diversity = val;
    } else if (slider == HIT_BUILDER_SLIDER_POPULARITY) {
        scene->builder_draft.popularity = val;
    } else {
        scene->builder_draft.era_weight = val;
    }

    return true;
}

bool builder_scene_activate(Scene *scene, const View *view, HitId id) {
    builder_scene_ensure_draft(scene, view);

    if (id == HIT_BUILDER_SEARCH_CLEAR) {
        scene->builder_search[0] = 0;
        scene->builder_search_input = (InputState){0};
        scene->builder_search_due = 0;
        app_rec_seed_search("", scene->builder_search_filter);
        return true;
    }

    if (id == HIT_BUILDER_TAB_SONGS || id == HIT_BUILDER_TAB_PLAYLISTS || id == HIT_BUILDER_TAB_ALBUMS) {
        scene->builder_search_filter = id == HIT_BUILDER_TAB_PLAYLISTS ? SEARCH_PLAYLISTS
                                       : id == HIT_BUILDER_TAB_ALBUMS  ? SEARCH_ALBUMS
                                                                       : SEARCH_SONGS;
        scene->builder_search_due = 0;
        app_rec_seed_search(scene->builder_search, scene->builder_search_filter);
        return true;
    }

    if (id == HIT_BUILDER_SEED_BACK) {
        scene->builder_search_due = 0;
        app_rec_seed_search(scene->builder_search, scene->builder_search_filter);
        return true;
    }

    if (id >= HIT_BUILDER_REMOVE_SEED_FIRST && id <= HIT_BUILDER_REMOVE_SEED_LAST) {
        unsigned idx = (unsigned)(id - HIT_BUILDER_REMOVE_SEED_FIRST);

        if (idx < scene->builder_draft.seed_count) {
            for (unsigned j = idx + 1; j < scene->builder_draft.seed_count; ++j) {
                scene->builder_draft.seeds[j - 1] = scene->builder_draft.seeds[j];
            }

            --scene->builder_draft.seed_count;
        }

        return true;
    }

    if (id >= HIT_BUILDER_RESULT_FIRST && id <= HIT_BUILDER_RESULT_LAST) {
        unsigned idx = (unsigned)(id - HIT_BUILDER_RESULT_FIRST);
        RecSeedItem items[BUILDER_RESULT_SLOTS];
        unsigned count = collect_browser_items(scene, view, items, BUILDER_RESULT_SLOTS);

        if (idx < count) {
            const RecSeedItem *picked = &items[idx];

            if (picked->kind == ITEM_PLAYLIST || picked->kind == ITEM_ALBUM) {
                app_rec_seed_open(picked);
            } else {
                CatalogItem seed = {.kind = ITEM_TRACK, .playable = picked->playable};
                snprintf(seed.id, sizeof(seed.id), "%s", picked->id);
                snprintf(seed.title, sizeof(seed.title), "%s", picked->title);
                snprintf(seed.detail, sizeof(seed.detail), "%s", picked->detail);
                snprintf(seed.release_date, sizeof(seed.release_date), "%s", picked->release_date);
                rec_engine_toggle_seed(&scene->builder_draft, &seed);
            }
        }

        return true;
    }

    if (id == HIT_BUILDER_ADVANCED_TOGGLE) {
        scene->builder_advanced_open = !scene->builder_advanced_open;
        return true;
    }

    if (id >= HIT_BUILDER_LEN_FIRST && id <= HIT_BUILDER_LEN_LAST) {
        static const unsigned lengths[4] = {15, 25, 40, 50};
        scene->builder_draft.track_limit = lengths[(unsigned)(id - HIT_BUILDER_LEN_FIRST)];
        return true;
    }

    if (id == HIT_BUILDER_TOGGLE_SKIP_RECENT) {
        scene->builder_draft.skip_recent = !scene->builder_draft.skip_recent;
        return true;
    }

    if (id == HIT_BUILDER_TOGGLE_EXPLICIT) {
        scene->builder_draft.allow_explicit = !scene->builder_draft.allow_explicit;
        return true;
    }

    if (id == HIT_BUILDER_GENERATE) {
        scene->builder_draft.sources =
            scene->builder_draft.seed_count > 0 ? REC_SOURCE_SEEDS
                                                : (REC_SOURCE_RECENT | REC_SOURCE_LIKED);
        app_rec_generate(&scene->builder_draft);
        return true;
    }

    if (id == HIT_BUILDER_PLAY) {
        app_rec_play_preview(0);
        return true;
    }

    if (id == HIT_BUILDER_SAVE_PLAYLIST) {
        char pl_name[64];

        if (scene->builder_draft.seed_count > 0 && scene->builder_draft.seeds[0].title[0]) {
            snprintf(pl_name, sizeof(pl_name), "Mixtape · %.48s", scene->builder_draft.seeds[0].title);
        } else {
            snprintf(pl_name, sizeof(pl_name), "Mixtape");
        }

        app_rec_save_playlist(pl_name);
        return true;
    }

    if (id == HIT_BUILDER_RECONNECT) {
        app_connect();
        return true;
    }

    if (id == HIT_BUILDER_OPEN_PLAYLIST) {
        if (spotify_id_valid(view->rec_preview.saved_playlist_id)) {
            CatalogItem playlist = {.kind = ITEM_PLAYLIST};
            snprintf(playlist.id, sizeof(playlist.id), "%s", view->rec_preview.saved_playlist_id);
            snprintf(playlist.title, sizeof(playlist.title), "%s",
                     view->rec_preview.saved_playlist_name[0] ? view->rec_preview.saved_playlist_name
                                                              : "Sound Lab Mix");
            scene_open_collection(scene, &playlist);
        }

        return true;
    }

    if (id == HIT_BUILDER_PIN_HOME) {
        char section_name[64];

        if (scene->builder_draft.seed_count > 0 && scene->builder_draft.seeds[0].title[0]) {
            snprintf(section_name, sizeof(section_name), "Mixtape · %.48s",
                     scene->builder_draft.seeds[0].title);
        } else {
            snprintf(section_name, sizeof(section_name), "Mixtape");
        }

        app_rec_pin_home(section_name);
        return true;
    }

    if (id >= HIT_BUILDER_PREVIEW_FIRST && id <= HIT_BUILDER_PREVIEW_LAST) {
        unsigned idx = (unsigned)(id - HIT_BUILDER_PREVIEW_FIRST);
        app_rec_play_preview(idx);
        return true;
    }

    if (id >= HIT_BUILDER_PREVIEW_LIKE_FIRST && id <= HIT_BUILDER_PREVIEW_LIKE_LAST) {
        unsigned idx = (unsigned)(id - HIT_BUILDER_PREVIEW_LIKE_FIRST);
        RecPreviewTrack tracks[REC_RESULT_LIMIT];
        unsigned track_count = app_rec_preview_tracks(tracks, REC_RESULT_LIMIT);

        if (idx < track_count) {
            const RecPreviewTrack *src = &tracks[idx];
            CatalogItem item = {.kind = ITEM_TRACK, .playable = src->playable, .liked = src->liked};
            snprintf(item.id, sizeof(item.id), "%s", src->id);
            snprintf(item.title, sizeof(item.title), "%s", src->title);
            snprintf(item.detail, sizeof(item.detail), "%s", src->detail);
            app_toggle_song_like(&item);
        }

        return true;
    }

    if (id >= HIT_BUILDER_PREVIEW_REMOVE_FIRST && id <= HIT_BUILDER_PREVIEW_REMOVE_LAST) {
        unsigned idx = (unsigned)(id - HIT_BUILDER_PREVIEW_REMOVE_FIRST);
        app_rec_remove_preview_track(idx);
        return true;
    }

    return false;
}
