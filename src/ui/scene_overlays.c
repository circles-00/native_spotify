#include "scene_draw_internal.h"
#include "credits_dialog.h"
#include "share_dialog.h"
#include "create_dialog.h"
#include "dark_palette.h"
#include "scene_internal.h"
#include "skeleton.h"
#include <stdio.h>

void scene_draw_setup(const Scene *scene, const View *view, Canvas *canvas) {
    if (!scene->setup_popup) {
        return;
    }

    static const char *steps[] = {
        [ENGINE_OFF] = "Log in to Spotify first.",
        [ENGINE_NEEDS_KEY] =
            "Spotify plays music on this computer through Spotify Soloist, its official "
            "background player. Create your free Soloist key (Premium account), copy it, then "
            "press Paste key. You only do this once.",
        [ENGINE_DOWNLOADING] = "Downloading Spotify Soloist from Spotify…",
        [ENGINE_STARTING] = "Starting Spotify Soloist…",
        [ENGINE_PAIRING] = "",
        [ENGINE_READY] = "Ready. Music now plays on this computer.",
        [ENGINE_FAILED] = "",
    };
    Rect panel = scene->setup_panel;
    bool instructions = view->engine == ENGINE_NEEDS_KEY;
    const char *message =
        !instructions && view->engine_message[0] ? view->engine_message : steps[view->engine];

    canvas->box(canvas->context, (Rect){panel.x - 4, panel.y - 4, panel.w + 8, panel.h + 8}, 16, DARK_BODY);
    canvas->box(canvas->context, panel, 14, DARK_SHEET);
    canvas_icon(canvas, ICON_DEVICE, (Rect){panel.x + 32, panel.y + 30, 28, 28}, DARK_ACCENT);
    scene_draw_text(canvas, "Play on this computer", (Rect){panel.x + 72, panel.y + 28, panel.w - 130, 32},
                    20, true, DARK_TEXT);
    scene_draw_button(scene, canvas, HIT_CLOSE_SETUP, NULL, ICON_CLOSE, false, DARK_SHEET, 18, true);
    scene_draw_text(canvas, message, (Rect){panel.x + 32, panel.y + 84, panel.w - 64, 96}, 14, false,
                    DARK_MUTED);

    if (instructions && view->engine_message[0]) {
        scene_draw_text(canvas, view->engine_message, (Rect){panel.x + 32, panel.y + 188, panel.w - 64, 48},
                        13, false, DARK_ERROR);
    }

    Rect key = scene->hits[HIT_SETUP_KEY].rect;
    canvas->box(canvas->context, key, key.h / 2,
                color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, scene->hover[HIT_SETUP_KEY]));
    canvas->text(canvas->context, "Get your key", key, 14, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_TEXT);
    scene_draw_button(scene, canvas, HIT_SETUP_PASTE, "Paste key", ICON_LINK, true, DARK_SHEET, 18, false);

    if (scene->hits[HIT_SETUP_FORGET].enabled) {
        canvas->text(canvas->context, "Remove key", scene->hits[HIT_SETUP_FORGET].rect, 12,
                     TEXT_CENTER | TEXT_VCENTER,
                     color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_SETUP_FORGET]));
    }
}

