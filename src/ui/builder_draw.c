#include "builder_scene_internal.h"
#include "builder_scene.h"
#include "scene_internal.h"
#include "dark_palette.h"
#include "platform.h"
#include "skeleton.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static void label(Canvas *canvas, const char *value, Rect rect, float size, bool bold, Color color) {
    canvas->text(canvas->context, value, rect, size, bold ? TEXT_BOLD : 0, color);
}

static void draw_slider(const Scene *scene, Canvas *canvas, HitId id, const char *title, const char *badge,
                        const char *left_label, const char *right_label, unsigned value) {
    Rect track = scene->hits[id].rect;
    float hover = scene->dragging == id ? 1.0f : scene->hover[id];

    label(canvas, title, (Rect){track.x, track.y - 26.0f, track.w * 0.55f, 20.0f}, 14, true, DARK_TEXT);

    float val_w = canvas->measure ? canvas->measure(canvas->context, badge, 12.5f) + 6.0f : 180.0f;
    label(canvas, badge, (Rect){track.x + track.w - val_w, track.y - 25.0f, val_w, 20.0f}, 12.5f, true,
          DARK_ACCENT);

    float bar_y = track.y + (track.h - 6.0f) * 0.5f;
    Rect rail = {track.x, bar_y, track.w, 6.0f};
    canvas->box(canvas->context, rail, 3.0f, DARK_BORDER);

    float frac = (float)value / 100.0f;
    float fill_w = rail.w * frac;

    if (fill_w > 0.0f) {
        Color fill = color_mix(DARK_PROGRESS, DARK_ACCENT, hover);
        canvas->box(canvas->context, (Rect){rail.x, rail.y, fill_w, rail.h}, 3.0f, fill);
    }

    float knob_d = hover > 0.05f ? 16.0f : 14.0f;
    float knob_x = rail.x + fill_w - knob_d * 0.5f;

    if (knob_x < rail.x) {
        knob_x = rail.x;
    }

    if (knob_x + knob_d > rail.x + rail.w) {
        knob_x = rail.x + rail.w - knob_d;
    }

    canvas->ellipse(canvas->context, (Rect){knob_x, track.y + (track.h - knob_d) * 0.5f, knob_d, knob_d},
                    true, 0, DARK_TEXT);

    label(canvas, left_label, (Rect){track.x, track.y + 24.0f, 180.0f, 16.0f}, 11.5f, false, DARK_MUTED);
    float rw = canvas->measure ? canvas->measure(canvas->context, right_label, 11.5f) + 4.0f : 100.0f;
    label(canvas, right_label, (Rect){track.x + track.w - rw, track.y + 24.0f, rw, 16.0f}, 11.5f, false,
          DARK_MUTED);
}

static void draw_tab(const Scene *scene, Canvas *canvas, HitId id, const char *text_label, bool active) {
    Rect r = scene->hits[id].rect;
    float hover = scene->hover[id];
    Color bg = active ? DARK_TEXT : color_mix(DARK_CHROME, DARK_HOVER, hover);
    Color fg = active ? DARK_BODY : DARK_TEXT;
    canvas->box(canvas->context, r, r.h * 0.5f, bg);
    canvas->text(canvas->context, text_label, r, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, fg);
}

static void format_duration(unsigned ms, char *out, size_t capacity) {
    unsigned total_s = ms / 1000u;
    snprintf(out, capacity, "%u:%02u", total_s / 60u, total_s % 60u);
}

