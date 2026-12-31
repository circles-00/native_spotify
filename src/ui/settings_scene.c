#include "settings_scene.h"
#include "dark_palette.h"

#include <stdio.h>

// NOTE: The page is a table of rows grouped into sections. One layout pass assigns every row's
// position and hit area; drawing walks the same table, so adding a setting is one table entry.

#define SETTINGS_ROW_LIMIT 16
#define SETTINGS_TOP 102.0f
#define SETTINGS_SECTION_GAP 28.0f
#define SETTINGS_HEADER_HEIGHT 34.0f
#define SETTINGS_ROW_GAP 10.0f
#define SETTINGS_BOTTOM_PADDING 40.0f

typedef enum { ROW_SECTION, ROW_TOGGLE, ROW_ACTION, ROW_CHOICE, ROW_FRAME_RATE } RowKind;

typedef struct {
    RowKind kind;
    HitId id;
    const char *title;
    float top;
    float height;
} SettingsRow;

static const char *const source_labels[3] = {"Automatic", "Built-in", "Spotify"};

static void label(Canvas *canvas, const char *value, Rect rect, float size, bool bold, Color color) {
    canvas->text(canvas->context, value, rect, size, bold ? TEXT_BOLD : 0, color);
}

static float row_height(RowKind kind) {
    switch (kind) {
    case ROW_SECTION:
        return SETTINGS_HEADER_HEIGHT;
    case ROW_TOGGLE:
        return 88.0f;
    case ROW_CHOICE:
    case ROW_FRAME_RATE:
        return 112.0f;
    case ROW_ACTION:
    default:
        return 66.0f;
    }
}

static unsigned add_row(SettingsRow *rows, unsigned count, RowKind kind, HitId id, const char *title) {
    if (count >= SETTINGS_ROW_LIMIT) {
        return count;
    }

    rows[count] = (SettingsRow){.kind = kind, .id = id, .title = title, .height = row_height(kind)};
    return count + 1;
}

static unsigned settings_rows(SettingsRow *rows) {
    unsigned count = 0;

    count = add_row(rows, count, ROW_SECTION, HIT_NONE, "Appearance");
    count = add_row(rows, count, ROW_FRAME_RATE, HIT_NONE, NULL);

    count = add_row(rows, count, ROW_SECTION, HIT_NONE, "Playback");
    count = add_row(rows, count, ROW_TOGGLE, HIT_SETTING_SEARCH_RADIO, NULL);

    count = add_row(rows, count, ROW_SECTION, HIT_NONE, "Radio & mixes");
    count = add_row(rows, count, ROW_CHOICE, HIT_SETTING_SOURCE_AUTO, NULL);
    count = add_row(rows, count, ROW_ACTION, HIT_SETTING_REGEN_MIXES, NULL);
    count = add_row(rows, count, ROW_ACTION, HIT_SETTING_REGEN_PLAYLISTS, NULL);
    count = add_row(rows, count, ROW_ACTION, HIT_SETTING_REGEN_TRACKS, NULL);
    count = add_row(rows, count, ROW_ACTION, HIT_SETTING_REGEN_ALL, NULL);

    count = add_row(rows, count, ROW_SECTION, HIT_NONE, "Lyrics");
    count = add_row(rows, count, ROW_TOGGLE, HIT_SETTING_LYRICS_HIDE_BAR, NULL);

    if (friends_available()) {
        count = add_row(rows, count, ROW_SECTION, HIT_NONE, "Spotify connection");
        count = add_row(rows, count, ROW_ACTION, HIT_SETTING_FRIENDS, NULL);
    }

    float top = SETTINGS_TOP;

    for (unsigned i = 0; i < count; ++i) {
        if (rows[i].kind == ROW_SECTION && i > 0) {
            top += SETTINGS_SECTION_GAP - SETTINGS_ROW_GAP;
        }

        rows[i].top = top;
        top += rows[i].height + (rows[i].kind == ROW_SECTION ? 0.0f : SETTINGS_ROW_GAP);
    }

    return count;
}

static float settings_height(const SettingsRow *rows, unsigned count) {
    if (!count) {
        return SETTINGS_TOP;
    }

    const SettingsRow *last = &rows[count - 1];
    return last->top + last->height + SETTINGS_BOTTOM_PADDING;
}

static Rect row_rect(const Scene *scene, const SettingsRow *row) {
    float x = scene->content.x + 24;
    float y = scene->content.y - scene->main_scroll.offset;
    float card_w = scene->content.w - 48;

    if (card_w > 760) {
        card_w = 760;
    }

    if (card_w < 260) {
        card_w = 260;
    }

    return (Rect){x, y + row->top, card_w, row->height};
}

