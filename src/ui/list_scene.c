#include "scene_draw_internal.h"
#include "home_scene.h"
#include "dark_palette.h"
#include "scene_internal.h"
#include "artwork_cache.h"
#include "collection_scene.h"
#include "skeleton.h"
#include <stdio.h>
#include <string.h>

static void card(const Scene *scene, Canvas *canvas, HitId id, const char *title, const char *subtitle,
                 Icon fallback, const char *url) {
    Rect rect = scene->hits[id].rect;

    if (rect.w <= 0 || rect.y + rect.h <= scene->content.y || rect.y >= scene->content.y + scene->content.h) {
        return;
    }

    float hover = scene->hover[id];
    canvas->box(canvas->context, rect, 8, color_mix(DARK_TILE, DARK_HOVER, hover));

    Rect cover = {rect.x + 12, rect.y + 12, rect.w - 24, rect.w - 24};
    canvas_cover(canvas, url, cover, fallback == ICON_USER ? cover.w / 2 : 6, fallback);
    scene_draw_text(canvas, title, (Rect){rect.x + 12, cover.y + cover.h + 10, rect.w - 24, 22}, 14, true,
                    DARK_TEXT);
    scene_draw_text(canvas, subtitle, (Rect){rect.x + 12, cover.y + cover.h + 34, rect.w - 24, 36}, 12, false,
                    DARK_MUTED);
}

static void sort_arrow(Canvas *canvas, float x, float cy, bool descending, Color color) {
    Point up[] = {{x, cy + 2.5f}, {x + 7, cy + 2.5f}, {x + 3.5f, cy - 2.5f}};
    Point down[] = {{x, cy - 2.5f}, {x + 7, cy - 2.5f}, {x + 3.5f, cy + 2.5f}};
    canvas->path(canvas->context, descending ? down : up, 3, true, true, 1, color);
}

static void sort_header(const Scene *scene, const View *view, Canvas *canvas, HitId id, const char *label,
                        Rect rect, bool sortable) {
    ListSort sort = (ListSort)(id - HIT_SORT_INDEX);
    bool active = sortable && sort != LIST_SORT_NONE && view->list.sort == sort;
    Color color = active ? DARK_TEXT : color_mix(DARK_MUTED, DARK_TEXT, sortable ? scene->hover[id] : 0);
    scene_draw_text(canvas, label, rect, 12, false, color);

    if (!active || !canvas->measure) {
        return;
    }

    float width = canvas->measure(canvas->context, label, 12);
    sort_arrow(canvas, rect.x + width + 6, rect.y + rect.h / 2, view->list.sort_descending, DARK_ACCENT);
}

static void list_filter(Scene *scene, Canvas *canvas) {
    Rect box = scene->hits[HIT_LIST_FILTER].rect;

    if (!scene->hits[HIT_LIST_FILTER].enabled) {
        return;
    }

    bool focused = scene->focus == HIT_LIST_FILTER;
    Color fill = color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_LIST_FILTER]);

    if (focused) {
        canvas->box(canvas->context, box, 4, DARK_ACCENT);
        canvas->box(canvas->context, (Rect){box.x + 1, box.y + 1, box.w - 2, box.h - 2}, 3, fill);
    } else {
        canvas->box(canvas->context, box, 4, fill);
    }

    canvas_icon(canvas, ICON_SEARCH, (Rect){box.x + 9, box.y + 8, 16, 16}, focused ? DARK_TEXT : DARK_MUTED);
    const char *placeholder = scene->section == BROWSE_SAVED_TRACKS ? "Search in Liked Songs"
                              : scene->section == BROWSE_SONG_RADIO ? "Search in radio"
                                                                    : "Search in playlist";
    float inset = scene->list_filter[0] ? 66 : 42;
    scene_draw_input_text(scene, canvas, (Rect){box.x + 32, box.y + 4, box.w - inset, box.h - 8},
                          scene->list_filter, box.w < 200 ? "Search" : placeholder, HIT_LIST_FILTER, focused);

    Rect clear = scene->hits[HIT_LIST_FILTER_CLEAR].rect;

    if (scene->hits[HIT_LIST_FILTER_CLEAR].enabled) {
        canvas_icon(canvas, ICON_CLOSE, (Rect){clear.x + 6, clear.y + 6, 12, 12},
                    color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_LIST_FILTER_CLEAR]));
    }
}