void scene_draw_search_history(const Scene *scene, const View *view, Canvas *canvas) {
    Rect panel = scene->search_history_panel;

    if (!scene->search_history_open || panel.w <= 0) {
        return;
    }

    canvas->box(canvas->context, panel, 8, DARK_TILE);
    scene_draw_text(canvas, "Recent searches", (Rect){panel.x + 14, panel.y + 7, panel.w - 28, 22}, 13, true,
                    DARK_TEXT);

    if (!view->search_history_count) {
        scene_draw_text(canvas, "No recent searches", (Rect){panel.x + 14, panel.y + 34, panel.w - 28, 28},
                        12, false, DARK_MUTED);
        return;
    }

    Rect list = {panel.x + 5, panel.y + 34, panel.w - 10, scene->search_history_scroll.viewport};
    canvas->clip(canvas->context, list, 0);

    for (unsigned i = 0; i < view->search_history_count && i < DESKTOP_SEARCH_HISTORY_LIMIT; ++i) {
        HitId id = (HitId)(HIT_HISTORY_FIRST + i);
        HitId like = (HitId)(HIT_HISTORY_LIKE_FIRST + i);
        HitId remove = (HitId)(HIT_HISTORY_REMOVE_FIRST + i);
        Rect row = scene->hits[id].rect;

        if (row.w <= 0) {
            continue;
        }

        const CatalogItem *item = &view->search_history[i];
        bool active = scene->hot == id || scene->hot == like || scene->hot == remove || scene->focus == id;

        if (active) {
            canvas->box(canvas->context, row, 5, DARK_HOVER);
        }

        Rect art = scene_song_art(scene, id);
        canvas_cover(canvas, item->artwork, art, 4, ICON_SONG);
        canvas_song_play(canvas, art, 4, scene->hover[id], item_can_play(item));
        scene_draw_text(canvas, item->title, (Rect){row.x + 56, row.y + 5, row.w - 122, 21}, 13, true,
                        DARK_TEXT);
        scene_draw_text(canvas, item->detail, (Rect){row.x + 56, row.y + 26, row.w - 122, 18}, 12, false,
                        DARK_MUTED);
        Rect clear = scene->hits[remove].rect;

        if (clear.w > 0) {
            canvas_icon(canvas, ICON_CLOSE, (Rect){clear.x + 6, clear.y + 6, 14, 14},
                        color_mix(DARK_MUTED, DARK_TEXT, scene->hover[remove]));
        }

        if (active || scene->focus == like) {
            scene_draw_song_heart(scene, canvas, like, (SongHeart){item->liked, item->like_unknown}, 18);
        }
    }

    canvas->unclip(canvas->context);
    Rect thumb =
        scroll_thumb(&scene->search_history_scroll, (Rect){panel.x + panel.w - 6, list.y, 3, list.h});

    if (thumb.h > 0) {
        canvas->box(canvas->context, thumb, 2, DARK_MUTED);
    }
}

static void modal_frame(const Scene *scene, Canvas *canvas, Rect panel) {
    canvas->box(canvas->context, (Rect){0, 0, scene->width, scene->height}, 0, DARK_SCRIM);
    canvas->box(canvas->context, panel, 12, DARK_BORDER);
    canvas->box(canvas->context, (Rect){panel.x + 1, panel.y + 1, panel.w - 2, panel.h - 2}, 11, DARK_TILE);
}

static void confirm_remove_dialog(const Scene *scene, Canvas *canvas) {
    if (!scene->confirm_remove_open) {
        return;
    }

    Rect panel = scene->confirm_panel;
    modal_frame(scene, canvas, panel);

    const char *heading = "Remove playlist?";
    const char *action_label = "Remove";
    char body[256];
    const char *label_name = scene->confirm_remove_title[0] ? scene->confirm_remove_title : "This item";

    switch (scene->confirm_kind) {
    case CONFIRM_QUEUE_CLEAR:
        heading = "Clear queue?";
        action_label = "Clear";
        snprintf(body, sizeof(body), "%s",
                 scene->jam_bar.h > 0 ? "Every song added to the Jam queue will be removed for everyone."
                                      : "Every song added to your queue will be removed.");
        break;
    case CONFIRM_HOME_MIX_REMOVE:
        heading = "Remove Mixtape?";
        snprintf(body, sizeof(body), "\"%s\" will be removed from your Home screen.", label_name);
        break;
    case CONFIRM_PLAYLIST_TRACK_REMOVE:
        heading = "Remove from playlist?";
        snprintf(body, sizeof(body), "\"%s\" will be removed from this playlist.", label_name);
        break;
    case CONFIRM_MIX_TRACK_REMOVE:
        heading = "Remove from Mixtape?";
        snprintf(body, sizeof(body), "\"%s\" will be removed from this Mixtape.", label_name);
        break;
    case CONFIRM_DISCONNECT:
        heading = "Sign out?";
        action_label = "Sign out";
        snprintf(body, sizeof(body), "You will be disconnected from your Spotify account.");
        break;
    case CONFIRM_FRIENDS_DISCONNECT:
        heading = "Disconnect Spotify?";
        action_label = "Disconnect";
        snprintf(body, sizeof(body),
                 "Listening activity, Spotify radio, and song credits stop until you sign in again. Radio "
                 "and mixes use the built-in engine meanwhile.");
        break;
    case CONFIRM_PLAYLIST_REMOVE:
    default:
        heading = "Remove playlist?";
        snprintf(body, sizeof(body), "\"%s\" will be removed from your library and profile.", label_name);
        break;
    }

    scene_draw_text(canvas, heading, (Rect){panel.x + 24, panel.y + 22, panel.w - 48, 28}, 18, true,
                    DARK_TEXT);
    scene_draw_text(canvas, body, (Rect){panel.x + 24, panel.y + 60, panel.w - 48, 44}, 13, false,
                    DARK_MUTED);

    Rect cancel = scene->hits[HIT_CONFIRM_CANCEL].rect;
    canvas->box(canvas->context, cancel, cancel.h * 0.5f,
                color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_CONFIRM_CANCEL]));
    canvas->text(canvas->context, "Cancel", cancel, 12.5f, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_TEXT);

    Rect remove = scene->hits[HIT_CONFIRM_REMOVE].rect;
    canvas->box(canvas->context, remove, remove.h * 0.5f,
                color_mix(DARK_DANGER, DARK_DANGER_HOVER, scene->hover[HIT_CONFIRM_REMOVE]));
    canvas->text(canvas->context, action_label, remove, 12.5f, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                 DARK_TEXT);
}

