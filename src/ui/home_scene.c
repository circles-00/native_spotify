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
    unsigned shelf_columns = (unsigned)((width + 16) / 146);

    if (shelf_columns < 2) {
        shelf_columns = 2;
    }

    if (shelf_columns > HOME_SHELF_COLUMNS) {
        shelf_columns = HOME_SHELF_COLUMNS;
    }

    // Align outer artwork edges with the shortcuts. The 8 px hover padding sits outside the artwork.
    float card = (width + 16) / shelf_columns;

    if (card > 212) {
        card = 212;
    }

    float headings[HOME_SHELF_COUNT];

    for (unsigned shelf = 0; shelf < HOME_SHELF_COUNT; ++shelf) {
        bool optional = shelf <= 4;
        bool has_items = scene_home_item(view, shelf * HOME_SHELF_COLUMNS) != NULL;

        if (optional && !has_items) {
            headings[shelf] = -10000.0f;
            continue;
        }

        headings[shelf] = shelf_y;
        shelf_y += has_items ? card + 103 : 60;
    }

    scene->home_extent = shelf_y;
    scroll_layout(&scene->main_scroll, scene->home_extent, scene->content.h);
    scene->home_scroll = scene->main_scroll.offset;
    float y = scene->content.y - scene->home_scroll;

    if (view->recent_permission_required) {
        place(scene, HIT_HOME_HISTORY, (Rect){x + width - 168, y + 14, 168, 28});
    }

    for (unsigned i = 0; i < count; ++i) {
        place(scene, (HitId)(HIT_HOME_QUICK_FIRST + i),
              (Rect){x + i % columns * (tile + 10), y + 60 + i / columns * 64, tile, 56});
    }

    const HitId headings_ids[HOME_SHELF_COUNT] = {
        HIT_NONE, HIT_NONE, HIT_NONE, HIT_NONE, HIT_NONE, HIT_NONE,
        scene_home_made_for_you(view) ? HIT_NONE : HIT_HOME_PLAYLISTS, HIT_HOME_ALBUMS};

    for (unsigned shelf = 0; shelf < HOME_SHELF_COUNT; ++shelf) {
        if (headings[shelf] < 0) {
            scene->home_headings[shelf] = -10000.0f;
            continue;
        }

        scene->home_headings[shelf] = y + headings[shelf];

        if (headings_ids[shelf] != HIT_NONE) {
            place(scene, headings_ids[shelf], (Rect){x + width - 72, y + headings[shelf], 72, 24});
        }

        for (unsigned i = 0; i < shelf_columns; ++i) {
            unsigned index = shelf * HOME_SHELF_COLUMNS + i;

            if (scene_home_item(view, index)) {
                place(scene, (HitId)(HIT_CARD_FIRST + index),
                      (Rect){x - 8 + i * card, y + headings[shelf] + 28, card, card + 46});
            }
        }
    }
}

void home_scene_draw(Scene *scene, const View *view, Canvas *canvas) {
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
        canvas->box(canvas->context, rect, 8, color_mix(DARK_TILE, DARK_HOVER, scene->hover[id]));
        canvas_cover(canvas, item ? item->artwork : NULL, (Rect){rect.x, rect.y, 56, 56}, 8,
                     item ? ICON_PLAYLIST : icons[i < 4 ? i : 2]);
        label(canvas, item ? item->title : shortcuts[i < 4 ? i : 2],
              (Rect){rect.x + 68, rect.y, rect.w - 80, rect.h}, 14, TEXT_BOLD, DARK_TEXT);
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

    for (unsigned shelf = 0; shelf < HOME_SHELF_COUNT; ++shelf) {
        float top = scene->home_headings[shelf];

        if (top <= -9000.0f) {
            continue;
        }

        label(canvas, titles[shelf], (Rect){x, top, width - 82, 24}, 20, TEXT_BOLD, DARK_TEXT);

        if (!scene_home_item(view, shelf * HOME_SHELF_COLUMNS)) {
            label(canvas, empty[shelf], (Rect){x, top + 24, width, 23}, 12, 0, DARK_MUTED);
        }
    }

    const HitId links[] = {HIT_HOME_PLAYLISTS, HIT_HOME_ALBUMS};

    for (unsigned i = 0; i < 2; ++i) {
        HitId id = links[i];

        if (scene->hits[id].enabled) {
            label(canvas, "Show all", scene->hits[id].rect, 12, TEXT_CENTER,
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
        canvas->box(canvas->context, rect, 10, color_mix(DARK_BODY, DARK_TILE, scene->hover[id]));
        float art = rect.w - 16;
        canvas_cover(canvas, item->artwork, (Rect){rect.x + 8, rect.y + 8, art, art}, 8, fallback);
        label(canvas, item->title, (Rect){rect.x + 8, rect.y + art + 16, art, 20}, 14, TEXT_BOLD, DARK_TEXT);
        label(canvas, item->detail, (Rect){rect.x + 8, rect.y + art + 37, art, 18}, 12, 0, DARK_MUTED);
    }
}
