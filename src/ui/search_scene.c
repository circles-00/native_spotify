#include "search_scene.h"
#include "dark_palette.h"
#include "skeleton.h"

#include <stdio.h>

static void label(Canvas *canvas, const char *value, Rect rect, float size, bool bold, Color color) {
    canvas->text(canvas->context, value, rect, size, bold ? TEXT_BOLD : 0, color);
}

const CatalogItem *search_scene_item(const Scene *scene, const View *view, HitId id) {
    if (id == HIT_SEARCH_TOP) {
        if (view->list.request.kind == BROWSE_SEARCH && view->list.request.filter == SEARCH_ALL &&
            view->search_top_loaded) {
            return &view->search_top;
        }

        const char *query = view->list.request.query[0] ? view->list.request.query : scene->query;
        const CatalogItem *tracks = view->list.first == 0 ? view->list.rows : NULL;
        unsigned track_count = 0;

        if (tracks) {
            track_count = view->list.rows_count < view->list.count ? view->list.rows_count : view->list.count;
        }

        const CatalogItem *top = browse_search_top(
            query, tracks, track_count, view->search_artists, view->search_artist_count, view->search_albums,
            view->search_album_count, view->search_playlists, view->search_playlist_count);
        return top ? top : list_row(&view->list, 0);
    }

    if (id >= HIT_SEARCH_ARTIST_FIRST && id <= HIT_SEARCH_ARTIST_LAST) {
        unsigned index = (unsigned)(id - HIT_SEARCH_ARTIST_FIRST);
        return index < view->search_artist_count ? &view->search_artists[index] : NULL;
    }

    if (id >= HIT_SEARCH_ALBUM_FIRST && id <= HIT_SEARCH_ALBUM_LAST) {
        unsigned index = (unsigned)(id - HIT_SEARCH_ALBUM_FIRST);
        return index < view->search_album_count ? &view->search_albums[index] : NULL;
    }

    if (id >= HIT_SEARCH_PLAYLIST_FIRST && id <= HIT_SEARCH_PLAYLIST_LAST) {
        unsigned index = (unsigned)(id - HIT_SEARCH_PLAYLIST_FIRST);
        return index < view->search_playlist_count ? &view->search_playlists[index] : NULL;
    }

    if (id >= HIT_ROW_FIRST && id <= HIT_ROW_LAST) {
        return list_row(&view->list, scene->first_row + (unsigned)(id - HIT_ROW_FIRST));
    }

    return NULL;
}

static const HitId shelf_ids[] = {HIT_SEARCH_ARTIST_FIRST, HIT_SEARCH_ALBUM_FIRST, HIT_SEARCH_PLAYLIST_FIRST};
static const char *const shelf_titles[] = {"Artists", "Albums", "Playlists"};

static bool has_results(const Scene *scene, const View *view) {
    return view->list.loading || view->list.count ||
           (scene->search_filter == SEARCH_ALL &&
            (view->search_artist_count || view->search_album_count || view->search_playlist_count));
}

