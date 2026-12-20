#include "scene_draw_internal.h"
#include "dark_palette.h"
#include "scene_internal.h"
#include <stdio.h>
#include <string.h>

void scene_draw_header(Scene *scene, const View *view, Canvas *canvas) {
    if (view->authenticated && view->playback.has_device && view->playback.device[0] &&
        strcmp(view->playback.device_id, view->engine_device_id) != 0 &&
        (canvas->measure_bold || canvas->measure)) {
        float measured = canvas->measure_bold
                             ? canvas->measure_bold(canvas->context, view->playback.device, 12.0f)
                             : canvas->measure(canvas->context, view->playback.device, 12.0f) * 1.07f;
        scene_layout_playing_on(scene, view, measured);
    }

    for (unsigned i = 0; i < 2; ++i) {
        HitId id = i ? HIT_FORWARD : HIT_BACK;
        Rect rect = scene->hits[id].rect;
        canvas->box(canvas->context, rect, rect.h / 2, color_mix(DARK_CHROME, DARK_HOVER, scene->hover[id]));
        canvas_icon(canvas, i ? ICON_CHEVRON_RIGHT : ICON_CHEVRON_LEFT,
                    (Rect){rect.x + 6, rect.y + 6, 16, 16},
                    scene->hits[id].enabled ? DARK_TEXT : DARK_DISABLED);
    }

    Rect top_home = scene->hits[HIT_TOP_HOME].rect;

    if (top_home.w > 0) {
        canvas->box(canvas->context, top_home, top_home.h / 2,
                    color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_TOP_HOME]));
        canvas_icon(canvas, ICON_HOME,
                    (Rect){top_home.x + (top_home.w - 18) / 2, top_home.y + (top_home.h - 18) / 2, 18, 18},
                    scene->home ? DARK_TEXT : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_TOP_HOME]));
    }

    bool search_focused = scene->focus == HIT_SEARCH;
    Color search_fill = color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_SEARCH]);
    float radius = scene->search.h * 0.5f;

    if (search_focused) {
        Rect outline = scene->search;
        canvas->box(canvas->context, outline, radius, DARK_ACCENT);
        canvas->box(canvas->context, (Rect){outline.x + 1, outline.y + 1, outline.w - 2, outline.h - 2},
                    radius - 1, search_fill);
    } else {
        canvas->box(canvas->context, scene->search, radius, search_fill);
    }

    float icon_size = 17;
    canvas_icon(canvas, ICON_SEARCH,
                (Rect){scene->search.x + 13, scene->search.y + (scene->search.h - icon_size) / 2, icon_size,
                       icon_size},
                search_focused ? DARK_TEXT : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_SEARCH]));

    Rect input = {scene->search.x + 38, scene->search.y + 6, scene->search.w - (scene->query[0] ? 70 : 52),
                  scene->search.h - 12};
    scene_draw_input_text(scene, canvas, input, scene->query, "Search", HIT_SEARCH, search_focused);

    if (scene->query[0]) {
        Rect clear = scene->hits[HIT_SEARCH_CLEAR].rect;

        if (scene->hover[HIT_SEARCH_CLEAR] > .01f) {
            canvas->box(canvas->context, clear, clear.h / 2,
                        color_mix(search_fill, DARK_HOVER, scene->hover[HIT_SEARCH_CLEAR]));
        }

        canvas_icon(canvas, ICON_CLOSE,
                    (Rect){clear.x + (clear.w - 12) / 2, clear.y + (clear.h - 12) / 2, 12, 12},
                    color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_SEARCH_CLEAR]));
    }

    Rect badge = scene->hits[HIT_PLAYING_ON].rect;

    if (scene->hits[HIT_PLAYING_ON].enabled) {
        float hover = scene->hover[HIT_PLAYING_ON];
        canvas->box(canvas->context, badge, badge.h / 2,
                    color_mix(DARK_ACCENT_TINT_HOVER, DARK_ART_TINT, hover));
        canvas->box(canvas->context, (Rect){badge.x + 1, badge.y + 1, badge.w - 2, badge.h - 2},
                    badge.h / 2 - 1, color_mix(DARK_ACCENT_TINT, DARK_ACCENT_TINT_HOVER, hover));
        canvas_icon(canvas, ICON_SPEAKER, (Rect){badge.x + 11, badge.y + 7, 16, 16}, DARK_ACCENT);

        canvas->text(canvas->context, view->playback.device,
                     (Rect){badge.x + 33, badge.y, badge.w - 45, badge.h}, 12, TEXT_BOLD | TEXT_VCENTER,
                     DARK_ACCENT);
    }

    Rect friends = scene->hits[HIT_FRIENDS].rect;
    bool friends_active = scene->panel == PANEL_FRIENDS;

    if (friends_active || scene->hover[HIT_FRIENDS] > .01f) {
        canvas->box(canvas->context, friends, friends.w / 2,
                    friends_active ? DARK_TILE
                                   : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_FRIENDS]));
    }

    canvas_icon(canvas, ICON_FRIENDS, (Rect){friends.x + 7, friends.y + 7, 18, 18},
                friends_active ? DARK_ACCENT : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_FRIENDS]));

    if (scene->hits[HIT_CHAT].enabled) {
        Rect chat = scene->hits[HIT_CHAT].rect;
        bool chat_active = scene->panel == PANEL_MESSAGES;

        if (chat_active || scene->hover[HIT_CHAT] > .01f) {
            canvas->box(canvas->context, chat, chat.w / 2,
                        chat_active ? DARK_TILE : color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_CHAT]));
        }

        canvas_icon(canvas, ICON_CHAT, (Rect){chat.x + 7, chat.y + 7, 18, 18},
                    chat_active ? DARK_ACCENT : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_CHAT]));
    }

    Rect avatar = scene->hits[HIT_PROFILE].rect;
    canvas->box(canvas->context, avatar, avatar.w / 2,
                color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_PROFILE]));
    Rect inner = {avatar.x + 3, avatar.y + 3, avatar.w - 6, avatar.h - 6};
    if (!canvas_artwork(canvas, view->profile.artwork, inner, inner.w / 2)) {
        canvas_icon(canvas, ICON_USER, (Rect){inner.x + 6, inner.y + 6, inner.w - 12, inner.h - 12},
                    DARK_TEXT);
    }
}

