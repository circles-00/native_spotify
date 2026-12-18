#include "settings_scene.h"
#include "dark_palette.h"

static void label(Canvas *canvas, const char *value, Rect rect, float size, bool bold, Color color) {
    canvas->text(canvas->context, value, rect, size, bold ? TEXT_BOLD : 0, color);
}

static Rect settings_card_rect(const Scene *scene, float top) {
    float x = scene->content.x + 24;
    float y = scene->content.y - scene->main_scroll.offset;
    float card_w = scene->content.w - 48;

    if (card_w > 760) {
        card_w = 760;
    }

    if (card_w < 260) {
        card_w = 260;
    }

    return (Rect){x, y + top, card_w, 88};
}

void settings_scene_layout(Scene *scene, const View *view) {
    scroll_layout(&scene->main_scroll, 750, scene->content.h);
    Rect radio_card = settings_card_rect(scene, 136);
    Rect toggle = {radio_card.x + radio_card.w - 64, radio_card.y + (radio_card.h - 24) * 0.5f, 44, 24};
    bool radio_visible =
        radio_card.y + radio_card.h > scene->content.y && radio_card.y < scene->content.y + scene->content.h;
    scene->hits[HIT_SETTING_SEARCH_RADIO] = (Hit){toggle, radio_visible};

    static const HitId home_ids[4] = {HIT_SETTING_REGEN_MIXES, HIT_SETTING_REGEN_PLAYLISTS,
                                      HIT_SETTING_REGEN_TRACKS, HIT_SETTING_REGEN_ALL};

    for (unsigned i = 0; i < 4; ++i) {
        Rect card = settings_card_rect(scene, 286.0f + i * 76.0f);
        card.h = 66;
        float btn_w = 112.0f;
        Rect btn = {card.x + card.w - btn_w - 20.0f, card.y + (card.h - 32.0f) * 0.5f, btn_w, 32.0f};
        bool visible = card.y + card.h > scene->content.y && card.y < scene->content.y + scene->content.h;
        scene->hits[home_ids[i]] = (Hit){btn, visible && view->authenticated};
    }

    if (friends_available()) {
        Rect card = settings_card_rect(scene, 636.0f);
        card.h = 66;
        float btn_w = 112.0f;
        Rect btn = {card.x + card.w - btn_w - 20.0f, card.y + (card.h - 32.0f) * 0.5f, btn_w, 32.0f};
        bool visible = card.y + card.h > scene->content.y && card.y < scene->content.y + scene->content.h;
        scene->hits[HIT_SETTING_FRIENDS] = (Hit){btn, visible};
    }
}

