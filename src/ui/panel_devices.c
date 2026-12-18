#include "panel_scene_internal.h"
#include "panel_scene.h"
#include "dark_palette.h"
#include <stdio.h>
#include <string.h>

Icon panel_device_icon(const View *view, const Device *device) {
    if (view->engine_device_id[0] && !strcmp(device->id, view->engine_device_id)) {
        return ICON_DEVICE;
    }

    if (!strcmp(device->type, "Computer")) {
        return ICON_DEVICE;
    }

    if (!strcmp(device->type, "Smartphone") || !strcmp(device->type, "Tablet")) {
        return ICON_PHONE;
    }

    return ICON_SPEAKER;
}

static int current_device(const View *view) {
    for (unsigned i = 0; i < view->devices.count; ++i) {
        const Device *device = &view->devices.items[i];

        if (view->playback.has_device && device->id[0] && !strcmp(device->id, view->playback.device_id)) {
            return (int)i;
        }
    }

    for (unsigned i = 0; i < view->devices.count; ++i) {
        if (view->devices.items[i].active) {
            return (int)i;
        }
    }

    return -1;
}

static unsigned other_devices(const View *view, int *out) {
    int current = current_device(view);
    unsigned count = 0;

    if (view->engine != ENGINE_READY) {
        out[count++] = -1;
    }

    for (unsigned i = 0; i < view->devices.count; ++i) {
        if ((int)i != current) {
            out[count++] = (int)i;
        }
    }

    return count;
}

static Rect device_card(Rect panel) {
    return (Rect){panel.x + 12, panel.y + 52, panel.w - 24, 140};
}

static float device_list_top(Rect panel) {
    return panel.y + 236;
}

void panel_devices_layout(Scene *scene, const View *view, Rect rect) {
    Rect card = device_card(rect);
    float center = card.x + card.w / 2;
    bool connected = view->playback.has_device;

    scene->hits[HIT_PANEL_PREVIOUS] = (Hit){{center - 68, card.y + 92, 32, 32},
                                            connected && playback_can_command(&view->playback, "previous")};
    scene->hits[HIT_PANEL_PLAY] = (Hit){{center - 20, card.y + 88, 40, 40}, connected};
    scene->hits[HIT_PANEL_NEXT] =
        (Hit){{center + 36, card.y + 92, 32, 32}, connected && playback_can_command(&view->playback, "next")};

    int entries[DEVICE_LIMIT + 1];
    unsigned count = other_devices(view, entries);
    float top = device_list_top(rect);
    float bottom = rect.y + rect.h - 8;
    unsigned capacity = bottom > top ? (unsigned)((bottom - top) / 56) : 0;
    scene->device_visible = capacity;

    if (scene->device_first + capacity > count) {
        scene->device_first = count > capacity ? count - capacity : 0;
    }

    for (unsigned slot = 0; slot < capacity && scene->device_first + slot < count; ++slot) {
        int index = entries[scene->device_first + slot];
        Rect row = {rect.x + 8, top + slot * 56, rect.w - 16, 52};

        if (index < 0) {
            scene->hits[HIT_TRANSFER] = (Hit){row, true};
            continue;
        }

        scene->hits[HIT_DEVICE_FIRST + index] = (Hit){row, device_can_transfer(&view->devices.items[index])};
    }
}

