#include "mini_player.h"
#include "app_name.h"
#include "artwork_cache.h"
#include "dark_palette.h"
#include "lyrics_scene.h"

#include <stdlib.h>
#include <string.h>

enum { MINI_BAR_HEIGHT = 34, MINI_BAR_BUTTON_SIZE = 22 };

static const HitId buttons[] = {HIT_LYRICS, HIT_PANEL_CLOSE, HIT_PREVIOUS, HIT_PLAY, HIT_NEXT};

bool mini_player_init(MiniPlayer *mini) {
    scene_init(&mini->scene);
    mini->scene.panel = PANEL_LYRICS;
    mini->snapshot = malloc(sizeof(*mini->snapshot));

    return mini->snapshot != NULL;
}

void mini_player_destroy(MiniPlayer *mini) {
    if (mini->scene.mini_lyrics) {
        app_mini_lyrics_visible(false);
    }

    free(mini->snapshot);
    mini->snapshot = NULL;
}

static void draw_button(MiniPlayer *mini, Canvas *canvas, HitId id, Icon icon, const char *label) {
    Scene *scene = &mini->scene;
    Hit hit = scene->hits[id];
    bool active = scene->hot == id || scene->focus == id;
    Color background = active ? DARK_HOVER : DARK_TILE;
    Color foreground = hit.enabled ? DARK_TEXT : DARK_MUTED;

    if (id == HIT_PLAY && hit.enabled) {
        background = active ? 0xffffff : 0xe8e8e8;
        foreground = DARK_CHROME;
    }

    if (id == HIT_PANEL_CLOSE) {
        background = active ? 0xc43a45 : 0xa72c38;
    }

    canvas->box(canvas->context, hit.rect, hit.rect.h / 2, background);

    if (label) {
        canvas->text(canvas->context, label, hit.rect, 12, TEXT_CENTER | TEXT_VCENTER | TEXT_BOLD,
                     foreground);
    } else {
        float size = id == HIT_PANEL_CLOSE ? 13 : 16;
        Rect bounds = {hit.rect.x + (hit.rect.w - size) / 2, hit.rect.y + (hit.rect.h - size) / 2, size,
                       size};
        canvas_icon(canvas, icon, bounds, foreground);
    }
}

void mini_player_draw(MiniPlayer *mini, Canvas *canvas, float width, float height) {
    View *view = mini->snapshot;
    app_snapshot_into(view);
    artwork_reset(view->session_revision);

    mini->width = width;
    mini->height = height;

    Scene *scene = &mini->scene;
    bool controls_visible = mini->pointer_inside || mini->frame_dragging || scene->focus != HIT_NONE;
    const Playback *track = &view->playback;
    memset(scene->hits, 0, sizeof(scene->hits));
    canvas->box(canvas->context, (Rect){0, 0, width, height}, 0, DARK_CHROME);

    if (scene->mini_lyrics) {
        scene->side_panel = (Rect){0, 0, width, height - 58};
        lyrics_scene_layout(scene, view);
        lyrics_scene_draw(scene, view, canvas, controls_visible);

        if (!controls_visible) {
            scene->hits[HIT_LYRICS_FOLLOW].enabled = false;
        }
    } else {
        float art_top = MINI_BAR_HEIGHT + 4;
        float art_height = height - art_top - 105;
        float size = width - 36 < art_height ? width - 36 : art_height;
        Rect art = {(width - size) / 2, art_top + (art_height - size) / 2, size, size};
        canvas->box(canvas->context, art, 10, DARK_TILE);

        if (!canvas_artwork(canvas, track->artwork, art, 10)) {
            canvas_icon(canvas, ICON_ALBUM, (Rect){art.x + (size - 48) / 2, art.y + (size - 48) / 2, 48, 48},
                        DARK_MUTED);
        }

        const char *title = track->title[0] ? track->title : "Nothing playing yet";
        canvas->text(canvas->context, title, (Rect){18, art.y + size + 9, width - 36, 25}, 17,
                     TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_TEXT);
        canvas->text(canvas->context, track->artist, (Rect){18, art.y + size + 34, width - 36, 20}, 12,
                     TEXT_CENTER | TEXT_VCENTER, DARK_MUTED);
    }

    float middle = width / 2;
    float bar_button_y = (MINI_BAR_HEIGHT - MINI_BAR_BUTTON_SIZE) / 2.0f;
    scene->hits[HIT_LYRICS] = (Hit){{width - 105, bar_button_y, 66, MINI_BAR_BUTTON_SIZE}, true};
    scene->hits[HIT_PANEL_CLOSE] =
        (Hit){{width - 32, bar_button_y, MINI_BAR_BUTTON_SIZE, MINI_BAR_BUTTON_SIZE}, true};
    scene->hits[HIT_PREVIOUS] =
        (Hit){{middle - 68, height - 44, 34, 34}, playback_can_command(track, "previous")};
    scene->hits[HIT_PLAY] = (Hit){{middle - 18, height - 45, 36, 36}, view->authenticated};
    scene->hits[HIT_NEXT] = (Hit){{middle + 34, height - 44, 34, 34}, playback_can_command(track, "next")};

    if (!controls_visible) {
        return;
    }

    canvas->box(canvas->context, (Rect){0, 0, width, MINI_BAR_HEIGHT}, 0, DARK_CHROME);
    canvas->text(canvas->context, NATIVE_APP_NAME, (Rect){12, 0, width - 124, MINI_BAR_HEIGHT}, 12,
                 TEXT_BOLD | TEXT_VCENTER, DARK_TEXT);
    draw_button(mini, canvas, HIT_LYRICS, ICON_LYRICS, scene->mini_lyrics ? "Artwork" : "Lyrics");
    draw_button(mini, canvas, HIT_PANEL_CLOSE, ICON_CLOSE, NULL);
    draw_button(mini, canvas, HIT_PREVIOUS, ICON_PREVIOUS, NULL);
    draw_button(mini, canvas, HIT_PLAY, track->playing ? ICON_PAUSE : ICON_PLAY, NULL);
    draw_button(mini, canvas, HIT_NEXT, ICON_NEXT, NULL);
}

