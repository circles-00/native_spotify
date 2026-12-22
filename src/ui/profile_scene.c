#include "profile_scene.h"

#include "artwork_cache.h"
#include "dark_palette.h"
#include "profile_people_scene.h"
#include "profile_playlist_scene.h"
#include "profile_skeleton.h"
#include "profile_top_scene.h"
#include "scene_draw_internal.h"
#include "scene_layout_internal.h"
#include "skeleton.h"

#include <stdio.h>
#include <string.h>

#define PROFILE_PREVIEW 6
#define PROFILE_GUTTER 28.0f
#define PROFILE_SECTION_GAP 60.0f
#define PROFILE_COUNT_GAP 10.0f

enum { SEC_TOP_ARTISTS, SEC_TOP_TRACKS, SEC_PLAYLISTS, SEC_FOLLOWERS, SEC_FOLLOWING, SEC_COUNT };

typedef struct {
    bool own;
    float scale;
    float hero;
    float hero_y;
    float avatar_side;
    float text_x;
    float counts_y;
    float counts_font;
    float notice_y;
    float inner_x;
    float inner_w;
    bool present[SEC_COUNT];
    float header_y[SEC_COUNT];
    float content_y[SEC_COUNT];
    unsigned cols[SEC_COUNT];
    unsigned actual[SEC_COUNT];
    unsigned display[SEC_COUNT];
    float cell[SEC_COUNT];
    float card_h[SEC_COUNT];
    bool loading[SEC_COUNT];
    bool error[SEC_COUNT];
    bool empty[SEC_COUNT];
    float playlists_scroll;
    float extent;
} ProfileGeom;

static const HitId show_all_ids[SEC_COUNT] = {HIT_PROFILE_SHOW_ALL_TOP_ARTISTS,
                                              HIT_PROFILE_SHOW_ALL_TOP_TRACKS, HIT_PROFILE_SHOW_ALL_PLAYLISTS,
                                              HIT_PROFILE_SHOW_ALL_FOLLOWERS, HIT_PROFILE_SHOW_ALL_FOLLOWING};

bool profile_page(BrowseKind kind) {
    return kind == BROWSE_PROFILE_PLAYLISTS;
}

static bool viewing_other(const View *view) {
    return view->list.request.kind == BROWSE_PROFILE_PLAYLISTS && view->list.request.query[0];
}

const char *profile_scene_target(const View *view) {
    if (viewing_other(view)) {
        return view->list.request.query;
    }

    return view->profile.id;
}

static bool social_matches(const View *view, const char *target) {
    return view->friends.connected && view->profile_social.loaded && target && target[0] &&
           view->profile_social.user[0] && !strcmp(view->profile_social.user, target);
}

static bool profile_name_known(const View *view, bool own) {
    if (own) {
        return view->profile.name[0] != 0;
    }

    const char *target = profile_scene_target(view);

    return target[0] && !strcmp(view->viewed_profile.id, target) && view->viewed_profile.name[0];
}

static const char *profile_name(const View *view, bool own) {
    if (own) {
        return view->profile.name[0] ? view->profile.name : "Your profile";
    }

    if (profile_name_known(view, own)) {
        return view->viewed_profile.name;
    }

    return profile_scene_target(view)[0] ? profile_scene_target(view) : "Profile";
}

static bool social_waiting(const View *view, const char *target) {
    if (!target || !target[0] || !view->friends.connected) {
        return false;
    }

    return !social_matches(view, target) && !app_profile_social_backed_off(target);
}

static bool profile_name_loading(const View *view, bool own) {
    if (own || profile_name_known(view, own)) {
        return false;
    }

    return social_waiting(view, profile_scene_target(view)) || view->list.loading;
}

static const char *profile_artwork(const View *view, bool own) {
    if (own) {
        return view->profile.artwork;
    }

    const char *target = profile_scene_target(view);

    return !strcmp(view->viewed_profile.id, target) ? view->viewed_profile.artwork : "";
}