void builder_scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    builder_scene_ensure_draft(scene, view);
    scene->builder_loading = view->rec_preview.loading;
    RecSeedItem items[BUILDER_RESULT_SLOTS];
    unsigned item_count = builder_collect_browser_items(scene, view, items, BUILDER_RESULT_SLOTS);
    LabMetrics m = builder_compute_metrics(scene, view, item_count);
    const RecEngine *draft = &scene->builder_draft;

    float y0 = scene->content.y - scene->main_scroll.offset;

    Rect badge = {m.left_x, y0 + 20.0f, 44.0f, 44.0f};
    canvas->box(canvas->context, badge, 12.0f, DARK_ACCENT_TINT);
    canvas_icon(canvas, ICON_MIX_BUILDER, (Rect){badge.x + 11.0f, badge.y + 11.0f, 22.0f, 22.0f},
                DARK_ACCENT);
    label(canvas, "Mixtape", (Rect){m.left_x + 58.0f, y0 + 18.0f, 300.0f, 30.0f}, 26, true, DARK_TEXT);
    label(canvas, "Choose songs to build your mix.",
          (Rect){m.left_x + 58.0f, y0 + 50.0f, m.left_w + m.right_w - 58.0f, 20.0f}, 13, false, DARK_MUTED);

    Rect seeds_card = {m.left_x, y0 + m.y_seeds, m.left_w, m.h_seeds};
    canvas->box(canvas->context, seeds_card, 12.0f, DARK_TILE);
    const char *selection = draft->seed_count >= REC_SEED_LIMIT ? "Song limit reached" : "Selected songs";
    label(canvas, selection, (Rect){seeds_card.x + 18.0f, seeds_card.y + 16.0f, 180.0f, 20.0f}, 14, true,
          DARK_TEXT);

    char count_badge[16];
    snprintf(count_badge, sizeof(count_badge), "%u / %u", draft->seed_count, REC_SEED_LIMIT);
    Rect pill_r = {seeds_card.x + seeds_card.w - 64.0f, seeds_card.y + 14.0f, 46.0f, 24.0f};
    canvas->box(canvas->context, pill_r, 12.0f, draft->seed_count > 0 ? DARK_ACCENT_TINT : DARK_CHROME);
    canvas->text(canvas->context, count_badge, pill_r, 11.5f, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                 draft->seed_count > 0 ? DARK_ACCENT : DARK_MUTED);

    if (draft->seed_count == 0) {
        label(canvas, "Add songs from the list below.",
              (Rect){seeds_card.x + 18.0f, seeds_card.y + 56.0f, seeds_card.w - 36.0f, 20.0f}, 12.5f, false,
              DARK_MUTED);
    } else {
        for (unsigned i = 0; i < draft->seed_count && i < REC_SEED_LIMIT; ++i) {
            HitId id = (HitId)(HIT_BUILDER_REMOVE_SEED_FIRST + i);
            Rect r = scene->hits[id].rect;
            float hover = scene->hover[id];
            canvas->box(canvas->context, r, 8.0f, color_mix(DARK_ACCENT_TINT, DARK_ACCENT_TINT_HOVER, hover));

            const char *title = draft->seeds[i].title[0] ? draft->seeds[i].title : draft->seeds[i].detail;
            canvas->text(canvas->context, title, (Rect){r.x + 12.0f, r.y, r.w - 36.0f, r.h}, 12.5f,
                         TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
            canvas_icon(canvas, ICON_CLOSE, (Rect){r.x + r.w - 22.0f, r.y + 11.0f, 12.0f, 12.0f},
                        color_mix(DARK_MUTED, DARK_TEXT, hover));
        }
    }

    Rect browser_card = {m.left_x, y0 + m.y_browser, m.left_w, m.h_browser};
    canvas->box(canvas->context, browser_card, 12.0f, DARK_TILE);

    Rect search_r = scene->hits[HIT_BUILDER_SEARCH].rect;
    bool focused = scene->focus == HIT_BUILDER_SEARCH;
    canvas->box(canvas->context, search_r, search_r.h * 0.5f, focused ? DARK_ACCENT : DARK_BORDER);
    canvas->box(canvas->context,
                (Rect){search_r.x + 1.0f, search_r.y + 1.0f, search_r.w - 2.0f, search_r.h - 2.0f},
                search_r.h * 0.5f - 1.0f, DARK_CHROME);
    canvas_icon(canvas, ICON_SEARCH, (Rect){search_r.x + 13.0f, search_r.y + 11.0f, 16.0f, 16.0f},
                focused ? DARK_TEXT : DARK_MUTED);

    const char *placeholder = scene->builder_search_filter == SEARCH_PLAYLISTS ? "Search playlists"
                              : scene->builder_search_filter == SEARCH_ALBUMS  ? "Search albums"
                                                                               : "Search songs";
    Rect text_r = {search_r.x + 36.0f, search_r.y, search_r.w - 68.0f, search_r.h};
    scene_draw_input_text(scene, canvas, text_r, scene->builder_search, placeholder, HIT_BUILDER_SEARCH,
                          focused);

    if (scene->builder_search[0]) {
        Rect clr = scene->hits[HIT_BUILDER_SEARCH_CLEAR].rect;
        canvas_icon(canvas, ICON_CLOSE, (Rect){clr.x + 6.0f, clr.y + 6.0f, 12.0f, 12.0f},
                    color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_BUILDER_SEARCH_CLEAR]));
    }

    draw_tab(scene, canvas, HIT_BUILDER_TAB_SONGS, "Songs", scene->builder_search_filter == SEARCH_SONGS);
    draw_tab(scene, canvas, HIT_BUILDER_TAB_PLAYLISTS, "Playlists",
             scene->builder_search_filter == SEARCH_PLAYLISTS);
    draw_tab(scene, canvas, HIT_BUILDER_TAB_ALBUMS, "Albums", scene->builder_search_filter == SEARCH_ALBUMS);

    if (view->rec_seed_browser.drilled) {
        Rect back_r = scene->hits[HIT_BUILDER_SEED_BACK].rect;
        canvas->box(canvas->context, back_r, back_r.h * 0.5f,
                    color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_SEED_BACK]));
        canvas_icon(canvas, ICON_CHEVRON_LEFT, (Rect){back_r.x + 8.0f, back_r.y + 7.0f, 14.0f, 14.0f},
                    DARK_TEXT);
        canvas->text(canvas->context, "Back", (Rect){back_r.x + 24.0f, back_r.y, back_r.w - 28.0f, back_r.h},
                     12, TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
        canvas->text(
            canvas, view->rec_seed_browser.container_title,
            (Rect){back_r.x + back_r.w + 12.0f, back_r.y, browser_card.w - back_r.w - 48.0f, back_r.h}, 13,
            TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
    }

    if (scene->builder_search_due || view->rec_seed_browser.loading) {
        for (unsigned i = 0; i < m.browser_rows; ++i) {
            skeleton_row(canvas, scene->hits[HIT_BUILDER_RESULT_FIRST + i].rect, 8, 38, 56);
        }
    } else if (view->rec_seed_browser.error[0]) {
        label(canvas, view->rec_seed_browser.error,
              (Rect){browser_card.x + 18.0f,
                     browser_card.y + (view->rec_seed_browser.drilled ? 152.0f : 116.0f),
                     browser_card.w - 36.0f, 22.0f},
              12.5f, false, DARK_ERROR);
    } else if (m.browser_rows == 0) {
        const char *empty_msg = scene->builder_search[0] ? "No matches found. Try a different search."
                                                         : "Search for songs, playlists or albums.";
        label(canvas, empty_msg,
              (Rect){browser_card.x + 18.0f,
                     browser_card.y + (view->rec_seed_browser.drilled ? 152.0f : 116.0f),
                     browser_card.w - 36.0f, 22.0f},
              12.5f, false, DARK_MUTED);
    } else {
        for (unsigned i = 0; i < m.browser_rows && i < BUILDER_RESULT_SLOTS; ++i) {
            HitId rid = (HitId)(HIT_BUILDER_RESULT_FIRST + i);
            Rect row = scene->hits[rid].rect;

            if (row.h <= 0 || !builder_rect_visible(scene, row)) {
                continue;
            }

            const RecSeedItem *item = &items[i];
            bool picked = item->kind == ITEM_TRACK && rec_engine_has_seed(draft, item->id);
            scene_draw_picker_row(scene, canvas, rid, item, picked ? SONG_ADD_DONE : SONG_ADD_IDLE);
        }
    }

    Rect tune_card = {m.left_x, y0 + m.y_tune, m.left_w, m.h_tune};
    canvas->box(canvas->context, tune_card, 12.0f, DARK_TILE);

    const char *disc_badge = draft->discovery < 35   ? "Mostly artists you know"
                             : draft->discovery < 70 ? "Familiar and new"
                                                     : "Mostly new artists";
    draw_slider(scene, canvas, HIT_BUILDER_SLIDER_DISCOVERY, "Discovery", disc_badge, "Artists you know",
                "New artists", draft->discovery);

    unsigned max_art = rec_max_per_artist(draft->diversity);
    char div_badge[32];

    if (max_art == 1) {
        snprintf(div_badge, sizeof(div_badge), "1 song per artist");
    } else {
        snprintf(div_badge, sizeof(div_badge), "Up to %u per artist", max_art);
    }

    draw_slider(scene, canvas, HIT_BUILDER_SLIDER_DIVERSITY, "Songs per artist", div_badge, "More repeats",
                "One per artist", draft->diversity);

    Rect adv_r = scene->hits[HIT_BUILDER_ADVANCED_TOGGLE].rect;
    canvas->box(
        canvas->context, adv_r, adv_r.h * 0.5f,
        scene->builder_advanced_open
            ? color_mix(DARK_ACCENT_TINT, DARK_ACCENT_TINT_HOVER, scene->hover[HIT_BUILDER_ADVANCED_TOGGLE])
            : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_ADVANCED_TOGGLE]));
    Color disclosure = scene->builder_advanced_open ? DARK_TEXT : DARK_MUTED;
    canvas->text(canvas->context, "Advanced", (Rect){adv_r.x, adv_r.y, adv_r.w - 16, adv_r.h}, 12,
                 TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, disclosure);
    canvas_icon(canvas, scene->builder_advanced_open ? ICON_CHEVRON_DOWN : ICON_CHEVRON_RIGHT,
                (Rect){adv_r.x + adv_r.w - 30, adv_r.y + 7, 14, 14}, disclosure);

    if (scene->builder_advanced_open) {
        const char *pop_badge = draft->popularity < 35   ? "Deep cuts"
                                : draft->popularity < 70 ? "Balanced"
                                                         : "Mainstream hits";
        draw_slider(scene, canvas, HIT_BUILDER_SLIDER_POPULARITY, "Popularity", pop_badge, "Underground",
                    "Mainstream hits", draft->popularity);

        const char *era_badge = draft->era_weight < 20   ? "Any era"
                                : draft->era_weight < 65 ? "Similar era"
                                                         : "Strict era match";
        draw_slider(scene, canvas, HIT_BUILDER_SLIDER_ERA, "Release date", era_badge, "Any decade",
                    "Similar years", draft->era_weight);

        static const unsigned lengths[4] = {15, 25, 40, 50};
        label(canvas, "Length", (Rect){tune_card.x + 20.0f, tune_card.y + 396.0f, 68.0f, 18.0f}, 12, true,
              DARK_MUTED);

        for (unsigned i = 0; i < 4; ++i) {
            HitId lid = (HitId)(HIT_BUILDER_LEN_FIRST + i);
            Rect lr = scene->hits[lid].rect;
            bool active = draft->track_limit == lengths[i];
            canvas->box(canvas->context, lr, lr.h * 0.5f,
                        active ? DARK_BRAND : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[lid]));
            char num[8];
            snprintf(num, sizeof(num), "%u", lengths[i]);
            canvas->text(canvas->context, num, lr, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_TEXT);
        }

        Rect skip_r = scene->hits[HIT_BUILDER_TOGGLE_SKIP_RECENT].rect;
        bool skip_on = draft->skip_recent;
        canvas->box(canvas->context, skip_r, skip_r.h * 0.5f,
                    skip_on
                        ? color_mix(DARK_ACCENT_TINT, DARK_ACCENT_TINT_HOVER,
                                    scene->hover[HIT_BUILDER_TOGGLE_SKIP_RECENT])
                        : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_TOGGLE_SKIP_RECENT]));
        canvas->ellipse(canvas->context, (Rect){skip_r.x + 9.0f, skip_r.y + 8.0f, 10.0f, 10.0f}, true, 0,
                        skip_on ? DARK_ACCENT : DARK_DISABLED);
        canvas->text(canvas->context, "Skip recently played",
                     (Rect){skip_r.x + 25.0f, skip_r.y, skip_r.w - 30.0f, skip_r.h}, 11.5f,
                     TEXT_BOLD | TEXT_VCENTER, skip_on ? DARK_TEXT : DARK_MUTED);

        Rect clean_r = scene->hits[HIT_BUILDER_TOGGLE_EXPLICIT].rect;
        bool clean_on = !draft->allow_explicit;
        canvas->box(canvas->context, clean_r, clean_r.h * 0.5f,
                    clean_on ? color_mix(DARK_ACCENT_TINT, DARK_ACCENT_TINT_HOVER,
                                         scene->hover[HIT_BUILDER_TOGGLE_EXPLICIT])
                             : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_TOGGLE_EXPLICIT]));
        canvas->ellipse(canvas->context, (Rect){clean_r.x + 9.0f, clean_r.y + 8.0f, 10.0f, 10.0f}, true, 0,
                        clean_on ? DARK_ACCENT : DARK_DISABLED);
        canvas->text(canvas->context, "Clean only",
                     (Rect){clean_r.x + 25.0f, clean_r.y, clean_r.w - 30.0f, clean_r.h}, 11.5f,
                     TEXT_BOLD | TEXT_VCENTER, clean_on ? DARK_TEXT : DARK_MUTED);
    }

    Rect gen_btn = scene->hits[HIT_BUILDER_GENERATE].rect;
    Color gen_bg = view->rec_preview.loading
                       ? DARK_CHROME
                       : color_mix(DARK_BRAND, DARK_BRAND_HOVER, scene->hover[HIT_BUILDER_GENERATE]);
    canvas->box(canvas->context, gen_btn, gen_btn.h * 0.5f, gen_bg);
    canvas->text(canvas->context, view->rec_preview.loading ? "Creating mix…" : "Create mix", gen_btn, 13,
                 TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, view->rec_preview.loading ? DARK_MUTED : DARK_TEXT);

    if (view->rec_preview.error[0]) {
        label(
            canvas, view->rec_preview.error,
            (Rect){gen_btn.x + gen_btn.w + 16.0f, gen_btn.y + 10.0f, tune_card.w - gen_btn.w - 56.0f, 20.0f},
            12, false, DARK_ERROR);
    }

    Rect preview_card = {m.right_x, y0 + m.y_preview, m.right_w, m.h_preview};
    canvas->box(canvas->context, preview_card, 12.0f, DARK_TILE);

    label(canvas, "Preview", (Rect){preview_card.x + 20.0f, preview_card.y + 16.0f, 180.0f, 22.0f}, 16, true,
          DARK_TEXT);

    bool has_preview = !view->rec_preview.loading && view->rec_preview.ready && view->rec_preview.count > 0;

    if (has_preview) {
        char stats[96];
        snprintf(stats, sizeof(stats), "%u tracks · %u artists", view->rec_preview.count,
                 view->rec_preview.unique_artists);
        label(canvas, stats, (Rect){preview_card.x + 20.0f, preview_card.y + 40.0f, 220.0f, 18.0f}, 12, false,
              DARK_MUTED);
    }

    Rect play_btn = scene->hits[HIT_BUILDER_PLAY].rect;
    bool can_play = scene->hits[HIT_BUILDER_PLAY].enabled;
    canvas->box(canvas->context, play_btn, play_btn.h * 0.5f,
                can_play ? color_mix(DARK_TEXT, DARK_ACCENT_HOVER, scene->hover[HIT_BUILDER_PLAY])
                         : DARK_CHROME);
    canvas_icon(canvas, ICON_PLAY, (Rect){play_btn.x + 16.0f, play_btn.y + 10.0f, 15.0f, 15.0f},
                can_play ? DARK_BODY : DARK_DISABLED);
    canvas->text(canvas->context, "Play mix",
                 (Rect){play_btn.x + 36.0f, play_btn.y, play_btn.w - 42.0f, play_btn.h}, 12.5f,
                 TEXT_BOLD | TEXT_VCENTER, can_play ? DARK_BODY : DARK_DISABLED);

    if (has_preview) {
        if (view->rec_preview.playlist_permission_required) {
            Rect recon = scene->hits[HIT_BUILDER_RECONNECT].rect;
            canvas->box(canvas->context, recon, recon.h * 0.5f,
                        color_mix(DARK_BRAND, DARK_BRAND_HOVER, scene->hover[HIT_BUILDER_RECONNECT]));
            canvas_icon(canvas, ICON_LOGIN, (Rect){recon.x + 12.0f, recon.y + 8.0f, 14.0f, 14.0f}, DARK_TEXT);
            canvas->text(canvas->context, "Reconnect Spotify",
                         (Rect){recon.x + 30.0f, recon.y, recon.w - 36.0f, recon.h}, 11.5f,
                         TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
        } else if (spotify_id_valid(view->rec_preview.saved_playlist_id)) {
            Rect open_pl = scene->hits[HIT_BUILDER_OPEN_PLAYLIST].rect;
            canvas->box(canvas->context, open_pl, open_pl.h * 0.5f,
                        color_mix(DARK_BRAND, DARK_BRAND_HOVER, scene->hover[HIT_BUILDER_OPEN_PLAYLIST]));
            canvas_icon(canvas, ICON_PLAYLIST, (Rect){open_pl.x + 12.0f, open_pl.y + 8.0f, 14.0f, 14.0f},
                        DARK_TEXT);
            canvas->text(canvas->context, "Open playlist",
                         (Rect){open_pl.x + 30.0f, open_pl.y, open_pl.w - 36.0f, open_pl.h}, 11.5f,
                         TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
        } else {
            Rect save_pl = scene->hits[HIT_BUILDER_SAVE_PLAYLIST].rect;
            canvas->box(canvas->context, save_pl, save_pl.h * 0.5f,
                        color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_SAVE_PLAYLIST]));
            canvas_icon(canvas, ICON_PLUS, (Rect){save_pl.x + 11.0f, save_pl.y + 8.0f, 14.0f, 14.0f},
                        DARK_TEXT);
            canvas->text(canvas->context, view->rec_preview.saving_playlist ? "Saving…" : "Save playlist",
                         (Rect){save_pl.x + 28.0f, save_pl.y, save_pl.w - 34.0f, save_pl.h}, 11.5f,
                         TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
        }

        Rect pin_r = scene->hits[HIT_BUILDER_PIN_HOME].rect;
        bool pinned = view->rec_preview.pinned_home;
        Color pin_bg =
            pinned ? color_mix(DARK_ACCENT_TINT, DARK_ACCENT_TINT_HOVER, scene->hover[HIT_BUILDER_PIN_HOME])
                   : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_BUILDER_PIN_HOME]);
        canvas->box(canvas->context, pin_r, pin_r.h * 0.5f, pin_bg);
        canvas_icon(canvas, pinned ? ICON_CHECK : ICON_HOME,
                    (Rect){pin_r.x + 11.0f, pin_r.y + 8.0f, 14.0f, 14.0f}, pinned ? DARK_ACCENT : DARK_TEXT);
        canvas->text(canvas->context, pinned ? "On Home" : "Pin to Home",
                     (Rect){pin_r.x + 29.0f, pin_r.y, pin_r.w - 35.0f, pin_r.h}, 11.5f,
                     TEXT_BOLD | TEXT_VCENTER, pinned ? DARK_ACCENT : DARK_TEXT);

        if (view->rec_preview.save_notice[0] || view->rec_preview.error[0]) {
            float nx = pin_r.x + pin_r.w + 12.0f;
            float nw = preview_card.x + preview_card.w - 20.0f - nx;

            if (nw > 60.0f) {
                bool is_err = view->rec_preview.error[0] != 0;
                canvas->text(
                    canvas->context, is_err ? view->rec_preview.error : view->rec_preview.save_notice,
                    (Rect){nx, pin_r.y, nw, pin_r.h}, 11.5f, TEXT_VCENTER, is_err ? DARK_ERROR : DARK_ACCENT);
            }
        }
    }

    canvas->box(canvas->context,
                (Rect){preview_card.x + 20.0f, preview_card.y + (has_preview ? 106.0f : 66.0f),
                       preview_card.w - 40.0f, 1.0f},
                0, DARK_BORDER);

    if (view->rec_preview.loading) {
        scene->animating = true;
        uint64_t now = platform_milliseconds();
        float phase = (float)(now % 62831u) * 0.0065f;

        for (unsigned i = 0; i < 7; ++i) {
            float ry = preview_card.y + 86.0f + (float)i * 54.0f;
            float pulse = 0.5f + 0.5f * sinf(phase * 0.7f - (float)i * 0.45f);
            Color sk = color_mix(DARK_HOVER, DARK_CONTROL, pulse * 0.65f);
            float title_w = (preview_card.w - 160.0f) * (i % 2 == 0 ? 0.62f : 0.48f);

            if (title_w < 80.0f) {
                title_w = 80.0f;
            }

            canvas->box(canvas->context, (Rect){preview_card.x + 24.0f, ry + 6.0f, 38.0f, 38.0f}, 6.0f, sk);
            canvas->box(canvas->context, (Rect){preview_card.x + 74.0f, ry + 11.0f, title_w, 12.0f}, 6.0f,
                        sk);
            canvas->box(canvas->context, (Rect){preview_card.x + 74.0f, ry + 30.0f, title_w * 0.6f, 10.0f},
                        5.0f, sk);
        }

        return;
    }

    if (!has_preview) {
        Rect icon_box = {preview_card.x + (preview_card.w - 48.0f) * 0.5f, preview_card.y + 112.0f, 48.0f,
                         48.0f};
        canvas->box(canvas->context, icon_box, 14.0f, DARK_CHROME);
        canvas_icon(canvas, ICON_MIX_BUILDER, (Rect){icon_box.x + 12.0f, icon_box.y + 12.0f, 24.0f, 24.0f},
                    DARK_MUTED);
        canvas->text(canvas->context, "Create a mix to preview the songs.",
                     (Rect){preview_card.x + 24.0f, preview_card.y + 174.0f, preview_card.w - 48.0f, 20.0f},
                     13, TEXT_CENTER, DARK_MUTED);
        return;
    }

    RecPreviewTrack tracks[REC_RESULT_LIMIT];
    unsigned track_count = app_rec_preview_tracks(tracks, REC_RESULT_LIMIT);

    for (unsigned i = 0; i < track_count && i < view->rec_preview.count; ++i) {
        HitId rid = (HitId)(HIT_BUILDER_PREVIEW_FIRST + i);
        HitId lid = (HitId)(HIT_BUILDER_PREVIEW_LIKE_FIRST + i);
        HitId xid = (HitId)(HIT_BUILDER_PREVIEW_REMOVE_FIRST + i);
        Rect row = scene->hits[rid].rect;

        if (row.h <= 0 || !builder_rect_visible(scene, row)) {
            continue;
        }

        const RecPreviewTrack *track = &tracks[i];
        float hover = scene->hover[rid] > scene->hover[lid] ? scene->hover[rid] : scene->hover[lid];

        if (scene->hover[xid] > hover) {
            hover = scene->hover[xid];
        }

        if (hover > 0.01f) {
            canvas->box(canvas->context, row, 8.0f, color_mix(DARK_TILE, DARK_HOVER, hover));
        }

        char idx[16];
        snprintf(idx, sizeof(idx), "%u", i + 1);
        canvas->text(canvas->context, idx, (Rect){row.x + 6.0f, row.y, 24.0f, row.h}, 12,
                     TEXT_CENTER | TEXT_VCENTER, DARK_MUTED);

        Rect art = {row.x + 36.0f, row.y + 6.0f, 38.0f, 38.0f};

        canvas_cover(canvas, track->artwork, art, 5, ICON_SONG);
        canvas_song_play(canvas, art, 5.0f, hover, track->playable);

        bool playing = view->playback.uri[0] && track->id[0] && strstr(view->playback.uri, track->id) != NULL;
        float text_x = row.x + 84.0f;
        float text_w = row.w - 212.0f;

        if (text_w < 60.0f) {
            text_w = 60.0f;
        }

        label(canvas, track->title, (Rect){text_x, row.y + 7.0f, text_w, 18.0f}, 13, false,
              playing ? DARK_ACCENT : DARK_TEXT);
        label(canvas, track->detail, (Rect){text_x, row.y + 27.0f, text_w, 16.0f}, 12, false, DARK_MUTED);

        Rect heart = scene->hits[lid].rect;
        canvas_icon(canvas, track->liked ? ICON_HEART : ICON_HEART_OUTLINE,
                    (Rect){heart.x + 5.0f, heart.y + 5.0f, 16.0f, 16.0f},
                    track->liked ? DARK_ACCENT : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[lid]));

        Rect rem_r = scene->hits[xid].rect;

        if (hover > 0.05f || scene->hover[xid] > 0.05f) {
            if (scene->hover[xid] > 0.05f) {
                canvas->box(canvas->context, rem_r, rem_r.h * 0.5f,
                            color_mix(DARK_TILE, DARK_REMOVE_TINT, scene->hover[xid]));
            }

            canvas_icon(canvas, ICON_CLOSE, (Rect){rem_r.x + 7.0f, rem_r.y + 7.0f, 12.0f, 12.0f},
                        color_mix(DARK_MUTED, DARK_ERROR, scene->hover[xid]));
        }

        char dur[16];
        format_duration(track->duration_ms, dur, sizeof(dur));
        canvas->text(canvas->context, dur, (Rect){row.x + row.w - 54.0f, row.y, 46.0f, row.h}, 12,
                     TEXT_CENTER | TEXT_VCENTER, DARK_MUTED);
    }
}