static HitId mini_hit(const MiniPlayer *mini, float x, float y) {
    const Scene *scene = &mini->scene;

    for (unsigned i = 0; i < sizeof(buttons) / sizeof(*buttons); ++i) {
        HitId id = buttons[i];

        if (scene->hits[id].enabled && scene_contains(scene->hits[id].rect, x, y)) {
            return id;
        }
    }

    for (HitId id = HIT_LYRICS_FOLLOW; id <= HIT_LYRIC_LAST; ++id) {
        if (scene->hits[id].enabled && scene_contains(scene->hits[id].rect, x, y)) {
            return id;
        }
    }

    return HIT_NONE;
}

static bool activate(MiniPlayer *mini, HitId id) {
    Scene *scene = &mini->scene;

    if (id == HIT_NONE || !scene->hits[id].enabled) {
        return false;
    }

    if (id == HIT_PANEL_CLOSE) {
        return true;
    }

    if (id == HIT_LYRICS) {
        scene->mini_lyrics = !scene->mini_lyrics;
        lyrics_scene_reset(scene);
        app_mini_lyrics_visible(scene->mini_lyrics);
    } else {
        app_snapshot_into(mini->snapshot);
        scene_activate(scene, mini->snapshot, id);
    }

    return false;
}

bool mini_player_motion(MiniPlayer *mini, float x, float y) {
    bool inside = x >= 0 && y >= 0 && x < mini->width && y < mini->height;
    HitId hot = inside ? mini_hit(mini, x, y) : HIT_NONE;
    bool changed = inside != mini->pointer_inside || hot != mini->scene.hot;
    mini->pointer_inside = inside;
    mini->scene.hot = hot;

    return changed;
}

MiniFrameHit mini_player_frame_hit(const MiniPlayer *mini, float x, float y) {
    const float grip = 6;
    const float width = mini->width;
    const float height = mini->height;

    if (x < 0 || y < 0 || x >= width || y >= height) {
        return MINI_FRAME_NONE;
    }

    MiniFrameHit horizontal = x < grip            ? MINI_FRAME_LEFT
                              : x >= width - grip ? MINI_FRAME_RIGHT
                                                  : MINI_FRAME_NONE;
    MiniFrameHit vertical = y < grip             ? MINI_FRAME_TOP
                            : y >= height - grip ? MINI_FRAME_BOTTOM
                                                 : MINI_FRAME_NONE;

    if (horizontal || vertical) {
        return horizontal | vertical;
    }

    return y < MINI_BAR_HEIGHT && mini_hit(mini, x, y) == HIT_NONE ? MINI_FRAME_MOVE : MINI_FRAME_NONE;
}

void mini_player_blur(MiniPlayer *mini) {
    mini->scene.focus = HIT_NONE;
}

void mini_player_press(MiniPlayer *mini, float x, float y) {
    mini->scene.pressed = mini_hit(mini, x, y);
    mini->scene.focus = HIT_NONE;
}

bool mini_player_release(MiniPlayer *mini, float x, float y) {
    HitId pressed = mini->scene.pressed;
    mini->scene.pressed = HIT_NONE;

    return pressed == mini_hit(mini, x, y) && activate(mini, pressed);
}

bool mini_player_key(MiniPlayer *mini, SceneKey key, bool shift) {
    Scene *scene = &mini->scene;

    if (key == KEY_ESCAPE) {
        return true;
    }

    if (key == KEY_ENTER) {
        return activate(mini, scene->focus);
    }

    if (key == KEY_SPACE) {
        return activate(mini, scene->focus == HIT_NONE ? HIT_PLAY : scene->focus);
    }

    if (key == KEY_UP || key == KEY_DOWN) {
        mini_player_scroll(mini, key == KEY_UP ? -1 : 1);
    }

    if (key == KEY_TAB && scene->hits[HIT_PANEL_CLOSE].enabled) {
        const int count = sizeof(buttons) / sizeof(*buttons);
        int index = shift ? 0 : count - 1;

        for (int i = 0; i < count; ++i) {
            if (buttons[i] == scene->focus) {
                index = i;
                break;
            }
        }

        do {
            index = (index + count + (shift ? -1 : 1)) % count;
        } while (!scene->hits[buttons[index]].enabled);

        scene->focus = buttons[index];
    }

    return false;
}

void mini_player_scroll(MiniPlayer *mini, int direction) {
    Scene *scene = &mini->scene;

    if (scene->mini_lyrics && scene->panel_scroll.extent > scene->panel_scroll.viewport) {
        scene->lyrics_follow = false;
        scroll_to(&scene->panel_scroll, scene->panel_scroll.offset + direction * 65, 0, false);
    }
}
