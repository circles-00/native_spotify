#define _POSIX_C_SOURCE 200809L
#include "app.h"
#include "app_internal.h"
#include "platform.h"
#include "test_storage.h"
#include "ui/artwork_cache.h"
#include "ui/dark_palette.h"
#include "ui/profile_people_scene.h"
#include "ui/profile_playlist_scene.h"
#include "ui/profile_scene.h"
#include "ui/profile_top_scene.h"
#include "ui/scene.h"
#include "ui/scene_internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include "platform/linux_canvas.h"
#endif

#define FIXTURE_USER "devfixture"
#define FIXTURE_OTHER "devother"
#define FIXTURE_TOP_COUNT 40

static unsigned checks;

#if defined(__GNUC__) || defined(__clang__)
#define TEST_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define TEST_NOINLINE __declspec(noinline)
#else
#define TEST_NOINLINE
#endif

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        ++checks;                                                                                            \
        if (!(condition)) {                                                                                  \
            fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #condition);                           \
            exit(EXIT_FAILURE);                                                                              \
        }                                                                                                    \
    } while (0)

#define RECORD_TEXTS 512
#define RECORD_GRADIENTS 64
#define RECORD_BOXES 256

typedef struct {
    char texts[RECORD_TEXTS][160];
    Rect text_rects[RECORD_TEXTS];
    float text_sizes[RECORD_TEXTS];
    unsigned text_styles[RECORD_TEXTS];
    unsigned text_count;
    Rect gradients[RECORD_GRADIENTS];
    unsigned gradient_count;
    Rect boxes[RECORD_BOXES];
    float box_radii[RECORD_BOXES];
    unsigned box_count;
} RecordingCanvas;

static void record_box(void *context, Rect rect, float radius, Color color) {
    RecordingCanvas *record = context;
    (void)color;

    if (record->box_count < RECORD_BOXES) {
        record->boxes[record->box_count] = rect;
        record->box_radii[record->box_count] = radius;
        ++record->box_count;
    }
}

static void record_gradient(void *context, Rect rect, float radius, Color top, Color bottom) {
    RecordingCanvas *record = context;
    (void)radius;
    (void)top;
    (void)bottom;

    if (record->gradient_count < RECORD_GRADIENTS) {
        record->gradients[record->gradient_count++] = rect;
    }
}

static void record_text(void *context, const char *value, Rect rect, float size, unsigned style,
                        Color color) {
    RecordingCanvas *record = context;
    (void)color;

    if (!value || record->text_count >= RECORD_TEXTS) {
        return;
    }

    snprintf(record->texts[record->text_count], sizeof(record->texts[record->text_count]), "%s", value);
    record->text_rects[record->text_count] = rect;
    record->text_sizes[record->text_count] = size;
    record->text_styles[record->text_count] = style;
    ++record->text_count;
}

static void record_path(void *context, const Point *points, unsigned count, bool closed, bool fill,
                        float width, Color color) {
    (void)context;
    (void)points;
    (void)count;
    (void)closed;
    (void)fill;
    (void)width;
    (void)color;
}

static void record_ellipse(void *context, Rect rect, bool fill, float width, Color color) {
    (void)context;
    (void)rect;
    (void)fill;
    (void)width;
    (void)color;
}

static float record_measure(void *context, const char *value, float size) {
    (void)context;
    return value ? strlen(value) * size * 0.55f : 0.0f;
}

static float record_measure_bold(void *context, const char *value, float size) {
    (void)context;
    return value ? strlen(value) * size * 0.58f : 0.0f;
}

static bool record_image(void *context, const char *url, Rect rect, float radius) {
    (void)context;
    (void)url;
    (void)rect;
    (void)radius;
    return false;
}

static void record_clip(void *context, Rect rect, float radius) {
    (void)context;
    (void)rect;
    (void)radius;
}

static void record_unclip(void *context) {
    (void)context;
}

static bool record_retain(void *context, Rect rect) {
    (void)context;
    (void)rect;
    return false;
}

static void record_replay(void *context, Rect rect, float opacity) {
    (void)context;
    (void)rect;
    (void)opacity;
}

static void record_release(void *context) {
    (void)context;
}

static Canvas recording_canvas(RecordingCanvas *record) {
    memset(record, 0, sizeof(*record));
    return (Canvas){record,         record_box,     record_gradient, record_text,        record_path,
                    record_ellipse, record_measure, record_image,    record_clip,        record_unclip,
                    record_retain,  record_replay,  record_release,  record_measure_bold};
}

static int recorded_text_index(const RecordingCanvas *record, const char *value) {
    for (unsigned i = 0; i < record->text_count; ++i) {
        if (!strcmp(record->texts[i], value)) {
            return (int)i;
        }
    }

    return -1;
}

static const Rect *recorded_text_rect(const RecordingCanvas *record, const char *value) {
    int index = recorded_text_index(record, value);
    return index < 0 ? NULL : &record->text_rects[index];
}

static bool recorded_box(const RecordingCanvas *record, Rect rect, float radius) {
    for (unsigned i = 0; i < record->box_count; ++i) {
        if (fabsf(record->boxes[i].x - rect.x) < 0.5f && fabsf(record->boxes[i].y - rect.y) < 0.5f &&
            fabsf(record->boxes[i].w - rect.w) < 0.5f && fabsf(record->boxes[i].h - rect.h) < 0.5f &&
            fabsf(record->box_radii[i] - radius) < 0.5f) {
            return true;
        }
    }

    return false;
}

static double channel_luminance(unsigned value) {
    double channel = (value & 255) / 255.0;
    return channel <= 0.04045 ? channel / 12.92 : pow((channel + 0.055) / 1.055, 2.4);
}

