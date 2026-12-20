#include "home_scene.h"
#include "dark_palette.h"

#include <time.h>

static void label(Canvas *canvas, const char *value, Rect rect, float size, unsigned style, Color color) {
    canvas->text(canvas->context, value, rect, size, style | TEXT_VCENTER, color);
}

static void place(Scene *scene, HitId id, Rect rect) {
    scene->hits[id] =
        (Hit){rect, rect.y + rect.h > scene->content.y && rect.y < scene->content.y + scene->content.h};
}

void category_view_layout(Scene *scene, float center_y) {
    float x = scene->content.x + scene->content.w - 100;
    place(scene, HIT_CATEGORY_GRID, (Rect){x, center_y - 18, 38, 36});
    place(scene, HIT_CATEGORY_LIST, (Rect){x + 38, center_y - 18, 38, 36});
}

static void category_icon(Canvas *canvas, Rect rect, bool list, Color color) {
    float x = rect.x + (rect.w - 14) / 2;
    float y = rect.y + (rect.h - 14) / 2;

    if (list) {
        for (unsigned row = 0; row < 3; ++row) {
            float top = y + 1 + row * 5;
            canvas->box(canvas->context, (Rect){x, top, 2, 2}, 1, color);
            canvas->box(canvas->context, (Rect){x + 4, top, 10, 2}, 1, color);
        }

        return;
    }

    for (unsigned i = 0; i < 4; ++i) {
        canvas->box(canvas->context, (Rect){x + i % 2 * 8, y + i / 2 * 8, 6, 6}, 1, color);
    }
}

void category_view_draw(const Scene *scene, Canvas *canvas) {
    if (!scene->hits[HIT_CATEGORY_GRID].enabled) {
        return;
    }

    Rect grid = scene->hits[HIT_CATEGORY_GRID].rect;
    canvas->box(canvas->context, (Rect){grid.x + 3, grid.y + 3, 70, 30}, 15, DARK_TILE);

    for (HitId id = HIT_CATEGORY_GRID; id <= HIT_CATEGORY_LIST; ++id) {
        Rect rect = scene->hits[id].rect;
        bool list = id == HIT_CATEGORY_LIST;
        bool active = list == scene->category_list;

        if (active) {
            canvas->box(canvas->context, (Rect){rect.x + 5, rect.y + 5, 28, 26}, 13, DARK_SELECTED);
        }

        Color color = active ? DARK_TEXT : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[id]);
        category_icon(canvas, rect, list, color);
    }
}

void category_row_draw(Canvas *canvas, Rect rect, const CatalogItem *item, Icon fallback, float hover) {
    canvas->box(canvas->context, rect, 8, color_mix(DARK_BODY, DARK_TILE, hover));
    canvas_cover(canvas, item->artwork, (Rect){rect.x + 8, rect.y + 8, 48, 48}, 6, fallback);
    label(canvas, item->title, (Rect){rect.x + 68, rect.y + 10, rect.w - 80, 22}, 14, TEXT_BOLD, DARK_TEXT);
    label(canvas, item->detail, (Rect){rect.x + 68, rect.y + 33, rect.w - 80, 20}, 12, 0, DARK_MUTED);
}

static bool shelf_loading(const View *view, unsigned shelf) {
    if (shelf == 5) {
        return !view->recent_loaded && !view->recent_permission_required;
    }

    if (shelf == 6) {
        return !view->library_loaded[2];
    }

    if (shelf == 7) {
        return !view->library_loaded[1];
    }

    return false;
}

static unsigned home_shelf_columns(float width) {
    unsigned shelf_columns = (unsigned)((width + 16) / 146);

    if (shelf_columns < 2) {
        shelf_columns = 2;
    }

    if (shelf_columns > HOME_PREVIEW_COLUMNS) {
        shelf_columns = HOME_PREVIEW_COLUMNS;
    }

    return shelf_columns;
}

static float home_card_width(float width, unsigned shelf_columns) {
    float card = (width + 16) / shelf_columns;
    return card > 212 ? 212 : card;
}

static unsigned quick_count(const View *view) {
    unsigned playlists = view->library[2].count;

    if (!playlists) {
        return 4;
    }

    return playlists < 7 ? playlists + 1 : 8;
}