static void playlist_picker_dialog(const Scene *scene, const View *view, Canvas *canvas) {
    if (!scene->playlist_picker_open) {
        return;
    }

    Rect panel = scene->picker_panel;
    modal_frame(scene, canvas, panel);

    scene_draw_text(canvas, "Add to playlist", (Rect){panel.x + 20, panel.y + 16, panel.w - 64, 24}, 16, true,
                    DARK_TEXT);
    scene_draw_text(canvas, scene->playlist_picker_track.title,
                    (Rect){panel.x + 20, panel.y + 42, panel.w - 40, 18}, 12, false, DARK_MUTED);

    Rect close = scene->hits[HIT_PICKER_CLOSE].rect;
    canvas_icon(canvas, ICON_CLOSE, (Rect){close.x + 6, close.y + 6, 14, 14},
                color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_PICKER_CLOSE]));

    unsigned rows = view->library[2].count < 8 ? view->library[2].count : 8;

    if (!rows) {
        scene_draw_text(canvas, "No playlists loaded yet.",
                        (Rect){panel.x + 20, panel.y + 78, panel.w - 40, 20}, 13, false, DARK_MUTED);
        return;
    }

    for (unsigned i = 0; i < rows; ++i) {
        HitId id = (HitId)(HIT_PICKER_ROW_FIRST + i);
        Rect r = scene->hits[id].rect;
        const CatalogItem *pl = &view->library[2].items[i];

        if (scene->hover[id] > 0.01f) {
            canvas->box(canvas->context, r, 8, color_mix(DARK_TILE, DARK_HOVER, scene->hover[id]));
        }

        Rect art = {r.x + 8, r.y + 5, 30, 30};
        canvas_cover(canvas, pl->artwork, art, 4, ICON_PLAYLIST);
        canvas->text(canvas->context, pl->title, (Rect){r.x + 48, r.y, r.w - 80, r.h}, 13, TEXT_VCENTER,
                     DARK_TEXT);
        canvas_icon(canvas, ICON_PLUS, (Rect){r.x + r.w - 26, r.y + 13, 14, 14},
                    color_mix(DARK_MUTED, DARK_ACCENT, scene->hover[id]));
    }
}

static void picker_action(Canvas *canvas, Rect button, Color background, bool active, bool pressed,
                          SongAddState state, bool enabled) {
    bool picked = state == SONG_ADD_DONE;
    Color border = DARK_OUTLINE;
    Color fill = background;
    Color ink = DARK_TEXT;

    if (picked) {
        border = active ? DARK_ACCENT_HOVER : DARK_ACCENT;
        fill = color_mix(background, DARK_ACCENT, pressed ? .18f : active ? .13f : .06f);
        ink = DARK_ACCENT_HOVER;
    } else if (!enabled) {
        border = DARK_CONTROL;
        ink = state == SONG_ADD_PENDING ? DARK_MUTED : DARK_DISABLED;
    } else if (active) {
        fill = pressed ? DARK_MUTED : DARK_TEXT;
        border = fill;
        ink = DARK_BODY;
    }

    canvas->box(canvas->context, button, button.h / 2, border);

    if (fill != border) {
        Rect inside = {button.x + 1, button.y + 1, button.w - 2, button.h - 2};
        canvas->box(canvas->context, inside, inside.h / 2, fill);
    }

    if (state == SONG_ADD_PENDING || state == SONG_ADD_FAILED) {
        const char *caption = state == SONG_ADD_PENDING ? "Adding…" : "Retry";
        canvas->text(canvas->context, caption, button, 12, TEXT_CENTER | TEXT_BOLD | TEXT_VCENTER, ink);
        return;
    }

    float inset = picked ? 10 : 17;
    Rect icon = {button.x + inset, button.y + 8, 14, 14};
    Rect label = {icon.x + 18, button.y, button.w - inset - 22, button.h};
    canvas_icon(canvas, picked ? ICON_CHECK : ICON_PLUS, icon, ink);
    canvas->text(canvas->context, picked ? "Added" : "Add", label, 12, TEXT_BOLD | TEXT_VCENTER, ink);
}

