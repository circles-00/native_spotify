#include "scene.h"
#include "builder_scene.h"
#include "credits_dialog.h"
#include "share_dialog.h"
#include "create_dialog.h"
#include "lyrics_scene.h"

static Rect scrollbar_track(const Scene *scene, HitId id) {
    if (id == HIT_SCROLL_LIBRARY) {
        return (Rect){scene->sidebar.w - 5, scene->library_rows.y, 4, scene->library_rows.h};
    }

    if (id == HIT_SCROLL_PANEL) {
        if (scene->panel == PANEL_LYRICS) {
            return lyrics_scene_scroll_track(scene);
        }

        Rect panel = scene->side_panel;
        return (Rect){panel.x + panel.w - 5, panel.y + scene_queue_top(scene), 4,
                      panel.h - scene_queue_top(scene) - QUEUE_LIST_BOTTOM};
    }

    float top = scene->content.y + (!scene->home && scene->section == BROWSE_SEARCH ? 68 : 8);
    return (Rect){scene->content.x + scene->content.w - 10, top, 6,
                  scene->content.y + scene->content.h - 8 - top};
}

static Scroll *scrollbar_state(Scene *scene, HitId id) {
    return id == HIT_SCROLL_LIBRARY ? &scene->library_scroll
           : id == HIT_SCROLL_PANEL ? &scene->panel_scroll
                                    : &scene->main_scroll;
}

HitId scene_scrollbar_zone(const Scene *scene, float x, float y) {
    HitId tracks[] = {HIT_SCROLL_MAIN, HIT_SCROLL_LIBRARY, HIT_SCROLL_PANEL};

    for (unsigned i = 0; i < 3; ++i) {
        HitId id = tracks[i];
        Rect track = scrollbar_track(scene, id);
        bool hidden = id == HIT_SCROLL_MAIN && scene->panel != PANEL_NONE &&
                      scene->content.x + scene->content.w > scene->side_panel.x;

        if (!hidden && scene->hits[id].enabled && x >= track.x - 6 && x <= track.x + track.w + 4 &&
            y >= track.y && y <= track.y + track.h) {
            return id;
        }
    }

    return HIT_NONE;
}

bool scene_is_text_input(HitId id) {
    return id == HIT_SEARCH || id == HIT_LIST_FILTER || id == HIT_LIBRARY_FILTER ||
           id == HIT_CREATE_NAME || id == HIT_PLAYLIST_RENAME || id == HIT_CLIENT_ID || id == HIT_BUILDER_SEARCH ||
           id == HIT_ADD_SONG_SEARCH || id == HIT_CHAT_INPUT || id == HIT_CHAT_RECIPIENT_SEARCH ||
           id == HIT_SHARE_SEARCH;
}

void scene_motion(Scene *scene, float x) {
    if (scene_is_text_input(scene->dragging)) {
        scene->input_click_x = x;
        scene->input_drag_pending = true;
        return;
    }

    if (scene->dragging == HIT_BUILDER_SLIDER_DISCOVERY || scene->dragging == HIT_BUILDER_SLIDER_DIVERSITY ||
        scene->dragging == HIT_BUILDER_SLIDER_POPULARITY || scene->dragging == HIT_BUILDER_SLIDER_ERA) {
        builder_scene_drag_slider(scene, scene->dragging, x);
        return;
    }

    if (scene->dragging != HIT_SEEK && scene->dragging != HIT_VOLUME) {
        return;
    }

    const Rect rect = scene->hits[scene->dragging].rect;
    float fraction = (x - rect.x) / rect.w;

    if (fraction < 0) {
        fraction = 0;
    }

    if (fraction > 1) {
        fraction = 1;
    }

    if (scene->dragging == HIT_SEEK) {
        scene->draft.seek = (unsigned)(fraction * 1000);
    }

    if (scene->dragging == HIT_VOLUME) {
        unsigned previous = scene->draft.volume;
        scene->draft.volume = (unsigned)(fraction * 100.0f + 0.5f);

        if (scene->draft.volume != previous) {
            app_volume(scene->draft.volume);
        }
    }
}

static float clamp_edge(float value, float minimum, float maximum) {
    if (value > maximum) {
        value = maximum;
    }

    return value < minimum ? minimum : value;
}

