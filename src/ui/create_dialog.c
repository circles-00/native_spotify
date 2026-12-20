#include "create_dialog.h"
#include "dark_palette.h"
#include "jam_ui.h"
#include "panel_scene.h"
#include "scene_draw_internal.h"
#include "scene_layout_internal.h"

#include <stdio.h>
#include <string.h>

static bool jam_available(const View *view) {
    return friends_available() && view->friends.connected;
}

static bool has_name(const Scene *scene) {
    return scene->create_name[strspn(scene->create_name, " \t\r\n")] != 0;
}

void create_close(Scene *scene) {
    scene->create_mode = CREATE_CLOSED;
    scene->focus = HIT_CREATE;
    scene->select_all = false;
    scene->create_name[0] = 0;
    scene->create_input = (InputState){0};
    scene->invite_copied = false;
}

// An active Jam is managed from the queue panel, as in Spotify.
static void open_jam_panel(Scene *scene) {
    create_close(scene);
    scene->jam_people_open = false;
    scene->jam_invite_open = true;
    scene->panel_recent = false;

    if (scene->panel != PANEL_QUEUE) {
        panel_scene_toggle(scene, PANEL_QUEUE);
    }
}

static const char *confirm_name(const Scene *scene) {
    unsigned member = scene->jam_confirm_member;

    if (member < scene->jam_people.count && scene->jam_people.members[member].name[0]) {
        return scene->jam_people.members[member].name;
    }

    return "this guest";
}

void create_layout(Scene *scene, const View *view) {
    if (scene->create_mode == CREATE_CLOSED) {
        return;
    }

    bool jam = jam_available(view);
    bool playlist = scene->create_mode == CREATE_PLAYLIST;

    if (scene->create_mode == CREATE_MENU) {
        Rect button = scene->hits[HIT_CREATE].rect;
        Rect menu = {button.x, button.y + button.h + 6, 304, jam ? 140 : 76};
        scene->create_panel = menu;
        scene_set_hit(scene, HIT_CREATE_PLAYLIST, (Rect){menu.x + 6, menu.y + 6, menu.w - 12, 64}, true);
        scene_set_hit(scene, HIT_CREATE_JAM, (Rect){menu.x + 6, menu.y + 70, menu.w - 12, 64}, jam);
        return;
    }

    if (!playlist && !jam) {
        create_close(scene);
        return;
    }

    // A started Jam continues in the queue panel; a Jam that ended takes its confirmation with it.
    if (scene->create_mode == CREATE_JAM && jam_ui_visible(view)) {
        open_jam_panel(scene);
        return;
    }

    if (scene->create_mode == CREATE_CONFIRM &&
        (!jam_ui_visible(view) ||
         (scene->jam_confirm == JAM_CONFIRM_REMOVE && scene->jam_confirm_revision != view->jam.revision))) {
        create_close(scene);
        return;
    }

    Rect panel = {scene->width / 2 - 202, scene->height / 2 - 105, 404, 210};
    scene->create_panel = panel;
    scene_set_hit(scene, HIT_CREATE_CLOSE, (Rect){panel.x + 354, panel.y + 16, 32, 32}, true);
    scene_set_hit(scene, HIT_CREATE_NAME, (Rect){panel.x + 24, panel.y + 78, 356, 44}, playlist);

    bool enabled = playlist ? has_name(scene) : !view->jam.busy;
    scene_set_hit(scene, HIT_CREATE_PRIMARY, (Rect){panel.x + 252, panel.y + 148, 128, 40}, enabled);
    scene_set_hit(scene, HIT_CREATE_SECONDARY, (Rect){panel.x + 116, panel.y + 148, 124, 40}, true);
}

static void confirmed(Scene *scene, const View *view) {
    if (view->jam.busy) {
        return;
    }

    if (scene->jam_confirm == JAM_CONFIRM_EXIT) {
        app_jam(JAM_EXIT);
    } else if (scene->jam_confirm == JAM_CONFIRM_REMOVE_ALL) {
        app_jam(JAM_REMOVE_ALL);
    } else {
        app_jam_remove(scene->jam_confirm_member, scene->jam_confirm_revision);
    }

    create_close(scene);
    scene->focus = HIT_NONE;
}

void create_activate(Scene *scene, const View *view, HitId id) {
    if (id == HIT_CREATE && scene->create_mode == CREATE_CLOSED && view->authenticated) {
        scene->search_history_open = false;
        scene->create_mode = CREATE_MENU;
        scene->focus = HIT_CREATE_PLAYLIST;
        return;
    }

    if (scene->create_mode == CREATE_MENU) {
        if (id == HIT_CREATE_PLAYLIST) {
            scene->create_mode = CREATE_PLAYLIST;
            scene->focus = HIT_CREATE_NAME;
        } else if (id == HIT_CREATE_JAM && jam_available(view)) {
            if (jam_ui_visible(view)) {
                open_jam_panel(scene);
                return;
            }

            scene->create_mode = CREATE_JAM;
            scene->focus = HIT_CREATE_PRIMARY;
        }

        return;
    }

    if (id == HIT_CREATE_CLOSE || id == HIT_CREATE_SECONDARY) {
        create_close(scene);
        return;
    }

    if (id != HIT_CREATE_PRIMARY) {
        return;
    }

    if (scene->create_mode == CREATE_PLAYLIST) {
        if (has_name(scene) && app_playlist_create(scene->create_name, NULL)) {
            create_close(scene);
        }
    } else if (scene->create_mode == CREATE_CONFIRM) {
        confirmed(scene, view);
    } else if (jam_available(view) && !view->jam.busy && !view->jam.active) {
        app_jam(JAM_START);
    }
}