static void format_count(uint64_t value, char *out, size_t capacity) {
    if (!capacity) {
        return;
    }

    if (value < 1000) {
        snprintf(out, capacity, "%llu", (unsigned long long)value);
        return;
    }

    static const uint64_t units[] = {1000, 1000000, 1000000000, 1000000000000};
    static const char suffixes[] = {'K', 'M', 'B', 'T'};
    unsigned unit = 0;

    while (unit + 1 < sizeof(units) / sizeof(units[0]) && value >= units[unit + 1]) {
        ++unit;
    }

    double scaled = (double)value / (double)units[unit];

    if (scaled >= 999.5 && unit + 1 < sizeof(units) / sizeof(units[0])) {
        ++unit;
        scaled = (double)value / (double)units[unit];
    }

    if (scaled < 10.0) {
        snprintf(out, capacity, "%.1f%c", scaled, suffixes[unit]);
    } else {
        snprintf(out, capacity, "%.0f%c", scaled, suffixes[unit]);
    }
}

static HitId count_id(unsigned index) {
    return index == 0   ? HIT_PROFILE_COUNT_PLAYLISTS
           : index == 1 ? HIT_PROFILE_FOLLOWERS
                        : HIT_PROFILE_FOLLOWING;
}

static float count_label_width(const char *label, float font) {
    return strlen(label) * font * 0.54f + 4.0f;
}

static void count_labels(const View *view, const char *target, char labels[3][64], bool shown[3],
                         bool loading[3]) {
    char count[32];
    unsigned playlists = view->list.loaded ? (view->list.total ? view->list.total : view->list.count) : 0;
    shown[0] = playlists > 0;
    loading[0] = !shown[0] && !view->list.loaded && view->list.loading;

    if (shown[0]) {
        format_count(playlists, count, sizeof(count));
        snprintf(labels[0], 64, "%s public playlists", count);
    }

    bool match = social_matches(view, target);
    bool waiting = social_waiting(view, target);
    shown[1] = match && view->profile_social.followers_known && view->profile_social.followers > 0;
    shown[2] = match && view->profile_social.following_known && view->profile_social.following > 0;
    loading[1] = !shown[1] && (waiting || view->profile_social.loading);
    loading[2] = !shown[2] && (waiting || view->profile_social.loading);

    if (shown[1]) {
        format_count(view->profile_social.followers, count, sizeof(count));
        snprintf(labels[1], 64, "%s followers", count);
    }

    if (shown[2]) {
        format_count(view->profile_social.following, count, sizeof(count));
        snprintf(labels[2], 64, "%s following", count);
    }
}

typedef struct {
    const char *label;
    float width;
    bool skeleton;
    HitId id;
} CountSegment;

static unsigned count_segments(const View *view, const char *target, float font, char labels[3][64],
                               CountSegment out[3]) {
    bool shown[3];
    bool loading[3];
    count_labels(view, target, labels, shown, loading);
    unsigned count = 0;

    for (unsigned i = 0; i < 3; ++i) {
        if (shown[i]) {
            out[count++] = (CountSegment){labels[i], count_label_width(labels[i], font), false, count_id(i)};
        } else if (loading[i]) {
            out[count++] = (CountSegment){NULL, 88.0f * (font / 15.0f), true, count_id(i)};
        }
    }

    return count;
}

static unsigned top_artists(const View *view) {
    if (!view->profile_top.loaded) {
        return 0;
    }

    return view->profile_top.artist_count;
}

static unsigned top_tracks(const View *view) {
    if (!view->profile_top.loaded) {
        return 0;
    }

    return view->profile_top.track_count;
}