static bool row_visible(const Scene *scene, Rect card) {
    return card.y + card.h > scene->content.y && card.y < scene->content.y + scene->content.h;
}

static Rect choice_segment(Rect card, unsigned index) {
    float width = card.w - 40.0f;

    if (width > 420.0f) {
        width = 420.0f;
    }

    float segment = width / 3.0f;
    return (Rect){card.x + 20.0f + segment * (float)index, card.y + card.h - 48.0f, segment, 32.0f};
}

static Rect frame_rate_segment(Rect card, unsigned index) {
    float width = card.w - 40.0f;

    if (width > 420.0f) {
        width = 420.0f;
    }

    float segment = width / 2.0f;
    return (Rect){card.x + 20.0f + segment * (float)index, card.y + card.h - 48.0f, segment, 32.0f};
}

static bool spotify_source_ready(const View *view) {
    return friends_available() && view->friends.connected;
}

void settings_scene_layout(Scene *scene, const View *view) {
    SettingsRow rows[SETTINGS_ROW_LIMIT];
    unsigned count = settings_rows(rows);

    scroll_layout(&scene->main_scroll, settings_height(rows, count), scene->content.h);

    for (unsigned i = 0; i < count; ++i) {
        const SettingsRow *row = &rows[i];
        Rect card = row_rect(scene, row);
        bool visible = row_visible(scene, card);

        if (row->kind == ROW_TOGGLE) {
            Rect toggle = {card.x + card.w - 64, card.y + (card.h - 24) * 0.5f, 44, 24};
            scene->hits[row->id] = (Hit){toggle, visible};
        } else if (row->kind == ROW_ACTION) {
            float btn_w = 118.0f;
            Rect btn = {card.x + card.w - btn_w - 20.0f, card.y + (card.h - 32.0f) * 0.5f, btn_w, 32.0f};
            bool needs_session = row->id != HIT_SETTING_FRIENDS;
            scene->hits[row->id] = (Hit){btn, visible && (!needs_session || view->authenticated)};
        } else if (row->kind == ROW_CHOICE) {
            for (unsigned option = 0; option < 3; ++option) {
                bool usable = option != 2 || friends_available();
                scene->hits[HIT_SETTING_SOURCE_AUTO + option] =
                    (Hit){choice_segment(card, option), visible && usable};
            }
        } else if (row->kind == ROW_FRAME_RATE) {
            scene->hits[HIT_SETTING_FRAME_RATE_SMOOTH] =
                (Hit){frame_rate_segment(card, 0), visible};
            scene->hits[HIT_SETTING_FRAME_RATE_LOW_POWER] =
                (Hit){frame_rate_segment(card, 1), visible};
        }
    }
}

static void draw_card(const Scene *scene, Canvas *canvas, Rect card, HitId id) {
    float hover = id != HIT_NONE ? scene->hover[id] : 0.0f;
    canvas->box(canvas->context, card, 8, color_mix(DARK_TILE, DARK_HOVER, hover * 0.35f));
}

static float text_width(Rect card, float reserved) {
    float width = card.w - reserved;
    return width < 120 ? 120 : width;
}

static void draw_toggle(const Scene *scene, const View *view, Canvas *canvas, const SettingsRow *row) {
    Rect card = row_rect(scene, row);
    bool search = row->id == HIT_SETTING_SEARCH_RADIO;
    bool enabled = search ? view->settings.search_radio : view->settings.lyrics_hide_player_bar;
    const char *title =
        search ? "Autoplay song radio from search" : "Auto-hide player bar in fullscreen lyrics";
    const char *line1 = search ? "Queue similar songs when you play a search result"
                               : "Slide the player bar out of view in fullscreen lyrics";
    const char *line2 = search ? "with repeat off or turn it off during playback."
                               : "and reveal it when moving the pointer to the bottom edge.";
    float width = text_width(card, 100);
    float hover = scene->hover[row->id];

    draw_card(scene, canvas, card, row->id);
    label(canvas, title, (Rect){card.x + 20, card.y + 16, width, 22}, 14, true, DARK_TEXT);
    label(canvas, line1, (Rect){card.x + 20, card.y + 42, width, 18}, 12, false, DARK_MUTED);
    label(canvas, line2, (Rect){card.x + 20, card.y + 60, width, 18}, 12, false, DARK_MUTED);

    Rect toggle = scene->hits[row->id].rect;
    Color track = enabled ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, hover)
                          : color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, hover);
    canvas->box(canvas->context, toggle, toggle.h * 0.5f, track);

    float knob_x = enabled ? toggle.x + toggle.w - 21 : toggle.x + 3;
    canvas->ellipse(canvas->context, (Rect){knob_x, toggle.y + 3, 18, 18}, true, 0,
                    enabled ? DARK_BODY : DARK_TEXT);
}