static void option(const Scene *scene, Canvas *canvas, HitId id, Icon icon, const char *title,
                   const char *subtitle) {
    if (!scene->hits[id].enabled) {
        return;
    }

    Rect row = scene->hits[id].rect;
    float hover = scene->keyboard_focus && scene->focus == id ? 1 : scene->hover[id];
    canvas->box(canvas->context, row, 6, color_mix(DARK_SHEET, DARK_CONTROL_HOVER, hover));

    bool playlist = id == HIT_CREATE_PLAYLIST;
    canvas->box(canvas->context, (Rect){row.x + 10, row.y + 10, 44, 44}, 22,
                playlist ? DARK_SELECTED : DARK_BODY);
    canvas_icon(canvas, icon, (Rect){row.x + 21, row.y + 21, 22, 22}, playlist ? DARK_ACCENT : DARK_TEXT);
    scene_draw_text(canvas, title, (Rect){row.x + 66, row.y + 10, row.w - 74, 22}, 15, true, DARK_TEXT);
    scene_draw_text(canvas, subtitle, (Rect){row.x + 66, row.y + 32, row.w - 74, 21}, 12, false, DARK_MUTED);
}

void create_draw(Scene *scene, const View *view, Canvas *canvas) {
    if (scene->create_mode == CREATE_CLOSED) {
        return;
    }

    Rect panel = scene->create_panel;

    if (scene->create_mode == CREATE_MENU) {
        canvas->box(canvas->context, (Rect){panel.x - 2, panel.y - 2, panel.w + 4, panel.h + 4}, 12,
                    DARK_BODY);
        canvas->box(canvas->context, panel, 10, DARK_SHEET);
        option(scene, canvas, HIT_CREATE_PLAYLIST, ICON_PLAYLIST, "Playlist",
               "Build a playlist with songs you love");
        option(scene, canvas, HIT_CREATE_JAM, ICON_RADIO, "Jam",
               view->jam.active ? "Manage your Jam" : "Listen together with friends");
        return;
    }

    canvas->box(canvas->context, (Rect){0, 0, scene->width, scene->height}, 0, DARK_SCRIM);
    canvas->box(canvas->context, panel, 14, DARK_SHEET);
    scene_draw_button(scene, canvas, HIT_CREATE_CLOSE, NULL, ICON_CLOSE, false, DARK_SHEET, 16, true);

    const Jam *jam = &view->jam;
    const char *title = "Create playlist";
    const char *primary = "Create";
    const char *secondary = "Cancel";
    const char *exit_label = jam->owner ? "End Jam" : "Leave Jam";

    if (scene->create_mode == CREATE_PLAYLIST) {
        Rect box = scene->hits[HIT_CREATE_NAME].rect;
        bool focused = scene->focus == HIT_CREATE_NAME;
        canvas->box(canvas->context, box, 7, focused ? DARK_ACCENT : DARK_BORDER);
        canvas->box(canvas->context, (Rect){box.x + 1, box.y + 1, box.w - 2, box.h - 2}, 6, DARK_BODY);
        scene_draw_input_text(scene, canvas, (Rect){box.x + 12, box.y, box.w - 24, box.h}, scene->create_name,
                              "Playlist name", HIT_CREATE_NAME, focused);
    } else {
        const char *body = "Start a Jam with Spotify Premium.";
        title = "Listen together";
        primary = "Start a Jam";
        secondary = "Close";

        if (scene->create_mode == CREATE_CONFIRM) {
            static char removal[160];
            secondary = "Cancel";

            if (scene->jam_confirm == JAM_CONFIRM_REMOVE) {
                snprintf(removal, sizeof(removal), "Remove %s from the Jam?", confirm_name(scene));
                title = removal;
                body = "They'll stop listening with you. They can join again with a new invite.";
                primary = "Remove";
            } else if (scene->jam_confirm == JAM_CONFIRM_REMOVE_ALL) {
                title = "Remove all guests?";
                body = "Everyone else leaves the Jam. It keeps playing for you.";
                primary = "Remove all";
            } else {
                title = jam->owner ? "End the Jam for everyone?" : "Leave the Jam?";
                body = jam->owner ? "You'll no longer be listening together, and the queue will be cleared."
                                  : "You'll no longer be listening together, and your queue will be cleared.";
                primary = exit_label;
            }
        } else if (jam->busy) {
            body = "Connecting to Spotify\u2026";
            primary = "Please wait";
        } else if (jam->error[0]) {
            body = jam->error;
        }

        canvas_icon(canvas, ICON_RADIO, (Rect){panel.x + 24, panel.y + 82, 32, 32}, DARK_ACCENT);
        canvas->text(canvas->context, body, (Rect){panel.x + 72, panel.y + 80, 308, 56}, 14, 0, DARK_MUTED);
    }

    scene_draw_text(canvas, title, (Rect){panel.x + 24, panel.y + 16, 320, 36},
                    title[0] && strlen(title) > 26 ? 18 : 22, true, DARK_TEXT);

    if (scene->hits[HIT_CREATE_SECONDARY].enabled) {
        scene_draw_button(scene, canvas, HIT_CREATE_SECONDARY, secondary, ICON_CLOSE, false, DARK_SHEET, 0,
                          false);
    }

    bool enabled = scene->hits[HIT_CREATE_PRIMARY].enabled;
    scene_draw_button(scene, canvas, HIT_CREATE_PRIMARY, primary, ICON_PLUS, enabled, DARK_SHEET, 0, false);
}
