#include "profile_people_scene.h"

#include "profile_skeleton.h"
#include "scene_layout_internal.h"
#include "scene_draw_internal.h"
#include "artwork_cache.h"
#include "dark_palette.h"

#include <stdio.h>

#define PEOPLE_PILLS_TOP 80.0f
#define PEOPLE_PILL_HEIGHT 30.0f
#define PEOPLE_GRID_TOP 124.0f
#define PEOPLE_ROW_GAP 8.0f

static const HitId filter_hits[] = {HIT_PROFILE_FILTER_ALL, HIT_PROFILE_FILTER_ARTISTS,
                                    HIT_PROFILE_FILTER_FRIENDS};
static const char *const filter_labels[] = {"All", "Artists", "Friends"};
static const float filter_widths[] = {48.0f, 78.0f, 84.0f};

bool profile_people_page(BrowseKind kind) {
    return kind == BROWSE_PROFILE_FOLLOWERS || kind == BROWSE_PROFILE_FOLLOWING;
}

static unsigned display_count(const View *view, unsigned columns) {
    if (view->profile_people.loaded) {
        return view->profile_people.filtered_total;
    }

    return view->profile_people.loading ? columns * 2 : 0;
}

static float row_height(float card) {
    return card + PROFILE_PEOPLE_TEXT_HEIGHT + PEOPLE_ROW_GAP;
}

static bool show_filters(const View *view) {
    return view->profile_people.loaded && view->profile_people.has_artists &&
           view->profile_people.has_friends;
}

static float grid_top(const View *view) {
    return show_filters(view) ? PEOPLE_GRID_TOP : PEOPLE_GRID_TOP - 42.0f;
}

static Rect filter_rect(const Scene *scene, unsigned index) {
    float x = scene->content.x + 24;

    for (unsigned i = 0; i < index; ++i) {
        x += filter_widths[i] + 8.0f;
    }

    return (Rect){x, scene->content.y + PEOPLE_PILLS_TOP - scene->main_scroll.offset, filter_widths[index],
                  PEOPLE_PILL_HEIGHT};
}

static const char *person_kind_label(ProfilePersonKind kind) {
    if (kind == PROFILE_PERSON_ARTIST) {
        return "Artist";
    }

    if (kind == PROFILE_PERSON_PLAYLIST) {
        return "Playlist";
    }

    return "Profile";
}

Icon profile_person_fallback(ProfilePersonKind kind) {
    return kind == PROFILE_PERSON_PLAYLIST ? ICON_PLAYLIST : ICON_USER;
}

void profile_people_card_draw(Canvas *canvas, Rect card, const ProfilePerson *person, float hover) {
    float side = card.w - 24;
    Rect avatar = {card.x + 12, card.y + 12, side, side};
    canvas_cover(canvas, person->image, avatar, side / 2, profile_person_fallback(person->kind));
    artwork_retain(person->image);

    float measured = canvas->measure_bold ? canvas->measure_bold(canvas->context, person->name, 16)
                                          : strlen(person->name) * 16.0f * 0.56f;
    unsigned lines = side > 1.0f ? (unsigned)(measured / side) + 1 : 1;
    lines = lines < 1 ? 1 : lines > 2 ? 2 : lines;
    Rect name = {avatar.x, avatar.y + side + 10, side, lines * 21.0f};
    canvas->text(canvas->context, person->name, name, 16, TEXT_BOLD, DARK_TEXT);
    Rect role = {avatar.x, name.y + name.h + 2, side, 18};
    canvas->text(canvas->context, person_kind_label(person->kind), role, 14, TEXT_VCENTER,
                 color_mix(DARK_MUTED, DARK_TEXT, hover));
}