static double contrast_ratio(Color lighter, Color darker) {
    double left = 0.2126 * channel_luminance(lighter >> 16) + 0.7152 * channel_luminance(lighter >> 8) +
                  0.0722 * channel_luminance(lighter);
    double right = 0.2126 * channel_luminance(darker >> 16) + 0.7152 * channel_luminance(darker >> 8) +
                   0.0722 * channel_luminance(darker);
    return left > right ? (left + 0.05) / (right + 0.05) : (right + 0.05) / (left + 0.05);
}

static void check_text_box(const RecordingCanvas *record, int index, float min_size, float max_size, Rect box,
                           bool wraps) {
    CHECK(index >= 0);
    CHECK(fabsf(record->text_rects[index].x - box.x) < 0.5f);
    CHECK(fabsf(record->text_rects[index].w - box.w) < 0.5f);
    CHECK(record->text_sizes[index] >= min_size && record->text_sizes[index] <= max_size);

    if (wraps) {
        CHECK(record->text_rects[index].h > record->text_sizes[index] * 2.0f);
        CHECK((record->text_styles[index] & (TEXT_CENTER | TEXT_VCENTER)) == 0);
    }
}

static void seed_previews(const char *user, unsigned count) {
    for (unsigned kind = 0; kind < 2; ++kind) {
        ProfilePeopleKind people_kind = kind ? PROFILE_PEOPLE_FOLLOWING : PROFILE_PEOPLE_FOLLOWERS;
        ProfilePerson *people = count ? calloc(count, sizeof(*people)) : NULL;
        CHECK(!count || people != NULL);

        for (unsigned i = 0; i < count; ++i) {
            ProfilePerson *person = &people[i];
            person->kind = (ProfilePersonKind)(i % 3);
            snprintf(person->user, sizeof(person->user), "devfixture%u%u", kind, i + 1);
            char label[96];
            snprintf(label, sizeof(label), "Dev %s %u", kind ? "Following" : "Follower", i + 1);
            snprintf(person->name, sizeof(person->name), "%s", label);
        }

        ProfilePeopleCacheEntry *entry = NULL;

        for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
            if (!app_state.profile_people_cache[i].used) {
                entry = &app_state.profile_people_cache[i];
                break;
            }
        }

        CHECK(entry != NULL);
        *entry = (ProfilePeopleCacheEntry){.used = true,
                                           .kind = people_kind,
                                           .fetched_ms = platform_milliseconds(),
                                           .last_used = ++app_state.profile_cache_clock,
                                           .count = count,
                                           .people = people};
        snprintf(entry->user, sizeof(entry->user), "%s", user);

        if (!count) {
            free(people);
        }
    }
}

static void seed_top(View *view, unsigned count) {
    static CatalogItem artists[FIXTURE_TOP_COUNT];
    static CatalogItem tracks[FIXTURE_TOP_COUNT];
    memset(artists, 0, sizeof(artists));
    memset(tracks, 0, sizeof(tracks));
    unsigned kept = count > FIXTURE_TOP_COUNT ? FIXTURE_TOP_COUNT : count;

    for (unsigned i = 0; i < kept; ++i) {
        artists[i].kind = ITEM_ARTIST;
        snprintf(artists[i].id, sizeof(artists[i].id), "%022u", 100 + i);
        snprintf(artists[i].title, sizeof(artists[i].title), "Dev Artist %u", i + 1);

        tracks[i].kind = ITEM_TRACK;
        snprintf(tracks[i].id, sizeof(tracks[i].id), "%022u", 500 + i);
        snprintf(tracks[i].title, sizeof(tracks[i].title), "Dev Track %u", i + 1);
        snprintf(tracks[i].detail, sizeof(tracks[i].detail), "Dev Artist %u", i + 1);
        snprintf(tracks[i].album_title, sizeof(tracks[i].album_title), "Dev Album %u", i + 1);
        tracks[i].duration_ms = 181000 + i * 7000;
        tracks[i].duration_known = true;
        tracks[i].playable = true;
        tracks[i].liked = (i % 2) == 0;
        tracks[i].explicit_content = i == 1;
    }

    app_profile_top_apply_locked(artists, kept, tracks, kept, platform_milliseconds());
    view->profile_top = app_state.view.profile_top;
}

static View *fixture_view(bool own, bool populated) {
    app_reset_session();
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);

    view->authenticated = true;
    view->friends.connected = true;
    view->friends.state = FRIENDS_READY;
    view->profile = (ProfileInfo){.loaded = true};
    snprintf(view->profile.id, sizeof(view->profile.id), "%s", FIXTURE_USER);
    snprintf(view->profile.name, sizeof(view->profile.name), "%s", own ? "Dev Listener" : "Dev Viewer");
    snprintf(view->status, sizeof(view->status), "OFFLINE DEV FIXTURE - not real Spotify account content.");

    const char *target = own ? FIXTURE_USER : FIXTURE_OTHER;
    view->list.request.kind = BROWSE_PROFILE_PLAYLISTS;

    if (!own) {
        snprintf(view->list.request.query, sizeof(view->list.request.query), "%s", FIXTURE_OTHER);
        snprintf(view->viewed_profile.id, sizeof(view->viewed_profile.id), "%s", FIXTURE_OTHER);
        snprintf(view->viewed_profile.name, sizeof(view->viewed_profile.name), "%s", "Dev Other");
    }

    view->list.first = 0;
    view->list.loaded = true;
    view->list.count = 20;
    view->list.total = 20;
    view->list.rows_count = 20;

    for (unsigned i = 0; i < 20; ++i) {
        CatalogItem *item = &view->list.rows[i];
        item->kind = ITEM_PLAYLIST;
        item->public_playlist = true;
        snprintf(item->id, sizeof(item->id), "%022u", 200 + i);
        snprintf(item->title, sizeof(item->title), "Dev Playlist %u", i + 1);
        snprintf(item->detail, sizeof(item->detail), "Dev Owner");
    }

    view->profile_social = (ProfileSocialState){.loaded = true,
                                                .followers_known = true,
                                                .following_known = true,
                                                .followers = own ? 24 : 12,
                                                .following = own ? 26 : 7};
    snprintf(view->profile_social.user, sizeof(view->profile_social.user), "%s", target);
    seed_previews(target, populated ? 6 : 0);

    if (own) {
        seed_top(view, populated ? FIXTURE_TOP_COUNT : 0);
    }

    return view;
}

