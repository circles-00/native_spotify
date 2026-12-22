#include "scene_layout_internal.h"
#include "home_scene.h"
#include "credits_dialog.h"
#include "share_dialog.h"
#include "create_dialog.h"
#include "skeleton.h"
#include "search_scene.h"

#include <string.h>

const CatalogItem *scene_like_item(const Scene *scene, const View *view, HitId id) {
    if (id >= HIT_PROFILE_TOP_TRACK_LIKE_FIRST && id <= HIT_PROFILE_TOP_TRACK_LIKE_LAST) {
        return app_profile_top_track((unsigned)(id - HIT_PROFILE_TOP_TRACK_LIKE_FIRST));
    }

    if (id >= HIT_ROW_LIKE_FIRST && id <= HIT_ROW_LIKE_LAST) {
        if (scene->section == BROWSE_TOP_TRACKS) {
            return app_profile_top_track(scene->first_row + (unsigned)(id - HIT_ROW_LIKE_FIRST));
        }

        return list_row(&view->list, scene->first_row + (unsigned)(id - HIT_ROW_LIKE_FIRST));
    }

    if (id >= HIT_POPULAR_LIKE_FIRST && id <= HIT_POPULAR_LIKE_LAST) {
        unsigned index = (unsigned)(id - HIT_POPULAR_LIKE_FIRST);
        return index < view->details.popular_count ? &view->details.popular[index] : NULL;
    }

    if (id >= HIT_QUEUE_LIKE_FIRST && id <= HIT_QUEUE_LIKE_LAST) {
        unsigned index = scene_queue_item(view, scene->panel_first + (unsigned)(id - HIT_QUEUE_LIKE_FIRST));
        return queue_row(&view->queue, index);
    }

    if (id >= HIT_HISTORY_LIKE_FIRST && id <= HIT_HISTORY_LIKE_LAST) {
        unsigned index = (unsigned)(id - HIT_HISTORY_LIKE_FIRST);
        return index < view->search_history_count ? &view->search_history[index] : NULL;
    }

    return id == HIT_TOP_LIKE ? search_scene_item(scene, view, HIT_SEARCH_TOP) : NULL;
}

bool scene_song_heart(const Scene *scene, const View *view, HitId id, SongHeart *heart) {
    *heart = (SongHeart){0};

    if (id == HIT_PLAYER_LIKE) {
        heart->liked = view->playback_liked;
        heart->unknown = view->playback_like_unknown;
        return true;
    }

    if (id >= HIT_BUILDER_PREVIEW_LIKE_FIRST && id <= HIT_BUILDER_PREVIEW_LIKE_LAST) {
        RecPreviewTrack tracks[REC_RESULT_LIMIT];
        unsigned count = app_rec_preview_tracks(tracks, REC_RESULT_LIMIT);
        unsigned index = (unsigned)(id - HIT_BUILDER_PREVIEW_LIKE_FIRST);

        if (index >= count) {
            return false;
        }

        heart->liked = tracks[index].liked;
        heart->unknown = tracks[index].like_unknown;
        return true;
    }

    bool listed = id == HIT_TOP_LIKE || (id >= HIT_ROW_LIKE_FIRST && id <= HIT_POPULAR_LIKE_LAST) ||
                  (id >= HIT_PROFILE_TOP_TRACK_LIKE_FIRST && id <= HIT_PROFILE_TOP_TRACK_LIKE_LAST) ||
                  (id >= HIT_QUEUE_LIKE_FIRST && id <= HIT_QUEUE_LIKE_LAST) ||
                  (id >= HIT_HISTORY_LIKE_FIRST && id <= HIT_HISTORY_LIKE_LAST);
    const CatalogItem *item = listed ? scene_like_item(scene, view, id) : NULL;

    if (!item) {
        return false;
    }

    heart->liked = item->liked;
    heart->unknown = item->like_unknown;
    return true;
}

bool scene_song_heart_unknown(const Scene *scene, const View *view, HitId id) {
    SongHeart heart;
    return scene_song_heart(scene, view, id, &heart) && heart.unknown;
}

