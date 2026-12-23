#include "profile_top_scene.h"

#include "artwork_cache.h"
#include "dark_palette.h"
#include "profile_skeleton.h"
#include "scene_draw_internal.h"
#include "scene_layout_internal.h"
#include "skeleton.h"

#include <stdio.h>

#define PROFILE_TOP_HEADER 104.0f
#define PROFILE_TOP_GUTTER 28.0f

bool profile_top_page(BrowseKind kind) {
    return kind == BROWSE_TOP_ARTISTS || kind == BROWSE_TOP_TRACKS;
}

unsigned profile_grid_columns(float width, float gap, float min_card, unsigned max_columns) {
    unsigned columns = max_columns;

    while (columns > 1) {
        float card = (width - (columns - 1) * gap) / columns;

        if (card >= min_card) {
            break;
        }

        --columns;
    }

    return columns;
}

void profile_top_artist_card(Canvas *canvas, Rect card, const CatalogItem *item, float hover) {
    if (card.w <= 0 || card.h <= 0) {
        return;
    }

    Rect art = {card.x, card.y, card.w, card.w};
    canvas_cover(canvas, item ? item->artwork : NULL, art, art.w / 2, ICON_USER);
    Rect name = {card.x, art.y + art.h + 6, card.w, 22};
    canvas->text(canvas->context, item ? item->title : "", name, 16, TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
    Rect byline = {card.x, art.y + art.h + 30, card.w, 18};
    canvas->text(canvas->context, "Artist", byline, 14, TEXT_VCENTER,
                 color_mix(DARK_MUTED, DARK_TEXT, hover));
}

void profile_top_track_row(const Scene *scene, Canvas *canvas, Rect row, HitId row_id, HitId like_id,
                           const CatalogItem *item, unsigned rank) {
    if (!item || row.w <= 0 || row.h <= 0) {
        return;
    }

    float hover = scene->hover[row_id];

    char number[16];
    snprintf(number, sizeof(number), "%u", rank);
    canvas->text(canvas->context, number, (Rect){row.x + 8, row.y, 28, row.h}, 14,
                 TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, color_mix(DARK_MUTED, DARK_TEXT, hover));

    Rect art = {row.x + 40, row.y + (row.h - 40) / 2, 40, 40};
    canvas_cover(canvas, item->artwork, art, 4, ICON_SONG);

    Rect like = scene->hits[like_id].rect;
    float right = row.x + row.w;
    float heart_x = like.w > 0 ? like.x : right - 96.0f;
    float details_x = row.x + 92.0f;
    float details_w = heart_x - 8.0f - details_x;

    if (details_w < 40.0f) {
        details_w = 40.0f;
    }

    float title_w = details_w * 0.46f;
    float album_x = details_x + title_w + 16.0f;
    float album_w = details_w - title_w - 16.0f;
    Color title_color = item->playable ? DARK_TEXT : DARK_DISABLED;

    canvas->text(canvas->context, item->title, (Rect){details_x, row.y + 4, title_w, 21}, 14,
                 TEXT_BOLD | TEXT_VCENTER, title_color);
    canvas->text(canvas->context, item->detail, (Rect){details_x, row.y + 25, title_w, 19}, 12, TEXT_VCENTER,
                 DARK_MUTED);

    if (album_w > 20.0f) {
        canvas->text(canvas->context, item->album_title, (Rect){album_x, row.y, album_w - 8, row.h}, 13,
                     TEXT_VCENTER, DARK_MUTED);
    }

    char duration[24] = {0};

    if (item->duration_known) {
        snprintf(duration, sizeof(duration), "%u:%02u", item->duration_ms / 60000,
                 item->duration_ms / 1000 % 60);
    }

    canvas->text(canvas->context, duration, (Rect){right - 64, row.y, 52, row.h}, 13,
                 TEXT_CENTER | TEXT_VCENTER, DARK_MUTED);
    scene_draw_song_heart(scene, canvas, like_id, (SongHeart){item->liked, item->like_unknown}, 18);
}

static unsigned top_count(const View *view, BrowseKind kind) {
    if (!view->profile_top.loaded) {
        return 0;
    }

    return kind == BROWSE_TOP_ARTISTS ? view->profile_top.artist_count : view->profile_top.track_count;
}

static unsigned display_count(const View *view, BrowseKind kind) {
    unsigned count = top_count(view, kind);

    if (count) {
        return count < PROFILE_TOP_LIMIT ? count : PROFILE_TOP_LIMIT;
    }

    return view->profile_top.loading && !view->profile_top.loaded ? 6 : 0;
}

static float header_y(const Scene *scene) {
    return scene->content.y - scene->main_scroll.offset;
}

static void top_draw_header(const Scene *scene, Canvas *canvas) {
    float x = scene->content.x + PROFILE_TOP_GUTTER;
    float width = scene->content.w - PROFILE_TOP_GUTTER * 2;
    float y = header_y(scene);
    const char *title =
        scene->section == BROWSE_TOP_ARTISTS ? "Top artists this month" : "Top tracks this month";

    scene_draw_text(canvas, title, (Rect){x, y + 22, width, 40}, 32, true, DARK_TEXT);
    scene_draw_text(canvas, "Only visible to you", (Rect){x, y + 64, width, 20}, 12, false, DARK_MUTED);
}

void profile_top_scene_layout(Scene *scene, const View *view) {
    Rect bounds = scene->content;
    float x = bounds.x + PROFILE_TOP_GUTTER;
    float width = bounds.w - PROFILE_TOP_GUTTER * 2;
    bool artists = scene->section == BROWSE_TOP_ARTISTS;
    unsigned count = top_count(view, scene->section);
    unsigned display = display_count(view, scene->section);

    if (artists) {
        unsigned columns = profile_grid_columns(width, PROFILE_TOP_GUTTER, 140.0f, 8);
        float cell = (width - (columns - 1) * PROFILE_TOP_GUTTER) / columns;
        float card_h = cell + PROFILE_TOP_ARTIST_TEXT_HEIGHT;
        float row_stride = card_h + PROFILE_TOP_GUTTER;
        unsigned rows = (display + columns - 1) / columns;
        float extent = PROFILE_TOP_HEADER + rows * row_stride + 48;

        scroll_layout(&scene->main_scroll, extent, bounds.h);
        scene->main_origin = PROFILE_TOP_HEADER;
        scene->main_row_height = row_stride;
        scene->main_columns = columns;
        float row_offset = scene->main_scroll.offset > PROFILE_TOP_HEADER
                               ? scene->main_scroll.offset - PROFILE_TOP_HEADER
                               : 0;
        unsigned first_row_index = (unsigned)(row_offset / row_stride);

        if (row_offset - first_row_index * row_stride >= card_h) {
            ++first_row_index;
        }

        scene->first_row = first_row_index * columns;

        if (scene->first_row > count) {
            scene->first_row = count;
        }

        for (unsigned slot = 0; slot < ROW_SLOTS && scene->first_row + slot < display; ++slot) {
            unsigned index = scene->first_row + slot;
            Rect cell_rect = {x + (index % columns) * (cell + PROFILE_TOP_GUTTER),
                              bounds.y + PROFILE_TOP_HEADER - scene->main_scroll.offset +
                                  (index / columns) * row_stride,
                              cell, card_h};

            if (cell_rect.y >= bounds.y + bounds.h) {
                break;
            }

            bool visible = cell_rect.y + cell_rect.h > bounds.y && cell_rect.y < bounds.y + bounds.h;
            scene_set_hit(scene, (HitId)(HIT_ROW_FIRST + slot), cell_rect,
                          visible && index < count && view->profile_top.loaded);
        }
    } else {
        float row_h = PROFILE_TOP_TRACK_ROW_HEIGHT;
        float extent = PROFILE_TOP_HEADER + display * row_h + 48;

        scroll_layout(&scene->main_scroll, extent, bounds.h);
        scene->main_origin = PROFILE_TOP_HEADER;
        scene->main_row_height = row_h;
        scene->main_columns = 1;
        float row_offset = scene->main_scroll.offset > PROFILE_TOP_HEADER
                               ? scene->main_scroll.offset - PROFILE_TOP_HEADER
                               : 0;
        scene->first_row = (unsigned)(row_offset / row_h);

        if (scene->first_row > count) {
            scene->first_row = count;
        }

        for (unsigned slot = 0; slot < ROW_SLOTS && scene->first_row + slot < display; ++slot) {
            unsigned index = scene->first_row + slot;
            Rect row = {x, bounds.y + PROFILE_TOP_HEADER - scene->main_scroll.offset + index * row_h, width,
                        row_h};

            if (row.y >= bounds.y + bounds.h) {
                break;
            }

            bool visible = row.y + row.h > bounds.y && row.y < bounds.y + bounds.h;
            scene_set_hit(scene, (HitId)(HIT_ROW_FIRST + slot), row,
                          visible && index < count && view->profile_top.loaded);
        }
    }

    app_viewport(scene->first_row);
}

void profile_top_scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    Rect bounds = scene->content;
    bool artists = scene->section == BROWSE_TOP_ARTISTS;
    unsigned count = top_count(view, scene->section);
    unsigned display = display_count(view, scene->section);
    float y = header_y(scene);

    top_draw_header(scene, canvas);

    if (!view->profile_top.loaded) {
        if (view->profile_top.loading) {
            // Skeletons below stand in for the first request.
        } else if (view->profile_top.error[0]) {
            scene_draw_text(canvas, view->profile_top.error,
                            (Rect){bounds.x + PROFILE_TOP_GUTTER, y + PROFILE_TOP_HEADER, bounds.w - 56, 32},
                            14, false, DARK_MUTED);
            return;
        } else {
            return;
        }
    }

    if (view->profile_top.loaded && !count) {
        const char *empty = artists ? "No top artists this month." : "No top tracks this month.";
        scene_draw_text(canvas, empty,
                        (Rect){bounds.x + PROFILE_TOP_GUTTER, y + PROFILE_TOP_HEADER, bounds.w - 56, 32}, 16,
                        true, DARK_TEXT);
        return;
    }

    for (unsigned slot = 0; slot < ROW_SLOTS; ++slot) {
        HitId id = (HitId)(HIT_ROW_FIRST + slot);
        Rect rect = scene->hits[id].rect;
        unsigned index = scene->first_row + slot;

        if (rect.w <= 0 || rect.y + rect.h <= bounds.y || rect.y >= bounds.y + bounds.h || index >= display) {
            continue;
        }

        const CatalogItem *item = artists ? app_profile_top_artist(index) : app_profile_top_track(index);

        if (item) {
            if (artists) {
                profile_top_artist_card(canvas, rect, item, scene->hover[id]);
            } else {
                profile_top_track_row(scene, canvas, rect, id, (HitId)(HIT_ROW_LIKE_FIRST + slot), item,
                                      index + 1);
            }

            continue;
        }

        if (!view->profile_top.loaded && view->profile_top.loading) {
            if (artists) {
                profile_skeleton_card(canvas, rect, true);
            } else {
                skeleton_row(canvas, rect, 40, 40, 92);
            }
        }
    }
}

void profile_top_scene_pin(const Scene *scene, const View *view) {
    (void)view;

    for (unsigned slot = 0; slot < ROW_SLOTS; ++slot) {
        Rect rect = scene->hits[HIT_ROW_FIRST + slot].rect;

        if (rect.w <= 0) {
            continue;
        }

        unsigned index = scene->first_row + slot;
        const CatalogItem *item = scene->section == BROWSE_TOP_ARTISTS ? app_profile_top_artist(index)
                                                                       : app_profile_top_track(index);

        if (item) {
            artwork_pin(item->artwork);
        }
    }
}