static View *fixture_loading(void) {
    app_reset_session();
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);
    view->authenticated = true;
    view->friends.connected = true;
    view->friends.state = FRIENDS_READY;
    view->profile = (ProfileInfo){.loaded = true};
    snprintf(view->profile.id, sizeof(view->profile.id), "%s", FIXTURE_USER);
    snprintf(view->profile.name, sizeof(view->profile.name), "%s", "Dev Loading");
    snprintf(view->status, sizeof(view->status),
             "OFFLINE DEV FIXTURE - loading state, not real account content.");
    view->list.request.kind = BROWSE_PROFILE_PLAYLISTS;
    view->list.loading = true;
    view->profile_social = (ProfileSocialState){.loading = true};
    snprintf(view->profile_social.user, sizeof(view->profile_social.user), "%s", FIXTURE_USER);
    view->profile_top = (ProfileTopState){.loading = true};
    return view;
}

static View *fixture_error(void) {
    app_reset_session();
    View *view = calloc(1, sizeof(*view));
    CHECK(view != NULL);
    view->authenticated = true;
    view->friends.connected = true;
    view->friends.state = FRIENDS_READY;
    view->profile = (ProfileInfo){.loaded = true};
    snprintf(view->profile.id, sizeof(view->profile.id), "%s", FIXTURE_USER);
    snprintf(view->profile.name, sizeof(view->profile.name), "%s", "Dev Error");
    snprintf(view->status, sizeof(view->status),
             "OFFLINE DEV FIXTURE - error state, not real account content.");
    view->list.request.kind = BROWSE_PROFILE_PLAYLISTS;
    view->list.loaded = true;
    view->profile_social = (ProfileSocialState){.error = "DEV FIXTURE: profile info unavailable."};
    snprintf(view->profile_social.user, sizeof(view->profile_social.user), "%s", FIXTURE_USER);
    app_profile_top_failed_locked("DEV FIXTURE: top lists unavailable.", false, platform_milliseconds());
    view->profile_top = app_state.view.profile_top;
    return view;
}

static void place_profile(Scene *scene) {
    scene->home = false;
    scene->section = BROWSE_PROFILE_PLAYLISTS;
    scene->profile_playlists_full = false;
}

static void render(Scene *scene, const View *view, unsigned width, unsigned height, const char *name) {
    scene_layout(scene, view, (float)width, (float)height);
#ifndef _WIN32
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, (int)width, (int)height);
    CHECK(cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS);
    cairo_t *paint = cairo_create(surface);
    Canvas canvas;
    LinuxCanvas backend = {0};
    linux_canvas_begin(&backend, paint, &canvas);
    scene_draw(scene, view, &canvas);
    linux_canvas_end(&backend);
    cairo_destroy(paint);

    const char *directory = getenv("NATIVE_RENDER_OUTPUT");

    if (directory && *directory) {
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", directory, name);
        cairo_surface_flush(surface);
        CHECK(cairo_surface_write_to_png(surface, path) == CAIRO_STATUS_SUCCESS);
    }

    cairo_surface_destroy(surface);
#else
    (void)name;
#endif
}