static void draw_volume(Scene *scene, Canvas *canvas, float opacity) {
    Rect volume = scene->hits[HIT_VOLUME].rect;
    bool hot_volume = scene->hot == HIT_VOLUME || scene->dragging == HIT_VOLUME;
    float vol_fill = volume.w * scene->draft.volume / 100;
    Color fill = hot_volume ? DARK_ACCENT_HOVER : DARK_TEXT;

    canvas->box(canvas->context, (Rect){volume.x, volume.y + 6, volume.w, 4}, 2,
                color_fade(DARK_TRACK, opacity));
    canvas->box(canvas->context, (Rect){volume.x, volume.y + 6, vol_fill, 4}, 2, color_fade(fill, opacity));

    if (hot_volume && scene->hits[HIT_VOLUME].enabled) {
        float knob = 8;
        canvas->ellipse(canvas->context,
                        (Rect){volume.x + vol_fill - knob / 2, volume.y + 8 - knob / 2, knob, knob}, true, 1,
                        color_fade(DARK_TEXT, opacity));
    }
}

void scene_draw_player(Scene *scene, const View *view, Canvas *canvas) {
    float y = scene->player.y;
    const char *title = view->playback.title[0] ? view->playback.title : "Nothing playing";
    const char *artist = view->playback.title[0] ? view->playback.artist : "Choose a song";
    float title_x = 77.0f;

    if (view->playback.title[0] && canvas->measure) {
        float title_w = canvas->measure(canvas->context, title, 13);
        float artist_w = canvas->measure(canvas->context, artist, 12);
        float measured = title_w > artist_w ? title_w : artist_w;

        scene->player_title_w = title_w;
        scene->player_artist_w = artist_w;
        scene->player_text_w = measured;
        scene->player_text_measured = true;
        copy_utf8(scene->player_measured_title, sizeof(scene->player_measured_title), title);
        copy_utf8(scene->player_measured_artist, sizeof(scene->player_measured_artist), artist);
        scene_player_update_text_hits(scene, view, title_w, artist_w);
    }

    bool has_like = scene->hits[HIT_PLAYER_LIKE].enabled;
    float title_width = scene_player_text_limit(scene, has_like);

    canvas->box(canvas->context, scene->player, 0, DARK_CHROME);
    scene_draw_line(canvas, 0, y, scene->width, DARK_BORDER);
    canvas_cover(canvas, view->playback.artwork, (Rect){18, y + 14, 49, 49}, 6, ICON_SONG);

    bool song_hot = scene->hits[HIT_PLAYER_SONG].enabled && scene->hover[HIT_PLAYER_SONG] > .05f;
    bool artist_hot = scene->hits[HIT_PLAYER_ARTIST].enabled && scene->hover[HIT_PLAYER_ARTIST] > .05f;
    Color song_color = DARK_TEXT;
    Color artist_color = scene->hits[HIT_PLAYER_ARTIST].enabled
                             ? color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_PLAYER_ARTIST])
                             : DARK_MUTED;
    scene_draw_text(canvas, title, (Rect){title_x, y + 21, title_width, 20}, 13, false, song_color);

    if (song_hot && scene->hits[HIT_PLAYER_SONG].rect.w > 0.0f) {
        scene_draw_line(canvas, title_x, y + 38.0f, scene->hits[HIT_PLAYER_SONG].rect.w, song_color);
    }

    scene_draw_text(canvas, artist, (Rect){title_x, y + 39, title_width, 18}, 12, false, artist_color);

    if (artist_hot && scene->hits[HIT_PLAYER_ARTIST].rect.w > 0.0f) {
        scene_draw_line(canvas, title_x, y + 54.0f, scene->hits[HIT_PLAYER_ARTIST].rect.w, artist_color);
    }

    scene_draw_button(scene, canvas, HIT_PREVIOUS, NULL, ICON_PREVIOUS, false, DARK_CHROME, 18, true);

    if (view->playback_preparing) {
        Rect play_r = scene->hits[HIT_PLAY].rect;
        canvas->box(canvas->context, play_r, play_r.h * 0.5f, DARK_TEXT);
        canvas_spinner(canvas, (Rect){play_r.x + 7, play_r.y + 7, 18, 18}, scene->play_spin, DARK_BODY);
    } else {
        scene_draw_button(scene, canvas, HIT_PLAY, NULL, view->playback.playing ? ICON_PAUSE : ICON_PLAY,
                          true, DARK_CHROME, 18, false);
    }

    scene_draw_button(scene, canvas, HIT_NEXT, NULL, ICON_NEXT, false, DARK_CHROME, 18, true);
    scene_draw_button(scene, canvas, HIT_MUTE, NULL,
                      scene->draft.volume == 0 && scene->hits[HIT_MUTE].enabled ? ICON_MUTE : ICON_VOLUME,
                      false, DARK_CHROME, 17, true);
    scene_draw_button(scene, canvas, HIT_QUEUE, NULL, ICON_QUEUE, false, DARK_CHROME, 18, true);
    scene_draw_button(scene, canvas, HIT_DEVICES, NULL, ICON_SPEAKER, false, DARK_CHROME, 18, true);
    scene_draw_button(scene, canvas, HIT_LYRICS, NULL, ICON_LYRICS, false, DARK_CHROME, 18, true);

    scene_draw_button(scene, canvas, HIT_MINI_PLAYER, NULL, ICON_MINI_PLAYER, false, DARK_CHROME, 18, true);

    Rect shuffle = scene->hits[HIT_SHUFFLE].rect;
    Color shuffle_color =
        !scene->hits[HIT_SHUFFLE].enabled
            ? DARK_DISABLED
            : (view->playback.shuffle ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, scene->hover[HIT_SHUFFLE])
                                      : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_SHUFFLE]));
    canvas_icon(canvas, ICON_SHUFFLE, (Rect){shuffle.x + 5, shuffle.y + 5, 18, 18}, shuffle_color);

    if (view->playback.shuffle) {
        canvas->ellipse(canvas->context, (Rect){shuffle.x + 12, shuffle.y + 25, 4, 4}, true, 1, DARK_ACCENT);
    }

    Rect repeat = scene->hits[HIT_REPEAT].rect;
    bool repeat_on = view->playback.repeat != REPEAT_OFF;
    Color repeat_color =
        !scene->hits[HIT_REPEAT].enabled
            ? DARK_DISABLED
            : (repeat_on ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, scene->hover[HIT_REPEAT])
                         : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_REPEAT]));
    canvas_icon(canvas, ICON_REPEAT, (Rect){repeat.x + 5, repeat.y + 5, 18, 18}, repeat_color);

    if (repeat_on) {
        canvas->ellipse(canvas->context, (Rect){repeat.x + 12, repeat.y + 25, 4, 4}, true, 1, DARK_ACCENT);
    }

    if (view->playback.repeat == REPEAT_TRACK) {
        canvas->text(canvas->context, "1", (Rect){repeat.x + 9, repeat.y + 7, 10, 14}, 8,
                     TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_ACCENT);
    }

    Rect seek = scene->hits[HIT_SEEK].rect;
    unsigned fraction =
        scene->dragging == HIT_SEEK ? scene->draft.seek
        : view->playback.duration_ms
            ? (unsigned)((uint64_t)view->playback.position_ms * 1000 / view->playback.duration_ms)
            : 0;

    if (fraction > 1000) {
        fraction = 1000;
    }

    bool hot_seek = scene->hot == HIT_SEEK || scene->dragging == HIT_SEEK;
    float seek_fill = seek.w * fraction / 1000;
    canvas->box(canvas->context, (Rect){seek.x, seek.y + 5, seek.w, 4}, 2, DARK_TRACK);
    canvas->box(canvas->context, (Rect){seek.x, seek.y + 5, seek_fill, 4}, 2,
                hot_seek ? DARK_ACCENT_HOVER : DARK_TEXT);

    if (hot_seek && scene->hits[HIT_SEEK].enabled) {
        float knob = 8;
        canvas->ellipse(canvas->context,
                        (Rect){seek.x + seek_fill - knob / 2, seek.y + 7 - knob / 2, knob, knob}, true, 1,
                        DARK_TEXT);
    }

    char position[24];
    unsigned milliseconds = scene->dragging == HIT_SEEK
                                ? (unsigned)((uint64_t)view->playback.duration_ms * scene->draft.seek / 1000)
                                : view->playback.position_ms;
    snprintf(position, sizeof(position), "%u:%02u", milliseconds / 60000, milliseconds / 1000 % 60);
    canvas->text(canvas->context, position, (Rect){seek.x - 40, seek.y, 36, 14}, 11,
                 TEXT_CENTER | TEXT_VCENTER, DARK_MUTED);
    snprintf(position, sizeof(position), "%u:%02u", view->playback.duration_ms / 60000,
             view->playback.duration_ms / 1000 % 60);
    canvas->text(canvas->context, position, (Rect){seek.x + seek.w + 6, seek.y, 40, 14}, 11, TEXT_VCENTER,
                 DARK_MUTED);

    draw_volume(scene, canvas, 1.0f);
}