void search_scene_layout(Scene *scene, const View *view) {
    float x = scene->content.x + 24;
    float width = scene->content.w - 48;

    float chip = (width - 32) / 5;

    if (chip > 80) {
        chip = 80;
    }

    for (unsigned i = 0; i < 5; ++i) {
        scene->hits[HIT_SEARCH_ALL + i] = (Hit){{x + i * (chip + 8), scene->content.y + 16, chip, 32}, true};
    }

    if (scene->search_filter == SEARCH_ALL) {
        scene->first_row = 0;
        unsigned columns = scene_columns(scene->content.w);
        float card = (width - (columns - 1) * 16) / columns;
        bool loading = view->list.loading && !view->list.loaded;
        unsigned counts[] = {view->search_artist_count, view->search_album_count,
                             view->search_playlist_count};
        float extent = has_results(scene, view) ? 388 : 0;

        for (unsigned shelf = 0; shelf < 3; ++shelf) {
            if (loading || counts[shelf]) {
                extent += card + 144;
            }
        }

        scroll_layout(&scene->main_scroll, extent, scene->content.h);
        scene->search_scroll = scene->main_scroll.offset;

        if (!extent) {
            return;
        }

        float y = scene->content.y + 84 - scene->search_scroll;
        float left = loading || view->list.count ? width * .4f : width;
        scene->hits[HIT_SEARCH_TOP] = (Hit){{x, y + 42, left, 232}, view->list.loaded};

        for (unsigned i = 0; i < 4 && (loading || i < view->list.count); ++i) {
            scene->hits[HIT_ROW_FIRST + i] =
                (Hit){{x + left + 24, y + 42 + i * 58, width - left - 24, 58}, i < view->list.count};
        }

        float top = y + 350;

        for (unsigned shelf = 0; shelf < 3; ++shelf) {
            if (!loading && !counts[shelf]) {
                continue;
            }

            for (unsigned i = 0; i < columns && (loading || i < counts[shelf]); ++i) {
                scene->hits[shelf_ids[shelf] + i] =
                    (Hit){{x + i * (card + 16), top, card, card + 72}, i < counts[shelf]};
            }

            top += card + 144;
        }

        return;
    }

    bool grid = scene->search_filter == SEARCH_ARTISTS || scene->search_filter == SEARCH_ALBUMS ||
                scene->search_filter == SEARCH_PLAYLISTS;
    unsigned columns = grid ? scene_columns(scene->content.w) : 1;
    float card = (width - (columns - 1) * 16) / columns;
    float row_height = grid ? card + 88 : 58;
    unsigned display_count = skeleton_count(&view->list, grid ? columns : 5);
    unsigned rows = (display_count + columns - 1) / columns;
    scroll_layout(&scene->main_scroll, 84 + rows * row_height + 24, scene->content.h);
    scene->main_origin = 20;
    scene->main_row_height = row_height;
    scene->main_columns = columns;
    unsigned visible = scene->content.h > 84
                           ? (unsigned)((scene->content.h - 84 + (grid ? 16 : 0)) / row_height) * columns
                           : 0;

    if (visible > ROW_SLOTS) {
        visible = ROW_SLOTS;
    }

    float row_offset = scene->main_scroll.offset > 20 ? scene->main_scroll.offset - 20 : 0;
    scene->first_row = (unsigned)(row_offset / row_height) * columns;

    if (scene->first_row > view->list.count) {
        scene->first_row = view->list.count;
    }

    if (view->list.selected != scene->last_selected && view->list.selected >= 0 && visible) {
        unsigned selected = (unsigned)view->list.selected;

        if (selected < scene->first_row) {
            scene->first_row = selected / columns * columns;
            scroll_to(&scene->main_scroll, 20 + (float)(scene->first_row / columns) * row_height, 0, false);
        }

        if (selected >= scene->first_row + visible) {
            scene->first_row = (selected / columns - visible / columns + 1) * columns;
            scroll_to(&scene->main_scroll, 20 + (float)(scene->first_row / columns) * row_height, 0, false);
        }
    }

    scene->last_selected = view->list.selected;
    scene->search_scroll = scene->main_scroll.offset;
    float y = scene->content.y + 84 - scene->main_scroll.offset;
    unsigned shown = 0;

    for (unsigned slot = 0; slot < ROW_SLOTS && scene->first_row + slot < display_count; ++slot) {
        unsigned index = scene->first_row + slot;
        Rect rect = {x + (index % columns) * (card + 16), y + (index / columns) * row_height, card,
                     grid ? card + 72 : 58};

        if (rect.y >= scene->content.y + scene->content.h) {
            break;
        }

        scene->hits[HIT_ROW_FIRST + slot] =
            (Hit){rect, index < view->list.count && rect.y + rect.h > scene->content.y + 64};
        shown = slot + 1;
    }

    if (view->list.more && !view->list.loading && scene->first_row + shown + ROW_SLOTS >= view->list.count) {
        app_load_more();
    }
}

static void cover(Canvas *canvas, const CatalogItem *item, Rect rect, float non_artist_radius) {
    float radius = item->kind == ITEM_ARTIST ? rect.w / 2 : non_artist_radius;
    Icon fallback = item->kind == ITEM_ARTIST     ? ICON_USER
                    : item->kind == ITEM_PLAYLIST ? ICON_PLAYLIST
                    : item->kind == ITEM_TRACK    ? ICON_SONG
                                                  : ICON_ALBUM;
    canvas_cover(canvas, item->artwork, rect, radius, fallback);
}

