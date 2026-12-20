#include "ui.h"
#include "scene.h"
#include "player_fixture.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// Headless substitutes for frontend hooks referenced by the presentation library.
void ui_wake(void) {
}

void ui_paste_engine_key(void) {
}

uint64_t fixture_milliseconds(void) {
    return 650;
}

typedef struct {
    uint64_t hash;
    unsigned calls;
    int depth;
    bool underflow;
} Recorder;

// FNV-1a over explicit little endian words, independent of padding and pointer values.
static void word(Recorder *r, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        r->hash ^= value & 255;
        r->hash *= UINT64_C(1099511628211);
        value >>= 8;
    }
}

static void string_value(Recorder *r, const char *s) {
    word(r, (uint32_t)strlen(s));

    while (*s) {
        word(r, (unsigned char)*s++);
    }
}

static void scalar(Recorder *r, float value) {
    // Quantize subpixel coordinates to suppress math library rounding noise.
    word(r, (uint32_t)(int32_t)(value * 64 + (value < 0 ? -0.5f : 0.5f)));
}

static Recorder *command(void *context, const char *name) {
    Recorder *r = context;
    ++r->calls;
    string_value(r, name);

    return r;
}

static void bounds(Recorder *r, Rect rect, float radius) {
    scalar(r, rect.x);
    scalar(r, rect.y);
    scalar(r, rect.w);
    scalar(r, rect.h);
    scalar(r, radius);
}

static void box(void *context, Rect rect, float radius, Color color) {
    Recorder *r = command(context, "box");
    bounds(r, rect, radius);
    word(r, color);
}

static void gradient(void *context, Rect rect, float radius, Color top, Color bottom) {
    Recorder *r = command(context, "gradient");
    bounds(r, rect, radius);
    word(r, top);
    word(r, bottom);
}

static void draw_text(void *context, const char *value, Rect rect, float size, unsigned flags, Color color) {
    Recorder *r = command(context, "text");

    // Home selects one of these greetings using local time.
    if (!strcmp(value, "Good morning") || !strcmp(value, "Good afternoon") ||
        !strcmp(value, "Good evening")) {
        value = "Good morning";
    }

    string_value(r, value);
    bounds(r, rect, size);
    word(r, flags);
    word(r, color);
}

static void path(void *context, const Point *points, unsigned count, bool closed, bool fill, float width,
                 Color color) {
    Recorder *r = command(context, "path");
    word(r, count);

    for (unsigned i = 0; i < count; ++i) {
        scalar(r, points[i].x);
        scalar(r, points[i].y);
    }

    word(r, closed);
    word(r, fill);
    scalar(r, width);
    word(r, color);
}

static void ellipse(void *context, Rect rect, bool fill, float width, Color color) {
    Recorder *r = command(context, "ellipse");
    bounds(r, rect, width);
    word(r, fill);
    word(r, color);
}

static float measure(void *context, const char *value, float size) {
    Recorder *r = command(context, "measure");
    string_value(r, value);
    scalar(r, size);

    return (float)strlen(value) * size * .5f;
}

static bool image(void *context, const char *url, Rect rect, float radius) {
    Recorder *r = command(context, "image");
    string_value(r, url);
    bounds(r, rect, radius);

    return true;
}

static void clip(void *context, Rect rect, float radius) {
    Recorder *r = command(context, "clip");
    bounds(r, rect, radius);
    ++r->depth;
}

static void unclip(void *context) {
    Recorder *r = command(context, "unclip");
    r->depth -= 1;

    if (r->depth < 0) {
        r->underflow = true;
    }
}

static bool retain(void *context, Rect rect) {
    bounds(command(context, "retain"), rect, 0);

    return true;
}

static void replay(void *context, Rect rect, float offset) {
    bounds(command(context, "replay"), rect, offset);
}

static void release(void *context) {
    command(context, "release");
}

typedef enum {
    INTRO,
    LOGIN,
    HOME,
    LOADED,
    LOADING,
    EMPTY,
    FILTERED,
    COLLAPSED,
    PLAYER,
    LYRICS,
    MENU,
    CONFIRM,
    PICKER,
    ADD_SONG,
    SETUP,
    BUILDER,
    DEVICES,
    FRIENDS,
    QUEUE
} State;

typedef struct {
    State state;
    const char *name;
    unsigned calls;
    uint64_t hash;
} Golden;