static void profile_geometry(const Scene *scene, const View *view, ProfileGeom *geom) {
    Rect bounds = scene->content;
    memset(geom, 0, sizeof(*geom));
    geom->own = !viewing_other(view);
    geom->scale = bounds.w / 1480.0f;

    if (geom->scale > 1.0f) {
        geom->scale = 1.0f;
    }

    if (geom->scale < 0.58f) {
        geom->scale = 0.58f;
    }

    geom->hero = 390.0f * geom->scale;
    geom->hero_y = bounds.y - scene->main_scroll.offset;
    geom->avatar_side = 272.0f * geom->scale;
    geom->text_x = bounds.x + PROFILE_GUTTER + geom->avatar_side + PROFILE_GUTTER * geom->scale;
    geom->counts_y = geom->hero_y + geom->hero - PROFILE_GUTTER - 24.0f;
    geom->counts_font = 15.0f * geom->scale;

    if (geom->counts_font < 12.0f) {
        geom->counts_font = 12.0f;
    }

    geom->inner_x = bounds.x + PROFILE_GUTTER;
    geom->inner_w = bounds.w - PROFILE_GUTTER * 2;

    unsigned columns = profile_grid_columns(geom->inner_w, PROFILE_GUTTER, 144.0f, PROFILE_PREVIEW);
    // People previews stop at five so their round avatars stay readable.
    unsigned people_columns = columns < 5 ? columns : 5;
    bool notice = geom->own && !view->profile_top.loaded && view->profile_top.error[0];

    // NOTE: Every section reserves its skeleton while loading, then disappears when it has
    // nothing to show. Empty headings are noise on a profile with few playlists or no followers.
    if (geom->own && !notice) {
        unsigned artists = top_artists(view);
        geom->actual[SEC_TOP_ARTISTS] = artists < PROFILE_PREVIEW ? artists : PROFILE_PREVIEW;
        geom->loading[SEC_TOP_ARTISTS] = !view->profile_top.loaded;
        geom->empty[SEC_TOP_ARTISTS] = view->profile_top.loaded && !geom->actual[SEC_TOP_ARTISTS];
        geom->present[SEC_TOP_ARTISTS] = geom->loading[SEC_TOP_ARTISTS] || geom->actual[SEC_TOP_ARTISTS];
        geom->cols[SEC_TOP_ARTISTS] = columns;
        geom->cell[SEC_TOP_ARTISTS] = (geom->inner_w - (geom->cols[SEC_TOP_ARTISTS] - 1) * PROFILE_GUTTER) /
                                      geom->cols[SEC_TOP_ARTISTS];
        geom->card_h[SEC_TOP_ARTISTS] = geom->cell[SEC_TOP_ARTISTS] + PROFILE_TOP_ARTIST_TEXT_HEIGHT;
        geom->display[SEC_TOP_ARTISTS] =
            geom->actual[SEC_TOP_ARTISTS]
                ? (geom->actual[SEC_TOP_ARTISTS] < geom->cols[SEC_TOP_ARTISTS] ? geom->actual[SEC_TOP_ARTISTS]
                                                                               : geom->cols[SEC_TOP_ARTISTS])
            : geom->loading[SEC_TOP_ARTISTS] ? geom->cols[SEC_TOP_ARTISTS]
                                             : 0;

        unsigned tracks = top_tracks(view);
        geom->actual[SEC_TOP_TRACKS] = tracks < PROFILE_PREVIEW ? tracks : PROFILE_PREVIEW;
        geom->loading[SEC_TOP_TRACKS] = !view->profile_top.loaded;
        geom->empty[SEC_TOP_TRACKS] = view->profile_top.loaded && !geom->actual[SEC_TOP_TRACKS];
        geom->present[SEC_TOP_TRACKS] = geom->loading[SEC_TOP_TRACKS] || geom->actual[SEC_TOP_TRACKS];
        geom->display[SEC_TOP_TRACKS] = geom->actual[SEC_TOP_TRACKS]    ? geom->actual[SEC_TOP_TRACKS]
                                        : geom->loading[SEC_TOP_TRACKS] ? PROFILE_PREVIEW
                                                                        : 0;
        geom->cols[SEC_TOP_TRACKS] = 1;
        geom->cell[SEC_TOP_TRACKS] = geom->inner_w;
        geom->card_h[SEC_TOP_TRACKS] = PROFILE_TOP_TRACK_ROW_HEIGHT;
    }

    unsigned playlists = view->list.loaded ? view->list.count : 0;
    geom->actual[SEC_PLAYLISTS] = playlists < PROFILE_PREVIEW ? playlists : PROFILE_PREVIEW;
    geom->loading[SEC_PLAYLISTS] = view->list.loading && !view->list.loaded;
    geom->empty[SEC_PLAYLISTS] = view->list.loaded && !geom->actual[SEC_PLAYLISTS];
    geom->present[SEC_PLAYLISTS] = geom->loading[SEC_PLAYLISTS] || geom->actual[SEC_PLAYLISTS];
    geom->cols[SEC_PLAYLISTS] = columns;
    geom->cell[SEC_PLAYLISTS] =
        (geom->inner_w - (geom->cols[SEC_PLAYLISTS] - 1) * PROFILE_GUTTER) / geom->cols[SEC_PLAYLISTS];
    geom->card_h[SEC_PLAYLISTS] = geom->cell[SEC_PLAYLISTS] + PROFILE_PLAYLIST_TEXT_HEIGHT;
    geom->display[SEC_PLAYLISTS] =
        geom->actual[SEC_PLAYLISTS]
            ? (geom->actual[SEC_PLAYLISTS] < geom->cols[SEC_PLAYLISTS] ? geom->actual[SEC_PLAYLISTS]
                                                                       : geom->cols[SEC_PLAYLISTS])
        : geom->loading[SEC_PLAYLISTS] ? geom->cols[SEC_PLAYLISTS]
                                       : 0;

    const char *target = profile_scene_target(view);
    ProfilePerson preview[PROFILE_PREVIEW];

    for (unsigned kind = 0; kind < 2; ++kind) {
        unsigned index = SEC_FOLLOWERS + kind;
        ProfilePeopleKind people_kind = kind ? PROFILE_PEOPLE_FOLLOWING : PROFILE_PEOPLE_FOLLOWERS;
        unsigned count =
            target[0] ? app_profile_previews_people(people_kind, target, preview, PROFILE_PREVIEW) : 0;
        bool backed_off = target[0] && app_profile_previews_backed_off(people_kind, target);
        bool waiting = target[0] && app_profile_preview_loading(people_kind, target);

        geom->actual[index] = count < PROFILE_PREVIEW ? count : PROFILE_PREVIEW;
        geom->loading[index] =
            !geom->actual[index] && !backed_off && (view->profile_social.loading || waiting);
        geom->error[index] =
            !geom->actual[index] && !geom->loading[index] && (backed_off || view->profile_social.error[0]);
        geom->empty[index] = !geom->actual[index] && !geom->loading[index] && !geom->error[index];
        geom->present[index] =
            view->friends.connected && target[0] && (geom->loading[index] || geom->actual[index]);
        geom->cols[index] = people_columns;
        geom->cell[index] = (geom->inner_w - (geom->cols[index] - 1) * PROFILE_GUTTER) / geom->cols[index];
        geom->card_h[index] = geom->cell[index] + PROFILE_PEOPLE_TEXT_HEIGHT;
        geom->display[index] =
            geom->actual[index]
                ? (geom->actual[index] < geom->cols[index] ? geom->actual[index] : geom->cols[index])
            : geom->loading[index] ? geom->cols[index]
                                   : 0;
    }

    float cursor = geom->hero + PROFILE_GUTTER;

    if (notice) {
        geom->notice_y = bounds.y + cursor - scene->main_scroll.offset;
        cursor += 44.0f;
    }

    for (unsigned i = 0; i < SEC_COUNT; ++i) {
        if (!geom->present[i]) {
            continue;
        }

        bool subtitle = i == SEC_TOP_ARTISTS || i == SEC_TOP_TRACKS;
        float header_block = subtitle ? 62.0f : 46.0f;
        geom->header_y[i] = bounds.y + cursor - scene->main_scroll.offset;
        geom->content_y[i] = geom->header_y[i] + header_block;
        float content_h = 32.0f;

        if (geom->display[i]) {
            if (i == SEC_TOP_TRACKS) {
                content_h = geom->display[i] * PROFILE_TOP_TRACK_ROW_HEIGHT;
            } else {
                unsigned rows = (geom->display[i] + geom->cols[i] - 1) / geom->cols[i];
                content_h = rows * geom->card_h[i] + (rows - 1) * PROFILE_GUTTER;
            }
        }

        if (i == SEC_PLAYLISTS) {
            geom->playlists_scroll = cursor > 60.0f ? cursor - 60.0f : 0.0f;
        }

        cursor += header_block + content_h + PROFILE_SECTION_GAP;
    }

    geom->extent = cursor - PROFILE_SECTION_GAP + 56.0f;
}

