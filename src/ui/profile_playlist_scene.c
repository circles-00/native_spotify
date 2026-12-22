#include "profile_playlist_scene.h"

#include "artwork_cache.h"
#include "dark_palette.h"
#include "profile_skeleton.h"
#include "profile_top_scene.h"
#include "scene_draw_internal.h"
#include "scene_layout_internal.h"

#include <stdio.h>
#include <string.h>

#define PROFILE_GUTTER 28.0f

static const char *playlist_byline(const CatalogItem *item, char *out, size_t capacity) {
    if (!item->detail[0]) {
        snprintf(out, capacity, "Public playlist");
    } else if (!strncmp(item->detail, "By ", 3)) {
        snprintf(out, capacity, "%s", item->detail);
    } else {
        snprintf(out, capacity, "By %s", item->detail);
    }

    return out;
}

void profile_playlist_card_draw(const Scene *scene, Canvas *canvas, HitId id, const CatalogItem *item,
                                Rect card) {
    float hover = scene->hover[id];

    Rect cover = {card.x, card.y, card.w, card.w};
    canvas_cover(canvas, item->artwork, cover, 8, ICON_PLAYLIST);
    Rect title = {card.x, cover.y + cover.h + 8.0f, card.w, 42.0f};
    canvas->text(canvas->context, item->title, title, 16, TEXT_BOLD, DARK_TEXT);
    char byline[260];
    playlist_byline(item, byline, sizeof(byline));
    canvas->text(canvas->context, byline, (Rect){card.x, title.y + title.h + 2.0f, card.w, 18.0f}, 14,
                 TEXT_VCENTER, color_mix(DARK_MUTED, DARK_TEXT, hover));
}

void profile_public_playlists_layout(Scene *scene, const View *view) {
    Rect bounds = scene->content;
    float x = bounds.x + PROFILE_GUTTER;
    float width = bounds.w - PROFILE_GUTTER * 2;
    float grid_top = 96.0f;
    unsigned columns = profile_grid_columns(width, PROFILE_GUTTER, 170.0f, 6);
    float cell = (width - (columns - 1) * PROFILE_GUTTER) / columns;
    float card_h = cell + PROFILE_PLAYLIST_TEXT_HEIGHT;
    float row_stride = card_h + PROFILE_GUTTER;
    unsigned count = view->list.count;
    unsigned display = count + (view->list.loading && (!view->list.loaded || view->list.more) ? columns : 0);
    unsigned rows = (display + columns - 1) / columns;
    float extent = grid_top + (rows ? rows * card_h + (rows - 1) * PROFILE_GUTTER : 0) + 40.0f;

    scroll_layout(&scene->main_scroll, extent, bounds.h);
    scene->main_origin = grid_top;
    scene->main_row_height = row_stride;
    scene->main_columns = columns;
    scene->sticky_offset = 0.0f;
    float row_offset = scene->main_scroll.offset > grid_top ? scene->main_scroll.offset - grid_top : 0.0f;
    unsigned first_row_index = (unsigned)(row_offset / row_stride);

    if (row_offset - first_row_index * row_stride >= card_h) {
        ++first_row_index;
    }

    scene->first_row = first_row_index * columns;

    if (scene->first_row > count) {
        scene->first_row = count;
    }

    unsigned shown = 0;

    for (unsigned slot = 0; slot < ROW_SLOTS && scene->first_row + slot < display; ++slot) {
        unsigned index = scene->first_row + slot;
        Rect rect = {x + (index % columns) * (cell + PROFILE_GUTTER),
                     bounds.y + grid_top - scene->main_scroll.offset + (index / columns) * row_stride, cell,
                     card_h};

        if (rect.y >= bounds.y + bounds.h) {
            break;
        }

        bool visible = rect.y + rect.h > bounds.y && rect.y < bounds.y + bounds.h;
        scene_set_hit(scene, (HitId)(HIT_ROW_FIRST + slot), rect,
                      visible && index < count && view->list.loaded);
        shown = slot + 1;
    }

    if (view->list.more && !view->list.loading && scene->first_row + shown + ROW_SLOTS >= count) {
        app_load_more();
    }

    app_viewport(scene->first_row);
}

void profile_public_playlists_draw(Scene *scene, const View *view, Canvas *canvas) {
    Rect bounds = scene->content;
    float x = bounds.x + PROFILE_GUTTER;
    float width = bounds.w - PROFILE_GUTTER * 2.0f;
    float y = bounds.y - scene->main_scroll.offset;
    scene_draw_text(canvas, "Public Playlists", (Rect){x, y + 24.0f, width, 42.0f}, 32, true, DARK_TEXT);

    if (view->list.loaded && !view->list.count && !view->list.more) {
        scene_draw_text(canvas, "No public playlists.", (Rect){x, y + 112.0f, width, 32.0f}, 16, true,
                        DARK_MUTED);
        return;
    }

    for (unsigned slot = 0; slot < ROW_SLOTS; ++slot) {
        HitId id = (HitId)(HIT_ROW_FIRST + slot);
        Rect card = scene->hits[id].rect;

        if (card.w <= 0 || card.y + card.h <= bounds.y || card.y >= bounds.y + bounds.h) {
            continue;
        }

        unsigned index = scene->first_row + slot;
        const CatalogItem *item = list_row(&view->list, index);

        if (item) {
            profile_playlist_card_draw(scene, canvas, id, item, card);
        } else if (view->list.loading && index >= view->list.count) {
            profile_skeleton_card(canvas, card, false);
        }
    }
}

void profile_public_playlists_pin(const Scene *scene, const View *view) {
    for (unsigned slot = 0; slot < ROW_SLOTS; ++slot) {
        if (scene->hits[HIT_ROW_FIRST + slot].rect.w <= 0) {
            continue;
        }

        const CatalogItem *item = list_row(&view->list, scene->first_row + slot);

        if (item) {
            artwork_pin(item->artwork);
        }
    }
}