static const Golden frames[] = {
    {INTRO, "INTRO", 10, UINT64_C(3389051897376325962)},
    {LOGIN, "LOGIN", 33, UINT64_C(4780645607910235179)},
    {HOME, "HOME", 167, UINT64_C(11963029665375953840)},
    {LOADED, "LOADED", 133, UINT64_C(6800865095655271276)},
    {LOADING, "LOADING", 137, UINT64_C(18110444903917441111)},
    {EMPTY, "EMPTY", 130, UINT64_C(911756575258316781)},
    {FILTERED, "FILTERED", 132, UINT64_C(10892283580823282303)},
    {COLLAPSED, "COLLAPSED", 112, UINT64_C(11445122994803502966)},
    {PLAYER, "PLAYER", 142, UINT64_C(11193488746797361152)},
    {LYRICS, "LYRICS", 24, UINT64_C(4602401307090771762)},
    {MENU, "MENU", 146, UINT64_C(12190494468240822881)},
    {CONFIRM, "CONFIRM", 142, UINT64_C(3996244577065655707)},
    {PICKER, "PICKER", 141, UINT64_C(6836282553220985448)},
    {ADD_SONG, "ADD_SONG", 148, UINT64_C(17461978182398163555)},
    {SETUP, "SETUP", 145, UINT64_C(9520665910692596775)},
    {BUILDER, "BUILDER", 173, UINT64_C(16105117676692749388)},
    {FRIENDS, "FRIENDS", 141, UINT64_C(4298261356799494704)},
    {DEVICES, "DEVICES", 169, UINT64_C(14169110683846691037)},
    {QUEUE, "QUEUE", 169, UINT64_C(1500994959973997275)},
};

static bool check_frame(Golden frame) {
    static Scene scene;
    static View view;
    scene_init(&scene);
    memset(&view, 0, sizeof(view));

    State state = frame.state;
    view.loading_intro = state == INTRO;
    view.authenticated = state != LOGIN && state != INTRO;
    view.settings.library_collapsed = state == COLLAPSED;
    scene.home = state == HOME;
    scene.section = state == BUILDER ? BROWSE_MIX_BUILDER : BROWSE_SAVED_TRACKS;
    view.list.request.kind = scene.section;
    view.list.loading = state == LOADING;
    view.list.loaded = !view.list.loading;
    view.list.selected = -1;

    if (state == FILTERED) {
        strcpy(scene.list_filter, "missing");
        strcpy(view.list.filter, "missing");
    } else if (state != EMPTY && state != LOADING) {
        view.list.count = 1;
        view.list.rows_count = 1;
        view.list.rows[0] = (CatalogItem){.kind = ITEM_TRACK, .title = "Orbit", .artwork = "fixture:cover"};
    }

    view.playlists.loaded = true;
    view.playlists.count = 1;
    view.playlists.rows_count = 1;
    view.playlists.rows[0] = (CatalogItem){.kind = ITEM_PLAYLIST, .title = "Favorites"};

    if (state == PLAYER || state == LYRICS || state == DEVICES || state == QUEUE) {
        if (!playback_parse(PLAYER_FIXTURE, &view.playback)) {
            return false;
        }

        ++view.playback_revision;
    }

    if (state == LYRICS) {
        scene.panel = PANEL_LYRICS;
        scene.lyrics_fullscreen = true;
    } else if (state == DEVICES) {
        scene.panel = PANEL_DEVICES;
    } else if (state == FRIENDS) {
        scene.panel = PANEL_FRIENDS;
    } else if (state == QUEUE) {
        scene.panel = PANEL_QUEUE;
    }

    scene.confirm_remove_open = state == CONFIRM;
    scene.playlist_picker_open = state == PICKER;
    scene.playlist_picker_track = view.list.rows[0];
    scene.add_song_open = state == ADD_SONG;
    scene.setup_popup = state == SETUP;

    if (state == MENU) {
        scene.menu = (ContextMenu){.open = true,
                                   .rect = {360, 240, 212, 80},
                                   .count = 2,
                                   .actions = {CTX_PLAY, CTX_REMOVE_FROM_PLAYLIST},
                                   .labels = {"Play", "Remove"}};
    }

    scene_layout(&scene, &view, 1280, 800);

    Recorder r = {.hash = UINT64_C(14695981039346656037)};
    Canvas canvas = {&r,    box,  gradient, draw_text, path,   ellipse, measure,
                     image, clip, unclip,   retain,    replay, release, NULL};
    scene_draw(&scene, &view, &canvas);

    if (r.underflow || r.depth || !r.calls || r.calls != frame.calls || r.hash != frame.hash) {
        fprintf(stderr, "%s %u %" PRIu64 " depth=%d underflow=%d\n", frame.name, r.calls, r.hash, r.depth,
                r.underflow);
        return false;
    }

    return true;
}

int main(void) {
    int failures = 0;

    for (unsigned i = 0; i < sizeof(frames) / sizeof(frames[0]); ++i) {
        if (!check_frame(frames[i])) {
            ++failures;
        }
    }

    return failures != 0;
}