void scene_draw_picker_row(const Scene *scene, Canvas *canvas, HitId id, const RecSeedItem *item,
                           SongAddState state) {
    Hit hit = scene->hits[id];
    Rect row = hit.rect;
    bool focused = scene->keyboard_focus && scene->focus == id;
    bool active = hit.enabled && (scene->keyboard_focus ? focused : scene->hot == id);
    bool pressed = scene->pressed == id && scene->hot == id;
    float hover = hit.enabled && !scene->keyboard_focus ? scene->hover[id] : 0;
    Color background = color_mix(DARK_TILE, DARK_HOVER, focused ? 1 : hover);

    if (pressed) {
        background = DARK_SELECTED;
    }

    if (background != DARK_TILE) {
        canvas->box(canvas->context, row, 8, background);
    }

    float middle = row.y + row.h / 2;
    float side = row.h - 12;
    Rect art = {row.x + 8, middle - side / 2, side, side};
    Icon fallback = item->kind == ITEM_PLAYLIST ? ICON_PLAYLIST
                    : item->kind == ITEM_ALBUM  ? ICON_ALBUM
                                                : ICON_SONG;
    canvas_cover(canvas, item->artwork, art, 5, fallback);

    bool song = item->kind == ITEM_TRACK;
    float action_width = song ? 80 : 20;
    Rect action = {row.x + row.w - 10 - action_width, middle - 15, action_width, 30};
    float left = art.x + side + 12;
    float width = action.x - left - 12;
    Rect title = {left, item->detail[0] ? middle - 19 : middle - 10, width, 20};
    canvas->text(canvas->context, item->title, title, 14, TEXT_VCENTER, DARK_TEXT);

    if (item->detail[0]) {
        Rect detail = {left, middle + 1, width, 18};
        canvas->text(canvas->context, item->detail, detail, 12, TEXT_VCENTER, DARK_MUTED);
    }

    if (song) {
        picker_action(canvas, action, background, active, pressed, state, hit.enabled);
    } else {
        canvas_icon(canvas, ICON_CHEVRON_RIGHT, (Rect){action.x + 2, middle - 8, 16, 16},
                    active ? DARK_TEXT : DARK_MUTED);
    }
}

static void add_song_dialog(Scene *scene, const View *view, Canvas *canvas) {
    if (!scene->add_song_open) {
        return;
    }

    Rect panel = scene->add_song_panel;
    modal_frame(scene, canvas, panel);

    scene_draw_text(canvas, "Add songs to playlist", (Rect){panel.x + 20, panel.y + 16, panel.w - 64, 24}, 16,
                    true, DARK_TEXT);
    scene_draw_text(canvas, scene->add_song_playlist_title,
                    (Rect){panel.x + 20, panel.y + 40, panel.w - 40, 18}, 12, false, DARK_MUTED);

    Rect close = scene->hits[HIT_ADD_SONG_CLOSE].rect;
    canvas_icon(canvas, ICON_CLOSE, (Rect){close.x + 6, close.y + 6, 14, 14},
                color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_ADD_SONG_CLOSE]));

    Rect search = scene->hits[HIT_ADD_SONG_SEARCH].rect;
    bool focused = scene->focus == HIT_ADD_SONG_SEARCH;
    canvas->box(canvas->context, search, search.h * 0.5f, focused ? DARK_ACCENT : DARK_BORDER);
    canvas->box(canvas->context, (Rect){search.x + 1, search.y + 1, search.w - 2, search.h - 2},
                search.h * 0.5f - 1, DARK_CHROME);
    canvas_icon(canvas, ICON_SEARCH, (Rect){search.x + 12, search.y + 10, 16, 16},
                focused ? DARK_TEXT : DARK_MUTED);
    scene_draw_input_text(scene, canvas, (Rect){search.x + 34, search.y, search.w - 46, search.h},
                          scene->add_song_query, "Search for a song", HIT_ADD_SONG_SEARCH, focused);

    if (scene->add_song_due || (scene->add_song_query[0] && view->rec_seed_browser.loading)) {
        for (unsigned i = 0; i < 4; ++i) {
            skeleton_row(canvas, scene->hits[HIT_ADD_SONG_ROW_FIRST + i].rect, 8, 36, 54);
        }

        return;
    }

    if (!scene->add_song_count) {
        const char *message = !scene->add_song_query[0]         ? "Search for a song to add to this playlist."
                              : view->rec_seed_browser.error[0] ? view->rec_seed_browser.error
                                                                : "No songs found. Try another search.";
        scene_draw_text(canvas, message, (Rect){panel.x + 22, panel.y + 120, panel.w - 44, 48}, 13, false,
                        DARK_MUTED);
        return;
    }

    for (unsigned i = 0; i < scene->add_song_count; ++i) {
        HitId id = (HitId)(HIT_ADD_SONG_ROW_FIRST + i);
        scene_draw_picker_row(scene, canvas, id, &scene->add_song_items[i], scene->add_song_states[i]);
    }
}