static void resize_motion(Scene *scene, float x) {
    float edge = x - scene->resize_grab;

    if (scene->dragging == HIT_PANEL_RESIZE) {
        float maximum = scene_panel_max(scene->width, scene->sidebar.w);
        scene->panel_width = clamp_edge(scene->width - edge, PANEL_MIN_WIDTH, maximum);
        return;
    }

    scene->library_collapsed = edge < (LIBRARY_COLLAPSED_WIDTH + LIBRARY_MIN_WIDTH) / 2;

    if (!scene->library_collapsed) {
        scene->library_width = clamp_edge(edge, LIBRARY_MIN_WIDTH, scene_library_max(scene->width));
    }
}

void scene_pointer_motion(Scene *scene, float x, float y) {
    scene_motion(scene, x);

    if (scene_resize_hit(scene->dragging)) {
        resize_motion(scene, x);
        return;
    }

    if (scene->dragging == HIT_CREDITS_SCROLL) {
        scroll_drag(&scene->credits_scroll, credits_dialog_scroll_track(scene), y, scene->scroll_grab, 0);
        return;
    }

    if (scene->dragging < HIT_SCROLL_MAIN || scene->dragging > HIT_SCROLL_PANEL) {
        return;
    }

    Scroll *scroll = scrollbar_state(scene, scene->dragging);
    scroll_drag(scroll, scrollbar_track(scene, scene->dragging), y, scene->scroll_grab, 0);

    if (scene->dragging == HIT_SCROLL_LIBRARY) {
        scene->library_first = (unsigned)(scroll->offset / LIBRARY_ROW_HEIGHT);
        app_library_viewport(scene->library_first);
        return;
    }

    if (scene->dragging == HIT_SCROLL_PANEL) {
        if (scene->panel == PANEL_LYRICS) {
            scene->lyrics_follow = false;
            return;
        }

        scene->panel_first = (unsigned)(scroll->offset / QUEUE_ROW_HEIGHT);
        return;
    }

    if (scene->home) {
        scene->home_scroll = scroll->offset;
        return;
    }

    if (scene->section == BROWSE_SEARCH) {
        scene->search_scroll = scroll->offset;
    }

    if (scene->main_row_height > 0 && scene->main_columns > 0) {
        float origin = scene->main_origin;
        float row_offset = scroll->offset > origin ? scroll->offset - origin : 0;
        scene->first_row = (unsigned)(row_offset / scene->main_row_height) * scene->main_columns;
        app_viewport(scene->first_row);
    }
}

