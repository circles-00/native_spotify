#include "scene_draw_internal.h"
#include "dark_palette.h"
#include "scene_internal.h"
#include "app_name.h"
#include "platform.h"
#include <string.h>

static void centered_text(Canvas *canvas, const char *value, Rect rect, float size, bool bold, Color color) {
    canvas->text(canvas->context, value, rect, size,
                 TEXT_CENTER | (bold ? TEXT_BOLD : 0) | (rect.h <= size * 2 ? TEXT_VCENTER : 0), color);
}

void scene_draw_intro(const Scene *scene, const View *view, Canvas *canvas) {
    float cx = scene->width * 0.5f;
    float cy = scene->height * 0.5f;
    canvas->box(canvas->context, (Rect){cx - 180, cy - 150, 360, 290}, 20,
                color_mix(DARK_BODY, DARK_TILE, 0.35f));
    canvas_brand_logo(canvas, (Rect){cx - 46, cy - 114, 92, 92});
    centered_text(canvas, NATIVE_APP_NAME, (Rect){cx - 160, cy - 4, 320, 36}, 26, true, DARK_TEXT);
    centered_text(canvas, view->authenticated ? "Loading your music…" : "Connecting to Spotify…",
                  (Rect){cx - 160, cy + 36, 320, 24}, 13, false, DARK_MUTED);

    Rect track = {cx - 96, cy + 82, 192, 4};
    canvas->box(canvas->context, track, 2, DARK_TILE);
    float phase = (float)(platform_milliseconds() % 1300) / 1300.0f;
    float pill_w = 64.0f;
    float pill_x = track.x - pill_w * 0.5f + phase * (track.w + pill_w * 0.5f);
    float left = pill_x < track.x ? track.x : pill_x;
    float right = pill_x + pill_w > track.x + track.w ? track.x + track.w : pill_x + pill_w;

    if (right > left) {
        canvas->box(canvas->context, (Rect){left, track.y, right - left, track.h}, 2, DARK_ACCENT);
    }
}

void scene_draw_login(Scene *scene, const View *view, Canvas *canvas) {
    Rect panel = scene->login_panel;
    canvas->gradient(canvas->context, panel, 16, DARK_TILE, DARK_BODY);
    canvas->clip(canvas->context, panel, 16);
    canvas_brand_logo(canvas, (Rect){panel.x + panel.w / 2 - 24, panel.y + 24, 48, 48});
    centered_text(canvas, NATIVE_APP_NAME, (Rect){panel.x + 40, panel.y + 78, panel.w - 80, 22}, 14, true,
                  DARK_MUTED);
    centered_text(canvas, "Log in to Spotify", (Rect){panel.x + 32, panel.y + 108, panel.w - 64, 40}, 28,
                  true, DARK_TEXT);

    scene_draw_text(canvas, "1. Create an app in the Spotify Developer Dashboard.",
                    (Rect){panel.x + 40, panel.y + 152, panel.w - 80, 22}, 13, false, DARK_MUTED);
    scene_draw_text(canvas, "2. Add this redirect URI in the app settings.",
                    (Rect){panel.x + 40, panel.y + 176, panel.w - 80, 22}, 13, false, DARK_MUTED);
    scene_draw_text(canvas, REDIRECT_URI, (Rect){panel.x + 58, panel.y + 198, panel.w - 186, 22}, 13, true,
                    DARK_TEXT);

    Rect copy = scene->hits[HIT_COPY_REDIRECT].rect;
    float copy_hover = scene->hover[HIT_COPY_REDIRECT];
    canvas->box(canvas->context, copy, copy.h / 2, color_mix(DARK_HOVER, DARK_CONTROL, copy_hover));
    canvas->text(canvas->context, scene->redirect_copied ? "Copied" : "Copy", copy, 12,
                 TEXT_CENTER | TEXT_BOLD | TEXT_VCENTER, scene->redirect_copied ? DARK_ACCENT : DARK_TEXT);

    const HitId link_ids[] = {HIT_DEV_DASHBOARD, HIT_DEV_GUIDE};
    const char *link_labels[] = {"Developer Dashboard", "Setup guide"};

    for (unsigned i = 0; i < 2; ++i) {
        Rect link = scene->hits[link_ids[i]].rect;
        float hover = scene->hover[link_ids[i]];
        canvas->box(canvas->context, link, link.h / 2, color_mix(DARK_HOVER, DARK_CONTROL, hover));
        canvas_icon(canvas, ICON_EXTERNAL_LINK, (Rect){link.x + 14, link.y + 10, 14, 14},
                    color_mix(DARK_MUTED, DARK_TEXT, hover));
        canvas->text(canvas->context, link_labels[i], (Rect){link.x + 34, link.y, link.w - 44, link.h}, 12,
                     TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
    }

    scene_draw_text(canvas, "3. Paste your Spotify Client ID",
                    (Rect){panel.x + 40, panel.y + 282, panel.w - 80, 20}, 13, true, DARK_TEXT);
    Rect field = scene->hits[HIT_CLIENT_ID].rect;
    bool focused = scene->focus == HIT_CLIENT_ID;
    Color fill = color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_CLIENT_ID]);

    if (focused) {
        canvas->box(canvas->context, field, 8, DARK_ACCENT);
        canvas->box(canvas->context, (Rect){field.x + 1, field.y + 1, field.w - 2, field.h - 2}, 7, fill);
    } else {
        canvas->box(canvas->context, field, 8, DARK_BORDER);
        canvas->box(canvas->context, (Rect){field.x + 1, field.y + 1, field.w - 2, field.h - 2}, 7, fill);
    }

    scene_draw_input_text(scene, canvas, (Rect){field.x + 12, field.y + 4, field.w - 24, field.h - 8},
                          scene->client_id, "32-character Client ID", HIT_CLIENT_ID, focused);

    scene_draw_button(scene, canvas, HIT_ACCOUNT,
                      view->connecting ? "Check your browser…" : "Continue with Spotify", ICON_LINK, true,
                      DARK_BODY, 18, false);
    char hint[128];
    bool has_hint = !view->connecting && client_id_hint(scene->client_id, hint, sizeof(hint));
    const char *footer = "Your Client ID is saved on this device.";

    if (view->connecting) {
        footer = "Approve Spotify access in your browser, then return here.";
    } else if (has_hint) {
        footer = hint;
    }

    centered_text(canvas, footer, (Rect){panel.x + 40, panel.y + 430, panel.w - 80, 22}, 12, view->connecting,
                  view->connecting ? DARK_TEXT : DARK_MUTED);

    if (view->status[0] && strcmp(view->status, SIGN_IN_PROMPT)) {
        centered_text(canvas, view->status, (Rect){panel.x + 40, panel.y + 458, panel.w - 80, 56}, 12, false,
                      view->connecting ? DARK_MUTED : DARK_ERROR);
    }

    canvas->unclip(canvas->context);
}