void home_scene_layout(Scene *scene, const View *view) {
    float x = scene->content.x + 24;
    float width = scene->content.w - 48;
    unsigned columns = width >= 1120 ? 4 : 2;
    unsigned count = quick_count(view);
    float tile = (width - (columns - 1) * 10) / columns;
    float shelf_y = 60 + ((count + columns - 1) / columns) * 64 + 18;
    unsigned shelf_columns = home_shelf_columns(width);

    float card = home_card_width(width, shelf_columns);

    float headings[HOME_SHELF_COUNT];
    unsigned counts[HOME_SHELF_COUNT] = {0};

    for (unsigned shelf = 0; shelf < HOME_SHELF_COUNT; ++shelf) {
        bool optional = shelf <= 4;
        unsigned first = shelf * HOME_SHELF_COLUMNS;

        while (counts[shelf] < HOME_SHELF_COLUMNS && scene_home_item(view, first + counts[shelf])) {
            ++counts[shelf];
        }

        if (scene->home_page) {
            if (scene->home_page == shelf + 1) {
                headings[shelf] = 16;
                unsigned rows = (counts[shelf] + shelf_columns - 1) / shelf_columns;
                shelf_y = 80 + (scene->category_list ? counts[shelf] * 64 : rows * (card + 54));
            } else {
                headings[shelf] = -10000.0f;
            }

            continue;
        }

        bool has_items = counts[shelf] > 0;
        bool loading = !has_items && shelf_loading(view, shelf);

        if (optional && !has_items) {
            headings[shelf] = -10000.0f;
            continue;
        }

        headings[shelf] = shelf_y;
        shelf_y += (has_items || loading) ? card + 103 : 60;
    }

    scene->home_extent = shelf_y;
    scroll_layout(&scene->main_scroll, scene->home_extent, scene->content.h);
    scene->home_scroll = scene->main_scroll.offset;
    float y = scene->content.y - scene->home_scroll;

    if (scene->home_page) {
        category_view_layout(scene, y + 35);
    }

    if (!scene->home_page && view->recent_permission_required) {
        place(scene, HIT_HOME_HISTORY, (Rect){x + width - 168, y + 14, 168, 28});
    }

    for (unsigned i = 0; !scene->home_page && i < count; ++i) {
        place(scene, (HitId)(HIT_HOME_QUICK_FIRST + i),
              (Rect){x + i % columns * (tile + 10), y + 60 + i / columns * 64, tile, 56});
    }

    for (unsigned shelf = 0; shelf < HOME_SHELF_COUNT; ++shelf) {
        if (headings[shelf] < 0) {
            scene->home_headings[shelf] = -10000.0f;
            continue;
        }

        scene->home_headings[shelf] = y + headings[shelf];

        if (!scene->home_page && counts[shelf] > HOME_SEE_ALL_THRESHOLD) {
            place(scene, (HitId)(HIT_HOME_ALL_FIRST + shelf),
                  (Rect){x + width - 72, y + headings[shelf], 72, 24});
        }

        bool category = scene->home_page != 0;

        for (unsigned i = 0; i < counts[shelf] && (category || i < shelf_columns); ++i) {
            unsigned index = shelf * HOME_SHELF_COLUMNS + i;
            float top = y + headings[shelf] + (category ? 44 : 28);
            Rect rect = {x - 8 + (i % shelf_columns) * card, top + (i / shelf_columns) * (card + 54), card,
                         card + 46};

            if (category && scene->category_list) {
                rect = (Rect){x - 8, top + i * 64, width + 16, 64};
            }

            place(scene, (HitId)(HIT_CARD_FIRST + index), rect);
        }
    }
}

static void draw_shortcuts(Scene *scene, const View *view, Canvas *canvas) {
    Rect bounds = scene->content;
    float x = bounds.x + 24;
    float width = bounds.w - 48;
    float y = bounds.y - scene->home_scroll;
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    int hour = local ? local->tm_hour : 12;
    const char *greeting = hour < 12 ? "Good morning" : hour < 18 ? "Good afternoon" : "Good evening";
    label(canvas, greeting, (Rect){x, y + 6, width - (view->recent_permission_required ? 176 : 0), 38}, 27,
          TEXT_BOLD, DARK_TEXT);

    if (scene->hits[HIT_HOME_HISTORY].enabled) {
        Rect rect = scene->hits[HIT_HOME_HISTORY].rect;
        canvas->box(canvas->context, rect, 14,
                    color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_HOME_HISTORY]));
        label(canvas, "Enable recently played", rect, 12, TEXT_CENTER, DARK_TEXT);
    }

    static const char *shortcuts[] = {"Liked Songs", "Albums", "Playlists", "Search"};
    static const Icon icons[] = {ICON_HEART, ICON_ALBUM, ICON_PLAYLIST, ICON_SEARCH};

    for (unsigned i = 0; i < quick_count(view); ++i) {
        HitId id = (HitId)(HIT_HOME_QUICK_FIRST + i);

        if (!scene->hits[id].enabled) {
            continue;
        }

        Rect rect = scene->hits[id].rect;
        const CatalogItem *item = scene_home_quick_item(view, i);

        if (i > 0 && !item && !view->library_loaded[2]) {
            canvas->box(canvas->context, rect, 8, DARK_TILE);
            canvas->box(canvas->context, (Rect){rect.x, rect.y, 56, 56}, 8, DARK_HOVER);
            canvas->box(canvas->context, (Rect){rect.x + 68, rect.y + 21, (rect.w - 86) * 0.62f, 13}, 6,
                        DARK_HOVER);
            continue;
        }

        canvas->box(canvas->context, rect, 8, color_mix(DARK_TILE, DARK_HOVER, scene->hover[id]));
        canvas_cover(canvas, item ? item->artwork : NULL, (Rect){rect.x, rect.y, 56, 56}, 8,
                     item ? ICON_PLAYLIST : icons[i < 4 ? i : 2]);
        label(canvas, item ? item->title : shortcuts[i < 4 ? i : 2],
              (Rect){rect.x + 68, rect.y, rect.w - 80, rect.h}, 14, TEXT_BOLD, DARK_TEXT);
    }
}