void scene_draw_content(Scene *scene, const View *view, Canvas *canvas) {
    Rect bounds = scene->content;
    float x = bounds.x + 24;
    float y = bounds.y - scene->main_scroll.offset;
    bool grid = scene->section == BROWSE_SAVED_ALBUMS || scene->section == BROWSE_PLAYLISTS ||
                scene->section == BROWSE_FOLLOWED_ARTISTS;
    bool category_list = grid && scene->section != BROWSE_FOLLOWED_ARTISTS && scene->category_list;
    bool loaded = view->list.loaded;
    const char *title = browse_label(scene->section);

    if (scene->section == BROWSE_SAVED_TRACKS) {
        title = "Liked Songs";
    }

    if ((scene->section == BROWSE_ALBUM_TRACKS || scene->section == BROWSE_PLAYLIST_TRACKS ||
         scene->section == BROWSE_ARTIST_ALBUMS || scene->section == BROWSE_ARTIST_LIKES ||
         scene->section == BROWSE_SONG_RADIO) &&
        scene->collection[0]) {
        title = scene->collection;
    }

    if (grid) {
        float width = bounds.w - (scene->section == BROWSE_FOLLOWED_ARTISTS ? 48 : 152);
        scene_draw_text(canvas, title, (Rect){x, y + 36, width, 48}, 32, true, DARK_TEXT);
        category_view_draw(scene, canvas);
    }

    if (!grid) {
        bool liked = scene->section == BROWSE_SAVED_TRACKS;
        Color tint = liked ? DARK_LIKED_HEADER : DARK_ART_TINT;

        if (scene->collection_artwork[0] &&
            (scene->section == BROWSE_ALBUM_TRACKS || scene->section == BROWSE_PLAYLIST_TRACKS ||
             scene->section == BROWSE_SONG_RADIO)) {
            artwork_color(scene->collection_artwork, &tint);
        }

        Color mid = color_mix(tint, DARK_BODY, .82f);
        canvas->gradient(canvas->context, (Rect){bounds.x, y, bounds.w, 184}, 0, tint, mid);
        canvas->gradient(canvas->context, (Rect){bounds.x, y + 184, bounds.w, 52}, 0, mid, DARK_BODY);

        Rect cover = {x, y + 20, 156, 156};
        const char *cover_url =
            (scene->section == BROWSE_ALBUM_TRACKS || scene->section == BROWSE_PLAYLIST_TRACKS ||
             scene->section == BROWSE_ARTIST_LIKES || scene->section == BROWSE_SONG_RADIO)
                ? scene->collection_artwork
                : NULL;
        canvas_cover(canvas, cover_url, cover, 6, liked ? ICON_HEART : ICON_PLAYLIST);

        const char *kind_label = scene->section == BROWSE_QUEUE          ? "Queue"
                                 : scene->section == BROWSE_SONG_RADIO   ? "Mix"
                                 : scene->section == BROWSE_SAVED_TRACKS ? "Your library"
                                                                         : "Playlist";
        float meta_x = x + 180;
        float meta_w = bounds.w - 204;
        scene_draw_text(canvas, kind_label, (Rect){meta_x, y + 48, meta_w, 20}, 13, true, DARK_TEXT);

        if (scene->section == BROWSE_PLAYLIST_TRACKS && scene->playlist_editing &&
            scene->hits[HIT_PLAYLIST_RENAME].enabled) {
            Rect rename = scene->hits[HIT_PLAYLIST_RENAME].rect;
            canvas->box(canvas->context, rename, 8, DARK_ACCENT);
            canvas->box(canvas->context, (Rect){rename.x + 1, rename.y + 1, rename.w - 2, rename.h - 2}, 7,
                        DARK_BODY);
            scene_draw_input_text(scene, canvas, (Rect){rename.x + 12, rename.y, rename.w - 24, rename.h},
                                  scene->playlist_rename, "Playlist name", HIT_PLAYLIST_RENAME,
                                  scene->focus == HIT_PLAYLIST_RENAME);
        } else {
            scene_draw_text(canvas, title, (Rect){meta_x, y + 72, meta_w, 56},
                            strlen(title) > 26 || meta_w < 420 ? 30 : 42, true, DARK_TEXT);
        }

        char summary[384];
        unsigned total = loaded ? view->list.total : 0;
        char duration[64] = {0};

        if (loaded && app_list_duration_ready(&view->list)) {
            collection_duration_label(view->list.duration_ms, duration, sizeof(duration));
        }

        const char *owner = scene->section == BROWSE_PLAYLIST_TRACKS ? view->list_owner : "";

        const char *progress = scene->section != BROWSE_ARTIST_LIKES || view->artist_likes_ready ? ""
                               : view->artist_likes_failed ? " · Incomplete; refresh to retry"
                                                           : " · Loading liked songs…";
        snprintf(summary, sizeof(summary), "%.64s%s%u %s%s%s%s", owner, owner[0] ? " · " : "", total,
                 scene->section == BROWSE_QUEUE ? "up next"
                 : total == 1                   ? "song"
                                                : "songs",
                 duration[0] ? ", " : "", duration, progress);

        if (scene->section == BROWSE_SEARCH && loaded) {
            snprintf(summary, sizeof(summary), "Results for %s", view->list.request.query);
        }

        if (loaded) {
            scene_draw_text(canvas, summary, (Rect){meta_x, y + 142, meta_w, 22}, 13, false, DARK_TEXT);
        } else if (view->list.loading) {
            skeleton_block(canvas, (Rect){meta_x, y + 149, meta_w * .38f, 10}, 4);
        }

        Rect play = scene->hits[HIT_OPEN].rect;
        Color play_fill = scene->hits[HIT_OPEN].enabled
                              ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, scene->hover[HIT_OPEN])
                              : DARK_TILE;
        canvas->box(canvas->context, play, play.h / 2, play_fill);
        canvas_icon(canvas, ICON_PLAY, (Rect){play.x + 13, play.y + 13, 18, 18}, DARK_BLACK);
        if (scene->hits[HIT_LINK].enabled) {
            scene_draw_button(scene, canvas, HIT_LINK, NULL, ICON_LINK, false, DARK_BODY, 20, true);
        }

        if (scene->hits[HIT_PLAYLIST_MORE].enabled) {
            scene_draw_button(scene, canvas, HIT_PLAYLIST_MORE, NULL, ICON_MORE, false, DARK_BODY, 20, true);
        }

        if (scene->hits[HIT_PLAYLIST_ADD_SONG].enabled) {
            Rect r = scene->hits[HIT_PLAYLIST_ADD_SONG].rect;
            canvas->box(canvas->context, r, r.h * 0.5f,
                        color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_PLAYLIST_ADD_SONG]));
            if (r.w == r.h) {
                canvas_icon(canvas, ICON_PLUS, (Rect){r.x + 7, r.y + 7, 18, 18}, DARK_TEXT);
            } else {
                canvas_icon(canvas, ICON_PLUS, (Rect){r.x + 11, r.y + 9, 14, 14}, DARK_TEXT);
                canvas->text(canvas->context, "Add songs", (Rect){r.x + 29, r.y, r.w - 35, r.h}, 12,
                             TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
            }
        }

        if (scene->hits[HIT_PLAYLIST_EDIT].enabled) {
            Rect r = scene->hits[HIT_PLAYLIST_EDIT].rect;
            canvas->box(canvas->context, r, r.h * 0.5f,
                        color_mix(DARK_BRAND, DARK_BRAND_HOVER, scene->hover[HIT_PLAYLIST_EDIT]));
            canvas->text(canvas->context, "Save", r, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_TEXT);
        }

        list_filter(scene, canvas);

        bool sortable = scene->hits[HIT_SORT_TITLE].enabled;
        const char *middle = scene->section == BROWSE_SEARCH ? "Artist / album" : "Album";
        sort_header(scene, view, canvas, HIT_SORT_INDEX, "#", (Rect){x + 6, y + 254, 24, 20}, sortable);
        sort_header(scene, view, canvas, HIT_SORT_TITLE, "Title", (Rect){x + 40, y + 254, 110, 20}, sortable);
        sort_header(scene, view, canvas, HIT_SORT_ALBUM, middle,
                    (Rect){x + bounds.w * .53f, y + 254, 110, 20}, sortable);

        bool by_duration = sortable && view->list.sort == LIST_SORT_DURATION;
        Color clock =
            by_duration ? DARK_TEXT : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_SORT_DURATION]);
        canvas_icon(canvas, ICON_CLOCK, (Rect){bounds.x + bounds.w - 66, y + 256, 16, 16}, clock);

        if (by_duration) {
            sort_arrow(canvas, bounds.x + bounds.w - 84, y + 264, view->list.sort_descending, DARK_ACCENT);
        }

        scene_draw_line(canvas, x, y + 277, bounds.w - 48, DARK_BORDER);
    }

    unsigned count = loaded ? view->list.count : 0;

    for (unsigned slot = 0; slot < ROW_SLOTS; ++slot) {
        HitId id = (HitId)(HIT_ROW_FIRST + slot);
        Rect row = scene->hits[id].rect;
        unsigned index = scene->first_row + slot;
        const CatalogItem *item = list_row(&view->list, index);

        if (row.w <= 0 || row.y + row.h <= bounds.y || row.y >= bounds.y + bounds.h) {
            continue;
        }

        if (!item) {
            if (view->list.loading && index >= view->list.count) {
                if (grid && !category_list) {
                    skeleton_card(canvas, row, scene->section == BROWSE_FOLLOWED_ARTISTS);
                } else {
                    skeleton_row(canvas, row, 48, 40, 100);
                }
            }

            continue;
        }

        if (category_list) {
            category_row_draw(canvas, row, item, item->kind == ITEM_PLAYLIST ? ICON_PLAYLIST : ICON_ALBUM,
                              scene->hover[id]);
            continue;
        }

        if (grid) {
            card(scene, canvas, id, item->title, item->kind == ITEM_ARTIST ? "Artist" : item->detail,
                 item->kind == ITEM_ARTIST     ? ICON_USER
                 : item->kind == ITEM_PLAYLIST ? ICON_PLAYLIST
                                               : ICON_ALBUM,
                 item->artwork);
            continue;
        }

        bool selected = (int)index == view->list.selected;
        float hover = scene->hover[id];

        if (selected || hover > .01f) {
            canvas->box(canvas->context, row, 6,
                        color_mix(selected ? DARK_SELECTED : DARK_BODY, DARK_HOVER, hover));
        }

        bool playing = view->playback.uri[0] && strlen(view->playback.uri) > 22 &&
                       !strcmp(view->playback.uri + strlen(view->playback.uri) - 22, item->id);

        if (playing) {
            scene_draw_equalizer(scene, canvas, row.x + 15, row.y + 22, 0, view->playback.playing);
        } else {
            char number[16];
            snprintf(number, sizeof(number), "%u", index + 1);
            scene_draw_text(canvas, number, (Rect){row.x + 14, row.y + 17, 28, 22}, 14, false, DARK_MUTED);
        }

        Rect cover = scene_song_art(scene, id);
        canvas_cover(canvas, item->artwork[0] ? item->artwork : scene->collection_artwork, cover, 4,
                     ICON_SONG);
        canvas_song_play(canvas, cover, 4, hover, item_can_play(item));

        float middle_x = x + bounds.w * .53f;
        float title_w = middle_x - row.x - 116;
        bool has_subtitle = item->detail[0] || !item->playable || item->explicit_content;
        float title_y = row.y + (has_subtitle ? 7 : 17);
        Color title_color = !item->playable ? DARK_DISABLED : playing ? DARK_ACCENT : DARK_TEXT;
        scene_draw_text(canvas, item->title, (Rect){row.x + 100, title_y, title_w, 22}, 14, false,
                        title_color);

        float sub_x = row.x + 100;
        float sub_w = title_w;

        if (item->explicit_content) {
            canvas->box(canvas->context, (Rect){sub_x, row.y + 33, 13, 13}, 2, DARK_MUTED);
            canvas->text(canvas->context, "E", (Rect){sub_x, row.y + 33, 13, 13}, 9,
                         TEXT_CENTER | TEXT_VCENTER | TEXT_BOLD, DARK_BODY);
            sub_x += 19;
            sub_w -= 19;
        }

        const char *artist_text = item->detail[0] ? item->detail : (item->playable ? "" : "Unavailable");
        scene_draw_text(canvas, artist_text, (Rect){sub_x, row.y + 29, sub_w, 20}, 12, false,
                        color_mix(DARK_MUTED, DARK_TEXT, hover * .45f));

        HitId rm_id = (HitId)(HIT_ROW_REMOVE_FIRST + slot);
        float controls_width = scene->hits[rm_id].enabled ? 142 : 103;
        scene_draw_text(canvas, item->album_title,
                        (Rect){middle_x, row.y + 17, row.x + row.w - controls_width - middle_x, 22}, 13,
                        false, color_mix(DARK_MUTED, DARK_TEXT, hover * .45f));

        if (item->duration_known) {
            char dur[24];
            snprintf(dur, sizeof(dur), "%u:%02u", item->duration_ms / 60000, item->duration_ms / 1000 % 60);
            scene_draw_text(canvas, dur, (Rect){bounds.x + bounds.w - 72, row.y + 17, 44, 22}, 13, false,
                            DARK_MUTED);
        }

        if (scene->hits[rm_id].enabled) {
            float rm_hov = scene->hover[rm_id];
            float row_show = hover > rm_hov ? hover : rm_hov;

            if (row_show > 0.01f) {
                Rect rm = scene->hits[rm_id].rect;
                Color bg = color_mix(DARK_TILE, DARK_REMOVE_HOVER, rm_hov);
                canvas->box(canvas->context, rm, rm.h * 0.5f, bg);
                canvas_icon(canvas, ICON_CLOSE, (Rect){rm.x + 6.0f, rm.y + 6.0f, 12.0f, 12.0f},
                            color_mix(DARK_MUTED, DARK_TEXT, rm_hov));
            }
        }
    }

    if (!count && !view->list.loading && view->list.filter[0]) {
        char message[SEARCH_CAPACITY + 32];
        snprintf(message, sizeof(message), "No songs match \"%s\".", view->list.filter);
        scene_draw_text(canvas, message, (Rect){x + 12, y + 318, bounds.w - 72, 32}, 16, true, DARK_TEXT);
        return;
    }

    if (!count && !view->list.loading) {
        float empty_y = bounds.y + (grid ? 150 : 318);
        const char *empty = scene->section == BROWSE_SAVED_TRACKS       ? "No liked songs yet"
                            : scene->section == BROWSE_SAVED_ALBUMS     ? "No saved albums yet"
                            : scene->section == BROWSE_FOLLOWED_ARTISTS ? "No followed artists yet"
                            : scene->section == BROWSE_PLAYLISTS        ? "No playlists yet"
                            : scene->section == BROWSE_PLAYLIST_TRACKS  ? "This playlist is empty"
                            : scene->section == BROWSE_QUEUE            ? "Your queue is empty"
                                                                        : "No songs found";
        scene_draw_text(canvas, empty, (Rect){x, empty_y, bounds.w - 48, 32}, 20, true, DARK_TEXT);

        if (scene->section == BROWSE_SAVED_TRACKS) {
            scene_draw_text(canvas, "Select the heart beside a song to save it here.",
                            (Rect){x, empty_y + 36, bounds.w - 48, 40}, 13, false, DARK_MUTED);
        }
    }
}

void scene_draw_list_hearts(const Scene *scene, const View *view, Canvas *canvas, HitId first, HitId last) {
    for (HitId id = first; id <= last; ++id) {
        HitId parent = id == HIT_TOP_LIKE        ? HIT_SEARCH_TOP
                       : id <= HIT_ROW_LIKE_LAST ? HIT_ROW_FIRST + id - HIT_ROW_LIKE_FIRST
                                                 : HIT_POPULAR_FIRST + id - HIT_POPULAR_LIKE_FIRST;

        if (scene->hot != id && scene->focus != id && scene->hot != parent && scene->hover[parent] <= .01f) {
            continue;
        }

        const CatalogItem *item = scene_like_item(scene, view, id);

        if (item) {
            scene_draw_song_heart(scene, canvas, id, (SongHeart){item->liked, item->like_unknown}, 18);
        }
    }
}