void profile_people_scene_layout(Scene *scene, const View *view) {
    Rect bounds = scene->content;
    float width = bounds.w - 48;
    unsigned columns = scene_columns(bounds.w);
    float card = (width - (columns - 1) * 16.0f) / columns;
    float height = row_height(card);
    float rows_y = grid_top(view);
    unsigned count = display_count(view, columns);
    unsigned rows = (count + columns - 1) / columns;
    bool filters = show_filters(view);

    scroll_layout(&scene->main_scroll, rows_y + rows * height + 32, bounds.h);
    scene->main_origin = rows_y;
    scene->main_row_height = height;
    scene->main_columns = columns;

    for (unsigned i = 0; i < 3; ++i) {
        Rect rect = filters ? filter_rect(scene, i) : (Rect){0};
        bool visible = filters && rect.y + rect.h > bounds.y && rect.y < bounds.y + bounds.h;
        scene_set_hit(scene, filter_hits[i], rect, visible);
    }

    float row_offset = scene->main_scroll.offset > rows_y ? scene->main_scroll.offset - rows_y : 0;
    scene->first_row = (unsigned)(row_offset / height) * columns;
    unsigned loaded_count = view->profile_people.loaded ? view->profile_people.filtered_total : 0;

    if (scene->first_row > loaded_count) {
        scene->first_row = loaded_count;
    }

    float x = bounds.x + 24;
    float grid_y = bounds.y + rows_y - scene->main_scroll.offset;

    for (unsigned slot = 0; slot < ROW_SLOTS && scene->first_row + slot < count; ++slot) {
        unsigned index = scene->first_row + slot;
        Rect rect = {x + (index % columns) * (card + 16.0f), grid_y + (index / columns) * height, card,
                     card + PROFILE_PEOPLE_TEXT_HEIGHT};

        if (rect.y >= bounds.y + bounds.h) {
            break;
        }

        bool visible = rect.y + rect.h > bounds.y && rect.y < bounds.y + bounds.h;
        scene_set_hit(scene, (HitId)(HIT_ROW_FIRST + slot), rect,
                      visible && view->profile_people.loaded && index < loaded_count);
    }

    app_viewport(scene->first_row);
}

void profile_people_scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    Rect bounds = scene->content;
    float x = bounds.x + 24;
    float y = bounds.y - scene->main_scroll.offset;
    float width = bounds.w - 48;
    bool followers = view->profile_people.kind == PROFILE_PEOPLE_FOLLOWERS;
    const char *title = followers ? "Followers" : "Following";
    scene_draw_text(canvas, title, (Rect){x, y + 20, width, 44}, 32, true, DARK_TEXT);

    if (show_filters(view)) {
        for (unsigned i = 0; i < 3; ++i) {
            scene_draw_pill(scene, canvas, filter_hits[i], filter_labels[i],
                            view->profile_people.filter == (ProfilePeopleFilter)i);
        }
    }

    float top = grid_top(view);

    if (view->profile_people.loaded && !view->profile_people.filtered_total) {
        const char *empty = followers ? "No followers yet" : "Not following anyone yet";

        if (view->profile_people.total) {
            if (view->profile_people.filter == PROFILE_PEOPLE_FILTER_ARTISTS) {
                empty = "No artists followed yet";
            } else if (view->profile_people.filter == PROFILE_PEOPLE_FILTER_FRIENDS) {
                empty = "No friends yet";
            }
        }

        scene_draw_text(canvas, empty, (Rect){x, y + top + 16, width, 32}, 20, true, DARK_TEXT);
        return;
    }

    if (!view->profile_people.loaded && !view->profile_people.loading && view->profile_people.error[0]) {
        scene_draw_text(canvas, view->profile_people.error, (Rect){x, y + top + 16, width, 32}, 16, false,
                        DARK_MUTED);
        return;
    }

    unsigned count = display_count(view, scene->main_columns);
    unsigned loaded_count = view->profile_people.loaded ? view->profile_people.filtered_total : 0;

    for (unsigned slot = 0; slot < ROW_SLOTS; ++slot) {
        HitId id = (HitId)(HIT_ROW_FIRST + slot);
        Rect card = scene->hits[id].rect;
        unsigned index = scene->first_row + slot;

        if (card.w <= 0 || card.y + card.h <= bounds.y || card.y >= bounds.y + bounds.h || index >= count) {
            continue;
        }

        const ProfilePerson *person = profile_person_row(&view->profile_people, index);

        if (!person) {
            if (!view->profile_people.loaded && view->profile_people.loading && index >= loaded_count) {
                profile_skeleton_people_card(canvas, card);
            }

            continue;
        }

        float hover = scene->hover[id];
        profile_people_card_draw(canvas, card, person, hover);
    }
}

void profile_people_scene_pin(const Scene *scene, const View *view) {
    for (unsigned slot = 0; slot < ROW_SLOTS; ++slot) {
        const ProfilePerson *person = profile_person_row(&view->profile_people, scene->first_row + slot);

        if (person && scene->hits[HIT_ROW_FIRST + slot].rect.w > 0) {
            artwork_pin(person->image);
        }
    }
}