void settings_scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    float x = scene->content.x + 24;
    float y = scene->content.y - scene->main_scroll.offset;
    float width = scene->content.w - 48;

    label(canvas, "Settings", (Rect){x, y + 36, width, 46}, 32, true, DARK_TEXT);
    label(canvas, "Playback", (Rect){x, y + 102, width, 24}, 16, true, DARK_TEXT);

    Rect card = settings_card_rect(scene, 136);
    canvas->box(canvas->context, card, 8,
                color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_SETTING_SEARCH_RADIO] * 0.35f));

    float text_w = card.w - 100;

    if (text_w < 120) {
        text_w = 120;
    }

    label(canvas, "Autoplay song radio from search", (Rect){card.x + 20, card.y + 16, text_w, 22}, 14, true,
          DARK_TEXT);
    label(canvas, "Queue similar songs when you play a search result",
          (Rect){card.x + 20, card.y + 42, text_w, 18}, 12, false, DARK_MUTED);
    label(canvas, "with repeat off or turn it off during playback.",
          (Rect){card.x + 20, card.y + 60, text_w, 18}, 12, false, DARK_MUTED);

    Rect toggle = scene->hits[HIT_SETTING_SEARCH_RADIO].rect;
    bool enabled = view->settings.search_radio;
    Color track = enabled
                      ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, scene->hover[HIT_SETTING_SEARCH_RADIO])
                      : color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, scene->hover[HIT_SETTING_SEARCH_RADIO]);
    canvas->box(canvas->context, toggle, toggle.h * 0.5f, track);

    float knob_x = enabled ? toggle.x + toggle.w - 21 : toggle.x + 3;
    canvas->ellipse(canvas->context, (Rect){knob_x, toggle.y + 3, 18, 18}, true, 0,
                    enabled ? DARK_BODY : DARK_TEXT);

    label(canvas, "Home", (Rect){x, y + 252, width, 24}, 16, true, DARK_TEXT);

    static const HitId home_ids[4] = {HIT_SETTING_REGEN_MIXES, HIT_SETTING_REGEN_PLAYLISTS,
                                      HIT_SETTING_REGEN_TRACKS, HIT_SETTING_REGEN_ALL};
    static const char *home_titles[4] = {"Daily mixes", "Suggested playlists", "Recommended songs",
                                         "All Home suggestions"};
    static const char *home_subs[4] = {
        "Mixes based on artists you’ve played recently.", "Playlists featuring artists you listen to.",
        "Songs based on your recent listening.", "Refresh all suggestions before the next daily update."};
    static const char *home_btns[4] = {"Refresh", "Refresh", "Refresh", "Refresh"};

    for (unsigned i = 0; i < 4; ++i) {
        Rect row = settings_card_rect(scene, 286.0f + i * 76.0f);
        row.h = 66;
        float hover = scene->hover[home_ids[i]];
        canvas->box(canvas->context, row, 8, color_mix(DARK_TILE, DARK_HOVER, hover * 0.35f));

        float row_text_w = row.w - 164.0f;

        if (row_text_w < 120) {
            row_text_w = 120;
        }

        label(canvas, home_titles[i], (Rect){row.x + 20, row.y + 13, row_text_w, 20}, 14, true, DARK_TEXT);
        label(canvas, home_subs[i], (Rect){row.x + 20, row.y + 36, row_text_w, 18}, 12, false, DARK_MUTED);

        Rect btn = scene->hits[home_ids[i]].rect;
        Color pill_fill = i == 3 ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, hover)
                                 : color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, hover);
        Color pill_text = i == 3 ? DARK_BODY : DARK_TEXT;
        canvas->box(canvas->context, btn, btn.h * 0.5f, pill_fill);
        canvas->text(canvas->context, home_btns[i], btn, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                     pill_text);
    }

    if (friends_available()) {
        label(canvas, "Social", (Rect){x, y + 602, width, 24}, 16, true, DARK_TEXT);

        Rect row = settings_card_rect(scene, 636.0f);
        row.h = 66;
        float hover = scene->hover[HIT_SETTING_FRIENDS];
        canvas->box(canvas->context, row, 8, color_mix(DARK_TILE, DARK_HOVER, hover * 0.35f));

        float row_text_w = row.w - 164.0f;

        if (row_text_w < 120) {
            row_text_w = 120;
        }

        bool connected = view->friends.connected;
        bool waiting_login = view->friends.state == FRIENDS_LOADING && !connected;
        label(canvas, "Listening activity", (Rect){row.x + 20, row.y + 13, row_text_w, 20}, 14, true,
              DARK_TEXT);
        label(canvas,
              waiting_login ? "Waiting for Spotify sign-in in your browser…"
              : connected   ? "Connected to Spotify Listening Activity."
                            : "Sign in to see what your friends are listening to.",
              (Rect){row.x + 20, row.y + 36, row_text_w, 18}, 12, false, DARK_MUTED);

        Rect btn = scene->hits[HIT_SETTING_FRIENDS].rect;
        Color pill_fill = (connected || waiting_login)
                              ? color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, hover)
                              : color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, hover);
        Color pill_text = (connected || waiting_login) ? DARK_TEXT : DARK_BODY;
        const char *btn_label = waiting_login ? "Cancel" : connected ? "Disconnect" : "Connect";
        canvas->box(canvas->context, btn, btn.h * 0.5f, pill_fill);
        canvas->text(canvas->context, btn_label, btn, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                     pill_text);
    }
}
