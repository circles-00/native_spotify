#include "jam_ui.h"
#include "dark_palette.h"

#include <stdio.h>
#include <string.h>

bool jam_ui_visible(const View *view) {
    return view->jam.active && view->friends.connected && friends_available();
}

void jam_ui_refresh(Scene *scene, const View *view) {
    if (!jam_ui_visible(view)) {
        scene->jam_people.count = 0;
        scene->jam_qr.size = 0;
        scene->jam_qr_revision = 0;
        return;
    }

    app_jam_people(view, &scene->jam_people);

    // The invite link stays inside the core; only its QR pattern is kept here.
    if (scene->jam_qr_revision != view->jam.revision) {
        char link[SEARCH_CAPACITY];
        scene->jam_qr.size = 0;
        scene->jam_qr_revision = view->jam.revision;

        if (view->jam.has_link && app_jam_invite(view->jam.revision, link, sizeof(link))) {
            qr_encode(link, &scene->jam_qr);
        }
    }
}

const char *jam_ui_host_name(const Scene *scene) {
    for (unsigned i = 0; i < scene->jam_people.count; ++i) {
        if (scene->jam_people.members[i].host) {
            return scene->jam_people.members[i].name;
        }
    }

    return "";
}

static unsigned shown_faces(const Scene *scene, unsigned slots) {
    return scene->jam_people.count < slots ? scene->jam_people.count : slots;
}

float jam_ui_face_pile_width(const Scene *scene, unsigned slots, float size) {
    unsigned faces = shown_faces(scene, slots);

    if (!faces) {
        return 0;
    }

    float width = size + (faces - 1) * size * 0.64f;

    if (scene->jam_people.count > faces) {
        width += 24.0f;
    }

    return width;
}

void jam_ui_face_pile(const Scene *scene, Canvas *canvas, float x, float y, float size, unsigned slots,
                      Color ring) {
    unsigned faces = shown_faces(scene, slots);
    float step = size * 0.64f;

    // Draw right to left so the first member sits on top, as Spotify does.
    for (unsigned i = faces; i-- > 0;) {
        const JamMember *member = &scene->jam_people.members[i];
        Rect face = {x + i * step, y, size, size};
        canvas->ellipse(canvas->context, (Rect){face.x - 2, face.y - 2, size + 4, size + 4}, true, 0, ring);
        jam_ui_avatar(canvas, member, face);
    }

    if (scene->jam_people.count > faces) {
        char more[16];
        snprintf(more, sizeof(more), "+%u", scene->jam_people.count - faces);
        canvas->text(canvas->context, more, (Rect){x + (faces - 1) * step + size + 4, y, 24, size}, 12,
                     TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
    }
}

// A picture when Spotify has one; otherwise the first letter of the name, as Spotify shows it.
void jam_ui_avatar(Canvas *canvas, const JamMember *member, Rect rect) {
    if (canvas_artwork(canvas, member->image, rect, rect.w / 2)) {
        return;
    }

    char initial[8] = {0};
    const unsigned char *name = (const unsigned char *)member->name;
    size_t length = name[0] < 0x80 ? 1 : name[0] < 0xe0 ? 2 : name[0] < 0xf0 ? 3 : 4;

    if (name[0]) {
        memcpy(initial, name, strnlen(member->name, length));
        initial[0] = initial[0] >= 'a' && initial[0] <= 'z' ? (char)(initial[0] - 32) : initial[0];
    }

    canvas->ellipse(canvas->context, rect, true, 0, DARK_ACCENT);

    if (!initial[0]) {
        canvas_icon(canvas, ICON_USER,
                    (Rect){rect.x + rect.w * .25f, rect.y + rect.h * .25f, rect.w / 2, rect.h / 2},
                    DARK_BODY);
        return;
    }

    canvas->text(canvas->context, initial, rect, rect.h * 0.55f, TEXT_CENTER | TEXT_VCENTER | TEXT_BOLD,
                 DARK_BODY);
}

const JamMember *jam_ui_queued_by(const Scene *scene, unsigned row) {
    if (row >= QUEUE_LIMIT) {
        return NULL;
    }

    unsigned member = scene->jam_people.added_by[row];

    if (!member || member > scene->jam_people.count) {
        return NULL;
    }

    return &scene->jam_people.members[member - 1];
}

void jam_ui_draw_qr(const Scene *scene, Canvas *canvas, Rect card) {
    const QrCode *code = &scene->jam_qr;
    canvas->box(canvas->context, card, 10, DARK_WHITE);

    if (!code->size) {
        canvas_icon(canvas, ICON_LINK, (Rect){card.x + card.w / 2 - 14, card.y + card.h / 2 - 14, 28, 28},
                    DARK_DISABLED);
        return;
    }

    // Whole pixel modules with a four module quiet zone keep the code scannable.
    unsigned span = code->size + 8;
    float module = (float)(int)(card.w / span);

    if (module < 1) {
        module = 1;
    }

    float origin_x = (float)(int)(card.x + (card.w - module * code->size) / 2);
    float origin_y = (float)(int)(card.y + (card.h - module * code->size) / 2);

    for (unsigned y = 0; y < code->size; ++y) {
        unsigned x = 0;

        while (x < code->size) {
            if (!qr_dark(code, x, y)) {
                ++x;
                continue;
            }

            unsigned run = x;

            while (run < code->size && qr_dark(code, run, y)) {
                ++run;
            }

            Rect cells = {origin_x + x * module, origin_y + y * module, (run - x) * module, module};
            canvas->box(canvas->context, cells, 0, DARK_BLACK);
            x = run;
        }
    }
}

void jam_ui_draw_toggle(const Scene *scene, Canvas *canvas, HitId id, float on) {
    if (!scene->hits[id].enabled) {
        return;
    }

    Rect toggle = scene->hits[id].rect;
    float hover = scene->keyboard_focus && scene->focus == id ? 1 : scene->hover[id];
    Color off = color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, hover);
    Color lit = color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, hover);
    canvas->box(canvas->context, toggle, toggle.h * 0.5f, color_mix(off, lit, on));

    float knob_x = toggle.x + 3 + (toggle.w - 24) * on;
    canvas->ellipse(canvas->context, (Rect){knob_x, toggle.y + 3, 18, 18}, true, 0,
                    color_mix(DARK_TEXT, DARK_BODY, on));
}