void scene_layout_song_hearts(Scene *scene, const View *view) {
    // The top result shows a play button instead of a heart.
    for (int id = HIT_TOP_LIKE + 1; id <= HIT_POPULAR_LIKE_LAST; ++id) {
        HitId parent = id == HIT_TOP_LIKE        ? HIT_SEARCH_TOP
                       : id <= HIT_ROW_LIKE_LAST ? HIT_ROW_FIRST + id - HIT_ROW_LIKE_FIRST
                                                 : HIT_POPULAR_FIRST + id - HIT_POPULAR_LIKE_FIRST;
        Rect row = scene->hits[parent].rect;

        if (row.w <= 0 || row.h <= 0) {
            continue;
        }

        const CatalogItem *item = scene_like_item(scene, view, (HitId)id);

        if (!item || item->kind != ITEM_TRACK || !spotify_id_valid(item->id)) {
            continue;
        }

        float right = id == HIT_TOP_LIKE ? 70 : 96;
        float y = id == HIT_TOP_LIKE ? row.y + row.h - 52 : row.y + (row.h - 26) / 2;
        scene_set_hit(scene, (HitId)id, (Rect){row.x + row.w - right, y, 26, 26},
                      y >= scene->content.y && y + 26 <= scene->content.y + scene->content.h);
    }
}

void scene_layout_search_history(Scene *scene, const View *view) {
    scene->search_history_panel = (Rect){0};

    if (!scene->search_history_open || scene->setup_popup) {
        return;
    }

    unsigned count = view->search_history_count < DESKTOP_SEARCH_HISTORY_LIMIT ? view->search_history_count
                                                                               : DESKTOP_SEARCH_HISTORY_LIMIT;
    float y = scene->search.y + scene->search.h + 6;
    float extent = count ? count * HISTORY_ROW_HEIGHT : 36;
    float available = scene->player.y - y - 48;
    float viewport = extent < available ? extent : available;

    if (viewport < HISTORY_ROW_HEIGHT && count) {
        return;
    }

    scroll_layout(&scene->search_history_scroll, extent, viewport);
    Rect panel = {scene->search.x, y, scene->search.w, viewport + 42};
    scene->search_history_panel = panel;

    for (unsigned i = 0; i < count; ++i) {
        Rect row = {panel.x + 6, panel.y + 34 + i * HISTORY_ROW_HEIGHT - scene->search_history_scroll.offset,
                    panel.w - 17, HISTORY_ROW_HEIGHT};
        float top = panel.y + 34;
        float bottom = top + viewport;
        float visible_y = row.y < top ? top : row.y;
        float visible_end = row.y + row.h > bottom ? bottom : row.y + row.h;

        if (visible_end <= visible_y) {
            continue;
        }

        scene_set_hit(scene, (HitId)(HIT_HISTORY_FIRST + i), row, true);

        if (row.y + 12 >= top && row.y + 38 <= bottom) {
            scene_set_hit(scene, (HitId)(HIT_HISTORY_LIKE_FIRST + i),
                          (Rect){row.x + row.w - 60, row.y + 12, 26, 26}, true);
            scene_set_hit(scene, (HitId)(HIT_HISTORY_REMOVE_FIRST + i),
                          (Rect){row.x + row.w - 29, row.y + 12, 26, 26}, true);
        }
    }
}

