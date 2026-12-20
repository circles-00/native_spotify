#include "scene_draw_internal.h"
#include "dark_palette.h"
#include "scene_internal.h"
#include "skeleton.h"
#include <stdio.h>
#include <string.h>

static bool playlist_playing(const View *view, const CatalogItem *item) {
    return item->id[0] && !strncmp(view->playback.context_uri, "spotify:playlist:", 17) &&
           !strcmp(item->id, view->playback.context_uri + 17);
}

static bool playlist_open(const Scene *scene, const View *view, const CatalogItem *item) {
    return !scene->home &&
           (scene->section == BROWSE_PLAYLIST_TRACKS || scene->section == BROWSE_ALBUM_TRACKS) &&
           item->id[0] && !strcmp(item->id, view->list.request.id);
}

static void collapsed_library(const Scene *scene, const View *view, Canvas *canvas) {
    Rect builder = scene->hits[HIT_MIX_BUILDER].rect;
    bool builder_active = !scene->home && scene->section == BROWSE_MIX_BUILDER;
    float builder_hover = scene->hover[HIT_MIX_BUILDER];

    if (builder_active || builder_hover > .01f) {
        canvas->box(canvas->context, builder, 6,
                    color_mix(builder_active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, builder_hover));
    }

    canvas_icon(canvas, ICON_MIX_BUILDER, (Rect){builder.x + (builder.w - 19) / 2, builder.y + 7, 19, 19},
                builder_active ? DARK_ACCENT : color_mix(DARK_MUTED, DARK_TEXT, builder_hover));
    canvas->box(canvas->context, (Rect){14, 49, scene->sidebar.w - 28, 1}, 0, DARK_BORDER);

    Rect toggle = scene->hits[HIT_LIBRARY_COLLAPSE].rect;

    if (scene->hover[HIT_LIBRARY_COLLAPSE] > .01f) {
        canvas->box(canvas->context, toggle, 6,
                    color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_LIBRARY_COLLAPSE]));
    }

    canvas_icon(canvas, ICON_LIBRARY, (Rect){toggle.x + (toggle.w - 19) / 2, toggle.y + 6, 19, 19},
                color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_LIBRARY_COLLAPSE]));

    Rect liked = scene->hits[HIT_TRACKS].rect;
    bool liked_active = !scene->home && scene->section == BROWSE_SAVED_TRACKS;

    if (liked_active || scene->hover[HIT_TRACKS] > .01f) {
        canvas->box(
            canvas->context, liked, 6,
            color_mix(liked_active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, scene->hover[HIT_TRACKS]));
    }

    canvas_cover(canvas, NULL, (Rect){liked.x + (liked.w - 39) / 2, liked.y + 7, 39, 39}, 6, ICON_HEART);
    canvas->clip(canvas->context, scene->library_rows, 0);

    for (unsigned i = 0; i < 24; ++i) {
        HitId id = (HitId)(HIT_LIBRARY_FIRST + i);
        Rect row = scene->hits[id].rect;
        const CatalogItem *item = row.h > 0 ? list_row(&view->playlists, scene->library_first + i) : NULL;

        if (!item) {
            continue;
        }

        bool active = playlist_open(scene, view, item);

        if (active || scene->hover[id] > .01f) {
            canvas->box(canvas->context, row, 6,
                        color_mix(active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, scene->hover[id]));
        }

        Rect cover = {row.x + (row.w - 39) / 2, row.y + 7, 39, 39};
        canvas_cover(canvas, item->artwork, cover, 6, ICON_PLAYLIST);

        if (playlist_playing(view, item)) {
            canvas->box(canvas->context, (Rect){cover.x + cover.w - 15, cover.y + cover.h - 15, 18, 18}, 9,
                        DARK_CHROME);
            canvas_icon(canvas, ICON_VOLUME, (Rect){cover.x + cover.w - 13, cover.y + cover.h - 13, 14, 14},
                        DARK_ACCENT);
        }
    }

    canvas->unclip(canvas->context);
}

