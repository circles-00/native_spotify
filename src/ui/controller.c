#include "controller.h"
#include "artwork_cache.h"
#include "frame_pacing.h"
#include "scene_internal.h"
#include "ui.h"
#include <stdlib.h>
#include <string.h>

static bool needs_resnapshot(const Scene *scene, const View *view) {
    return scene->first_row < view->list.first ||
           (scene->first_row + ROW_SLOTS > view->list.first + view->list.rows_count &&
            view->list.first + view->list.rows_count < view->list.count) ||
           scene->first_row < view->profile_people.first ||
           (scene->first_row + ROW_SLOTS > view->profile_people.first + view->profile_people.rows_count &&
            view->profile_people.first + view->profile_people.rows_count <
                (view->profile_people.loaded ? view->profile_people.filtered_total : 0)) ||
           scene->library_first < view->playlists.first ||
           (scene->library_first + 24 > view->playlists.first + view->playlists.rows_count &&
            view->playlists.first + view->playlists.rows_count < view->playlists.count);
}

static bool queue_needs_resnapshot(const Scene *scene, const View *view) {
    unsigned slots = scene_queue_slots(view);

    if (scene->panel != PANEL_QUEUE || scene->panel_recent || scene->panel_first >= slots) {
        return false;
    }

    unsigned last = scene->panel_first + QUEUE_VISIBLE_SLOTS - 1;

    if (last >= slots) {
        last = slots - 1;
    }

    unsigned first = scene_queue_item(view, scene->panel_first);
    unsigned final = scene_queue_item(view, last);
    return (first != QUEUE_HEADING && !queue_row(&view->queue, first)) ||
           (final != QUEUE_HEADING && !queue_row(&view->queue, final));
}

static View *controller_snapshot(UiController *controller) {
    if (!controller->snapshot) {
        controller->snapshot = calloc(1, sizeof(*controller->snapshot));

        if (!controller->snapshot) {
            return NULL;
        }
    }

    app_snapshot_into(controller->snapshot);
    return controller->snapshot;
}

void ui_controller_init(UiController *controller, uint64_t now) {
    scene_init(&controller->scene);
    controller->pointer_inside = false;
    controller->snapshot = NULL;
    controller->artwork_scope = 0;
    controller->scene.last_ms = now;
    controller->zoom_percent = app_zoom_percent();
    controller->refresh_hz = 60;
    controller->frame_interval_ns = frame_pacing_period_ns(60, app_frame_rate_mode());
}

void ui_controller_set_refresh_rate(UiController *controller, unsigned refresh_hz) {
    if (refresh_hz < 24 || refresh_hz > 1000) {
        refresh_hz = 60;
    }

    if (controller->refresh_hz != refresh_hz) {
        controller->refresh_hz = refresh_hz;
    }

    controller->frame_interval_ns = frame_pacing_period_ns(controller->refresh_hz, app_frame_rate_mode());
}

uint64_t ui_controller_frame_interval_ns(const UiController *controller) {
    return controller->frame_interval_ns;
}

// direction > 0 zooms in, < 0 zooms out and 0 restores 100%. Returns true when
// the zoom changed, so the platform must recompute the logical viewport.
bool ui_controller_zoom(UiController *controller, int direction) {
    int next = scene_zoom_step(controller->zoom_percent, direction);

    if (next == controller->zoom_percent) {
        return false;
    }

    controller->zoom_percent = next;
    app_set_zoom_percent(next);

    return true;
}

int ui_controller_zoom_percent(const UiController *controller) {
    return controller->zoom_percent;
}

void ui_controller_destroy(UiController *controller) {
    if (!controller) {
        return;
    }

    free(controller->snapshot);
    controller->snapshot = NULL;
}

bool ui_controller_is_editing(const UiController *controller) {
    if (controller->scene.intro_screen || controller->scene.lyrics_fullscreen) {
        return false;
    }

    if (controller->scene.login_screen) {
        return controller->scene.focus == HIT_CLIENT_ID;
    }

    // NOTE: The client ID field only accepts text on the login screen.
    return controller->scene.focus != HIT_CLIENT_ID && scene_is_text_input(controller->scene.focus);
}

