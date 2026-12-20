#include "panel_jam.h"
#include "dark_palette.h"
#include "jam_ui.h"
#include "panel_scene.h"
#include "scene_draw_internal.h"
#include "scene_layout_internal.h"

#include <stdio.h>
#include <string.h>

#define JAM_TOP 50.0f
#define JAM_BUTTON_H 32.0f
#define JAM_QR 112.0f
#define JAM_CARD_TEXT_H 112.0f
#define JAM_CARD_H (JAM_CARD_TEXT_H + 1 + 12 + JAM_BUTTON_H + 12 + JAM_QR + 16)
#define JAM_TOGGLE_ROW 32.0f
#define JAM_MEMBER_ROW 52.0f
#define JAM_REMOVE_SLOTS (HIT_JAM_REMOVE_LAST - HIT_JAM_REMOVE_FIRST + 1)

static void title_for(const Scene *scene, const View *view, char *out, size_t capacity) {
    const char *host = jam_ui_host_name(scene);

    if (host[0]) {
        snprintf(out, capacity, "%s\u2019s Jam", host);
    } else {
        snprintf(out, capacity, "%s", view->jam.owner ? "Your Jam" : "Jam");
    }
}

static bool jam_locked(const View *view) {
    return view->jam.busy && !view->jam.updating;
}

static float pill_width(const char *label) {
    return 32.0f + (float)strlen(label) * 8.0f;
}

static const char *exit_label(const View *view) {
    return view->jam.owner ? "End" : "Leave";
}

static bool has_guests(const Scene *scene) {
    for (unsigned i = 0; i < scene->jam_people.count; ++i) {
        if (!scene->jam_people.members[i].host) {
            return true;
        }
    }

    return false;
}

static void layout_people(Scene *scene, const View *view, Rect rect) {
    float x = rect.x + 12;
    float y = rect.y + JAM_TOP + 80;
    bool owner = view->jam.owner;

    float back_w = pill_width("Back to queue");
    float remove_w = pill_width("Remove all guests");
    bool remove_all = owner && has_guests(scene);
    bool fits = back_w + 8 + remove_w <= rect.w - 24;
    scene_set_hit(scene, HIT_JAM_BACK, (Rect){x, y, back_w, JAM_BUTTON_H}, true);

    // A narrow panel puts "Remove all guests" on its own line instead of cutting it off.
    Rect remove = fits ? (Rect){x + back_w + 8, y, remove_w, JAM_BUTTON_H}
                       : (Rect){x, y + JAM_BUTTON_H + 8, remove_w, JAM_BUTTON_H};
    scene_set_hit(scene, HIT_JAM_REMOVE_ALL, remove, remove_all && !jam_locked(view));
    y += JAM_BUTTON_H + 16 + (remove_all && !fits ? JAM_BUTTON_H + 8 : 0);

    float bottom = rect.y + rect.h - 44;

    for (unsigned i = 0; i < scene->jam_people.count && i < JAM_REMOVE_SLOTS; ++i) {
        Rect row = {x, y + i * JAM_MEMBER_ROW, rect.w - 24, JAM_MEMBER_ROW};
        bool shown = row.y + row.h <= bottom;
        bool guest = !scene->jam_people.members[i].host;
        scene_set_hit(scene, (HitId)(HIT_JAM_REMOVE_FIRST + i),
                      (Rect){row.x + row.w - 80, row.y + 10, 80, 30},
                      shown && owner && guest && !jam_locked(view));
    }
}