void scene_press(Scene *scene, const View *view, float x, float y, uint64_t now) {
    (void)view;

    if (scene->create_mode != CREATE_CLOSED && !scene_contains(scene->create_panel, x, y)) {
        create_close(scene);
        return;
    }

    if (scene->menu.open && !scene_contains(scene->menu.rect, x, y)) {
        scene->menu.open = false;
        return;
    }

    HitId target = scene_hit(scene, x, y);

    if (target != HIT_SEARCH && target != HIT_SEARCH_CLEAR &&
        !scene_contains(scene->search_history_panel, x, y)) {
        scene->search_history_open = false;
        scene->search_history_scroll = (Scroll){0};
    }

    if (scene->credits_open && !scene_contains(scene->credits_panel, x, y)) {
        credits_dialog_close(scene);
        return;
    }

    if (scene->share_open && !scene_contains(scene->share_panel, x, y)) {
        share_dialog_close(scene);
        return;
    }

    if (scene->setup_popup && !scene_contains(scene->setup_panel, x, y)) {
        scene->setup_popup = false;
        return;
    }

    if (scene->create_mode == CREATE_CLOSED && !scene->add_song_open && !scene->credits_open &&
        (target < HIT_SCROLL_MAIN || target > HIT_SCROLL_PANEL) && !scene_resize_hit(target)) {
        HitId bar = scene_scrollbar_zone(scene, x, y);

        if (bar != HIT_NONE) {
            target = bar;
        }
    }

    scene->keyboard_focus = false;
    scene->pressed = target;
    scene->pressed_song_art = scene_contains(scene_song_art(scene, target), x, y);
    scene->double_click =
        scene->last_click == target && now >= scene->click_ms && now - scene->click_ms < 350;
    scene->last_click = target;
    scene->click_ms = now;
    scene->focus = target;

    if (scene_is_text_input(target)) {
        if (scene->double_click) {
            scene_select_input_all(scene);
            scene->input_click_pending = false;
            scene->input_drag_pending = false;
        } else {
            scene->select_all = false;
            scene->input_click_x = x;
            scene->input_click_pending = true;
            scene->input_drag_pending = false;
            scene->dragging = target;
        }
    } else {
        scene->select_all = false;
        scene->input_click_pending = false;
        scene->input_drag_pending = false;
    }

    scene_hover(scene, target, now);

    if (target == HIT_SEEK || target == HIT_VOLUME || target == HIT_BUILDER_SLIDER_DISCOVERY ||
        target == HIT_BUILDER_SLIDER_DIVERSITY || target == HIT_BUILDER_SLIDER_POPULARITY ||
        target == HIT_BUILDER_SLIDER_ERA) {
        scene->dragging = target;
        scene_motion(scene, x);
        return;
    }

    if (scene_resize_hit(target)) {
        float edge = target == HIT_PANEL_RESIZE ? scene->side_panel.x : scene->sidebar.x + scene->sidebar.w;
        scene->dragging = target;
        scene->focus = HIT_NONE;
        scene->resize_grab = x - edge;
        return;
    }

    if (target == HIT_CREDITS_SCROLL) {
        Rect thumb = scene->hits[target].rect;
        scene->dragging = target;
        scene->scroll_grab = y >= thumb.y && y <= thumb.y + thumb.h ? y - thumb.y : thumb.h * .5f;
        scene_pointer_motion(scene, x, y);
        return;
    }

    if (target >= HIT_SCROLL_MAIN && target <= HIT_SCROLL_PANEL) {
        Rect thumb = scene->hits[target].rect;
        scene->dragging = target;
        scene->scroll_grab = y >= thumb.y && y <= thumb.y + thumb.h ? y - thumb.y : thumb.h * .5f;
        scene_pointer_motion(scene, x, y);
        return;
    }
}

void scene_release(Scene *scene, const View *view, float x, float y) {
    if (scene->dragging == HIT_SEEK) {
        app_seek(scene->draft.seek);
    }

    if (scene->dragging == HIT_VOLUME && view->playback.volume_percent != (int)scene->draft.volume) {
        app_volume(scene->draft.volume);
    }

    if (scene_resize_hit(scene->dragging)) {
        scene_save_layout(scene);
    }

    if ((scene->dragging == HIT_NONE || scene_is_text_input(scene->dragging)) &&
        scene->pressed == scene_hit(scene, x, y)) {
        scene_activate(scene, view, scene->pressed);

        bool art = scene->pressed_song_art && scene_contains(scene_song_art(scene, scene->pressed), x, y);

        if ((scene->double_click || art) && scene->pressed >= HIT_ROW_FIRST &&
            scene->pressed <= HIT_ROW_LAST) {
            const CatalogItem *item =
                list_row(&view->list, scene->first_row + (unsigned)(scene->pressed - HIT_ROW_FIRST));

            if (item && item_can_play(item) && scene->section == BROWSE_QUEUE &&
                scene_queued(view, item->id)) {
                app_play_queued(item->id);
            } else if (item && item_can_play(item)) {
                app_open_item(item);
            }
        }

        if (art && !scene->double_click && scene->pressed >= HIT_POPULAR_FIRST &&
            scene->pressed <= HIT_POPULAR_LAST) {
            app_play_popular((unsigned)(scene->pressed - HIT_POPULAR_FIRST));
        }

        if (art && scene->pressed >= HIT_QUEUE_ROW_FIRST && scene->pressed <= HIT_QUEUE_ROW_LAST) {
            unsigned index =
                scene_queue_item(view, scene->panel_first + (unsigned)(scene->pressed - HIT_QUEUE_ROW_FIRST));

            const CatalogItem *item = queue_row(&view->queue, index);

            if (item && index < view->queue.queued) {
                app_play_queued(item->id);
            } else if (item) {
                app_play_upcoming(item);
            }
        }
    }

    scene->dragging = HIT_NONE;
    scene->pressed = HIT_NONE;
    scene->pressed_song_art = false;
}
