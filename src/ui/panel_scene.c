#include "panel_scene_internal.h"
#include "panel_scene.h"
#include "dark_palette.h"
#include "jam_ui.h"
#include "panel_jam.h"
#include "lyrics_scene.h"
#include "panel_chat.h"
#include <stdio.h>
#include <string.h>

void panel_scene_toggle(Scene *scene, SidePanel panel) {
    scene->panel = scene->panel == panel ? PANEL_NONE : panel;
    scene->panel_recent = false;
    scene->panel_first = 0;
    scene->panel_scroll = (Scroll){0};
    scene->lyrics_fullscreen = false;
    scene->player_bar_reveal = 1.0f;
    scene->player_bar_hide_at = 0;
    scene->player_bar_hover = false;
    lyrics_scene_reset(scene);
    app_lyrics_visible(scene->panel == PANEL_LYRICS);
    app_queue_visible(scene->panel == PANEL_QUEUE);
    app_devices_visible(scene->panel == PANEL_DEVICES);
    app_friends_visible(scene->panel == PANEL_FRIENDS);
    app_chat_visible(scene->panel == PANEL_MESSAGES);
    scene->device_first = 0;

    if (scene->panel == PANEL_QUEUE) {
        app_action(ACTION_QUEUE_PANEL);
    }
}

void panel_scene_layout(Scene *scene, const View *view) {
    if (scene->panel == PANEL_NONE) {
        return;
    }

    Rect rect = scene->side_panel;
    scene->hits[HIT_PANEL_CLOSE] = (Hit){{rect.x + rect.w - 36, rect.y + 11, 25, 26}, true};

    if (scene->panel == PANEL_LYRICS) {
        lyrics_scene_layout(scene, view);
        return;
    }

    if (scene->panel == PANEL_MESSAGES) {
        if (!friends_available() || !view->friends.connected) {
            panel_scene_toggle(scene, PANEL_MESSAGES);
            return;
        }

        panel_chat_layout(scene, view, rect);
        return;
    }

    if (scene->panel == PANEL_QUEUE) {
        scene->hits[HIT_PANEL_QUEUE_TAB] = (Hit){{rect.x + 14, rect.y + 11, 58, 26}, true};
        scene->hits[HIT_PANEL_RECENT_TAB] = (Hit){{rect.x + 79, rect.y + 11, 58, 26}, true};
        scene->hits[HIT_PANEL_QUEUE] = (Hit){{rect.x + rect.w - 71, rect.y + 11, 25, 26}, true};

        scene->queue_jam_h = 0;

        // A Jam's controls sit above the queue, as in Spotify's queue panel.
        if (!scene->panel_recent && panel_jam_layout(scene, view, rect) < 0) {
            return;
        }

        if (scene->panel_recent) {
            for (unsigned i = 0;
                 i < view->recent_count && i <= HIT_PANEL_RECENT_LAST - HIT_PANEL_RECENT_FIRST; ++i) {
                Rect row = {rect.x + 12, rect.y + 86 + i * QUEUE_ROW_HEIGHT, rect.w - 24, QUEUE_ROW_HEIGHT};
                scene->hits[HIT_PANEL_RECENT_FIRST + i] = (Hit){row, row.y + row.h <= rect.y + rect.h};
            }

            return;
        }

        float list_h = rect.h - scene_queue_top(scene) - QUEUE_LIST_BOTTOM;

        if (list_h < 0) {
            list_h = 0;
        }

        unsigned slots = scene_queue_slots(view);
        scroll_layout(&scene->panel_scroll, slots * QUEUE_ROW_HEIGHT, list_h);
        scene->panel_first = (unsigned)(scene->panel_scroll.offset / QUEUE_ROW_HEIGHT);

        if (scene->panel_first >= slots) {
            scene->panel_first = 0;
        }

        unsigned first_item = scene_queue_item(view, scene->panel_first);
        app_queue_viewport(first_item == QUEUE_HEADING ? scene_queue_split(view) : first_item);

        Rect thumb = scroll_thumb(&scene->panel_scroll,
                                  (Rect){rect.x + rect.w - 5, rect.y + scene_queue_top(scene), 4, list_h});

        float top = rect.y + scene_queue_top(scene);
        float sub = scene->panel_scroll.offset - scene->panel_first * QUEUE_ROW_HEIGHT;

        for (unsigned i = 0; i < QUEUE_VISIBLE_SLOTS && scene->panel_first + i < slots; ++i) {
            unsigned index = scene_queue_item(view, scene->panel_first + i);
            const CatalogItem *item = index == QUEUE_HEADING ? NULL : queue_row(&view->queue, index);

            if (!item) {
                continue;
            }

            float y = top + i * QUEUE_ROW_HEIGHT - sub;
            float first = y > top ? y : top;
            float end = y + QUEUE_ROW_HEIGHT < top + list_h ? y + QUEUE_ROW_HEIGHT : top + list_h;

            if (item->kind != ITEM_TRACK || !spotify_id_valid(item->id) || end <= first) {
                continue;
            }

            scene->hits[HIT_QUEUE_ROW_FIRST + i] = (Hit){{rect.x + 8, first, rect.w - 16, end - first}, true};
            scene->hits[HIT_QUEUE_LIKE_FIRST + i] =
                (Hit){{rect.x + rect.w - 76, y + 8, 25, 26}, y + 8 >= first && y + 34 <= end};
        }
        scene->hits[HIT_SCROLL_PANEL] = (Hit){thumb, thumb.h > 0};
        scene->hits[HIT_QUEUE_CLEAR] =
            (Hit){{rect.x + rect.w - 98, rect.y + scene->queue_jam_h + 172, 86, 26},
                  view->queue.queued + view->queue.added > 0};
        return;
    }

    if (scene->panel == PANEL_FRIENDS) {
        panel_friends_layout(scene, view, rect);
        return;
    }

    scene->panel_scroll = (Scroll){0};

    if (scene->panel == PANEL_DEVICES) {
        panel_devices_layout(scene, view, rect);
    }
}