void jam_ui_set_knobs(Scene *scene, bool volume, bool playback) {
    scene->jam_knob_target[0] = volume ? 1.0f : 0.0f;
    scene->jam_knob_target[1] = playback ? 1.0f : 0.0f;

    // The first time a Jam is shown the switches start where they are; later changes slide.
    if (!scene->jam_knob_known) {
        scene->jam_knob[0] = scene->jam_knob_target[0];
        scene->jam_knob[1] = scene->jam_knob_target[1];
        scene->jam_knob_known = true;
        return;
    }

    if (scene->jam_knob[0] != scene->jam_knob_target[0] || scene->jam_knob[1] != scene->jam_knob_target[1]) {
        scene->animating = true;
    }
}

// Eases each knob over about 160 ms; returns whether one is still moving.
bool jam_ui_tick(Scene *scene, uint64_t elapsed) {
    bool moving = false;
    float step = (float)elapsed / 160.0f;

    for (unsigned i = 0; i < 2; ++i) {
        float *knob = &scene->jam_knob[i];
        float target = scene->jam_knob_target[i];

        if (*knob < target) {
            *knob = *knob + step < target ? *knob + step : target;
        } else if (*knob > target) {
            *knob = *knob - step > target ? *knob - step : target;
        }

        moving = moving || *knob != target;
    }

    return moving;
}

// The bar under the player: who is in the Jam and where it plays.
void jam_ui_draw_bar(const Scene *scene, const View *view, Canvas *canvas) {
    Rect bar = scene->jam_bar;

    if (bar.h <= 0) {
        return;
    }

    float hover = scene->keyboard_focus && scene->focus == HIT_JAM_BAR ? 1 : scene->hover[HIT_JAM_BAR];
    Color fill = color_mix(DARK_BRAND, DARK_BRAND_HOVER, hover);
    canvas->box(canvas->context, (Rect){bar.x + 8, bar.y + 2, bar.w - 16, bar.h - 6}, 6, fill);

    const char *host = jam_ui_host_name(scene);
    char title[160];

    if (host[0]) {
        snprintf(title, sizeof(title), "%s\u2019s Jam", host);
    } else {
        snprintf(title, sizeof(title), "%s", view->jam.owner ? "Your Jam" : "Jam");
    }

    const char *device = view->playback.device[0] ? view->playback.device : "";
    float device_w = device[0] && canvas->measure ? canvas->measure(canvas->context, device, 12) + 30 : 0;
    float title_w = canvas->measure_bold ? canvas->measure_bold(canvas->context, title, 12)
                    : canvas->measure    ? canvas->measure(canvas->context, title, 12) * 1.07f
                                         : 120;
    float pile = jam_ui_face_pile_width(scene, 3, 16);
    float right = bar.x + bar.w - 20;
    float y = bar.y + 2;
    float h = bar.h - 6;

    if (device_w > 0) {
        canvas_icon(canvas, ICON_SPEAKER, (Rect){right - device_w, y + (h - 14) / 2, 14, 14}, DARK_TEXT);
        canvas->text(canvas->context, device, (Rect){right - device_w + 20, y, device_w - 20, h}, 12,
                     TEXT_VCENTER | TEXT_BOLD, DARK_TEXT);
        right -= device_w + 12;
        canvas->box(canvas->context, (Rect){right, y + 5, 1, h - 10}, 0, DARK_TEXT);
        right -= 12;
    }

    canvas->text(canvas->context, title, (Rect){right - title_w, y, title_w + 4, h}, 12,
                 TEXT_VCENTER | TEXT_BOLD, DARK_TEXT);
    right -= title_w + 8;
    jam_ui_face_pile(scene, canvas, right - pile, y + (h - 16) / 2, 16, 3, fill);
}