float panel_jam_layout(Scene *scene, const View *view, Rect rect) {
    scene->queue_jam_h = 0;

    if (!jam_ui_visible(view)) {
        scene->jam_people_open = false;
        scene->jam_was_active = false;
        scene->jam_knob_known = false;
        return 0;
    }

    // Spotify opens the invite card for each new Jam.
    if (!scene->jam_was_active) {
        scene->jam_was_active = true;
        scene->jam_invite_open = true;
        scene->jam_people_open = false;
    }

    if (scene->jam_people_open) {
        layout_people(scene, view, rect);
        return -1;
    }

    float x = rect.x + 12;
    float y = rect.y + JAM_TOP + 38;
    // A guest-control change keeps every button steady instead of greying them out for a moment.
    bool busy = jam_locked(view);
    float pile = jam_ui_face_pile_width(scene, 3, 22);
    float invite_w = pill_width("Invite");

    scene_set_hit(scene, HIT_PANEL_JAM, (Rect){x, y, pile + 20, JAM_BUTTON_H}, true);
    scene_set_hit(scene, HIT_JAM_INVITE, (Rect){x + pile + 28, y, invite_w, JAM_BUTTON_H}, true);
    scene_set_hit(scene, HIT_JAM_END,
                  (Rect){x + pile + 36 + invite_w, y, pill_width(exit_label(view)), JAM_BUTTON_H}, !busy);
    y += JAM_BUTTON_H + 14;

    if (scene->jam_invite_open) {
        Rect card = {x, y, rect.w - 24, JAM_CARD_H};
        float copy_y = card.y + JAM_CARD_TEXT_H + 13;
        scene_set_hit(scene, HIT_JAM_INVITE_CLOSE, (Rect){card.x + card.w - 34, card.y + 12, 24, 24}, true);
        scene_set_hit(scene, HIT_JAM_COPY, (Rect){card.x + card.w / 2 - 60, copy_y, 120, JAM_BUTTON_H},
                      !busy);
        y += JAM_CARD_H + 14;
    }

    if (view->jam.owner) {
        float switch_x = rect.x + rect.w - 54;
        jam_ui_set_knobs(scene, view->jam.volume_allowed, !view->jam.queue_only);

        scene_set_hit(scene, HIT_JAM_PLAYBACK_TOGGLE, (Rect){switch_x, y + 4, 42, 24}, !busy);
        y += JAM_TOGGLE_ROW;

        if (view->jam.volume_available) {
            scene_set_hit(scene, HIT_JAM_VOLUME_TOGGLE, (Rect){switch_x, y + 4, 42, 24}, !busy);
            y += JAM_TOGGLE_ROW;
        }

        y += 6;
    }

    // "Now playing" normally sits 90 pixels down; push it below the Jam.
    scene->queue_jam_h = y - (rect.y + 82);
    return scene->queue_jam_h;
}

static void pill(const Scene *scene, Canvas *canvas, HitId id, const char *label, bool inverted,
                 Color danger) {
    Rect rect = scene->hits[id].rect;
    float hover = scene->keyboard_focus && scene->focus == id ? 1 : scene->hover[id];
    Color fill =
        inverted ? color_mix(DARK_TEXT, DARK_WHITE, hover) : color_mix(DARK_SHEET, DARK_HOVER, hover);
    Color text = !scene->hits[id].enabled ? DARK_DISABLED
                 : inverted               ? DARK_BODY
                 : danger                 ? danger
                                          : DARK_TEXT;

    canvas->box(canvas->context, rect, rect.h / 2, inverted ? fill : DARK_OUTLINE);

    if (!inverted) {
        canvas->box(canvas->context, (Rect){rect.x + 1, rect.y + 1, rect.w - 2, rect.h - 2}, rect.h / 2 - 1,
                    fill);
    }

    canvas->text(canvas->context, label, rect, 13, TEXT_CENTER | TEXT_VCENTER | TEXT_BOLD, text);
}

#define PLAYBACK_LABEL "Let others change what's playing"
#define VOLUME_LABEL "Let others change the volume"

// One line each, and the same size for both: a narrow panel shrinks them together.
static float toggle_label_size(Canvas *canvas, Rect rect) {
    float width = rect.w - 84;
    float size = 13;
    float longest = 0;

    if (canvas->measure) {
        float playback = canvas->measure(canvas->context, PLAYBACK_LABEL, size);
        float volume = canvas->measure(canvas->context, VOLUME_LABEL, size);
        longest = playback > volume ? playback : volume;
    }

    if (longest > width) {
        size = size * width / longest;
        size = size < 10 ? 10 : size;
    }

    return size;
}

static void toggle_row(const Scene *scene, Canvas *canvas, HitId id, const char *label, bool enabled,
                       Rect rect) {
    Rect toggle = scene->hits[id].rect;

    if (!toggle.w) {
        return;
    }

    canvas->text(canvas->context, label, (Rect){rect.x + 12, toggle.y + 1, rect.w - 84, 22},
                 toggle_label_size(canvas, rect), TEXT_VCENTER, DARK_MUTED);

    if (scene->hits[id].enabled) {
        jam_ui_draw_toggle(scene, canvas, id, scene->jam_knob[id == HIT_JAM_VOLUME_TOGGLE ? 0 : 1]);
        return;
    }

    canvas->box(canvas->context, toggle, toggle.h * 0.5f, enabled ? DARK_ART_TINT : DARK_CONTROL);
}