static void result(Scene *scene, Canvas *canvas, HitId id, const CatalogItem *item, bool top, bool song,
                   bool loading) {
    Rect rect = scene->hits[id].rect;

    if (rect.w <= 0 || rect.y + rect.h < scene->content.y + 64 ||
        rect.y >= scene->content.y + scene->content.h) {
        return;
    }

    if (!item) {
        if (loading && song) {
            skeleton_row(canvas, rect, 8, 44, 64);
        } else if (loading && top) {
            canvas->box(canvas->context, rect, 8, DARK_TILE);
            skeleton_block(canvas, scene_song_art(scene, id), 6);
            skeleton_block(canvas, (Rect){rect.x + 20, rect.y + 136, (rect.w - 40) * .75f, 24}, 6);
            skeleton_block(canvas, (Rect){rect.x + 20, rect.y + 184, (rect.w - 40) * .55f, 12}, 4);
        } else if (loading) {
            skeleton_card(canvas, rect,
                          scene->search_filter == SEARCH_ARTISTS ||
                              (id >= HIT_SEARCH_ARTIST_FIRST && id <= HIT_SEARCH_ARTIST_LAST));
        }

        return;
    }

    float hover = scene->hover[id];

    if (!song || hover > .01f) {
        canvas->box(canvas->context, rect, song ? 6 : 8,
                    color_mix(song ? DARK_BODY : DARK_TILE, DARK_HOVER, hover));
    }

    if (song) {
        Rect art = scene_song_art(scene, id);
        cover(canvas, item, art, 4);
        canvas_song_play(canvas, art, 4, hover, item_can_play(item));
        label(canvas, item->title, (Rect){rect.x + 64, rect.y + 7, rect.w - 124, 22}, 14, false, DARK_TEXT);

        float sub_x = rect.x + 64;
        float sub_w = rect.w - 124;

        if (item->explicit_content) {
            canvas->box(canvas->context, (Rect){sub_x, rect.y + 33, 13, 13}, 2, DARK_MUTED);
            canvas->text(canvas->context, "E", (Rect){sub_x, rect.y + 33, 13, 13}, 9,
                         TEXT_CENTER | TEXT_VCENTER | TEXT_BOLD, DARK_BODY);
            sub_x += 19;
            sub_w -= 19;
        }

        label(canvas, item->detail, (Rect){sub_x, rect.y + 30, sub_w, 20}, 12, false,
              color_mix(DARK_MUTED, DARK_TEXT, hover * .45f));

        if (item->lyrics_match) {
            const char *badge = "Lyrics match";
            float used = canvas->measure ? canvas->measure(canvas->context, item->detail, 12)
                                         : strlen(item->detail) * 12.0f * .54f;
            float text = canvas->measure ? canvas->measure(canvas->context, badge, 10)
                                         : strlen(badge) * 10.0f * .54f;
            // The 12px detail line sits at the top of its 20px box; center the pill on its glyphs.
            Rect pill = {sub_x + used + 7, rect.y + 30, text + 10, 14};

            if (pill.x + pill.w < rect.x + rect.w - 56) {
                canvas->box(canvas->context, pill, 3, DARK_ACCENT_TINT);
                canvas->text(canvas->context, badge, pill, 10, TEXT_CENTER | TEXT_VCENTER, DARK_ACCENT);
            }
        }

        char duration[24];
        snprintf(duration, sizeof(duration), "%u:%02u", item->duration_ms / 60000,
                 item->duration_ms / 1000 % 60);
        label(canvas, duration, (Rect){rect.x + rect.w - 48, rect.y + 18, 44, 24}, 12, false, DARK_MUTED);
        return;
    }

    Rect art = top ? scene_song_art(scene, id) : (Rect){rect.x + 12, rect.y + 12, rect.w - 24, rect.w - 24};
    cover(canvas, item, art, 6);

    if (top) {
        if (hover > .05f && item_can_play(item)) {
            float side = 40.0f;
            Rect button = {rect.x + rect.w - side - 16, rect.y + rect.h - side - 16, side, side};
            float glyph = side * .42f;
            canvas->box(canvas->context, button, side / 2, DARK_ACCENT);
            canvas_icon(canvas, ICON_PLAY,
                        (Rect){button.x + (side - glyph) / 2, button.y + (side - glyph) / 2, glyph, glyph},
                        DARK_BODY);
        }
    } else {
        canvas_song_play(canvas, art, 6, hover, item_can_play(item));
    }
    label(canvas, item->title,
          (Rect){rect.x + (top ? 20 : 12), art.y + art.h + (top ? 20 : 10), rect.w - (top ? 40 : 24),
                 top ? 44 : 22},
          top ? 28 : 14, true, DARK_TEXT);

    char subtitle[320];

    if (item->kind == ITEM_ARTIST) {
        snprintf(subtitle, sizeof(subtitle), "Artist");
    } else if (item->kind == ITEM_PLAYLIST) {
        snprintf(subtitle, sizeof(subtitle), "Playlist%s%s", item->detail[0] ? " · " : "", item->detail);
    } else if (top && item->kind == ITEM_ALBUM) {
        snprintf(subtitle, sizeof(subtitle), "Album%s%s", item->detail[0] ? " · " : "", item->detail);
    } else if (top && item->kind == ITEM_TRACK) {
        snprintf(subtitle, sizeof(subtitle), "Song%s%s", item->detail[0] ? " · " : "", item->detail);
    } else if (item->kind == ITEM_ALBUM) {
        snprintf(subtitle, sizeof(subtitle), "%s", item->detail[0] ? item->detail : "Album");
    } else {
        snprintf(subtitle, sizeof(subtitle), "%s", item->detail);
    }

    float sub_w = (top && item->kind == ITEM_TRACK) ? rect.w - 94 : rect.w - (top ? 40 : 24);
    label(canvas, subtitle,
          (Rect){rect.x + (top ? 20 : 12), art.y + art.h + (top ? 72 : 34), sub_w, top ? 22 : 36}, 12, false,
          DARK_MUTED);
}

