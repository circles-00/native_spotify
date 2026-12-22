#include "scene_input_internal.h"
#include "collection_scene.h"
#include "credits_dialog.h"
#include "share_dialog.h"
#include "create_dialog.h"
#include "profile_people_scene.h"
#include "profile_scene.h"
#include "platform.h"

bool scene_key_mods(Scene *scene, const View *view, SceneKey key, bool shift, bool ctrl) {
    if (key == KEY_ESCAPE && scene->create_mode != CREATE_CLOSED) {
        create_close(scene);
        return true;
    }

    if (key == KEY_ESCAPE) {
        if (scene->credits_open) {
            credits_dialog_close(scene);
            return true;
        }

        if (scene->share_open) {
            share_dialog_close(scene);
            return true;
        }

        if (scene->playlist_picker_open) {
            scene->playlist_picker_open = false;
            return true;
        }

        if (scene->add_song_open) {
            scene->add_song_open = false;
            scene->add_song_due = 0;
            scene->focus = HIT_NONE;
            return true;
        }

        if (scene->confirm_remove_open) {
            scene->confirm_remove_open = false;
            return true;
        }

        if (scene->playlist_editing) {
            scene->playlist_editing = false;
            scene->focus = HIT_NONE;
            return true;
        }
        scene->select_all = false;
        scene->input_click_pending = false;

        if (scene->menu.open) {
            scene->menu.open = false;
            return true;
        }

        if (scene->search_history_open) {
            scene->search_history_open = false;
            scene->focus = HIT_NONE;
            return true;
        }

        if (scene->lyrics_fullscreen && !scene->setup_popup) {
            scene_activate(scene, view, HIT_LYRICS_FULLSCREEN);
            scene->focus = HIT_LYRICS_FULLSCREEN;
            return true;
        }

        if (scene->panel == PANEL_LYRICS && scene->setup_popup) {
            scene->setup_popup = false;
            return true;
        }

        if (scene->focus == HIT_CHAT_INPUT || scene->focus == HIT_CHAT_RECIPIENT_SEARCH) {
            scene->focus = HIT_NONE;
            return true;
        }

        scene->panel = PANEL_NONE;
        app_queue_visible(false);
        app_lyrics_visible(false);
        app_devices_visible(false);
        app_friends_visible(false);
        app_chat_visible(false);
        scene->setup_popup = false;
        scene->focus = HIT_NONE;
        return true;
    }

    if (key == KEY_TAB) {
        for (unsigned i = 1; i < HIT_COUNT; ++i) {
            int next = ((int)scene->focus + (shift ? -(int)i : (int)i) + HIT_COUNT) % HIT_COUNT;

            if (scene->create_mode != CREATE_CLOSED &&
                (next < HIT_CREATE_PLAYLIST || next > HIT_CREATE_CLOSE)) {
                continue;
            }

            if (scene->credits_open && (next < HIT_CREDITS_CLOSE || next > HIT_CREDITS_ARTIST_LAST)) {
                continue;
            }

            if (scene->share_open && (next < HIT_SHARE_CLOSE || next > HIT_SHARE_ROW_LAST)) {
                continue;
            }

            if (scene->add_song_open && (next < HIT_ADD_SONG_CLOSE || next > HIT_ADD_SONG_ROW_LAST)) {
                continue;
            }

            if (scene->hits[next].enabled && (next < HIT_QUEUE_ROW_FIRST || next > HIT_QUEUE_ROW_LAST) &&
                !scene_resize_hit((HitId)next)) {
                scene->keyboard_focus = true;
                scene->focus = (HitId)next;
                scene->search_history_open =
                    next == HIT_SEARCH || next == HIT_SEARCH_CLEAR || next >= HIT_HISTORY_FIRST;

                if (next == HIT_SEARCH || next == HIT_LIST_FILTER || next == HIT_LIBRARY_FILTER ||
                    next == HIT_CLIENT_ID || next == HIT_BUILDER_SEARCH) {
                    scene_select_input_all(scene);
                } else {
                    scene->select_all = false;
                }

                return true;
            }
        }
    }

    if (scene_edit_key(scene, view, key, shift, ctrl)) {
        return true;
    }

    if (scene->create_mode != CREATE_CLOSED) {
        if ((key == KEY_ENTER || key == KEY_SPACE) && scene->focus != HIT_CREATE_NAME) {
            scene_activate(scene, view, scene->focus);
            return true;
        }

        return false;
    }

    if (key == KEY_SPACE) {
        if (scene->login_screen || scene->intro_screen || scene->setup_popup || scene->menu.open) {
            return false;
        }

        app_action(ACTION_TOGGLE_PLAYBACK);
        return true;
    }

    if ((scene->focus == HIT_SEEK || scene->focus == HIT_VOLUME) && (key == KEY_LEFT || key == KEY_RIGHT)) {
        unsigned *value = scene->focus == HIT_SEEK ? &scene->draft.seek : &scene->draft.volume;
        unsigned previous = *value;
        unsigned maximum = scene->focus == HIT_SEEK ? 1000 : 100;
        int next = (int)*value + (key == KEY_LEFT ? -5 : 5);
        *value = next < 0 ? 0 : (unsigned)next > maximum ? maximum : (unsigned)next;

        if (scene->focus == HIT_VOLUME && *value != previous && scene->hits[HIT_VOLUME].enabled) {
            app_volume(*value);
        }

        return true;
    }

    if ((key == KEY_UP || key == KEY_DOWN) && scene->credits_open) {
        credits_dialog_wheel(scene, key == KEY_DOWN ? 1.0f : -1.0f, 1, false);
        return true;
    }

    if ((key == KEY_UP || key == KEY_DOWN) && scene->panel == PANEL_LYRICS &&
        (scene->lyrics_fullscreen || scene->focus == HIT_LYRICS || scene->focus == HIT_LYRICS_FULLSCREEN ||
         (scene->focus >= HIT_LYRICS_FOLLOW && scene->focus <= HIT_LYRIC_LAST))) {
        scene->over_panel = true;
        scene_wheel(scene, view, key == KEY_UP ? 1 : -1, 1, false);
        return true;
    }

    if ((key == KEY_UP || key == KEY_DOWN) && !scene->home && view->list.count &&
        (!profile_page(scene->section) || scene->profile_playlists_full)) {
        unsigned count =
            scene->section == BROWSE_SEARCH && scene->search_filter == SEARCH_ALL && view->list.count > 4
                ? 4
                : view->list.count;
        int next = view->list.selected + (key == KEY_UP ? -1 : 1);

        if (next < 0) {
            next = 0;
        }

        if ((unsigned)next >= count) {
            next = (int)count - 1;
        }

        app_select(next);

        unsigned slot = (unsigned)next >= scene->first_row ? (unsigned)next - scene->first_row : 0;
        scene->focus = (HitId)(HIT_ROW_FIRST + (slot < ROW_SLOTS ? slot : ROW_SLOTS - 1));
        return true;
    }

    if (key == KEY_ENTER || key == KEY_SPACE) {
        if (scene->focus == HIT_SEEK) {
            app_seek(scene->draft.seek);
        }

        if (scene->focus == HIT_VOLUME) {
            app_volume(scene->draft.volume);
        }

        if (scene->focus >= HIT_ROW_FIRST && scene->focus <= HIT_ROW_LAST) {
            if (profile_people_page(scene->section)) {
                scene_activate(scene, view, scene->focus);
                return true;
            }

            const CatalogItem *item =
                list_row(&view->list, scene->first_row + (unsigned)(scene->focus - HIT_ROW_FIRST));

            if (item &&
                (item->kind == ITEM_ALBUM || item->kind == ITEM_PLAYLIST || item->kind == ITEM_ARTIST)) {
                scene_activate(scene, view, scene->focus);
                return true;
            }

            if (item && scene->section == BROWSE_SEARCH && view->list.request.kind == BROWSE_SEARCH) {
                app_search_history_add(item);
            }

            app_activate();
        }

        if (scene->focus < HIT_ROW_FIRST || scene->focus > HIT_ROW_LAST) {
            scene_activate(scene, view, scene->focus);
        }

        return true;
    }

    return false;
}