void scene_draw_dialogs(Scene *scene, const View *view, Canvas *canvas) {
    if (scene->menu.open) {
        Rect r = scene->menu.rect;
        canvas->box(canvas->context, (Rect){r.x - 2, r.y - 2, r.w + 4, r.h + 4}, 10, DARK_BODY);
        canvas->box(canvas->context, r, 8, DARK_TILE);

        for (unsigned i = 0; i < scene->menu.count && i < CONTEXT_MENU_LIMIT; ++i) {
            HitId id = (HitId)(HIT_CTX_FIRST + i);
            Rect row = scene->hits[id].rect;
            canvas->box(canvas->context, row, 4, color_mix(DARK_TILE, DARK_HOVER, scene->hover[id]));
            static const Icon icons[] = {[CTX_PLAY] = ICON_PLAY,
                                         [CTX_QUEUE] = ICON_QUEUE,
                                         [CTX_DEQUEUE] = ICON_CLOSE,
                                         [CTX_RADIO] = ICON_RADIO,
                                         [CTX_ALBUM] = ICON_ALBUM,
                                         [CTX_ARTIST] = ICON_USER,
                                         [CTX_LINK] = ICON_EXTERNAL_LINK,
                                         [CTX_PROFILE] = ICON_USER,
                                         [CTX_SETTINGS] = ICON_SETTINGS,
                                         [CTX_LOGOUT] = ICON_LOGOUT,
                                         [CTX_ADD_TO_PLAYLIST] = ICON_PLUS,
                                         [CTX_REMOVE_FROM_PLAYLIST] = ICON_CLOSE,
                                         [CTX_PLAYLIST_EDIT] = ICON_SETTINGS,
                                         [CTX_PLAYLIST_PRIVACY] = ICON_USER,
                                         [CTX_PLAYLIST_REMOVE] = ICON_CLOSE,
                                         [CTX_PLAYLIST_ADD_SONGS] = ICON_PLUS,
                                         [CTX_REMOVE_HOME_MIX] = ICON_CLOSE,
                                         [CTX_CREDITS] = ICON_INFO,
                                         [CTX_SHARE] = ICON_SEND};
            ContextAction action = scene->menu.actions[i];
            Icon icon = icons[action];

            if (action == CTX_LOGOUT && !view->authenticated) {
                icon = ICON_LOGIN;
            }

            if (action == CTX_PLAY && !item_can_play(&scene->menu.item)) {
                icon = scene->menu.item.kind == ITEM_ALBUM    ? ICON_ALBUM
                       : scene->menu.item.kind == ITEM_ARTIST ? ICON_USER
                                                              : ICON_PLAYLIST;
            }

            bool danger = action == CTX_PLAYLIST_REMOVE || action == CTX_REMOVE_FROM_PLAYLIST ||
                          action == CTX_REMOVE_HOME_MIX;
            canvas_icon(canvas, icon, (Rect){row.x + 10, row.y + (row.h - 18) / 2, 18, 18},
                        danger ? DARK_ERROR : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[id]));
            canvas->text(canvas->context, scene->menu.labels[i], (Rect){row.x + 38, row.y, row.w - 48, row.h},
                         13, TEXT_VCENTER, danger ? DARK_ERROR : DARK_TEXT);
        }
    }

    confirm_remove_dialog(scene, canvas);
    playlist_picker_dialog(scene, view, canvas);
    add_song_dialog(scene, view, canvas);
    credits_dialog_draw(scene, view, canvas);
    share_dialog_draw(scene, canvas);
    create_draw(scene, view, canvas);
}
