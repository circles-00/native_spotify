#include "builder_scene_internal.h"
#include "builder_scene.h"
#include "scene_internal.h"
#include "dark_palette.h"
#include "platform.h"
#include "skeleton.h"

#include <math.h>
#include <stdio.h>
#include <string.h>


bool builder_rect_visible(const Scene *scene, Rect r) {
    return r.y + r.h > scene->content.y && r.y < scene->content.y + scene->content.h;
}

static void set_hit(Scene *scene, HitId id, Rect rect, bool enabled) {
    scene->hits[id] = (Hit){rect, enabled && builder_rect_visible(scene, rect)};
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

unsigned builder_collect_browser_items(const Scene *scene, const View *view, RecSeedItem *out, unsigned limit) {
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
            copy_utf8(dst->id, sizeof(dst->id), src->id);
            copy_utf8(dst->title, sizeof(dst->title), src->title);
            copy_utf8(dst->detail, sizeof(dst->detail), src->detail);
            copy_utf8(dst->artwork, sizeof(dst->artwork), src->artwork);
            copy_utf8(dst->release_date, sizeof(dst->release_date), src->release_date);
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
            copy_utf8(dst->id, sizeof(dst->id), src->id);
            copy_utf8(dst->title, sizeof(dst->title), src->title);
            copy_utf8(dst->detail, sizeof(dst->detail), src->detail[0] ? src->detail : "Playlist");
            copy_utf8(dst->artwork, sizeof(dst->artwork), src->artwork);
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
            copy_utf8(dst->id, sizeof(dst->id), src->id);
            copy_utf8(dst->title, sizeof(dst->title), src->title);
            copy_utf8(dst->detail, sizeof(dst->detail), src->detail[0] ? src->detail : "Album");
            copy_utf8(dst->artwork, sizeof(dst->artwork), src->artwork);
        }
    }

    return count;
}

float builder_selected_songs_height(unsigned count) {
    unsigned rows = (count + 1) / 2;

    return 64 + (rows ? rows : 1) * 42;
}

LabMetrics builder_compute_metrics(const Scene *scene, const View *view, unsigned browser_count) {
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

    m.y_seeds = 90.0f;
    m.h_seeds = builder_selected_songs_height(scene->builder_draft.seed_count);

    m.y_browser = m.y_seeds + m.h_seeds + 18.0f;
    m.browser_rows = browser_count < BUILDER_RESULT_SLOTS ? browser_count : BUILDER_RESULT_SLOTS;

    if (scene->builder_search_due || view->rec_seed_browser.loading) {
        m.browser_rows = 4;
    } else if (view->rec_seed_browser.error[0]) {
        m.browser_rows = 0;
    }

    float header_h = view->rec_seed_browser.drilled ? 142.0f : 106.0f;
    float list_h = m.browser_rows > 0 ? (float)m.browser_rows * 54.0f + 6.0f : 64.0f;
    m.h_browser = header_h + list_h + 14.0f;

    m.y_tune = m.y_browser + m.h_browser + 18.0f;
    m.h_tune = scene->builder_advanced_open ? 526.0f : 284.0f;

    float left_end = m.y_tune + m.h_tune;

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
    unsigned item_count = builder_collect_browser_items(scene, view, items, BUILDER_RESULT_SLOTS);
    LabMetrics m = builder_compute_metrics(scene, view, item_count);

    scroll_layout(&scene->main_scroll, m.total_height, scene->content.h);
    float y0 = scene->content.y - scene->main_scroll.offset;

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
        bool available = i < item_count && !scene->builder_search_due && !view->rec_seed_browser.loading;

        if (available && items[i].kind == ITEM_TRACK && scene->builder_draft.seed_count >= REC_SEED_LIMIT) {
            available = rec_engine_has_seed(&scene->builder_draft, items[i].id);
        }

        set_hit(scene, (HitId)(HIT_BUILDER_RESULT_FIRST + i), row, available);
    }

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