static TEST_NOINLINE void test_own_profile(void) {
    View *view = fixture_view(true, true);
    Scene scene;
    scene_init(&scene);
    place_profile(&scene);
    render(&scene, view, 1480, 1100, "profile-own-wide-1480-fixture.png");

    CHECK(scene.content.w > 900);
    CHECK(scene.hits[HIT_PROFILE_TOP_ARTIST_FIRST].enabled);
    CHECK(scene.hits[HIT_PROFILE_TOP_ARTIST_FIRST + 5].rect.w > 0);
    CHECK(scene.hits[HIT_PROFILE_TOP_TRACK_FIRST].enabled);
    CHECK(scene.hits[HIT_PROFILE_TOP_TRACK_LIKE_FIRST].enabled);
    CHECK(scene.hits[HIT_PROFILE_TOP_TRACK_FIRST + 5].rect.w > 0);
    CHECK(scene.hits[HIT_PROFILE_PLAYLIST_FIRST].rect.w > 0);
    CHECK(scene.hits[HIT_PROFILE_FOLLOWER_FIRST].rect.w > 0);
    CHECK(scene.hits[HIT_PROFILE_FOLLOWING_FIRST].rect.w > 0);
    CHECK(scene.hits[HIT_PROFILE_SHOW_ALL_TOP_ARTISTS].enabled);
    CHECK(scene.hits[HIT_PROFILE_COUNT_PLAYLISTS].enabled);
    CHECK(scene.hits[HIT_PROFILE_TOP_ARTIST_LAST].rect.y == scene.hits[HIT_PROFILE_TOP_ARTIST_FIRST].rect.y);
    CHECK(scene.sticky_offset > 0.0f);
    CHECK(scene.main_scroll.extent > scene.main_scroll.viewport);
    CHECK(!scene.animating);

    const float sticky = scene.sticky_offset;
    scene.main_scroll.offset = sticky + 260.0f;
    scene.main_scroll.target = scene.main_scroll.offset;
    render(&scene, view, 1480, 1100, "profile-own-scrolled-sticky-fixture.png");
    CHECK(scene.main_scroll.offset > sticky);
    CHECK(scene.hits[HIT_PROFILE_TOP_TRACK_FIRST + 5].enabled);

    scene.main_scroll.offset = scene.main_scroll.extent - scene.main_scroll.viewport;
    scene.main_scroll.target = scene.main_scroll.offset;
    scene_layout(&scene, view, 1480, 1100);
    CHECK(scene.hits[HIT_PROFILE_SHOW_ALL_FOLLOWERS].enabled);
    CHECK(scene.hits[HIT_PROFILE_SHOW_ALL_FOLLOWING].enabled);

    Scene narrow;
    scene_init(&narrow);
    place_profile(&narrow);
    render(&narrow, view, 900, 780, "profile-own-narrow-fixture.png");
    CHECK(narrow.sticky_offset > 0.0f && narrow.sticky_offset < sticky);
    CHECK(narrow.hits[HIT_PROFILE_TOP_ARTIST_FIRST].rect.w == narrow.hits[HIT_PROFILE_PLAYLIST_FIRST].rect.w);
    CHECK(narrow.hits[HIT_PROFILE_FOLLOWER_FIRST].rect.w == narrow.hits[HIT_PROFILE_PLAYLIST_FIRST].rect.w);
    Rect bounds = narrow.content;
    const HitId preview_ids[] = {HIT_PROFILE_TOP_ARTIST_FIRST, HIT_PROFILE_PLAYLIST_FIRST};

    for (unsigned k = 0; k < 2; ++k) {
        unsigned shown = 0;
        float row_y = -1.0f;

        for (unsigned i = 0; i < 6; ++i) {
            Rect card = narrow.hits[preview_ids[k] + i].rect;

            if (card.w <= 0) {
                continue;
            }

            CHECK(card.x >= bounds.x - 0.5f && card.x + card.w <= bounds.x + bounds.w + 0.5f);

            if (row_y < 0.0f) {
                row_y = card.y;
            } else {
                CHECK(fabsf(card.y - row_y) < 0.5f);
            }

            ++shown;
        }

        CHECK(shown > 0 && shown < 6);
    }

    CHECK(narrow.hits[HIT_PROFILE_SHOW_ALL_TOP_ARTISTS].enabled);
    float playlist_header = narrow.hits[HIT_PROFILE_SHOW_ALL_PLAYLISTS].rect.y;
    narrow.main_scroll.offset = playlist_header - narrow.content.y;
    narrow.main_scroll.target = narrow.main_scroll.offset;
    scene_layout(&narrow, view, 900, 780);
    CHECK(narrow.hits[HIT_PROFILE_SHOW_ALL_PLAYLISTS].enabled);

    free(view);
}

static TEST_NOINLINE void test_profile_layout_metrics(void) {
    View *view = fixture_view(true, true);
    Scene scene;
    scene_init(&scene);
    place_profile(&scene);
    view->profile_social.followers = 1234567;
    view->profile_social.following = 26000;
    scene_layout(&scene, view, 1703, 1100);
    CHECK(fabsf(scene.content.w - 1480.0f) < 0.5f);

    RecordingCanvas record;
    Canvas canvas = recording_canvas(&record);
    profile_scene_draw(&scene, view, &canvas);
    CHECK(recorded_text_rect(&record, "1.2M followers") != NULL);
    CHECK(recorded_text_rect(&record, "26K following") != NULL);
    CHECK(recorded_text_rect(&record, "1,234,567 followers") == NULL);
    CHECK(contrast_ratio(DARK_TEXT, artwork_backdrop(DARK_WHITE)) >= 4.5);
    CHECK(contrast_ratio(DARK_TEXT, artwork_backdrop(DARK_ACCENT_HOVER)) >= 4.5);

    const Rect *hero_gradient = NULL;

    for (unsigned i = 0; i < record.gradient_count; ++i) {
        if (fabsf(record.gradients[i].w - scene.content.w) < 0.5f) {
            CHECK(hero_gradient == NULL);
            hero_gradient = &record.gradients[i];
        }
    }

    CHECK(hero_gradient != NULL);
    CHECK(fabsf(hero_gradient->h - 390.0f) < 0.5f);
    CHECK(fabsf(hero_gradient->y - scene.content.y) < 0.5f);

    const Rect *avatar_gradient = NULL;

    for (unsigned i = 0; i < record.gradient_count; ++i) {
        if (fabsf(record.gradients[i].w - 272.0f) < 0.5f && fabsf(record.gradients[i].h - 272.0f) < 0.5f) {
            avatar_gradient = &record.gradients[i];
        }
    }

    CHECK(avatar_gradient != NULL);
    CHECK(fabsf(avatar_gradient->x - (scene.content.x + 28.0f)) < 0.5f);
    CHECK(fabsf(avatar_gradient->y - (scene.content.y + 390.0f - 28.0f - 272.0f)) < 0.5f);

    Rect first_show = scene.hits[HIT_PROFILE_SHOW_ALL_TOP_ARTISTS].rect;
    CHECK(scene.hits[HIT_PROFILE_SHOW_ALL_TOP_ARTISTS].enabled);
    CHECK(fabsf(first_show.y - (scene.content.y + 390.0f + 28.0f)) < 0.5f);
    CHECK(fabsf(first_show.x + first_show.w - (scene.content.x + scene.content.w - 28.0f)) < 0.5f);

    Rect card = scene.hits[HIT_PROFILE_TOP_ARTIST_FIRST].rect;
    CHECK(fabsf(card.x - (scene.content.x + 28.0f)) < 0.5f);
    CHECK(fabsf(card.h - (card.w + PROFILE_TOP_ARTIST_TEXT_HEIGHT)) < 0.5f);
    Rect playlist = scene.hits[HIT_PROFILE_PLAYLIST_FIRST].rect;
    CHECK(playlist.w > 0);
    CHECK(fabsf(playlist.h - (playlist.w + PROFILE_PLAYLIST_TEXT_HEIGHT)) < 0.5f);
    Rect follower = scene.hits[HIT_PROFILE_FOLLOWER_FIRST].rect;
    CHECK(follower.w > 0);
    CHECK(fabsf(follower.h - (follower.w + PROFILE_PEOPLE_TEXT_HEIGHT)) < 0.5f);

    Rect next_show = scene.hits[HIT_PROFILE_SHOW_ALL_TOP_TRACKS].rect;
    CHECK(fabsf(next_show.y - (card.y + card.h) - 60.0f) < 0.5f);

    const HitId count_ids[3] = {HIT_PROFILE_COUNT_PLAYLISTS, HIT_PROFILE_FOLLOWERS, HIT_PROFILE_FOLLOWING};
    Rect counts[3] = {scene.hits[HIT_PROFILE_COUNT_PLAYLISTS].rect, scene.hits[HIT_PROFILE_FOLLOWERS].rect,
                      scene.hits[HIT_PROFILE_FOLLOWING].rect};

    for (unsigned i = 0; i < 3; ++i) {
        CHECK(scene.hits[count_ids[i]].enabled);
        CHECK(fabsf(counts[i].y - counts[0].y) < 0.5f);
    }

    CHECK(fabsf(counts[1].x - (counts[0].x + counts[0].w) - 10.0f) < 0.5f);
    CHECK(fabsf(counts[2].x - (counts[1].x + counts[1].w) - 10.0f) < 0.5f);
    CHECK(recorded_text_rect(&record, "Public Playlists") != NULL);

    free(view);
}