static void place(Scene *scene, HitId id, Rect rect, bool enabled) {
    Rect bounds = scene->content;
    bool visible = rect.w > 0 && rect.h > 0 && rect.y + rect.h > bounds.y && rect.y < bounds.y + bounds.h &&
                   rect.x < bounds.x + bounds.w && rect.x + rect.w > bounds.x;
    scene_set_hit(scene, id, rect, enabled && visible);
}

void profile_scene_layout(Scene *scene, const View *view) {
    if (scene->profile_playlists_full) {
        profile_public_playlists_layout(scene, view);
        return;
    }

    const char *target = profile_scene_target(view);

    app_viewport(0);
    Rect bounds = scene->content;
    ProfileGeom geom;
    profile_geometry(scene, view, &geom);

    float offset = scene->main_scroll.offset;
    scroll_layout(&scene->main_scroll, geom.extent, bounds.h);

    if (scene->main_scroll.offset != offset) {
        profile_geometry(scene, view, &geom);
    }

    scene->main_origin = 0.0f;
    scene->main_row_height = 0.0f;
    scene->main_columns = 0;
    scene->first_row = 0;
    scene->sticky_offset = geom.hero;
    scene->profile_playlists_y = geom.playlists_scroll;

    char labels[3][64];
    CountSegment segments[3];
    unsigned segment_count = count_segments(view, target, geom.counts_font, labels, segments);
    float cursor = geom.text_x;

    for (unsigned i = 0; i < segment_count; ++i) {
        if (!segments[i].skeleton) {
            place(scene, segments[i].id, (Rect){cursor, geom.counts_y, segments[i].width, 24.0f}, true);
        }

        cursor += segments[i].width;

        if (i + 1 < segment_count) {
            cursor += PROFILE_COUNT_GAP;
        }
    }

    for (unsigned section = 0; section < SEC_COUNT; ++section) {
        if (!geom.present[section]) {
            continue;
        }

        bool has_content = geom.actual[section] > 0;
        Rect show = has_content ? (Rect){bounds.x + bounds.w - PROFILE_GUTTER - 90.0f, geom.header_y[section],
                                         90.0f, 30.0f}
                                : (Rect){0};
        place(scene, show_all_ids[section], show, has_content);

        if (section == SEC_TOP_ARTISTS) {
            for (unsigned i = 0; i < geom.display[section]; ++i) {
                unsigned col = i % geom.cols[section];
                unsigned row = i / geom.cols[section];
                Rect card = {geom.inner_x + col * (geom.cell[section] + PROFILE_GUTTER),
                             geom.content_y[section] + row * (geom.card_h[section] + PROFILE_GUTTER),
                             geom.cell[section], geom.card_h[section]};
                place(scene, (HitId)(HIT_PROFILE_TOP_ARTIST_FIRST + i), card,
                      i < geom.actual[section] && view->profile_top.loaded);
            }
        } else if (section == SEC_TOP_TRACKS) {
            for (unsigned i = 0; i < geom.display[section]; ++i) {
                Rect row = {geom.inner_x, geom.content_y[section] + i * PROFILE_TOP_TRACK_ROW_HEIGHT,
                            geom.inner_w, PROFILE_TOP_TRACK_ROW_HEIGHT};
                bool active = i < geom.actual[section] && view->profile_top.loaded;
                place(scene, (HitId)(HIT_PROFILE_TOP_TRACK_FIRST + i), row, active);
                Rect like = {row.x + row.w - 96.0f, row.y + (row.h - 26.0f) / 2.0f, 26.0f, 26.0f};
                place(scene, (HitId)(HIT_PROFILE_TOP_TRACK_LIKE_FIRST + i), like, active);
            }
        } else if (section == SEC_PLAYLISTS || section == SEC_FOLLOWERS || section == SEC_FOLLOWING) {
            HitId first = section == SEC_PLAYLISTS   ? HIT_PROFILE_PLAYLIST_FIRST
                          : section == SEC_FOLLOWERS ? HIT_PROFILE_FOLLOWER_FIRST
                                                     : HIT_PROFILE_FOLLOWING_FIRST;
            for (unsigned i = 0; i < geom.display[section]; ++i) {
                unsigned col = i % geom.cols[section];
                unsigned row = i / geom.cols[section];
                Rect card = {geom.inner_x + col * (geom.cell[section] + PROFILE_GUTTER),
                             geom.content_y[section] + row * (geom.card_h[section] + PROFILE_GUTTER),
                             geom.cell[section], geom.card_h[section]};
                bool active = i < geom.actual[section];
                place(scene, (HitId)(first + i), card, active);
            }

            if (section == SEC_PLAYLISTS && geom.loading[section] && geom.display[section]) {
                Rect placeholder = scene->hits[HIT_PROFILE_PLAYLIST_FIRST].rect;

                if (placeholder.w > 0) {
                    scene_set_hit(scene, HIT_ROW_FIRST, placeholder, false);
                }
            }
        }
    }
}