static const char *source_summary(const View *view) {
    int choice = view->settings.rec_provider;
    bool ready = spotify_source_ready(view);

    if (!friends_available()) {
        return "Spotify radio needs the Spotify bridge, which is not part of this build.";
    }

    if (choice == 1) {
        return "Always uses the built-in engine, which builds radio from public playlists.";
    }

    if (choice == 2) {
        return ready ? "Uses Spotify's own radio and your Daily Mixes."
                     : "Sign in under Spotify connection; the built-in engine is used until then.";
    }

    return ready ? "Now using Spotify's own radio and your Daily Mixes."
                 : "Now using the built-in engine. Sign in below to switch to Spotify radio.";
}

static void draw_choice(const Scene *scene, const View *view, Canvas *canvas, const SettingsRow *row) {
    Rect card = row_rect(scene, row);
    float width = text_width(card, 40);

    draw_card(scene, canvas, card, HIT_NONE);
    label(canvas, "Where radio and mixes come from", (Rect){card.x + 20, card.y + 16, width, 22}, 14, true,
          DARK_TEXT);
    label(canvas, source_summary(view), (Rect){card.x + 20, card.y + 40, width, 18}, 12, false, DARK_MUTED);

    for (unsigned option = 0; option < 3; ++option) {
        HitId id = HIT_SETTING_SOURCE_AUTO + option;
        Rect segment = scene->hits[id].rect;
        bool selected = view->settings.rec_provider == (int)option;
        bool usable = scene->hits[id].enabled;
        float hover = scene->hover[id];
        Rect pill = {segment.x + 2, segment.y, segment.w - 4, segment.h};
        Color fill = selected ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, hover)
                              : color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, hover);
        Color text = selected ? DARK_BODY : usable ? DARK_TEXT : DARK_MUTED;

        canvas->box(canvas->context, pill, pill.h * 0.5f, fill);
        canvas->text(canvas->context, source_labels[option], pill, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                     text);
    }
}

static void draw_frame_rate(const Scene *scene, const View *view, Canvas *canvas, const SettingsRow *row) {
    Rect card = row_rect(scene, row);
    float width = text_width(card, 40);
    bool low_power = view->settings.frame_rate_mode == FRAME_RATE_LOW_POWER;

    draw_card(scene, canvas, card, HIT_NONE);
    label(canvas, "Frame rate", (Rect){card.x + 20, card.y + 16, width, 22}, 14, true, DARK_TEXT);
    label(canvas,
          low_power ? "Caps rendering near 60 fps to save battery."
                    : "Matches your display refresh rate, up to 165 fps.",
          (Rect){card.x + 20, card.y + 40, width, 18}, 12, false, DARK_MUTED);

    static const char *const labels[2] = {"Smooth", "60 fps (low power)"};
    const HitId ids[2] = {HIT_SETTING_FRAME_RATE_SMOOTH, HIT_SETTING_FRAME_RATE_LOW_POWER};

    for (unsigned option = 0; option < 2; ++option) {
        Rect segment = scene->hits[ids[option]].rect;
        bool selected = (view->settings.frame_rate_mode == FRAME_RATE_LOW_POWER) == (option == 1);
        float hover = scene->hover[ids[option]];
        Rect pill = {segment.x + 2, segment.y, segment.w - 4, segment.h};
        Color fill = selected ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, hover)
                              : color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, hover);
        canvas->box(canvas->context, pill, pill.h * 0.5f, fill);
        canvas->text(canvas->context, labels[option], pill, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                     selected ? DARK_BODY : DARK_TEXT);
    }
}

static void action_text(const View *view, HitId id, const char **title, const char **subtitle,
                        const char **button, bool *primary) {
    *primary = false;
    *button = "Refresh";

    switch (id) {
    case HIT_SETTING_REGEN_MIXES:
        *title = "Daily mixes";
        *subtitle = "Your Daily Mixes and top mixes, or mixes from artists you played.";
        return;
    case HIT_SETTING_REGEN_PLAYLISTS:
        *title = "Suggested playlists";
        *subtitle = "Playlists featuring artists you listen to.";
        return;
    case HIT_SETTING_REGEN_TRACKS:
        *title = "Recommended songs";
        *subtitle = "Songs based on your recent listening.";
        return;
    case HIT_SETTING_REGEN_ALL:
        *title = "All Home suggestions";
        *subtitle = "Refresh all suggestions before the next daily update.";
        *primary = true;
        return;
    case HIT_SETTING_FRIENDS:
    default: {
        bool connected = view->friends.connected;
        bool waiting = view->friends.state == FRIENDS_LOADING && !connected;

        *title = "Spotify sign-in";
        *subtitle = waiting     ? "Waiting for Spotify sign-in in your browser…"
                    : connected ? "Connected: Spotify radio, Daily Mixes, Listening activity and credits."
                                : "Sign in for Spotify radio, Daily Mixes, Listening activity and credits.";
        *button = waiting ? "Cancel" : connected ? "Disconnect" : "Connect";
        *primary = !connected && !waiting;
        return;
    }
    }
}