static TEST_NOINLINE void test_profile_card_bylines_and_track_row(void) {
    View *view = fixture_view(true, true);
    Scene scene;
    scene_init(&scene);
    place_profile(&scene);
    scene_layout(&scene, view, 1480, 1100);

    RecordingCanvas record;
    Canvas canvas = recording_canvas(&record);
    const CatalogItem *playlist = list_row(&view->list, 0);
    CHECK(playlist != NULL);
    Rect playlist_card = {100, 100, 200, 200 + PROFILE_PLAYLIST_TEXT_HEIGHT};
    scene.hover[HIT_PROFILE_PLAYLIST_FIRST] = 1.0f;
    profile_playlist_card_draw(&scene, &canvas, HIT_PROFILE_PLAYLIST_FIRST, playlist, playlist_card);
    CHECK(!recorded_box(&record, playlist_card, 10));
    int playlist_title = recorded_text_index(&record, "Dev Playlist 1");
    int playlist_byline = recorded_text_index(&record, "By Dev Owner");
    Rect playlist_text = {playlist_card.x, playlist_card.y, playlist_card.w, 1};
    check_text_box(&record, playlist_title, 16, 18, playlist_text, true);
    check_text_box(&record, playlist_byline, 14, 15, playlist_text, false);
    CHECK(fabsf(record.gradients[0].x - playlist_card.x) < 0.5f);
    CHECK(fabsf(record.gradients[0].w - playlist_card.w) < 0.5f);
    CHECK(record.text_rects[playlist_byline].y >=
          record.text_rects[playlist_title].y + record.text_rects[playlist_title].h);

    CatalogItem prefixed = *playlist;
    snprintf(prefixed.detail, sizeof(prefixed.detail), "%s", "By Spotify");
    record = (RecordingCanvas){0};
    canvas = recording_canvas(&record);
    profile_playlist_card_draw(&scene, &canvas, HIT_PROFILE_PLAYLIST_FIRST, &prefixed, playlist_card);
    CHECK(recorded_text_rect(&record, "By Spotify") != NULL);
    CHECK(recorded_text_index(&record, "By By Spotify") < 0);

    record = (RecordingCanvas){0};
    canvas = recording_canvas(&record);
    const CatalogItem *artist = app_profile_top_artist(0);
    CHECK(artist != NULL);
    Rect artist_card = {100, 100, 200, 200 + PROFILE_TOP_ARTIST_TEXT_HEIGHT};
    profile_top_artist_card(&canvas, artist_card, artist, 1.0f);
    CHECK(!recorded_box(&record, artist_card, 10));
    int artist_name = recorded_text_index(&record, "Dev Artist 1");
    int artist_byline = recorded_text_index(&record, "Artist");
    check_text_box(&record, artist_name, 16, 18, artist_card, false);
    check_text_box(&record, artist_byline, 14, 15, artist_card, false);
    CHECK(record.text_rects[artist_byline].y >=
          record.text_rects[artist_name].y + record.text_rects[artist_name].h);

    ProfilePerson person = {.kind = PROFILE_PERSON_ARTIST};
    snprintf(person.name, sizeof(person.name), "%s", "Dev Long Artist Name That Wraps");
    record = (RecordingCanvas){0};
    canvas = recording_canvas(&record);
    Rect people_card = {100, 100, 200, 200 + PROFILE_PEOPLE_TEXT_HEIGHT};
    profile_people_card_draw(&canvas, people_card, &person, 1.0f);
    CHECK(!recorded_box(&record, people_card, 8));
    int person_name = recorded_text_index(&record, person.name);
    int person_role = recorded_text_index(&record, "Artist");
    Rect avatar = {people_card.x + 12, people_card.y + 12, people_card.w - 24, people_card.w - 24};
    check_text_box(&record, person_name, 16, 18, avatar, true);
    check_text_box(&record, person_role, 14, 15, avatar, false);
    CHECK(record.text_rects[person_role].y >=
          record.text_rects[person_name].y + record.text_rects[person_name].h);

    record = (RecordingCanvas){0};
    canvas = recording_canvas(&record);
    const CatalogItem *track = app_profile_top_track(0);
    CHECK(track != NULL);
    scene.hover[HIT_PROFILE_TOP_TRACK_FIRST] = 1.0f;
    Rect row = {100, 100, 800, 52};
    profile_top_track_row(&scene, &canvas, row, HIT_PROFILE_TOP_TRACK_FIRST, HIT_PROFILE_TOP_TRACK_LIKE_FIRST,
                          track, 1);
    CHECK(!recorded_box(&record, row, 6));
    const Rect *title = recorded_text_rect(&record, "Dev Track 1");
    const Rect *track_artist = recorded_text_rect(&record, "Dev Artist 1");
    CHECK(title != NULL && track_artist != NULL);
    CHECK(track_artist->y >= title->y + title->h - 0.5f);
    CHECK(fabsf(track_artist->x - title->x) < 0.5f);

    free(view);
}