static void draw_show_all(const Scene *scene, Canvas *canvas, HitId id) {
    Rect show = scene->hits[id].rect;

    if (show.w <= 0) {
        return;
    }

    float measured = 13.0f * 7.0f;

    if (canvas->measure_bold) {
        measured = canvas->measure_bold(canvas->context, "Show all", 13);
    } else if (canvas->measure) {
        measured = canvas->measure(canvas->context, "Show all", 13) * 1.08f;
    }

    float width = measured + 4.0f;

    if (width > show.w) {
        width = show.w;
    }

    canvas->text(canvas->context, "Show all", (Rect){show.x + show.w - width, show.y, width, show.h}, 13,
                 TEXT_BOLD | TEXT_VCENTER, color_mix(DARK_MUTED, DARK_TEXT, scene->hover[id]));
}

static void draw_section_header(const Scene *scene, const ProfileGeom *geom, unsigned section,
                                const char *title, Canvas *canvas) {
    scene_draw_text(canvas, title,
                    (Rect){geom->inner_x, geom->header_y[section], geom->inner_w - 110.0f, 34.0f}, 24, true,
                    DARK_TEXT);

    if (section == SEC_TOP_ARTISTS || section == SEC_TOP_TRACKS) {
        scene_draw_text(canvas, "Only visible to you",
                        (Rect){geom->inner_x, geom->header_y[section] + 30.0f, geom->inner_w - 110.0f, 18.0f},
                        12, false, DARK_MUTED);
    }

    draw_show_all(scene, canvas, show_all_ids[section]);
}