static unsigned refresh_mask_for(HitId id) {
    switch (id) {
    case HIT_SETTING_REGEN_MIXES:
        return HOME_CACHE_MIXES;
    case HIT_SETTING_REGEN_PLAYLISTS:
        return HOME_CACHE_PLAYLISTS;
    case HIT_SETTING_REGEN_TRACKS:
        return HOME_CACHE_TRACKS;
    case HIT_SETTING_REGEN_ALL:
        return HOME_CACHE_ALL;
    default:
        return 0;
    }
}

static void draw_action(const Scene *scene, const View *view, Canvas *canvas, const SettingsRow *row) {
    Rect card = row_rect(scene, row);
    const char *title = "";
    const char *subtitle = "";
    const char *button = "";
    bool primary = false;

    action_text(view, row->id, &title, &subtitle, &button, &primary);

    float width = text_width(card, 170);
    float hover = scene->hover[row->id];

    draw_card(scene, canvas, card, row->id);
    label(canvas, title, (Rect){card.x + 20, card.y + 13, width, 20}, 14, true, DARK_TEXT);
    label(canvas, subtitle, (Rect){card.x + 20, card.y + 36, width, 18}, 12, false, DARK_MUTED);

    Rect btn = scene->hits[row->id].rect;
    Color fill = primary ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, hover)
                         : color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, hover);
    Color ink = primary ? DARK_BODY : DARK_TEXT;
    canvas->box(canvas->context, btn, btn.h * 0.5f, fill);

    unsigned refresh_mask = refresh_mask_for(row->id);

    if (refresh_mask) {
        bool spinning = (view->home_refresh_mask & refresh_mask) == refresh_mask;
        float angle = spinning ? scene->home_refresh_spin : 0.0f;
        float icon_size = 14.0f;
        float gap = 7.0f;
        float text_w = canvas->measure_bold ? canvas->measure_bold(canvas->context, button, 12.0f)
                       : canvas->measure    ? canvas->measure(canvas->context, button, 12.0f)
                                            : 48.0f;
        float content_w = icon_size + gap + text_w;
        float start_x = btn.x + (btn.w - content_w) * 0.5f;

        if (start_x < btn.x + 10.0f) {
            start_x = btn.x + 10.0f;
        }

        Rect icon_rect = {start_x, btn.y + (btn.h - icon_size) * 0.5f, icon_size, icon_size};
        Rect text_rect = {start_x + icon_size + gap, btn.y, btn.x + btn.w - (start_x + icon_size + gap) - 8.0f,
                          btn.h};
        canvas_refresh_icon(canvas, icon_rect, angle, ink);
        canvas->text(canvas->context, button, text_rect, 12, TEXT_BOLD | TEXT_VCENTER, ink);
        return;
    }

    canvas->text(canvas->context, button, btn, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, ink);
}

void settings_scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    float x = scene->content.x + 24;
    float y = scene->content.y - scene->main_scroll.offset;
    float width = scene->content.w - 48;

    label(canvas, "Settings", (Rect){x, y + 36, width, 46}, 32, true, DARK_TEXT);

    SettingsRow rows[SETTINGS_ROW_LIMIT];
    unsigned count = settings_rows(rows);

    for (unsigned i = 0; i < count; ++i) {
        const SettingsRow *row = &rows[i];
        Rect card = row_rect(scene, row);

        if (!row_visible(scene, card)) {
            continue;
        }

        switch (row->kind) {
        case ROW_SECTION:
            label(canvas, row->title, (Rect){x, card.y, width, 24}, 16, true, DARK_TEXT);
            break;
        case ROW_TOGGLE:
            draw_toggle(scene, view, canvas, row);
            break;
        case ROW_CHOICE:
            draw_choice(scene, view, canvas, row);
            break;
        case ROW_FRAME_RATE:
            draw_frame_rate(scene, view, canvas, row);
            break;
        case ROW_ACTION:
            draw_action(scene, view, canvas, row);
            break;
        }
    }
}