static TEST_NOINLINE void test_other_and_states(void) {
    View *other = fixture_view(false, true);
    Scene scene;
    scene_init(&scene);
    place_profile(&scene);
    render(&scene, other, 1480, 1000, "profile-other-fixture.png");
    CHECK(!scene.hits[HIT_PROFILE_SHOW_ALL_TOP_ARTISTS].enabled);
    CHECK(!scene.hits[HIT_PROFILE_SHOW_ALL_TOP_TRACKS].enabled);
    CHECK(scene.hits[HIT_PROFILE_SHOW_ALL_PLAYLISTS].enabled);
    CHECK(scene.hits[HIT_PROFILE_PLAYLIST_FIRST].enabled);
    CHECK(scene.hits[HIT_PROFILE_FOLLOWER_FIRST].rect.w > 0);
    CHECK(scene.hits[HIT_PROFILE_FOLLOWING_FIRST].rect.w > 0);
    CHECK(scene.hits[HIT_PROFILE_COUNT_PLAYLISTS].enabled);
    free(other);

    View *empty = fixture_view(true, false);
    empty->list.loaded = true;
    empty->list.count = 0;
    empty->list.total = 0;
    empty->list.rows_count = 0;
    empty->profile_social.followers = 0;
    empty->profile_social.following = 0;
    scene_init(&scene);
    place_profile(&scene);
    render(&scene, empty, 1480, 1000, "profile-empty-fixture.png");
    CHECK(!scene.hits[HIT_PROFILE_TOP_ARTIST_FIRST].enabled);
    CHECK(!scene.hits[HIT_PROFILE_TOP_TRACK_FIRST].enabled);
    CHECK(!scene.hits[HIT_PROFILE_PLAYLIST_FIRST].enabled);
    CHECK(!scene.hits[HIT_PROFILE_FOLLOWER_FIRST].enabled);
    CHECK(!scene.hits[HIT_PROFILE_FOLLOWING_FIRST].enabled);
    CHECK(!scene.hits[HIT_PROFILE_SHOW_ALL_TOP_ARTISTS].enabled);
    CHECK(!scene.hits[HIT_PROFILE_SHOW_ALL_PLAYLISTS].enabled);
    CHECK(!scene.hits[HIT_PROFILE_COUNT_PLAYLISTS].enabled);
    CHECK(scene.hits[HIT_PROFILE_COUNT_PLAYLISTS].rect.w == 0);
    RecordingCanvas empty_record = {0};
    Canvas empty_canvas = recording_canvas(&empty_record);
    profile_scene_draw(&scene, empty, &empty_canvas);
    CHECK(recorded_text_rect(&empty_record, "Public Playlists") == NULL);
    CHECK(recorded_text_rect(&empty_record, "Followers") == NULL);
    CHECK(recorded_text_rect(&empty_record, "Following") == NULL);
    free(empty);

    View *error = fixture_error();
    scene_init(&scene);
    place_profile(&scene);
    render(&scene, error, 1480, 1000, "profile-error-fixture.png");
    CHECK(error->profile_top.error[0] && error->profile_social.error[0]);
    CHECK(!scene.hits[HIT_PROFILE_TOP_ARTIST_FIRST].enabled);
    CHECK(!scene.hits[HIT_PROFILE_FOLLOWER_FIRST].enabled);
    CHECK(!scene.hits[HIT_PROFILE_SHOW_ALL_TOP_ARTISTS].enabled);
    CHECK(!scene.hits[HIT_PROFILE_SHOW_ALL_PLAYLISTS].enabled);
    CHECK(!scene.hits[HIT_PROFILE_COUNT_PLAYLISTS].enabled);
    RecordingCanvas record = {0};
    Canvas canvas = recording_canvas(&record);
    profile_scene_draw(&scene, error, &canvas);
    CHECK(recorded_text_rect(&record, "Top artists this month") == NULL);
    CHECK(recorded_text_rect(&record, "Top tracks this month") == NULL);
    CHECK(recorded_text_rect(&record, "Public Playlists") == NULL);
    CHECK(recorded_text_rect(&record, "Followers") == NULL);
    CHECK(recorded_text_rect(&record, "Following") == NULL);
    CHECK(recorded_text_rect(&record, error->profile_top.error) != NULL);
    CHECK(recorded_text_rect(&record, error->profile_social.error) == NULL);

    // An expired retry must not turn a paint or scroll into another request.
    app_state.view.authenticated = true;
    app_state.view.profile_top.retry_ms = 0;
    unsigned revision = app_state.view.profile_top.revision;
    float extent = scene.main_scroll.extent;
    scene.main_scroll.offset = 9000;
    scene_layout(&scene, error, 1480, 1000);
    scene_layout(&scene, error, 1480, 1000);
    CHECK(app_state.view.profile_top.revision == revision);
    CHECK(!app_state.view.profile_top.loading);
    CHECK(scene.main_scroll.extent == extent);
    app_state.view.authenticated = false;
    free(error);

    View *loading = fixture_loading();
    scene_init(&scene);
    place_profile(&scene);
    render(&scene, loading, 1480, 1000, "profile-loading-fixture.png");
    CHECK(!scene.hits[HIT_PROFILE_TOP_ARTIST_FIRST].enabled);
    CHECK(scene.hits[HIT_PROFILE_TOP_ARTIST_FIRST + 5].rect.w > 0);
    CHECK(!scene.hits[HIT_PROFILE_TOP_TRACK_FIRST].enabled);
    CHECK(scene.hits[HIT_PROFILE_TOP_TRACK_FIRST + 5].rect.w > 0);
    CHECK(!scene.hits[HIT_PROFILE_PLAYLIST_FIRST].enabled);
    CHECK(scene.hits[HIT_PROFILE_PLAYLIST_FIRST + 5].rect.w > 0);
    CHECK(!scene.hits[HIT_PROFILE_FOLLOWER_FIRST].enabled);
    CHECK(scene.hits[HIT_PROFILE_FOLLOWER_FIRST + 5].rect.w > 0);
    CHECK(!scene.hits[HIT_PROFILE_FOLLOWING_FIRST].enabled);
    CHECK(scene.hits[HIT_PROFILE_FOLLOWING_FIRST + 5].rect.w > 0);
    CHECK(!scene.hits[HIT_PROFILE_SHOW_ALL_TOP_ARTISTS].enabled);
    CHECK(!scene.hits[HIT_PROFILE_SHOW_ALL_PLAYLISTS].enabled);
    CHECK(!scene.hits[HIT_PROFILE_COUNT_PLAYLISTS].enabled);
    free(loading);
}