void scene_draw_lyrics_controls(Scene *scene, const View *view, Canvas *canvas) {
    Rect pill = scene->lyrics_controls;
    float radius = pill.h * 0.5f;

    canvas->box(canvas->context, (Rect){pill.x - 1, pill.y - 1, pill.w + 2, pill.h + 2}, radius + 1,
                DARK_GLASS_EDGE);
    canvas->box(canvas->context, pill, radius, DARK_GLASS);

    scene_draw_button(scene, canvas, HIT_PREVIOUS, NULL, ICON_PREVIOUS, false, DARK_CHROME, 18, true);

    if (view->playback_preparing) {
        Rect play_r = scene->hits[HIT_PLAY].rect;
        canvas->box(canvas->context, play_r, play_r.h * 0.5f, DARK_TEXT);
        canvas_spinner(canvas, (Rect){play_r.x + 7, play_r.y + 7, 18, 18}, scene->play_spin, DARK_BODY);
    } else {
        scene_draw_button(scene, canvas, HIT_PLAY, NULL, view->playback.playing ? ICON_PAUSE : ICON_PLAY,
                          true, DARK_CHROME, 18, false);
    }

    scene_draw_button(scene, canvas, HIT_NEXT, NULL, ICON_NEXT, false, DARK_CHROME, 18, true);
    scene_draw_button(scene, canvas, HIT_MUTE, NULL,
                      scene->draft.volume == 0 && scene->hits[HIT_MUTE].enabled ? ICON_MUTE : ICON_VOLUME,
                      false, DARK_CHROME, 17, true);

    float open = scene->lyrics_volume_open;

    if (open > 0.02f) {
        float opacity = open * open * (3.0f - 2.0f * open);
        Rect inner = {pill.x, pill.y, pill.w - pill.h * 0.25f, pill.h};

        canvas->clip(canvas->context, inner, 0);
        draw_volume(scene, canvas, opacity);
        canvas->unclip(canvas->context);
    }
}