static void draw_empty_line(const ProfileGeom *geom, unsigned section, const char *message, Canvas *canvas) {
    scene_draw_text(canvas, message, (Rect){geom->inner_x, geom->content_y[section], geom->inner_w, 32.0f},
                    16, true, DARK_MUTED);
}

static void draw_hero(Scene *scene, const View *view, const ProfileGeom *geom, Canvas *canvas) {
    Rect bounds = scene->content;
    const char *image = profile_artwork(view, geom->own);
    Color tint = DARK_ART_TINT;

    if (image && image[0]) {
        // artwork_color caps bright covers through artwork_backdrop, keeping DARK_TEXT readable.
        artwork_color(image, &tint);
    }

    Rect hero = {bounds.x, geom->hero_y, bounds.w, geom->hero};

    if (hero.y + hero.h > bounds.y && hero.y < bounds.y + bounds.h) {
        canvas->gradient(canvas->context, hero, 0, tint, DARK_BODY);
    }

    Rect avatar = {bounds.x + PROFILE_GUTTER, geom->hero_y + geom->hero - PROFILE_GUTTER - geom->avatar_side,
                   geom->avatar_side, geom->avatar_side};
    canvas_cover(canvas, image, avatar, geom->avatar_side / 2.0f, ICON_USER);

    const char *name = profile_name(view, geom->own);
    bool name_loading = profile_name_loading(view, geom->own);
    float available = bounds.x + bounds.w - PROFILE_GUTTER - geom->text_x;

    if (available < 80.0f) {
        available = 80.0f;
    }

    float name_size = 84.0f * geom->scale;
    float estimated = canvas->measure_bold ? canvas->measure_bold(canvas->context, name, name_size)
                                           : strlen(name) * name_size * 0.56f;

    if (estimated > available) {
        name_size *= available / estimated;
    }

    if (name_size < 30.0f) {
        name_size = 30.0f;
    }

    float overline_size = 14.0f * geom->scale;

    if (overline_size < 10.0f) {
        overline_size = 10.0f;
    }

    float name_h = name_size * 1.15f;
    float name_y = geom->counts_y - 16.0f - name_h;
    float overline_h = overline_size + 6.0f;
    float overline_y = name_y - overline_h - 6.0f;
    scene_draw_text(canvas, "Profile", (Rect){geom->text_x, overline_y, available, overline_h}, overline_size,
                    true, DARK_TEXT);

    if (name_loading) {
        float width = available < 320.0f ? available : 320.0f;
        profile_skeleton_block(canvas, (Rect){geom->text_x, name_y + name_h * 0.22f, width, name_h * 0.56f},
                               12);
    } else {
        scene_draw_text(canvas, name, (Rect){geom->text_x, name_y, available, name_h}, name_size, true,
                        DARK_TEXT);
    }

    char labels[3][64];
    CountSegment segments[3];
    unsigned segment_count =
        count_segments(view, profile_scene_target(view), geom->counts_font, labels, segments);
    float cursor = geom->text_x;

    for (unsigned i = 0; i < segment_count; ++i) {
        if (segments[i].skeleton) {
            profile_skeleton_block(
                canvas,
                (Rect){cursor, geom->counts_y + (24.0f - geom->counts_font) / 2.0f, segments[i].width,
                       geom->counts_font},
                4);
        } else {
            scene_draw_text(canvas, segments[i].label,
                            (Rect){cursor, geom->counts_y, segments[i].width, 24.0f}, geom->counts_font,
                            true,
                            color_mix(DARK_TEXT, DARK_ACCENT, scene->hover[segments[i].id] * 0.7f));
        }

        cursor += segments[i].width;

        if (i + 1 < segment_count) {
            // A drawn dot shares the labels' vertical center exactly; a bullet glyph sits high.
            canvas->ellipse(
                canvas->context,
                (Rect){cursor + PROFILE_COUNT_GAP / 2.0f - 1.5f, geom->counts_y + 12.0f - 1.5f, 3.0f, 3.0f},
                true, 0, DARK_MUTED);
            cursor += PROFILE_COUNT_GAP;
        }
    }
}