UiCursor ui_controller_cursor(const UiController *controller) {
    const Scene *scene = &controller->scene;
    bool chrome_hidden = scene->lyrics_fullscreen && scene->lyrics_hide_bar_enabled &&
                         scene->player_bar_reveal <= 0.0f && scene->player_bar_hide_at == 0 &&
                         scene->dragging == HIT_NONE;

    if (chrome_hidden) {
        return UI_CURSOR_NONE;
    }

    if (scene_resize_hit(controller->scene.dragging) || scene_resize_hit(controller->scene.hot)) {
        return UI_CURSOR_RESIZE;
    }

    if (scene_is_text_input(controller->scene.hot)) {
        return UI_CURSOR_IBEAM;
    }

    if (controller->snapshot && scene_song_heart_unknown(scene, controller->snapshot, scene->hot)) {
        return UI_CURSOR_NOT_ALLOWED;
    }

    if (controller->scene.hot != HIT_NONE) {
        return UI_CURSOR_HAND;
    }

    return UI_CURSOR_ARROW;
}

static void remember_pointer(UiController *controller, float x, float y) {
    controller->pointer_inside = true;
    controller->pointer_x = x;
    controller->pointer_y = y;
    controller->scene.pointer_inside = true;
    controller->scene.pointer_x = x;
    controller->scene.pointer_y = y;
    controller->scene.keyboard_focus = false;
}

static void refresh_hover(UiController *controller) {
    Scene *scene = &controller->scene;

    if (controller->pointer_inside && !scene->keyboard_focus && scene->dragging == HIT_NONE) {
        HitId target = scene_hit(scene, controller->pointer_x, controller->pointer_y);
        scene_hover(scene, target, scene->last_ms);
    }
}

static uint64_t hash_bytes(uint64_t hash, const void *data, size_t size) {
    const unsigned char *bytes = data;

    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }

    return hash;
}

uint64_t ui_controller_artwork_scope(const Scene *scene, const View *view) {
    const BrowseRequest *request = &view->list.request;
    uint64_t hash = 14695981039346656037ull;
    unsigned page[3] = {scene->home, (unsigned)scene->section, (unsigned)request->kind};

    hash = hash_bytes(hash, page, sizeof(page));

    if (scene->home) {
        return hash;
    }

    hash = hash_bytes(hash, request->id, strlen(request->id));
    hash = hash_bytes(hash, "/", 1);
    hash = hash_bytes(hash, request->query, strlen(request->query));
    return hash;
}

void ui_controller_layout(UiController *controller, float width, float height) {
    View *view = controller_snapshot(controller);

    if (!view) {
        return;
    }

    artwork_reset(view->session_revision);
    controller->frame_interval_ns =
        frame_pacing_period_ns(controller->refresh_hz, view->settings.frame_rate_mode);
    scene_layout(&controller->scene, view, width, height);

    if (queue_needs_resnapshot(&controller->scene, view)) {
        app_snapshot_into(view);
        scene_layout(&controller->scene, view, width, height);
    }

    refresh_hover(controller);
}

void ui_controller_draw(UiController *controller, float width, float height, Canvas *canvas) {
    View *view = controller_snapshot(controller);

    if (!view) {
        return;
    }

    artwork_reset(view->session_revision);
    controller->frame_interval_ns =
        frame_pacing_period_ns(controller->refresh_hz, view->settings.frame_rate_mode);
    scene_layout(&controller->scene, view, width, height);

    bool queue_changed = queue_needs_resnapshot(&controller->scene, view);

    if (queue_changed || needs_resnapshot(&controller->scene, view)) {
        app_snapshot_into(view);
    }

    if (queue_changed) {
        scene_layout(&controller->scene, view, width, height);
    }

    refresh_hover(controller);
    scene_draw(&controller->scene, view, canvas);
    uint64_t scope = ui_controller_artwork_scope(&controller->scene, view);

    // NOTE: Covers stay in the bounded artwork cache across pages so going back shows them
    // without another download; the cache evicts the oldest off-screen entries when full.
    if (scope != controller->artwork_scope) {
        controller->artwork_scope = scope;
    }
}

bool ui_controller_tick(UiController *controller, uint64_t now) {
    if (!controller->scene.animating) {
        return false;
    }

    return scene_tick(&controller->scene, now);
}

void ui_controller_scroll(UiController *controller, float x, float y, int direction, uint64_t now) {
    ui_controller_wheel(controller, x, y, (float)direction, UI_WHEEL_LINES, false, now);
}