void panel_scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    if (scene->panel == PANEL_NONE) {
        return;
    }

    if (scene->panel == PANEL_LYRICS) {
        lyrics_scene_draw(scene, view, canvas, true);
        return;
    }

    if (scene->panel == PANEL_MESSAGES) {
        panel_chat_draw(scene, view, canvas, scene->side_panel);
        return;
    }

    static const char *titles[] = {"", "Connect to a device", "Queue", "Listening activity"};
    Rect rect = scene->side_panel;

    canvas->box(canvas->context, rect, 0, DARK_CHROME);
    canvas->box(canvas->context, (Rect){rect.x, rect.y, 1, rect.h}, 0, DARK_BORDER);
    canvas->clip(canvas->context, rect, 0);
    Rect title = {rect.x + 12, rect.y + 10, rect.w - 58, 24};

    if (scene->panel == PANEL_QUEUE) {
        for (unsigned i = 0; i < 2; ++i) {
            HitId id = i ? HIT_PANEL_RECENT_TAB : HIT_PANEL_QUEUE_TAB;
            Rect tab = scene->hits[id].rect;
            bool selected = scene->panel_recent == (i != 0);
            canvas->box(canvas->context, tab, tab.h / 2,
                        selected ? DARK_TEXT : color_mix(DARK_TILE, DARK_HOVER, scene->hover[id]));
            canvas->text(canvas->context, i ? "Recent" : "Queue", tab, 12, TEXT_CENTER | TEXT_VCENTER,
                         selected ? DARK_BODY : DARK_TEXT);
        }

        Rect full = scene->hits[HIT_PANEL_QUEUE].rect;
        canvas_icon(canvas, ICON_QUEUE, (Rect){full.x + 4, full.y + 4, 17, 17},
                    color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_PANEL_QUEUE]));
    } else {
        panel_label(canvas, titles[scene->panel], title, 15, true, DARK_TEXT);
    }

    Rect close = scene->hits[HIT_PANEL_CLOSE].rect;

    if (scene->hover[HIT_PANEL_CLOSE] > .01f) {
        canvas->box(canvas->context, close, close.h / 2,
                    color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_PANEL_CLOSE]));
    }

    canvas_icon(canvas, ICON_CLOSE, (Rect){close.x + 6, close.y + 6, 13, 13},
                color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_PANEL_CLOSE]));

    if (scene->panel == PANEL_DEVICES) {
        panel_devices_draw(scene, view, canvas, rect);
    }

    if (scene->panel == PANEL_QUEUE && scene->panel_recent) {
        panel_label(canvas, "Recently played", (Rect){rect.x + 11, rect.y + 54, rect.w - 22, 22}, 13, true,
                    DARK_TEXT);

        if (!view->recent_count) {
            panel_label(canvas, "Play a song to see it here.",
                        (Rect){rect.x + 11, rect.y + 87, rect.w - 22, 48}, 12, false, DARK_MUTED);
        }

        for (unsigned i = 0; i < view->recent_count && i <= HIT_PANEL_RECENT_LAST - HIT_PANEL_RECENT_FIRST;
             ++i) {
            HitId id = (HitId)(HIT_PANEL_RECENT_FIRST + i);

            if (!scene->hits[id].enabled) {
                continue;
            }

            Rect row = scene->hits[id].rect;
            const CatalogItem *item = &view->recent[i];
            canvas->box(canvas->context, row, 6, color_mix(DARK_CHROME, DARK_HOVER, scene->hover[id]));
            canvas_cover(canvas, item->artwork, (Rect){row.x + 7, row.y + 5, 32, 32}, 4, ICON_SONG);
            panel_label(canvas, item->title, (Rect){row.x + 45, row.y + 5, row.w - 55, 19}, 13, false,
                        DARK_TEXT);
            panel_label(canvas, item->detail, (Rect){row.x + 45, row.y + 23, row.w - 55, 17}, 11, false,
                        DARK_MUTED);
        }
    }

    if (scene->panel == PANEL_QUEUE && !scene->panel_recent) {
        const char *source = NULL;
        const char *uri = view->playback.context_uri;

        if (!strncmp(uri, "spotify:playlist:", 17)) {
            const BrowsePage *playlists = &view->library[2];

            for (unsigned i = 0; i < playlists->count; ++i) {
                if (!strcmp(uri + 17, playlists->items[i].id)) {
                    source = playlists->items[i].title;
                    break;
                }
            }
        }

        if (!strncmp(uri, "spotify:album:", 14)) {
            source = view->playback.album;
        }

        if (jam_ui_visible(view)) {
            panel_jam_draw(scene, view, canvas, rect);

            if (scene->jam_people_open) {
                canvas->unclip(canvas->context);
                return;
            }
        } else if (source && source[0]) {
            panel_label(canvas, "Playing from", (Rect){rect.x + 11, rect.y + 55, 74, 20}, 12, false,
                        DARK_MUTED);
            panel_label(canvas, source, (Rect){rect.x + 86, rect.y + 55, rect.w - 98, 20}, 12, true,
                        DARK_TEXT);
        }

        panel_label(canvas, "Now playing",
                    (Rect){rect.x + 11, rect.y + scene->queue_jam_h + 90, rect.w - 24, 20}, 12, true,
                    DARK_TEXT);

        if (view->playback.title[0]) {
            Rect now_art = {rect.x + 19, rect.y + scene->queue_jam_h + 119, 32, 32};
            canvas_cover(canvas, view->playback.artwork, now_art, 4, ICON_SONG);
            panel_label(canvas, view->playback.title,
                        (Rect){rect.x + 57, rect.y + scene->queue_jam_h + 118, rect.w - 108, 19}, 13, false,
                        DARK_ACCENT);
            panel_label(canvas, view->playback.artist,
                        (Rect){rect.x + 57, rect.y + scene->queue_jam_h + 136, rect.w - 108, 16}, 11, false,
                        DARK_MUTED);

            if (view->playback.duration_ms > 0) {
                char now_dur[24];
                snprintf(now_dur, sizeof(now_dur), "%u:%02u", view->playback.duration_ms / 60000,
                         view->playback.duration_ms / 1000 % 60);
                panel_label(canvas, now_dur,
                            (Rect){rect.x + rect.w - 48, rect.y + scene->queue_jam_h + 128, 34, 17}, 12,
                            false, DARK_MUTED);
            }
        } else {
            panel_label(canvas, "Nothing playing",
                        (Rect){rect.x + 19, rect.y + scene->queue_jam_h + 119, rect.w - 24, 20}, 12, false,
                        DARK_MUTED);
        }

        panel_label(canvas, view->queue.queued + view->queue.added ? "Next in queue" : "Next up",
                    (Rect){rect.x + 11, rect.y + scene->queue_jam_h + 175, rect.w - 120, 20}, 12, true,
                    DARK_TEXT);

        Rect clear = scene->hits[HIT_QUEUE_CLEAR].rect;

        if (scene->hits[HIT_QUEUE_CLEAR].enabled) {
            canvas->box(canvas->context, clear, clear.h / 2,
                        color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_QUEUE_CLEAR]));
            canvas->text(canvas->context, "Clear queue", clear, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                         color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_QUEUE_CLEAR]));
        }

        float list_h = rect.h - scene_queue_top(scene) - QUEUE_LIST_BOTTOM;
        float top = rect.y + scene_queue_top(scene);
        canvas->clip(canvas->context, (Rect){rect.x + 8, top, rect.w - 16, list_h}, 0);

        unsigned slots = scene_queue_slots(view);

        for (unsigned i = 0; i < QUEUE_VISIBLE_SLOTS && scene->panel_first + i < slots; ++i) {
            unsigned index = scene_queue_item(view, scene->panel_first + i);
            HitId id = (HitId)(HIT_QUEUE_ROW_FIRST + i);
            Rect cover = scene_song_art(scene, id);

            if (cover.y + 34 <= top || cover.y >= top + list_h) {
                continue;
            }

            // The playing context starts here, after the songs that were queued.
            if (index == QUEUE_HEADING) {
                panel_label(canvas, "Next up", (Rect){rect.x + 11, cover.y + 12, rect.w - 24, 20}, 12, true,
                            DARK_TEXT);
                continue;
            }

            const CatalogItem *item = queue_row(&view->queue, index);

            if (!item) {
                continue;
            }

            canvas_cover(canvas, item->artwork, cover, 4, ICON_SONG);
            canvas_song_play(canvas, cover, 4, scene->hover[id], item_can_play(item));

            if (index < view->queue.queued) {
                canvas->box(canvas->context, (Rect){rect.x + 10, cover.y + 4, 3, cover.h - 8}, 1.5f,
                            DARK_ACCENT);
            }
            float text_w = rect.w - 137;
            HitId like = (HitId)(HIT_QUEUE_LIKE_FIRST + i);
            bool heart =
                scene->hot == (HitId)(HIT_QUEUE_ROW_FIRST + i) || scene->hot == like || scene->focus == like;
            unsigned shown = index - view->queue.first;
            const JamMember *queued_by = jam_ui_queued_by(scene, shown);

            if (heart) {
                scene_draw_song_heart(scene, canvas, like, (SongHeart){item->liked, item->like_unknown}, 18);
            }

            if (queued_by) {
                // Keep the member visible alongside the heart on hover.
                text_w -= 26;
                Rect face = {rect.x + rect.w - 101, cover.y + 5, 22, 22};
                jam_ui_avatar(canvas, queued_by, face);
            }

            panel_label(canvas, item->title, (Rect){rect.x + 57, cover.y - 1, text_w, 19}, 13, false,
                        DARK_TEXT);

            float sub_x = rect.x + 57;
            float sub_w = text_w;

            if (item->explicit_content) {
                canvas->box(canvas->context, (Rect){sub_x, cover.y + 18, 10, 10}, 2, DARK_MUTED);
                canvas->text(canvas->context, "E", (Rect){sub_x, cover.y + 18, 10, 10}, 8,
                             TEXT_CENTER | TEXT_VCENTER | TEXT_BOLD, DARK_BODY);
                sub_x += 14;
                sub_w -= 14;
            }

            panel_label(canvas, item->detail, (Rect){sub_x, cover.y + 17, sub_w, 17}, 12, false, DARK_MUTED);

            if (item->duration_known) {
                char dur[24];
                snprintf(dur, sizeof(dur), "%u:%02u", item->duration_ms / 60000,
                         item->duration_ms / 1000 % 60);
                panel_label(canvas, dur, (Rect){rect.x + rect.w - 48, cover.y + 9, 34, 17}, 12, false,
                            DARK_MUTED);
            }
        }

        canvas->unclip(canvas->context);

        if (!view->queue.total) {
            panel_label(canvas, "Your queue is empty.", (Rect){rect.x + 12, top + 6, rect.w - 24, 54}, 12,
                        false, DARK_MUTED);
        }
    }

    if (scene->panel == PANEL_FRIENDS) {
        panel_friends_draw(scene, view, canvas, rect);
    }

    canvas->unclip(canvas->context);
}