static void draw_people_section(Scene *scene, const View *view, const ProfileGeom *geom, unsigned section,
                                Canvas *canvas) {
    ProfilePeopleKind kind = section == SEC_FOLLOWERS ? PROFILE_PEOPLE_FOLLOWERS : PROFILE_PEOPLE_FOLLOWING;
    HitId first = section == SEC_FOLLOWERS ? HIT_PROFILE_FOLLOWER_FIRST : HIT_PROFILE_FOLLOWING_FIRST;
    const char *target = profile_scene_target(view);
    ProfilePerson people[PROFILE_PREVIEW];
    unsigned count = target[0] ? app_profile_previews_people(kind, target, people, PROFILE_PREVIEW) : 0;

    if (count) {
        for (unsigned i = 0; i < count && i < geom->display[section]; ++i) {
            HitId id = (HitId)(first + i);
            Rect card = scene->hits[id].rect;

            if (card.w <= 0 || card.y + card.h <= scene->content.y ||
                card.y >= scene->content.y + scene->content.h) {
                continue;
            }

            profile_people_card_draw(canvas, card, &people[i], scene->hover[id]);
        }

        return;
    }

    if (geom->loading[section]) {
        for (unsigned i = 0; i < geom->display[section]; ++i) {
            Rect card = scene->hits[first + i].rect;

            if (card.w <= 0 || card.y + card.h <= scene->content.y ||
                card.y >= scene->content.y + scene->content.h) {
                continue;
            }

            profile_skeleton_people_card(canvas, card);
        }

        return;
    }

    if (geom->error[section]) {
        const char *message =
            kind == PROFILE_PEOPLE_FOLLOWERS ? "Could not load followers." : "Could not load following.";
        draw_empty_line(geom, section, message, canvas);
        return;
    }

    draw_empty_line(geom, section,
                    kind == PROFILE_PEOPLE_FOLLOWERS ? "No followers yet" : "Not following anyone yet",
                    canvas);
}