void scene_draw_resize_edge(const Scene *scene, Canvas *canvas, HitId id, float x) {
    float hover = scene->dragging == id ? 1 : scene->hover[id];

    if (!scene->hits[id].enabled || hover <= .01f) {
        return;
    }

    Rect handle = scene->hits[id].rect;
    canvas->box(canvas->context, (Rect){x - 1, handle.y, 2, handle.h}, 1,
                color_mix(DARK_BORDER, DARK_OUTLINE, hover));
}

void scene_draw_sidebar(Scene *scene, const View *view, Canvas *canvas) {
    Rect bounds = scene->sidebar;
    bool collapsed = scene->library_collapsed;

    canvas->box(canvas->context, bounds, 0, DARK_CHROME);

    if (collapsed) {
        collapsed_library(scene, view, canvas);
        return;
    }

    Rect builder = scene->hits[HIT_MIX_BUILDER].rect;
    bool builder_active = !scene->home && scene->section == BROWSE_MIX_BUILDER;
    float builder_hover = scene->hover[HIT_MIX_BUILDER];

    if (builder_active || builder_hover > .01f) {
        canvas->box(canvas->context, builder, 6,
                    color_mix(builder_active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, builder_hover));
    }

    canvas_icon(canvas, ICON_MIX_BUILDER, (Rect){17, builder.y + 8, 18, 18},
                builder_active ? DARK_ACCENT : color_mix(DARK_MUTED, DARK_TEXT, builder_hover));
    scene_draw_text(canvas, "Mixtape", (Rect){42, builder.y + 6, builder.w - 31, 22}, 13, true, DARK_TEXT);

    Rect create = scene->hits[HIT_CREATE].rect;
    float hover = scene->create_mode == CREATE_MENU ? 1 : scene->hover[HIT_CREATE];
    canvas->box(canvas->context, create, 16, color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, hover));
    canvas_icon(canvas, ICON_PLUS, (Rect){create.x + (create.w - 58) / 2, create.y + 9, 14, 14}, DARK_TEXT);
    scene_draw_text(canvas, "Create", (Rect){create.x + create.w / 2 - 10, create.y + 5, 48, 22}, 13, true, DARK_TEXT);

    canvas->box(canvas->context, (Rect){14, 49, bounds.w - 28, 1}, 0, DARK_BORDER);

    Rect toggle = scene->hits[HIT_LIBRARY_COLLAPSE].rect;
    float toggle_hover = scene->hover[HIT_LIBRARY_COLLAPSE];

    if (toggle_hover > .01f) {
        canvas->box(canvas->context, toggle, 6, color_mix(DARK_CHROME, DARK_HOVER, toggle_hover));
    }

    canvas_icon(canvas, ICON_LIBRARY, (Rect){17, toggle.y + 6, 17, 17},
                color_mix(DARK_MUTED, DARK_TEXT, toggle_hover));
    scene_draw_text(canvas, "Library", (Rect){44, toggle.y + 3, bounds.w - 118, 22}, 13, true, DARK_TEXT);

    Rect search_toggle = scene->hits[HIT_LIBRARY_SEARCH_TOGGLE].rect;
    float search_toggle_hover = scene->hover[HIT_LIBRARY_SEARCH_TOGGLE];
    bool search_open = scene->hits[HIT_LIBRARY_FILTER].enabled;

    if (search_toggle_hover > .01f || search_open) {
        canvas->box(canvas->context, search_toggle, 6,
                    color_mix(search_open ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, search_toggle_hover));
    }

    canvas_icon(canvas, ICON_SEARCH,
                (Rect){search_toggle.x + (search_toggle.w - 15) * 0.5f,
                       search_toggle.y + (search_toggle.h - 15) * 0.5f, 15, 15},
                search_open ? DARK_ACCENT : color_mix(DARK_MUTED, DARK_TEXT, search_toggle_hover));

    Rect refresh_btn = scene->hits[HIT_REFRESH].rect;
    float refresh_hover = scene->hover[HIT_REFRESH];

    if (refresh_hover > .01f) {
        canvas->box(canvas->context, refresh_btn, 6, color_mix(DARK_CHROME, DARK_HOVER, refresh_hover));
    }

    Color refresh_color =
        scene->refresh_spin > 0.0f ? DARK_ACCENT : color_mix(DARK_MUTED, DARK_TEXT, refresh_hover);
    canvas_refresh_icon(canvas,
                        (Rect){refresh_btn.x + (refresh_btn.w - 16) * 0.5f,
                               refresh_btn.y + (refresh_btn.h - 16) * 0.5f, 16, 16},
                        scene->refresh_spin, refresh_color);

    scene_draw_pill(scene, canvas, HIT_PLAYLISTS, "Playlists",
                    scene->home || scene->section == BROWSE_PLAYLISTS);
    scene_draw_pill(scene, canvas, HIT_ALBUMS, "Albums",
                    !scene->home && scene->section == BROWSE_SAVED_ALBUMS);
    scene_draw_pill(scene, canvas, HIT_ARTISTS, "Artists",
                    !scene->home && scene->section == BROWSE_FOLLOWED_ARTISTS);

    if (search_open) {
        Rect lib_search = scene->hits[HIT_LIBRARY_FILTER].rect;
        bool lib_focused = scene->focus == HIT_LIBRARY_FILTER;
        canvas->box(canvas->context, lib_search, lib_search.h * 0.5f,
                    lib_focused ? DARK_ACCENT
                                : color_mix(DARK_BORDER, DARK_OUTLINE, scene->hover[HIT_LIBRARY_FILTER]));
        canvas->box(canvas->context,
                    (Rect){lib_search.x + 1, lib_search.y + 1, lib_search.w - 2, lib_search.h - 2},
                    lib_search.h * 0.5f - 1, DARK_BODY);
        canvas_icon(canvas, ICON_SEARCH, (Rect){lib_search.x + 9, lib_search.y + 7, 14, 14},
                    lib_focused ? DARK_TEXT : DARK_MUTED);
        scene_draw_input_text(scene, canvas,
                              (Rect){lib_search.x + 28, lib_search.y, lib_search.w - 54, lib_search.h},
                              scene->library_filter, "Filter library", HIT_LIBRARY_FILTER, lib_focused);

        if (scene->hits[HIT_LIBRARY_FILTER_CLEAR].enabled) {
            Rect clr = scene->hits[HIT_LIBRARY_FILTER_CLEAR].rect;
            canvas_icon(canvas, ICON_CLOSE, (Rect){clr.x + 4, clr.y + 4, 12, 12},
                        color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_LIBRARY_FILTER_CLEAR]));
        }
    } else {
        Rect sort_rect = scene->hits[HIT_LIBRARY_SORT].rect;
        float sort_hover = scene->hover[HIT_LIBRARY_SORT];
        canvas->box(canvas->context, sort_rect, sort_rect.h * 0.5f,
                    color_mix(DARK_TILE, DARK_HOVER, sort_hover));
        canvas_icon(canvas, ICON_CHEVRON_DOWN, (Rect){sort_rect.x + 9, sort_rect.y + 9, 10, 10},
                    color_mix(DARK_MUTED, DARK_TEXT, sort_hover));
        const char *sort_label = view->library_sort == LIBRARY_SORT_ALPHA     ? "A–Z"
                                 : view->library_sort == LIBRARY_SORT_CREATOR ? "Creator"
                                                                              : "Recently played";
        canvas->text(canvas->context, sort_label,
                     (Rect){sort_rect.x + 23, sort_rect.y, sort_rect.w - 30, sort_rect.h}, 11.5f,
                     TEXT_VCENTER, color_mix(DARK_TEXT, DARK_TEXT, sort_hover));

        scene_draw_pill(scene, canvas, HIT_LIBRARY_BY_YOU, "By You", view->library_by_you);
    }

    Rect liked = scene->hits[HIT_TRACKS].rect;
    bool liked_active = !scene->home && scene->section == BROWSE_SAVED_TRACKS;

    if (liked_active || scene->hover[HIT_TRACKS] > .01f) {
        canvas->box(
            canvas->context, liked, 6,
            color_mix(liked_active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, scene->hover[HIT_TRACKS]));
    }

    canvas_cover(canvas, NULL, (Rect){liked.x + 7, liked.y + 7, 39, 39}, 6, ICON_HEART);
    scene_draw_text(canvas, "Liked Songs", (Rect){liked.x + 56, liked.y + 9, liked.w - 58, 20}, 13, false,
                    liked_active ? DARK_ACCENT : DARK_TEXT);
    char saved[48];

    if (view->library_loaded[0]) {
        unsigned total = view->library[0].total;
        snprintf(saved, sizeof(saved), "Playlist · %u %s", total, total == 1 ? "song" : "songs");
    } else {
        snprintf(saved, sizeof(saved), "Playlist · Saved tracks");
    }

    scene_draw_text(canvas, saved, (Rect){liked.x + 56, liked.y + 27, liked.w - 58, 18}, 12, false,
                    DARK_MUTED);

    if (view->playlists.count) {
        canvas->clip(canvas->context, scene->library_rows, 0);

        for (unsigned i = 0; i < 24; ++i) {
            HitId id = (HitId)(HIT_LIBRARY_FIRST + i);
            Rect row = scene->hits[id].rect;

            if (row.h <= 0) {
                continue;
            }

            const CatalogItem *item = list_row(&view->playlists, scene->library_first + i);

            if (!item) {
                continue;
            }

            bool playing_context = playlist_playing(view, item);
            bool active = playlist_open(scene, view, item);

            if (active || scene->hover[id] > .01f) {
                canvas->box(canvas->context, row, 6,
                            color_mix(active ? DARK_SELECTED : DARK_CHROME, DARK_HOVER, scene->hover[id]));
            }

            canvas_cover(canvas, item->artwork, (Rect){row.x + 7, row.y + 7, 39, 39}, 6, ICON_PLAYLIST);
            scene_draw_text(canvas, item->title,
                            (Rect){row.x + 56, row.y + 9, row.w - (playing_context ? 80 : 58), 20}, 13, false,
                            active || playing_context ? DARK_ACCENT : DARK_TEXT);
            float detail_width = row.w - (playing_context ? 80 : 58);
            char detail[320];
            snprintf(detail, sizeof(detail), "Playlist%s%s", item->detail[0] ? " · " : "", item->detail);
            bool compact = item->detail[0] && canvas->measure &&
                           canvas->measure(canvas->context, detail, 12) > detail_width;
            scene_draw_text(canvas, compact ? item->detail : detail,
                            (Rect){row.x + 56, row.y + 27, detail_width, 18}, 12, false, DARK_MUTED);

            if (playing_context) {
                canvas_icon(canvas, ICON_VOLUME, (Rect){row.x + row.w - 20, row.y + 19, 14, 14}, DARK_ACCENT);
            }
        }

        canvas->unclip(canvas->context);
        return;
    }

    if (view->playlists.loading || (!view->playlists.loaded && !scene->library_filter[0])) {
        for (unsigned i = 0; i < 6; ++i) {
            Rect row = {11, scene->library_rows.y + i * LIBRARY_ROW_HEIGHT, bounds.w - 22,
                        LIBRARY_ROW_HEIGHT};
            skeleton_row(canvas, row, 7, 39, 56);
        }

        return;
    }

    const char *empty =
        scene->library_filter[0] ? "No matching playlists" : "Your playlists will appear here.";
    scene_draw_text(canvas, empty, (Rect){18, scene->library_rows.y + 14, bounds.w - 36, 52}, 12, false,
                    DARK_MUTED);
}