void ui_controller_wheel(UiController *controller, float x, float y, float notches, unsigned lines, bool page,
                         uint64_t now) {
    remember_pointer(controller, x, y);
    View *view = controller_snapshot(controller);

    if (!view) {
        return;
    }

    Scene *scene = &controller->scene;

    if (scene->animating) {
        scene_tick(scene, now);
    }

    scene->last_ms = now;
    scene_hover(scene, scene_hit(scene, x, y), now);
    scene->over_search_history = scene_contains(scene->search_history_panel, x, y);
    scene->over_panel = scene->panel != PANEL_NONE && scene_contains(scene->side_panel, x, y);
    scene->over_library =
        x < scene->sidebar.x + scene->sidebar.w && y >= scene->sidebar.y && y < scene->player.y;
    scene_wheel(scene, view, notches, lines, page);
}

bool ui_controller_motion(UiController *controller, float x, float y, uint64_t now, bool *cursor_changed) {
    Scene *scene = &controller->scene;
    UiCursor cursor_before = ui_controller_cursor(controller);
    HitId target = scene_hit(scene, x, y);
    bool hot_changed = scene->hot != target;
    bool changed = hot_changed || scene->dragging != HIT_NONE || scene->keyboard_focus;
    remember_pointer(controller, x, y);

    if (scene->lyrics_fullscreen && scene->lyrics_hide_bar_enabled) {
        bool over_controls = scene_contains(scene->lyrics_controls, x, y);
        bool over_header = y < 56.0f;
        bool over_chrome = scene->player_bar_reveal > 0.05f && (over_controls || over_header);

        if (scene->player_bar_reveal < 1.0f || scene->player_bar_hover != over_chrome) {
            changed = true;
        }

        scene->player_bar_hover = over_chrome;
        scene->player_bar_hide_at = over_chrome ? 0 : now + LYRICS_CHROME_IDLE_MS;

        if (!scene->animating) {
            scene->last_ms = now;
        }

        scene->animating = true;
    }

    if (scene->dragging != HIT_NONE) {
        scene_pointer_motion(scene, x, y);
    }

    scene_hover(scene, target, now);

    if (scene->lyrics_fullscreen) {
        float volume_target = scene_lyrics_volume_wanted(scene) ? 1.0f : 0.0f;

        if (scene->lyrics_volume_open != volume_target) {
            if (!scene->animating) {
                scene->last_ms = now;
            }

            scene->animating = true;
            changed = true;
        }
    }

    if (cursor_changed) {
        *cursor_changed = hot_changed || cursor_before != ui_controller_cursor(controller);
    }

    return changed;
}

void ui_controller_leave(UiController *controller, uint64_t now) {
    Scene *scene = &controller->scene;
    controller->pointer_inside = false;
    scene->pointer_inside = false;
    scene->player_bar_hover = false;

    if (scene->lyrics_fullscreen && scene->lyrics_hide_bar_enabled && scene->player_bar_reveal > 0.0f) {
        if (scene->player_bar_hide_at == 0) {
            scene->player_bar_hide_at = now + 650;
        }

        if (!scene->animating) {
            scene->last_ms = now;
        }

        scene->animating = true;
    }

    scene_hover(scene, HIT_NONE, now);
}

bool ui_controller_press(UiController *controller, float x, float y, uint64_t now) {
    remember_pointer(controller, x, y);
    View *view = controller_snapshot(controller);

    if (!view) {
        return false;
    }

    scene_press(&controller->scene, view, x, y, now);
    return controller->scene.dragging != HIT_NONE;
}

void ui_controller_release(UiController *controller, float x, float y, uint64_t now) {
    remember_pointer(controller, x, y);
    View *view = controller_snapshot(controller);

    if (!view) {
        return;
    }

    scene_pointer_motion(&controller->scene, x, y);
    scene_release(&controller->scene, view, x, y);

    if (controller->scene.entrance == 0) {
        controller->scene.last_ms = now;
    }
}

void ui_controller_context_press(UiController *controller, float x, float y) {
    View *view = controller_snapshot(controller);

    if (!view) {
        return;
    }

    scene_context_press(&controller->scene, view, x, y);
}