void panel_devices_draw(const Scene *scene, const View *view, Canvas *canvas, Rect rect) {
    Rect card = device_card(rect);
    int current = current_device(view);
    bool connected = view->playback.has_device;
    canvas->box(canvas->context, card, 8, DARK_TILE);

    if (!connected) {
        canvas_icon(canvas, ICON_SPEAKER, (Rect){card.x + 16, card.y + 18, 28, 28}, DARK_MUTED);
        panel_label(canvas, "No active device", (Rect){card.x + 56, card.y + 14, card.w - 68, 20}, 14, true,
                    DARK_TEXT);
        panel_label(canvas, "Choose a device below to start listening.",
                    (Rect){card.x + 56, card.y + 36, card.w - 68, 36}, 12, false, DARK_MUTED);
    } else {
        const Device *device = current >= 0 ? &view->devices.items[current] : NULL;
        bool local = view->engine_device_id[0] && !strcmp(view->playback.device_id, view->engine_device_id);
        Icon icon = device ? panel_device_icon(view, device) : local ? ICON_DEVICE : ICON_SPEAKER;
        const char *name = local                      ? "This computer"
                           : view->playback.device[0] ? view->playback.device
                                                      : "Device";

        canvas_icon(canvas, icon, (Rect){card.x + 16, card.y + 18, 28, 28}, DARK_ACCENT);
        panel_label(canvas, view->playback.playing ? "Playing on" : "Current device",
                    (Rect){card.x + 56, card.y + 12, card.w - 68, 18}, 11, false, DARK_MUTED);
        panel_label(canvas, name, (Rect){card.x + 56, card.y + 30, card.w - 68, 24}, 15, true, DARK_ACCENT);

        if (view->playback.title[0]) {
            char now[1100];
            snprintf(now, sizeof(now), "%s%s%s", view->playback.title, view->playback.artist[0] ? " · " : "",
                     view->playback.artist);
            panel_label(canvas, now, (Rect){card.x + 56, card.y + 54, card.w - 68, 20}, 12, false,
                        DARK_MUTED);
        }
    }

    const HitId controls[] = {HIT_PANEL_PREVIOUS, HIT_PANEL_PLAY, HIT_PANEL_NEXT};
    const Icon icons[] = {ICON_PREVIOUS, view->playback.playing ? ICON_PAUSE : ICON_PLAY, ICON_NEXT};

    for (unsigned i = 0; i < 3; ++i) {
        HitId id = controls[i];
        Rect button = scene->hits[id].rect;
        bool enabled = scene->hits[id].enabled;
        bool play = id == HIT_PANEL_PLAY;
        float inset = play ? 11 : 8;

        if (play) {
            canvas->box(canvas->context, button, button.h / 2,
                        enabled ? color_mix(DARK_TEXT, DARK_WHITE, scene->hover[id]) : DARK_HOVER);
        } else if (scene->hover[id] > .01f) {
            canvas->box(canvas->context, button, button.h / 2,
                        color_mix(DARK_TILE, DARK_HOVER, scene->hover[id]));
        }

        Color color = play      ? DARK_BODY
                      : enabled ? color_mix(DARK_MUTED, DARK_TEXT, scene->hover[id])
                                : DARK_DISABLED;
        canvas_icon(canvas, icons[i],
                    (Rect){button.x + inset, button.y + inset, button.w - 2 * inset, button.h - 2 * inset},
                    color);
    }

    panel_label(canvas, "Select another device", (Rect){rect.x + 16, rect.y + 206, rect.w - 32, 22}, 14, true,
                DARK_TEXT);

    int entries[DEVICE_LIMIT + 1];
    unsigned count = other_devices(view, entries);

    if (!count) {
        panel_label(canvas,
                    "No other devices found. Open Spotify on your phone, speaker or TV to see it here.",
                    (Rect){rect.x + 16, device_list_top(rect) + 4, rect.w - 32, 54}, 12, false, DARK_MUTED);
        return;
    }

    for (unsigned slot = 0; slot < scene->device_visible && scene->device_first + slot < count; ++slot) {
        int index = entries[scene->device_first + slot];
        HitId id = index < 0 ? HIT_TRANSFER : (HitId)(HIT_DEVICE_FIRST + index);
        Rect row = scene->hits[id].rect;
        bool enabled = scene->hits[id].enabled;

        if (scene->hover[id] > .01f && enabled) {
            canvas->box(canvas->context, row, 6, color_mix(DARK_CHROME, DARK_HOVER, scene->hover[id]));
        }

        const Device *device = index < 0 ? NULL : &view->devices.items[index];
        bool local = !device || (view->engine_device_id[0] && !strcmp(device->id, view->engine_device_id));
        Icon icon = device ? panel_device_icon(view, device) : ICON_DEVICE;
        const char *name = local ? "This computer" : device->name;
        const char *detail = !device              ? "Set up Spotify Soloist to play here"
                             : device->restricted ? "Can't be controlled from this app"
                             : local              ? "This app"
                                                  : "Spotify Connect";
        Color color = enabled ? DARK_TEXT : DARK_DISABLED;

        canvas_icon(canvas, icon, (Rect){row.x + 10, row.y + 13, 26, 26}, color);
        panel_label(canvas, name, (Rect){row.x + 48, row.y + 7, row.w - 56, 20}, 14, false, color);
        panel_label(canvas, detail, (Rect){row.x + 48, row.y + 27, row.w - 56, 18}, 11, false, DARK_MUTED);
    }
}