void scene_layout_main_list(Scene *scene, const View *view) {
    float x = scene->content.x + 24;
    float y = scene->content.y;
    const bool grid = scene->section == BROWSE_SAVED_ALBUMS || scene->section == BROWSE_PLAYLISTS ||
                      scene->section == BROWSE_FOLLOWED_ARTISTS;
    const unsigned count = view->list.count;
    bool selection_moved = view->list.selected != scene->last_selected;
    scene->last_selected = view->list.selected;
    unsigned shown = 0;

    if (grid) {
        bool can_toggle = scene->section != BROWSE_FOLLOWED_ARTISTS;
        bool list = can_toggle && scene->category_list;
        unsigned columns = list ? 1 : scene_columns(scene->content.w);
        float card_width = (scene->content.w - 48 - (columns - 1) * 8) / columns;
        float card_height = list ? 64 : card_width + 72;
        unsigned display_count = skeleton_count(&view->list, columns);
        unsigned rows = (display_count + columns - 1) / columns;
        scroll_layout(&scene->main_scroll, 100 + rows * card_height + 24, scene->content.h);
        scene->main_origin = 100;
        scene->main_row_height = card_height;
        scene->main_columns = columns;
        unsigned visible_rows =
            scene->content.h > 152 ? (unsigned)((scene->content.h - 112) / card_height) : 0;

        float row_offset = scene->main_scroll.offset > 100 ? scene->main_scroll.offset - 100 : 0;
        scene->first_row = (unsigned)(row_offset / card_height) * columns;

        if (scene->first_row > count) {
            scene->first_row = count;
        }

        if (selection_moved && view->list.selected >= 0 && visible_rows) {
            unsigned row = (unsigned)view->list.selected / columns;

            if ((unsigned)view->list.selected < scene->first_row) {
                scene->first_row = row * columns;
                scroll_to(&scene->main_scroll, 100 + row * card_height, 0, false);
            }

            if ((unsigned)view->list.selected >= scene->first_row + visible_rows * columns) {
                scene->first_row = (row - visible_rows + 1) * columns;
                scroll_to(&scene->main_scroll, 100 + (row - visible_rows + 1) * card_height, 0, false);
            }
        }

        float grid_y = y + 100 - scene->main_scroll.offset;

        if (can_toggle) {
            category_view_layout(scene, grid_y - 40);
        }

        for (unsigned slot = 0; slot < ROW_SLOTS && scene->first_row + slot < display_count; ++slot) {
            unsigned index = scene->first_row + slot;
            Rect rect = {x + (index % columns) * (card_width + 8), grid_y + (index / columns) * card_height,
                         card_width, list ? card_height : card_height - 8};

            if (rect.y >= scene->content.y + scene->content.h) {
                break;
            }

            bool visible = rect.y + rect.h > scene->content.y &&
                           rect.y + rect.h <= scene->content.y + scene->content.h - 8;
            scene_set_hit(scene, (HitId)(HIT_ROW_FIRST + slot), rect, visible && index < count);
            shown = slot + 1;
        }
    }

    if (!grid) {
        unsigned display_count = skeleton_count(&view->list, 5);
        scroll_layout(&scene->main_scroll, 280 + display_count * 56.0f + 24, scene->content.h);
        scene->main_origin = 280;
        scene->main_row_height = 56;
        scene->main_columns = 1;
        unsigned visible = scene->content.h > 296 ? (unsigned)(scene->content.h - 296) / 56 : 0;

        if (visible > ROW_SLOTS) {
            visible = ROW_SLOTS;
        }

        float row_offset = scene->main_scroll.offset > 280 ? scene->main_scroll.offset - 280 : 0;
        scene->first_row = (unsigned)(row_offset / 56.0f);

        if (scene->first_row > count) {
            scene->first_row = count;
        }

        if (selection_moved && view->list.selected >= 0 && (unsigned)view->list.selected < scene->first_row) {
            scene->first_row = (unsigned)view->list.selected;
            scroll_to(&scene->main_scroll, 280 + scene->first_row * 56.0f, 0, false);
        }

        if (selection_moved && visible && view->list.selected >= 0 &&
            (unsigned)view->list.selected >= scene->first_row + visible) {
            scene->first_row = (unsigned)view->list.selected - visible + 1;
            scroll_to(&scene->main_scroll, 280 + scene->first_row * 56.0f, 0, false);
        }

        float list_y = y + 280 - scene->main_scroll.offset;

        bool is_custom_mix =
            scene->section == BROWSE_SONG_RADIO && !strncmp(view->list.request.id, "soundlabmix", 11);

        for (unsigned slot = 0; slot < ROW_SLOTS && scene->first_row + slot < display_count; ++slot) {
            unsigned index = scene->first_row + slot;
            Rect rect = {x - 8, list_y + index * 56, scene->content.w - 32, 56};

            if (rect.y >= scene->content.y + scene->content.h) {
                break;
            }

            bool row_visible = rect.y + rect.h > scene->content.y &&
                               rect.y + rect.h <= scene->content.y + scene->content.h - 8;
            scene_set_hit(scene, (HitId)(HIT_ROW_FIRST + slot), rect, row_visible && index < count);

            if (is_custom_mix && row_visible && index < count) {
                scene_set_hit(scene, (HitId)(HIT_ROW_REMOVE_FIRST + slot),
                              (Rect){rect.x + rect.w - 134.0f, rect.y + 16.0f, 24.0f, 24.0f}, true);
            }

            shown = slot + 1;
        }

        bool selected = view->list.selected >= 0 && (unsigned)view->list.selected < count;
        bool arrangeable = app_list_arrangeable(scene->section) && view->list.loaded;
        float controls_y = y + 192 - scene->main_scroll.offset;
        float bottom = scene->content.y + scene->content.h;

        scene_set_hit(scene, HIT_OPEN, (Rect){x, controls_y, 44, 44},
                      (arrangeable ? count > 0 : selected) && controls_y + 44 > scene->content.y &&
                          controls_y < bottom);

        if (scene->focus != HIT_LIST_FILTER) {
            copy_utf8(scene->list_filter, sizeof(scene->list_filter), view->list.filter);
        }

        float right = scene->content.x + scene->content.w - 24;
        bool playlist_controls = scene->section == BROWSE_PLAYLIST_TRACKS &&
                                 spotify_id_valid(view->list.request.id) &&
                                 controls_y + 38 > scene->content.y && controls_y + 6 < bottom;

        if (!playlist_controls) {
            scene_set_hit(scene, HIT_LINK, (Rect){x + 56, controls_y + 6, 32, 32},
                          !is_custom_mix && selected && controls_y + 38 > scene->content.y &&
                              controls_y + 6 < bottom);
        }

        if (is_custom_mix && controls_y + 38 > scene->content.y && controls_y + 6 < bottom) {
            scene_set_hit(scene, HIT_PLAYLIST_MORE, (Rect){x + 56, controls_y + 6, 32, 32}, true);
        }

        float controls_end = x + (scene->playlist_editing ? 226 : 144);
        float filter_width = 240;

        if (playlist_controls && right - filter_width < controls_end + 12) {
            filter_width = right - controls_end - 12;
        }

        Rect filter = {right - filter_width, controls_y + 6, filter_width, 32};
        bool filter_visible = arrangeable && filter.y >= scene->content.y && filter.y + filter.h <= bottom;
        scene_set_hit(scene, HIT_LIST_FILTER, filter, filter_visible);
        scene_set_hit(scene, HIT_LIST_FILTER_CLEAR, (Rect){filter.x + filter.w - 30, filter.y + 4, 24, 24},
                      filter_visible && scene->list_filter[0]);

        if (playlist_controls) {
            // Play, shuffle, then options, evenly spaced.
            scene_set_hit(scene, HIT_PLAYLIST_SHUFFLE, (Rect){x + 56, controls_y + 6, 32, 32}, true);
            scene_set_hit(scene, HIT_PLAYLIST_MORE, (Rect){x + 100, controls_y + 6, 32, 32}, true);

            if (scene->playlist_editing) {
                scene_set_hit(scene, HIT_PLAYLIST_EDIT, (Rect){x + 144, controls_y + 6, 70, 32}, true);
                float title_y = y + 76.0f - scene->main_scroll.offset;
                Rect rename_r = {x + 188.0f, title_y, scene->content.w - 236.0f, 44.0f};
                scene_set_hit(scene, HIT_PLAYLIST_RENAME, rename_r,
                              rename_r.y + rename_r.h > scene->content.y && rename_r.y < bottom);
            }
        }

        float header_y = y + 250 - scene->main_scroll.offset;
        bool header_visible = arrangeable && header_y >= scene->content.y && header_y + 26 <= bottom;
        scene_set_hit(scene, HIT_SORT_INDEX, (Rect){x, header_y, 30, 26}, header_visible);
        scene_set_hit(scene, HIT_SORT_TITLE, (Rect){x + 34, header_y, 120, 26}, header_visible);
        float album_x = x + scene->content.w * .53f - 6;
        float album_width = right - 68 - album_x;
        scene_set_hit(scene, HIT_SORT_ALBUM,
                      (Rect){album_x, header_y, album_width < 120 ? album_width : 120, 26}, header_visible);
        scene_set_hit(scene, HIT_SORT_DURATION,
                      (Rect){scene->content.x + scene->content.w - 92, header_y, 60, 26}, header_visible);
    }

    if (view->list.more && !view->list.loading && scene->first_row + shown + 2 * ROW_SLOTS >= count) {
        app_load_more();
    }

    app_viewport(scene->first_row);
}