static TEST_NOINLINE void test_profile_skeleton_geometry(void) {
    View *loading = fixture_loading();
    Scene scene;
    scene_init(&scene);
    place_profile(&scene);
    scene_layout(&scene, loading, 1480, 2600);

    RecordingCanvas record;
    Canvas canvas = recording_canvas(&record);
    profile_scene_draw(&scene, loading, &canvas);

    Rect artist = scene.hits[HIT_PROFILE_TOP_ARTIST_FIRST].rect;
    CHECK(recorded_box(&record, (Rect){artist.x, artist.y, artist.w, artist.w}, artist.w / 2.0f));

    Rect playlist = scene.hits[HIT_PROFILE_PLAYLIST_FIRST].rect;
    CHECK(recorded_box(&record, (Rect){playlist.x, playlist.y, playlist.w, playlist.w}, 8.0f));

    Rect follower = scene.hits[HIT_PROFILE_FOLLOWER_FIRST].rect;
    float side = follower.w - 24.0f;
    CHECK(recorded_box(&record, (Rect){follower.x + 12.0f, follower.y + 12.0f, side, side}, side / 2.0f));

    scene.profile_playlists_full = true;
    scene.section = BROWSE_PROFILE_PLAYLISTS;
    scene_layout(&scene, loading, 1480, 900);
    record = (RecordingCanvas){0};
    canvas = recording_canvas(&record);
    profile_scene_draw(&scene, loading, &canvas);
    Rect full_playlist = scene.hits[HIT_ROW_FIRST].rect;
    CHECK(full_playlist.w > 0);
    CHECK(recorded_box(&record, (Rect){full_playlist.x, full_playlist.y, full_playlist.w, full_playlist.w},
                       8.0f));

    scene.profile_playlists_full = false;
    scene.section = BROWSE_TOP_ARTISTS;
    scene.pending_browse = false;
    scene_layout(&scene, loading, 1480, 900);
    record = (RecordingCanvas){0};
    canvas = recording_canvas(&record);
    profile_top_scene_draw(&scene, loading, &canvas);
    Rect full_artist = scene.hits[HIT_ROW_FIRST].rect;
    CHECK(full_artist.w > 0);
    CHECK(recorded_box(&record, (Rect){full_artist.x, full_artist.y, full_artist.w, full_artist.w},
                       full_artist.w / 2.0f));

    loading->profile_people.kind = PROFILE_PEOPLE_FOLLOWERS;
    loading->profile_people.loading = true;
    scene.section = BROWSE_PROFILE_FOLLOWERS;
    scene_layout(&scene, loading, 1480, 900);
    record = (RecordingCanvas){0};
    canvas = recording_canvas(&record);
    profile_people_scene_draw(&scene, loading, &canvas);
    Rect full_person = scene.hits[HIT_ROW_FIRST].rect;
    CHECK(full_person.w > 0);
    float full_side = full_person.w - 24.0f;
    CHECK(recorded_box(&record, (Rect){full_person.x + 12.0f, full_person.y + 12.0f, full_side, full_side},
                       full_side / 2.0f));

    free(loading);
}