void home_scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    Rect bounds = scene->content;
    float x = bounds.x + 24;
    float width = bounds.w - 48;

    if (!scene->home_page) {
        draw_shortcuts(scene, view, canvas);
    }

    const char *titles[HOME_SHELF_COUNT] = {"Mixtapes",
                                            "Daily mixes",
                                            "Discover",
                                            "Recommended for you",
                                            "Suggested playlists",
                                            "Recently played",
                                            scene_home_made_for_you(view) ? "Made for you" : "Your playlists",
                                            "Saved albums"};
    static const char *empty[HOME_SHELF_COUNT] = {"",
                                                  "",
                                                  "",
                                                  "",
                                                  "",
                                                  "Play a song to see it here.",
                                                  "Your playlists will appear here.",
                                                  "Save albums to find them here."};

    unsigned shelf_columns = home_shelf_columns(width);
    float card = home_card_width(width, shelf_columns);

    for (unsigned shelf = 0; shelf < HOME_SHELF_COUNT; ++shelf) {
        float top = scene->home_headings[shelf];

        if (top <= -9000.0f) {
            continue;
        }

        if (scene->home_page) {
            label(canvas, titles[shelf], (Rect){x, top, width - 104, 38}, 27, TEXT_BOLD, DARK_TEXT);
            category_view_draw(scene, canvas);
            continue;
        }

        label(canvas, titles[shelf], (Rect){x, top, width - 82, 24}, 20, TEXT_BOLD, DARK_TEXT);

        if (!scene_home_item(view, shelf * HOME_SHELF_COLUMNS)) {
            if (shelf_loading(view, shelf)) {
                float art = card - 16;

                for (unsigned i = 0; i < shelf_columns; ++i) {
                    Rect rect = {x - 8 + i * card, top + 28, card, card + 46};

                    if (rect.y + rect.h <= bounds.y || rect.y >= bounds.y + bounds.h) {
                        continue;
                    }

                    canvas->box(canvas->context, (Rect){rect.x + 8, rect.y + 8, art, art}, 8, DARK_TILE);
                    canvas->box(canvas->context, (Rect){rect.x + 8, rect.y + art + 18, art * 0.72f, 12}, 6,
                                DARK_TILE);
                    canvas->box(canvas->context, (Rect){rect.x + 8, rect.y + art + 36, art * 0.48f, 10}, 5,
                                DARK_HOVER);
                }
            } else {
                label(canvas, empty[shelf], (Rect){x, top + 24, width, 23}, 12, 0, DARK_MUTED);
            }
        }
    }

    for (unsigned shelf = 0; shelf < HOME_SHELF_COUNT; ++shelf) {
        HitId id = (HitId)(HIT_HOME_ALL_FIRST + shelf);

        if (scene->hits[id].enabled) {
            label(canvas, "See all", scene->hits[id].rect, 12, TEXT_CENTER,
                  color_mix(DARK_MUTED, DARK_TEXT, scene->hover[id]));
        }
    }

    for (unsigned i = 0; i < HOME_SHELF_COUNT * HOME_SHELF_COLUMNS; ++i) {
        HitId id = (HitId)(HIT_CARD_FIRST + i);
        const CatalogItem *item = scene_home_item(view, i);

        if (!item || !scene->hits[id].enabled) {
            continue;
        }

        Icon fallback = item->kind == ITEM_TRACK   ? ICON_SONG
                        : item->kind == ITEM_ALBUM ? ICON_ALBUM
                                                   : ICON_PLAYLIST;
        Rect rect = scene->hits[id].rect;

        if (scene->home_page && scene->category_list) {
            category_row_draw(canvas, rect, item, fallback, scene->hover[id]);
            continue;
        }

        canvas->box(canvas->context, rect, 10, color_mix(DARK_BODY, DARK_TILE, scene->hover[id]));
        float art = rect.w - 16;
        canvas_cover(canvas, item->artwork, (Rect){rect.x + 8, rect.y + 8, art, art}, 8, fallback);
        label(canvas, item->title, (Rect){rect.x + 8, rect.y + art + 16, art, 20}, 14, TEXT_BOLD, DARK_TEXT);
        label(canvas, item->detail, (Rect){rect.x + 8, rect.y + art + 37, art, 18}, 12, 0, DARK_MUTED);
    }
}