static SongAddState song_add_state(const Scene *scene, const View *view, const char *track_id) {
    for (unsigned i = 0; i < PLAYLIST_ADD_HISTORY; ++i) {
        unsigned revision = view->addition_revision - i;
        const PlaylistAddition *addition = &view->additions[revision % PLAYLIST_ADD_HISTORY];

        if (addition->revision == revision && !strcmp(addition->playlist_id, scene->add_song_playlist_id) &&
            !strcmp(addition->track_id, track_id)) {
            if (addition->state == SONG_ADD_PENDING || revision > scene->add_song_revision) {
                return addition->state;
            }

            break;
        }
    }

    return SONG_ADD_IDLE;
}

static void layout_song_picker(Scene *scene, const View *view, Rect panel) {
    bool searching = scene->add_song_query[0] != 0;
    bool pending = scene->add_song_due || (searching && view->rec_seed_browser.loading);
    scene->add_song_count = 0;

    if (!pending && searching && !view->rec_seed_browser.error[0]) {
        scene->add_song_count = app_rec_seed_items(scene->add_song_items, 7);
    } else if (!pending && !searching) {
        for (unsigned i = 0; i < view->recent_count && scene->add_song_count < 7; ++i) {
            const CatalogItem *track = &view->recent[i];

            if (!spotify_id_valid(track->id)) {
                continue;
            }

            RecSeedItem *item = &scene->add_song_items[scene->add_song_count++];
            item->kind = ITEM_TRACK;
            copy_utf8(item->id, sizeof(item->id), track->id);
            copy_utf8(item->title, sizeof(item->title), track->title);
            copy_utf8(item->detail, sizeof(item->detail), track->detail);
            copy_utf8(item->artwork, sizeof(item->artwork), track->artwork);
        }
    }

    unsigned rows = pending ? 4 : scene->add_song_count;

    for (unsigned i = 0; i < rows; ++i) {
        Rect row = {panel.x + 14, panel.y + 114 + i * 52, panel.w - 28, 48};
        SongAddState state =
            pending ? SONG_ADD_IDLE : song_add_state(scene, view, scene->add_song_items[i].id);
        scene->add_song_states[i] = state;
        scene_set_hit(scene, (HitId)(HIT_ADD_SONG_ROW_FIRST + i), row,
                      !pending && state != SONG_ADD_PENDING && state != SONG_ADD_DONE);
    }
}