void search_scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    float x = scene->content.x + 24;
    float y = scene->content.y + 84 - scene->search_scroll;
    float width = scene->content.w - 48;

    canvas->clip(canvas->context,
                 (Rect){scene->content.x, scene->content.y + 64, scene->content.w, scene->content.h - 64}, 0);

    if (!has_results(scene, view)) {
        label(canvas, "No results found", (Rect){x, y, width, 36}, 22, true, DARK_TEXT);
        label(canvas, "Try a different name or spelling.", (Rect){x, y + 40, width, 24}, 14, false,
              DARK_MUTED);
    } else if (scene->search_filter == SEARCH_ALL) {
        bool loading = view->list.loading && !view->list.loaded;
        label(canvas, "Top result", (Rect){x, y, scene->hits[HIT_SEARCH_TOP].rect.w, 34}, 22, true,
              DARK_TEXT);

        if (loading || view->list.count) {
            label(canvas, "Songs", (Rect){x + width * .4f + 24, y, width * .6f - 24, 34}, 22, true,
                  DARK_TEXT);
        }

        result(scene, canvas, HIT_SEARCH_TOP, search_scene_item(scene, view, HIT_SEARCH_TOP), true, false,
               loading);
        unsigned columns = scene_columns(scene->content.w);

        for (unsigned shelf = 0; shelf < 3; ++shelf) {
            Rect first = scene->hits[shelf_ids[shelf]].rect;

            if (first.w <= 0) {
                continue;
            }

            label(canvas, shelf_titles[shelf], (Rect){x, first.y - 46, width, 34}, 22, true, DARK_TEXT);

            for (unsigned i = 0; i < columns; ++i) {
                HitId id = (HitId)(shelf_ids[shelf] + i);
                result(scene, canvas, id, search_scene_item(scene, view, id), false, false, loading);
            }
        }
    }

    for (unsigned slot = 0; slot < ROW_SLOTS; ++slot) {
        HitId id = (HitId)(HIT_ROW_FIRST + slot);
        result(scene, canvas, id, search_scene_item(scene, view, id), false,
               scene->search_filter == SEARCH_ALL || scene->search_filter == SEARCH_SONGS,
               view->list.loading && scene->first_row + slot >= view->list.count);
    }

    canvas->unclip(canvas->context);
    canvas->box(canvas->context, (Rect){scene->content.x, scene->content.y, scene->content.w, 64}, 0,
                DARK_BODY);
    static const char *filters[] = {"All", "Songs", "Artists", "Albums", "Playlists"};

    for (unsigned i = 0; i < 5; ++i) {
        HitId id = (HitId)(HIT_SEARCH_ALL + i);
        Rect rect = scene->hits[id].rect;
        bool active = scene->search_filter == (SearchFilter)i;
        canvas->box(canvas->context, rect, 16,
                    active ? DARK_TEXT : color_mix(DARK_TILE, DARK_HOVER, scene->hover[id]));
        canvas->text(canvas->context, filters[i], rect, 13, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                     active ? 0 : DARK_TEXT);
    }
}