UiShortcutResult ui_controller_shortcut(UiController *controller, char key, bool ctrl) {
    if (key >= 'A' && key <= 'Z') {
        key = (char)(key - 'A' + 'a');
    }

    Scene *scene = &controller->scene;

    if (scene->create_mode != CREATE_CLOSED && (!ctrl || key == 'l')) {
        return UI_SHORTCUT_NONE;
    }

    if (!ctrl) {
        if (key == 'f' && !ui_controller_is_editing(controller) && !scene->login_screen &&
            !scene->intro_screen && !scene->setup_popup && !scene->menu.open && !scene->confirm_remove_open &&
            !scene->playlist_picker_open && !scene->add_song_open && !scene->credits_open &&
            !scene->share_open && scene->panel == PANEL_LYRICS) {
            View *view = controller_snapshot(controller);

            if (view) {
                scene_activate(scene, view, HIT_LYRICS_FULLSCREEN);
            }

            return UI_SHORTCUT_HANDLED;
        }

        return UI_SHORTCUT_NONE;
    }

    if (key == 'l') {
        if (!scene->login_screen && !scene->lyrics_fullscreen) {
            scene->focus = HIT_SEARCH;
            scene_select_input_all(scene);
            scene->search_history_open = true;
        }

        return UI_SHORTCUT_HANDLED;
    }

    if (scene->setup_popup && key == 'v') {
        ui_paste_engine_key();
        return UI_SHORTCUT_HANDLED;
    }

    if (ui_controller_is_editing(controller)) {
        if (key == 'a') {
            scene_select_input_all(scene);
            return UI_SHORTCUT_HANDLED;
        }

        if (key == 'c') {
            return UI_SHORTCUT_COPY_SEARCH;
        }

        if (key == 'x') {
            return UI_SHORTCUT_CUT_SEARCH;
        }

        if (key == 'u' && scene->focus == HIT_CREATE_NAME) {
            scene->create_name[0] = 0;
            scene->create_input = (InputState){0};
            scene->select_all = false;
            return UI_SHORTCUT_HANDLED;
        }

        if (key == 'u' && scene->focus == HIT_CLIENT_ID) {
            scene->client_id[0] = 0;
            scene->client_id_input = (InputState){0};
            scene->select_all = false;
            return UI_SHORTCUT_HANDLED;
        }

        if (key == 'u' && scene->focus == HIT_BUILDER_SEARCH) {
            scene->builder_search[0] = 0;
            scene->builder_search_input = (InputState){0};
            scene->select_all = false;
            scene->builder_search_due = 0;
            app_rec_seed_search("", scene->builder_search_filter);
            return UI_SHORTCUT_HANDLED;
        }

        if (key == 'u' && scene->focus == HIT_LIBRARY_FILTER) {
            scene->library_filter[0] = 0;
            scene->library_filter_input = (InputState){0};
            scene->select_all = false;
            scene->library_scroll = (Scroll){0};
            scene->library_first = 0;
            app_library_filter("");
            return UI_SHORTCUT_HANDLED;
        }

        if (key == 'u' && scene->focus == HIT_LIST_FILTER) {
            scene->list_filter[0] = 0;
            scene->filter_input = (InputState){0};
            scene->select_all = false;
            app_list_filter("");
            return UI_SHORTCUT_HANDLED;
        }

        if (key == 'u') {
            scene->query[0] = 0;
            scene->search_input = (InputState){0};
            scene->select_all = false;
            scene_query_changed(scene);
            return UI_SHORTCUT_HANDLED;
        }

        if (key == 'v') {
            return UI_SHORTCUT_PASTE_SEARCH;
        }
    }

    return UI_SHORTCUT_NONE;
}

bool ui_controller_copy(UiController *controller, char *out, size_t capacity, bool cut) {
    if (!ui_controller_is_editing(controller)) {
        return false;
    }

    return scene_copy(&controller->scene, out, capacity, cut);
}

bool ui_controller_take_clipboard(UiController *controller, char *out, size_t capacity) {
    Scene *scene = &controller->scene;

    if (!scene->clipboard_pending) {
        return false;
    }

    scene->clipboard_pending = false;
    copy_utf8(out, capacity, scene->clipboard);
    return out[0] != 0;
}

bool ui_controller_key_mods(UiController *controller, SceneKey key, bool shift, bool ctrl, uint64_t now) {
    View *view = controller_snapshot(controller);

    if (!view) {
        return false;
    }

    bool handled = scene_key_mods(&controller->scene, view, key, shift, ctrl);

    if (controller->scene.entrance == 0) {
        controller->scene.last_ms = now;
    }

    return handled;
}

bool ui_controller_key(UiController *controller, SceneKey key, bool shift, uint64_t now) {
    return ui_controller_key_mods(controller, key, shift, false, now);
}

bool ui_controller_text(UiController *controller, const char *utf8, size_t size) {
    if (!ui_controller_is_editing(controller)) {
        return false;
    }

    return scene_input(&controller->scene, utf8, size);
}