static void draw_people(Scene *scene, const View *view, Canvas *canvas, Rect rect) {
    float x = rect.x + 12;
    float w = rect.w - 24;
    float y = rect.y + JAM_TOP;

    scene_draw_text(canvas, "In this Jam", (Rect){x, y, w, 28}, 20, true, DARK_TEXT);
    canvas->text(canvas->context, "Listen and add songs together in real time, from anywhere.",
                 (Rect){x, y + 34, w, 40}, 13, 0, DARK_MUTED);

    pill(scene, canvas, HIT_JAM_BACK, "Back to queue", false, 0);

    if (scene->hits[HIT_JAM_REMOVE_ALL].enabled) {
        pill(scene, canvas, HIT_JAM_REMOVE_ALL, "Remove all guests", false, DARK_ERROR);
    }

    Rect back = scene->hits[HIT_JAM_BACK].rect;
    Rect remove_all = scene->hits[HIT_JAM_REMOVE_ALL].rect;
    float top = (remove_all.y > back.y ? remove_all.y : back.y) + JAM_BUTTON_H + 16;
    float bottom = rect.y + rect.h - 44;

    for (unsigned i = 0; i < scene->jam_people.count && i < JAM_REMOVE_SLOTS; ++i) {
        Rect row = {x, top + i * JAM_MEMBER_ROW, w, JAM_MEMBER_ROW};

        if (row.y + row.h > bottom) {
            char more[48];
            snprintf(more, sizeof(more), "and %u more", scene->jam_people.count - i);
            scene_draw_text(canvas, more, (Rect){x, row.y, w, 20}, 12, false, DARK_MUTED);
            break;
        }

        const JamMember *member = &scene->jam_people.members[i];
        HitId remove = (HitId)(HIT_JAM_REMOVE_FIRST + i);
        float text_w = row.w - 48 - (scene->hits[remove].enabled ? 88 : 0);

        jam_ui_avatar(canvas, member, (Rect){row.x, row.y + 6, 40, 40});
        scene_draw_text(canvas, member->name[0] ? member->name : "Spotify user",
                        (Rect){row.x + 52, row.y + 7, text_w, 20}, 14, true, DARK_TEXT);
        scene_draw_text(canvas, member->host ? "Host" : "Guest", (Rect){row.x + 52, row.y + 27, text_w, 18},
                        12, false, DARK_MUTED);

        if (scene->hits[remove].enabled) {
            pill(scene, canvas, remove, "Remove", false, 0);
        }
    }

    canvas->text(canvas->context, "People in the Jam can see your username and profile picture.",
                 (Rect){x, rect.y + rect.h - 40, w, 34}, 11, 0, DARK_MUTED);
    (void)view;
}

void panel_jam_draw(Scene *scene, const View *view, Canvas *canvas, Rect rect) {
    if (!jam_ui_visible(view)) {
        return;
    }

    if (scene->jam_people_open) {
        draw_people(scene, view, canvas, rect);
        return;
    }

    char title[160];
    title_for(scene, view, title, sizeof(title));

    float x = rect.x + 12;
    float w = rect.w - 24;
    scene_draw_text(canvas, title, (Rect){x, rect.y + JAM_TOP, w, 28}, 20, true, DARK_TEXT);

    // Face pile opens the people in the Jam.
    Rect faces = scene->hits[HIT_PANEL_JAM].rect;
    float hover = scene->keyboard_focus && scene->focus == HIT_PANEL_JAM ? 1 : scene->hover[HIT_PANEL_JAM];
    Color fill = color_mix(DARK_CHROME, DARK_HOVER, hover);
    canvas->box(canvas->context, faces, faces.h / 2, DARK_OUTLINE);
    canvas->box(canvas->context, (Rect){faces.x + 1, faces.y + 1, faces.w - 2, faces.h - 2}, faces.h / 2 - 1,
                fill);
    jam_ui_face_pile(scene, canvas, faces.x + 10, faces.y + 5, 22, 3, fill);

    pill(scene, canvas, HIT_JAM_INVITE, "Invite", false, 0);
    pill(scene, canvas, HIT_JAM_END, exit_label(view), false, 0);

    if (scene->jam_invite_open) {
        Rect card = {x, scene->hits[HIT_JAM_INVITE].rect.y + JAM_BUTTON_H + 14, w, JAM_CARD_H};
        const char *description =
            view->jam.error[0] ? view->jam.error
            : view->jam.has_link
                ? "Copy and share the link with your friends, or ask them to scan the QR code."
                : "The invite link isn't ready yet. Copy link tries again.";

        canvas->box(canvas->context, card, 8, DARK_TILE);
        scene_draw_text(canvas, "Invite friends to your Jam",
                        (Rect){card.x + 16, card.y + 16, card.w - 60, 20}, 13, true, DARK_TEXT);
        canvas->text(canvas->context, description, (Rect){card.x + 16, card.y + 42, card.w - 60, 64}, 12, 0,
                     view->jam.error[0] ? DARK_ERROR : DARK_MUTED);
        scene_draw_button(scene, canvas, HIT_JAM_INVITE_CLOSE, NULL, ICON_CLOSE, false, DARK_TILE, 12, true);
        canvas->box(canvas->context, (Rect){card.x, card.y + JAM_CARD_TEXT_H, card.w, 1}, 0, DARK_BORDER);

        Rect copy = scene->hits[HIT_JAM_COPY].rect;
        float copy_hover =
            scene->keyboard_focus && scene->focus == HIT_JAM_COPY ? 1 : scene->hover[HIT_JAM_COPY];
        canvas->box(canvas->context, copy, copy.h / 2, color_mix(DARK_TEXT, DARK_WHITE, copy_hover));
        canvas_icon(canvas, view->jam.has_link ? ICON_COPY : ICON_REFRESH,
                    (Rect){copy.x + 14, copy.y + 8, 16, 16}, DARK_BODY);
        canvas->text(canvas->context,
                     !view->jam.has_link    ? "Try again"
                     : scene->invite_copied ? "Copied"
                                            : "Copy link",
                     (Rect){copy.x + 36, copy.y, copy.w - 44, copy.h}, 13, TEXT_VCENTER | TEXT_BOLD,
                     DARK_BODY);

        Rect qr = {card.x + card.w / 2 - JAM_QR / 2, copy.y + JAM_BUTTON_H + 12, JAM_QR, JAM_QR};
        jam_ui_draw_qr(scene, canvas, qr);
    }

    if (view->jam.owner) {
        toggle_row(scene, canvas, HIT_JAM_PLAYBACK_TOGGLE, PLAYBACK_LABEL, !view->jam.queue_only, rect);

        if (view->jam.volume_available) {
            toggle_row(scene, canvas, HIT_JAM_VOLUME_TOGGLE, VOLUME_LABEL, view->jam.volume_allowed, rect);
        }
    }
}