bool scene_key(Scene *scene, const View *view, SceneKey key, bool shift) {
    return scene_key_mods(scene, view, key, shift, false);
}

void scene_scroll(Scene *scene, const View *view, int direction) {
    scene_wheel(scene, view, (float)direction, 3, false);
}

static float wheel_distance(float notches, unsigned lines, bool page, float row, float viewport) {
    return notches * (page ? viewport : lines * row);
}

static void animate_scroll(Scene *scene, const Scroll *scroll, uint64_t now) {
    if (scroll->active) {
        scene->last_ms = now;
        scene->animating = true;
    }
}

void scene_wheel(Scene *scene, const View *view, float notches, unsigned lines, bool page) {
    if (scene->create_mode != CREATE_CLOSED) {
        return;
    }

    if (scene->credits_open) {
        if (notches && (page || lines)) {
            credits_dialog_wheel(scene, notches, lines, page);
        }

        return;
    }

    if (scene->setup_popup || !notches || (!page && !lines)) {
        return;
    }

    uint64_t now = scene->last_ms ? scene->last_ms : platform_milliseconds();
    const bool smooth = scene->last_ms != 0;

    if (scene->over_search_history && scene->search_history_open) {
        Scroll *scroll = &scene->search_history_scroll;
        float target = scroll->active ? scroll->target : scroll->offset;
        scroll_to(scroll, target + wheel_distance(notches, lines, page, HISTORY_ROW_HEIGHT, scroll->viewport),
                  now, smooth);
        scene->animating = scene->animating || scroll->active;
        return;
    }

    if (scene->hot == HIT_VOLUME && scene->hits[HIT_VOLUME].enabled) {
        int change = (int)(-notches * 5 + (notches < 0 ? .5f : -.5f));
        int next = (int)scene->draft.volume + change;
        scene->draft.volume = next < 0 ? 0 : next > 100 ? 100 : (unsigned)next;

        if (change) {
            app_volume(scene->draft.volume);
        }

        return;
    }

    if (scene->over_panel && scene->panel == PANEL_DEVICES) {
        int count = (int)view->devices.count + (view->engine != ENGINE_READY);
        int max = count > (int)scene->device_visible ? count - (int)scene->device_visible : 0;
        float distance = wheel_distance(notches, lines, page, 1, (float)scene->device_visible);
        int next = (int)scene->device_first + (int)(distance + (distance < 0 ? -.5f : .5f));
        scene->device_first = next < 0 ? 0 : next > max ? (unsigned)max : (unsigned)next;
        return;
    }

    if (scene->over_panel && scene->panel != PANEL_NONE) {
        if (scene->panel == PANEL_LYRICS && scene->panel_scroll.extent > scene->panel_scroll.viewport) {
            Scroll *scroll = &scene->panel_scroll;
            scene->lyrics_follow = false;
            float target = scroll->active ? scroll->target : scroll->offset;
            scroll_to(scroll, target + wheel_distance(notches, lines, page, 36, scroll->viewport), now,
                      smooth);
            scene->animating = scene->animating || scroll->active;
        } else if (scene->panel == PANEL_QUEUE && !scene->panel_recent) {
            float target =
                (scene->panel_scroll.active ? scene->panel_scroll.target : scene->panel_scroll.offset) +
                wheel_distance(notches, lines, page, QUEUE_ROW_HEIGHT, scene->panel_scroll.viewport);
            scroll_to(&scene->panel_scroll, target, now, smooth);
            scene->panel_first = (unsigned)(scene->panel_scroll.offset / QUEUE_ROW_HEIGHT);

            animate_scroll(scene, &scene->panel_scroll, now);
        } else if (scene->panel == PANEL_FRIENDS &&
                   scene->panel_scroll.extent > scene->panel_scroll.viewport) {
            float target =
                (scene->panel_scroll.active ? scene->panel_scroll.target : scene->panel_scroll.offset) +
                wheel_distance(notches, lines, page, FRIEND_ROW_HEIGHT, scene->panel_scroll.viewport);
            scroll_to(&scene->panel_scroll, target, now, smooth);
            scene->panel_first = (unsigned)(scene->panel_scroll.offset / FRIEND_ROW_HEIGHT);

            animate_scroll(scene, &scene->panel_scroll, now);
        } else if (scene->panel == PANEL_MESSAGES &&
                   scene->panel_scroll.extent > scene->panel_scroll.viewport) {
            // NOTE: The inbox scrolls by rows; a conversation has variable heights, so the inbox row
            // index is only used while the inbox is showing.
            float target =
                (scene->panel_scroll.active ? scene->panel_scroll.target : scene->panel_scroll.offset) +
                wheel_distance(notches, lines, page, CHAT_ROW_HEIGHT * 0.6f, scene->panel_scroll.viewport);
            scroll_to(&scene->panel_scroll, target, now, smooth);
            scene->panel_first = (unsigned)(scene->panel_scroll.offset / CHAT_ROW_HEIGHT);

            animate_scroll(scene, &scene->panel_scroll, now);
        }

        return;
    }

    if (scene->over_library) {
        float target =
            (scene->library_scroll.active ? scene->library_scroll.target : scene->library_scroll.offset) +
            wheel_distance(notches, lines, page, LIBRARY_ROW_HEIGHT, scene->library_scroll.viewport);
        scroll_to(&scene->library_scroll, target, now, smooth);
        scene->library_first = (unsigned)(scene->library_scroll.offset / LIBRARY_ROW_HEIGHT);
        app_library_viewport(scene->library_first);

        animate_scroll(scene, &scene->library_scroll, now);

        return;
    }

    if (scene->home) {
        float target = (scene->main_scroll.active ? scene->main_scroll.target : scene->main_scroll.offset) +
                       wheel_distance(notches, lines, page, 32, scene->main_scroll.viewport);
        scroll_to(&scene->main_scroll, target, now, smooth);
        scene->home_scroll = scene->main_scroll.offset;

        animate_scroll(scene, &scene->main_scroll, now);

        return;
    }

    if (scene->section == BROWSE_SEARCH && scene->search_filter == SEARCH_ALL) {
        float target = (scene->main_scroll.active ? scene->main_scroll.target : scene->main_scroll.offset) +
                       wheel_distance(notches, lines, page, 32, scene->main_scroll.viewport);
        scroll_to(&scene->main_scroll, target, now, smooth);
        scene->search_scroll = scene->main_scroll.offset;

        animate_scroll(scene, &scene->main_scroll, now);

        return;
    }

    if (!view->list.count && scene->section != BROWSE_SETTINGS && !collection_page(scene->section) &&
        !profile_people_page(scene->section)) {
        return;
    }

    float row = scene->main_row_height > 0 ? scene->main_row_height : 56.0f;
    float delta = wheel_distance(notches, lines, page, scene->main_columns > 1 ? row / 3 : row,
                                 scene->main_scroll.viewport);
    float target =
        (scene->main_scroll.active ? scene->main_scroll.target : scene->main_scroll.offset) + delta;
    scroll_to(&scene->main_scroll, target, now, smooth);

    if (scene->main_row_height > 0 && scene->main_columns > 0) {
        float origin = scene->main_origin;
        float row_offset = scene->main_scroll.offset > origin ? scene->main_scroll.offset - origin : 0;
        scene->first_row = (unsigned)(row_offset / scene->main_row_height) * scene->main_columns;
        unsigned total = profile_people_page(scene->section)
                             ? (view->profile_people.loaded ? view->profile_people.filtered_total : 0)
                             : view->list.count;

        if (scene->first_row > total) {
            scene->first_row = total;
        }

        app_viewport(scene->first_row);
    }

    animate_scroll(scene, &scene->main_scroll, now);
}