static TEST_NOINLINE void test_profile_actions_and_show_all(void) {
    View *view = fixture_view(true, true);
    Scene scene;
    scene_init(&scene);
    place_profile(&scene);
    scene.history[0] = (SceneRoute){.kind = BROWSE_PROFILE_PLAYLISTS};
    scene.history_count = 1;
    scene.history_index = 0;
    scene_layout(&scene, view, 1480, 1100);

    scene_activate(&scene, view, HIT_PROFILE_COUNT_PLAYLISTS);
    CHECK(scene.main_scroll.target > 0.0f);

    scene_init(&scene);
    place_profile(&scene);
    scene.history[0] = (SceneRoute){.kind = BROWSE_PROFILE_PLAYLISTS};
    scene.history_count = 1;
    scene.history_index = 0;
    scene_layout(&scene, view, 1480, 1100);
    scene_activate(&scene, view, HIT_PROFILE_SHOW_ALL_PLAYLISTS);
    CHECK(scene.profile_playlists_full && scene.section == BROWSE_PROFILE_PLAYLISTS);
    render(&scene, view, 1480, 900, "profile-public-playlists-full-fixture.png");
    CHECK(scene.hits[HIT_ROW_FIRST].enabled);
    CHECK(fabsf(scene.hits[HIT_ROW_FIRST].rect.h -
                (scene.hits[HIT_ROW_FIRST].rect.w + PROFILE_PLAYLIST_TEXT_HEIGHT)) < 0.5f);
    CHECK(scene.main_scroll.extent > scene.main_scroll.viewport);

    RecordingCanvas record;
    Canvas canvas = recording_canvas(&record);
    profile_scene_draw(&scene, view, &canvas);
    CHECK(recorded_text_rect(&record, "Public Playlists") != NULL);

    scene.main_scroll.offset = scene.main_scroll.extent - scene.main_scroll.viewport;
    scene.main_scroll.target = scene.main_scroll.offset;
    scene_layout(&scene, view, 1480, 900);
    CHECK(scene.first_row > 0 && scene.hits[HIT_ROW_FIRST].enabled);
    scene_activate(&scene, view, HIT_BACK);
    CHECK(!scene.profile_playlists_full && scene.section == BROWSE_PROFILE_PLAYLISTS);
    scene_layout(&scene, view, 1480, 1100);
    CHECK(!scene.profile_playlists_full && scene.section == BROWSE_PROFILE_PLAYLISTS);

    scene_init(&scene);
    place_profile(&scene);
    scene.history[0] = (SceneRoute){.kind = BROWSE_PROFILE_PLAYLISTS};
    scene.history_count = 1;
    scene.history_index = 0;
    scene_layout(&scene, view, 1480, 1100);
    scene_activate(&scene, view, HIT_PROFILE_SHOW_ALL_TOP_ARTISTS);
    CHECK(scene.section == BROWSE_TOP_ARTISTS && profile_top_page(scene.section));
    scene.pending_browse = false;
    render(&scene, view, 1480, 900, "profile-top-artists-full-fixture.png");
    CHECK(scene.hits[HIT_ROW_FIRST].enabled);
    CHECK(scene.main_scroll.extent > scene.main_scroll.viewport);
    scene.main_scroll.offset = 520.0f;
    scene.main_scroll.target = scene.main_scroll.offset;
    scene_layout(&scene, view, 1480, 900);
    CHECK(scene.first_row > 0 && scene.hits[HIT_ROW_FIRST].enabled);
    scene_activate(&scene, view, HIT_BACK);
    CHECK(scene.section == BROWSE_PROFILE_PLAYLISTS && !scene.home);

    scene_init(&scene);
    place_profile(&scene);
    scene.history[0] = (SceneRoute){.kind = BROWSE_PROFILE_PLAYLISTS};
    scene.history_count = 1;
    scene.history_index = 0;
    scene_layout(&scene, view, 1480, 1100);
    scene_activate(&scene, view, HIT_PROFILE_SHOW_ALL_TOP_TRACKS);
    CHECK(scene.section == BROWSE_TOP_TRACKS && profile_top_page(scene.section));
    scene.pending_browse = false;
    render(&scene, view, 1480, 900, "profile-top-tracks-full-fixture.png");
    CHECK(scene.hits[HIT_ROW_FIRST].enabled && scene.hits[HIT_ROW_LIKE_FIRST].enabled);
    CHECK(scene.main_scroll.extent > scene.main_scroll.viewport);
    scene.main_scroll.offset = 320.0f;
    scene.main_scroll.target = scene.main_scroll.offset;
    scene_layout(&scene, view, 1480, 900);
    CHECK(scene.first_row > 0 && scene.hits[HIT_ROW_FIRST].enabled);
    scene_activate(&scene, view, HIT_BACK);
    CHECK(scene.section == BROWSE_PROFILE_PLAYLISTS && !scene.home);

    free(view);
}

int main(void) {
    CHECK(test_storage_init());
    CHECK(platform_init());
    app_initialize();
#ifndef _WIN32
    linux_load_font();
#endif
    test_own_profile();
    test_profile_layout_metrics();
    test_profile_card_bylines_and_track_row();
    test_profile_skeleton_geometry();
    test_other_and_states();
    test_profile_actions_and_show_all();
    app_reset_session();
    printf("profile_scene_tests: %u checks passed\n", checks);
    return 0;
}