void scene_layout_popups(Scene *scene, const View *view, float width, float height) {
    if (scene->setup_popup) {
        Rect panel = {width / 2 - 230, height / 2 - 170, 460, 340};
        bool keyed = view->engine != ENGINE_NEEDS_KEY && view->engine != ENGINE_OFF;
        scene->setup_panel = panel;

        scene_set_hit(scene, HIT_CLOSE_SETUP, (Rect){panel.x + panel.w - 44, panel.y + 16, 28, 28}, true);
        scene_set_hit(scene, HIT_SETUP_KEY, (Rect){panel.x + 32, panel.y + 248, 186, 44}, true);
        scene_set_hit(scene, HIT_SETUP_PASTE, (Rect){panel.x + 242, panel.y + 248, 186, 44}, true);
        scene_set_hit(scene, HIT_SETUP_FORGET, (Rect){panel.x + panel.w / 2 - 70, panel.y + 300, 140, 28},
                      keyed);
    }

    if (scene->confirm_remove_open) {
        Rect panel = {width / 2 - 200, height / 2 - 92, 400, 184};
        scene->confirm_panel = panel;
        scene_set_hit(scene, HIT_CONFIRM_CANCEL,
                      (Rect){panel.x + panel.w - 216, panel.y + panel.h - 56, 94, 36}, true);
        scene_set_hit(scene, HIT_CONFIRM_REMOVE,
                      (Rect){panel.x + panel.w - 112, panel.y + panel.h - 56, 92, 36}, true);
    }

    if (scene->playlist_picker_open) {
        unsigned rows = view->library[2].count < 8 ? view->library[2].count : 8;
        float h = 92.0f + (rows > 0 ? (float)rows * 44.0f : 44.0f);
        Rect panel = {width / 2 - 200, height / 2 - h * 0.5f, 400, h};
        scene->picker_panel = panel;
        scene_set_hit(scene, HIT_PICKER_CLOSE, (Rect){panel.x + panel.w - 40, panel.y + 16, 26, 26}, true);

        for (unsigned i = 0; i < rows; ++i) {
            scene_set_hit(scene, (HitId)(HIT_PICKER_ROW_FIRST + i),
                          (Rect){panel.x + 14, panel.y + 72 + (float)i * 44.0f, panel.w - 28, 40}, true);
        }
    }

    if (scene->add_song_open) {
        Rect panel = {width / 2 - 250, height / 2 - 250, 500, 500};
        scene->add_song_panel = panel;
        scene_set_hit(scene, HIT_ADD_SONG_CLOSE, (Rect){panel.x + panel.w - 40, panel.y + 16, 26, 26}, true);
        scene_set_hit(scene, HIT_ADD_SONG_SEARCH, (Rect){panel.x + 20, panel.y + 64, panel.w - 40, 36}, true);

        layout_song_picker(scene, view, panel);
    }

    if (scene->credits_open) {
        credits_dialog_layout(scene, view, width, height);
    }

    share_dialog_layout(scene, view, width, height);
    create_layout(scene, view);

    if (scene->menu.open) {
        for (unsigned i = 0; i < scene->menu.count && i < CONTEXT_MENU_LIMIT; ++i) {
            scene_set_hit(
                scene, (HitId)(HIT_CTX_FIRST + i),
                (Rect){scene->menu.rect.x + 4, scene->menu.rect.y + 6 + i * 34, scene->menu.rect.w - 8, 32},
                true);
        }
    }
}