static void confirm(Scene *scene, const View *view, JamConfirm kind, unsigned member) {
    scene->jam_confirm = kind;
    scene->jam_confirm_member = member;
    scene->jam_confirm_revision = view->jam.revision;
    scene->create_mode = CREATE_CONFIRM;
    scene->focus = HIT_CREATE_SECONDARY;
}

bool panel_jam_activate(Scene *scene, const View *view, HitId id) {
    bool jam_hit =
        id == HIT_PANEL_JAM || id == HIT_JAM_BAR || (id >= HIT_JAM_INVITE && id <= HIT_JAM_REMOVE_LAST);

    if (!jam_hit || scene->create_mode != CREATE_CLOSED) {
        return false;
    }

    if (!jam_ui_visible(view)) {
        return true;
    }

    const Jam *jam = &view->jam;

    switch (id) {
    case HIT_JAM_BAR:
        scene->jam_people_open = false;

        if (scene->panel != PANEL_QUEUE || scene->panel_recent) {
            if (scene->panel != PANEL_QUEUE) {
                panel_scene_toggle(scene, PANEL_QUEUE);
            }

            scene->panel_recent = false;
        }

        break;
    case HIT_PANEL_JAM:
        scene->jam_people_open = true;
        scene->focus = HIT_JAM_BACK;
        break;
    case HIT_JAM_BACK:
        scene->jam_people_open = false;
        scene->focus = HIT_PANEL_JAM;
        break;
    case HIT_JAM_INVITE:
        scene->jam_invite_open = !scene->jam_invite_open;
        scene->invite_copied = false;

        if (scene->jam_invite_open && !jam->has_link && !jam->busy) {
            app_jam(JAM_REFRESH);
        }

        break;
    case HIT_JAM_INVITE_CLOSE:
        scene->jam_invite_open = false;
        scene->focus = HIT_JAM_INVITE;
        break;
    case HIT_JAM_COPY:
        if (!jam->has_link) {
            app_jam(JAM_REFRESH);
        } else if (app_jam_invite(jam->revision, scene->clipboard, sizeof(scene->clipboard))) {
            scene->clipboard_pending = true;
            scene->invite_copied = true;
        }

        break;
    case HIT_JAM_END:
        confirm(scene, view, JAM_CONFIRM_EXIT, 0);
        break;
    case HIT_JAM_REMOVE_ALL:
        confirm(scene, view, JAM_CONFIRM_REMOVE_ALL, 0);
        break;
    case HIT_JAM_PLAYBACK_TOGGLE:
        if (jam->owner && !jam->busy) {
            app_jam(jam->queue_only ? JAM_ALLOW_PLAYBACK : JAM_QUEUE_ONLY);
        }

        break;
    case HIT_JAM_VOLUME_TOGGLE:
        if (jam->owner && !jam->busy && jam->volume_available) {
            app_jam(jam->volume_allowed ? JAM_BLOCK_VOLUME : JAM_ALLOW_VOLUME);
        }

        break;
    default:
        if (id >= HIT_JAM_REMOVE_FIRST && id <= HIT_JAM_REMOVE_LAST) {
            confirm(scene, view, JAM_CONFIRM_REMOVE, (unsigned)(id - HIT_JAM_REMOVE_FIRST));
        }

        break;
    }

    return true;
}