static void profile_sections_draw(Scene *scene, const View *view, const ProfileGeom *geom, Canvas *canvas) {
    static const char *const titles[SEC_COUNT] = {"Top artists this month", "Top tracks this month",
                                                  "Public Playlists", "Followers", "Following"};

    for (unsigned section = 0; section < SEC_COUNT; ++section) {
        if (!geom->present[section]) {
            continue;
        }

        draw_section_header(scene, geom, section, titles[section], canvas);

        if (section == SEC_TOP_ARTISTS) {
            if (geom->empty[section]) {
                draw_empty_line(geom, section, "No top artists this month.", canvas);
                continue;
            }

            for (unsigned i = 0; i < geom->display[section]; ++i) {
                HitId id = (HitId)(HIT_PROFILE_TOP_ARTIST_FIRST + i);
                Rect card = scene->hits[id].rect;

                if (card.w <= 0 || card.y + card.h <= scene->content.y ||
                    card.y >= scene->content.y + scene->content.h) {
                    continue;
                }

                const CatalogItem *item = i < geom->actual[section] ? app_profile_top_artist(i) : NULL;

                if (item) {
                    profile_top_artist_card(canvas, card, item, scene->hover[id]);
                } else if (geom->loading[section]) {
                    profile_skeleton_card(canvas, card, true);
                }
            }
        } else if (section == SEC_TOP_TRACKS) {
            if (geom->empty[section]) {
                draw_empty_line(geom, section, "No top tracks this month.", canvas);
                continue;
            }

            for (unsigned i = 0; i < geom->display[section]; ++i) {
                HitId id = (HitId)(HIT_PROFILE_TOP_TRACK_FIRST + i);
                Rect row = scene->hits[id].rect;

                if (row.w <= 0 || row.y + row.h <= scene->content.y ||
                    row.y >= scene->content.y + scene->content.h) {
                    continue;
                }

                const CatalogItem *item = i < geom->actual[section] ? app_profile_top_track(i) : NULL;

                if (item) {
                    profile_top_track_row(scene, canvas, row, id,
                                          (HitId)(HIT_PROFILE_TOP_TRACK_LIKE_FIRST + i), item, i + 1);
                } else if (geom->loading[section]) {
                    skeleton_row(canvas, row, 40.0f, 40.0f, 92.0f);
                }
            }
        } else if (section == SEC_PLAYLISTS) {
            if (geom->empty[section]) {
                draw_empty_line(geom, section, "No public playlists.", canvas);
                continue;
            }

            for (unsigned i = 0; i < geom->display[section]; ++i) {
                HitId id = (HitId)(HIT_PROFILE_PLAYLIST_FIRST + i);
                Rect card = scene->hits[id].rect;

                if (card.w <= 0 || card.y + card.h <= scene->content.y ||
                    card.y >= scene->content.y + scene->content.h) {
                    continue;
                }

                const CatalogItem *item = i < view->list.count ? list_row(&view->list, i) : NULL;

                if (item) {
                    profile_playlist_card_draw(scene, canvas, id, item, card);
                } else if (geom->loading[section]) {
                    profile_skeleton_card(canvas, card, false);
                }
            }
        } else {
            draw_people_section(scene, view, geom, section, canvas);
        }
    }
}

static void profile_sticky_draw(Scene *scene, const View *view, const ProfileGeom *geom, Canvas *canvas) {
    if (scene->main_scroll.offset <= scene->sticky_offset || scene->sticky_offset <= 0.0f) {
        return;
    }

    Rect bounds = scene->content;
    Rect bar = {bounds.x, bounds.y, bounds.w, 58.0f};
    canvas->box(canvas->context, bar, 0, DARK_BODY);
    scene_draw_line(canvas, bounds.x, bounds.y + 57.0f, bounds.w, DARK_BORDER);
    Rect title = {bounds.x + PROFILE_GUTTER, bounds.y + 9.0f, bounds.w - PROFILE_GUTTER * 2.0f, 40.0f};

    if (profile_name_loading(view, geom->own)) {
        profile_skeleton_block(canvas, (Rect){title.x, title.y + 10.0f, title.w < 260.0f ? title.w : 260.0f, 20.0f},
                               6);
    } else {
        scene_draw_text(canvas, profile_name(view, geom->own), title, 24, true, DARK_TEXT);
    }
}

void profile_scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    if (scene->profile_playlists_full) {
        profile_public_playlists_draw(scene, view, canvas);
        return;
    }

    ProfileGeom geom;
    profile_geometry(scene, view, &geom);
    draw_hero(scene, view, &geom, canvas);
    if (geom.own && !view->profile_top.loaded && view->profile_top.error[0]) {
        scene_draw_text(canvas, view->profile_top.error,
                        (Rect){geom.inner_x, geom.notice_y, geom.inner_w, 24.0f}, 14, false, DARK_MUTED);
    }

    profile_sections_draw(scene, view, &geom, canvas);
    profile_sticky_draw(scene, view, &geom, canvas);
}
