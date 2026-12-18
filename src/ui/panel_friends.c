#include "panel_scene_internal.h"
#include "panel_scene.h"
#include "dark_palette.h"
#include "lyrics_scene.h"
#include "skeleton.h"

#include <stdio.h>
#include <string.h>
#include <time.h>


void panel_friends_layout(Scene *scene, const View *view, Rect rect) {
        const Friends *friends = &view->friends;

        if (friends->connected) {
            scene->hits[HIT_FRIENDS_REFRESH] =
                (Hit){{rect.x + rect.w - 71, rect.y + 11, 25, 26}, friends->state != FRIENDS_LOADING};
        }

        if (friends->state == FRIENDS_LOADING && !friends->connected) {
            scene->panel_scroll = (Scroll){0};
            Rect card = {rect.x + 12, rect.y + 52, rect.w - 24, 142};
            scene->hits[HIT_FRIENDS_CONNECT] =
                (Hit){{card.x + 16, card.y + card.h - 48, card.w - 32, 32}, true};
            return;
        }

        if (friends->state == FRIENDS_NEEDS_LOGIN ||
            (friends->state == FRIENDS_ERROR && !friends->connected)) {
            scene->panel_scroll = (Scroll){0};
            Rect card = {rect.x + 12, rect.y + 52, rect.w - 24, 196};
            scene->hits[HIT_FRIENDS_CONNECT] =
                (Hit){{card.x + 16, card.y + card.h - 52, card.w - 32, 36}, friends_available()};
            return;
        }

        if (friends->state == FRIENDS_ERROR && friends->connected) {
            scene->panel_scroll = (Scroll){0};
            Rect card = {rect.x + 12, rect.y + 52, rect.w - 24, 168};
            scene->hits[HIT_FRIENDS_CONNECT] =
                (Hit){{card.x + 16, card.y + card.h - 52, card.w - 32, 36}, true};
            return;
        }

        if (friends->state == FRIENDS_READY && friends->count > 0) {
            float list_h = rect.h - FRIENDS_LIST_TOP - 8.0f;

            if (list_h < 0) {
                list_h = 0;
            }

            scroll_layout(&scene->panel_scroll, friends->count * FRIEND_ROW_HEIGHT, list_h);
            scene->panel_first = (unsigned)(scene->panel_scroll.offset / FRIEND_ROW_HEIGHT);

            if (scene->panel_first >= friends->count) {
                scene->panel_first = 0;
            }

            if (scene->friend_measure_rev != friends->revision ||
                scene->friend_measure_first != scene->panel_first) {
                memset(scene->friend_user_w, 0, sizeof(scene->friend_user_w));
                memset(scene->friend_track_w, 0, sizeof(scene->friend_track_w));
                memset(scene->friend_artist_w, 0, sizeof(scene->friend_artist_w));
                memset(scene->friend_context_w, 0, sizeof(scene->friend_context_w));
                scene->friend_measure_rev = friends->revision;
                scene->friend_measure_first = scene->panel_first;
            }

            Rect thumb = scroll_thumb(&scene->panel_scroll,
                                      (Rect){rect.x + rect.w - 5, rect.y + FRIENDS_LIST_TOP, 4, list_h});
            float top = rect.y + FRIENDS_LIST_TOP;
            float sub = scene->panel_scroll.offset - scene->panel_first * FRIEND_ROW_HEIGHT;

            for (unsigned i = 0; i < FRIENDS_VISIBLE_SLOTS && scene->panel_first + i < friends->count; ++i) {
                const FriendActivity *item = &friends->items[scene->panel_first + i];
                float y = top + i * FRIEND_ROW_HEIGHT - sub;
                float first = y > top ? y : top;
                float end = y + FRIEND_ROW_HEIGHT < top + list_h ? y + FRIEND_ROW_HEIGHT : top + list_h;

                if (end <= first) {
                    continue;
                }

                Rect row = {rect.x + 8, y + 2, rect.w - 16, FRIEND_ROW_HEIGHT - 4};
                Rect avatar = {row.x + 6, row.y + 12, 38, 38};
                float av_top = avatar.y > top ? avatar.y : top;
                float av_end = avatar.y + avatar.h < top + list_h ? avatar.y + avatar.h : top + list_h;

                if (av_end > av_top) {
                    scene->hits[HIT_FRIEND_PLAY_FIRST + i] =
                        (Hit){{avatar.x, av_top, avatar.w, av_end - av_top},
                              spotify_id_valid(item->track_id)};
                }

                float text_x = row.x + 52;
                float name_max_w = row.w - 58 - 44.0f;
                float full_w = row.w - 58 - (item->is_playing ? 26.0f : 6.0f);

                if (name_max_w < 40.0f) {
                    name_max_w = 40.0f;
                }

                if (full_w < 40.0f) {
                    full_w = 40.0f;
                }

                float user_w = scene->friend_user_w[i] > 0
                                   ? scene->friend_user_w[i]
                                   : (float)strlen(item->user_name) * 6.8f;

                if (user_w > name_max_w) {
                    user_w = name_max_w;
                }

                float line1_y = row.y + 6;
                float line1_h = 17.0f;

                if (line1_y + line1_h > top && line1_y < top + list_h && item->user_uri[0]) {
                    char uid[128];
                    scene->hits[HIT_FRIEND_USER_FIRST + i] =
                        (Hit){{text_x, line1_y, user_w, line1_h},
                              friends_profile_id(item, uid, sizeof(uid))};
                }

                float line2_y = row.y + 24;
                float line2_h = 17.0f;
                float sep_w = 10.0f;
                float track_w = scene->friend_track_w[i] > 0
                                    ? scene->friend_track_w[i]
                                    : (float)strlen(item->track_name) * 5.8f;
                float artist_w = scene->friend_artist_w[i] > 0
                                     ? scene->friend_artist_w[i]
                                     : (float)strlen(item->artist_name) * 5.8f;

                if (track_w + (item->artist_name[0] ? sep_w + artist_w : 0) > full_w) {
                    float cap = (full_w - sep_w) * 0.62f;

                    if (track_w > cap) {
                        track_w = cap;
                    }

                    artist_w = full_w - track_w - sep_w;

                    if (artist_w < 0) {
                        artist_w = 0;
                    }
                }

                if (line2_y + line2_h > top && line2_y < top + list_h) {
                    if (track_w > 4.0f &&
                        (spotify_id_valid(item->album_id) || spotify_id_valid(item->track_id))) {
                        scene->hits[HIT_FRIEND_TRACK_FIRST + i] =
                            (Hit){{text_x, line2_y, track_w, line2_h}, true};
                    }

                    if (item->artist_name[0] && artist_w > 4.0f && spotify_id_valid(item->artist_id)) {
                        scene->hits[HIT_FRIEND_ARTIST_FIRST + i] =
                            (Hit){{text_x + track_w + sep_w, line2_y, artist_w, line2_h}, true};
                    }
                }

                float line3_y = row.y + 42;
                float line3_h = 17.0f;
                const char *context = item->context_name[0] ? item->context_name : item->album_name;
                float ctx_w = scene->friend_context_w[i] > 0
                                  ? scene->friend_context_w[i]
                                  : (float)strlen(context) * 5.8f;

                if (ctx_w > full_w - 16.0f) {
                    ctx_w = full_w - 16.0f;
                }

                if (line3_y + line3_h > top && line3_y < top + list_h && context[0] && ctx_w > 4.0f &&
                    spotify_id_valid(item->context_id)) {
                    scene->hits[HIT_FRIEND_CONTEXT_FIRST + i] =
                        (Hit){{text_x, line3_y, ctx_w + 16.0f, line3_h}, true};
                }
            }

            scene->hits[HIT_SCROLL_PANEL] = (Hit){thumb, thumb.h > 0};
            return;
        }

        scene->panel_scroll = (Scroll){0};
        return;
}

void panel_friends_draw(Scene *scene, const View *view, Canvas *canvas, Rect rect) {
        const Friends *friends = &view->friends;

        if (friends->connected && scene->hits[HIT_FRIENDS_REFRESH].enabled) {
            Rect refresh = scene->hits[HIT_FRIENDS_REFRESH].rect;

            if (scene->hover[HIT_FRIENDS_REFRESH] > .01f) {
                canvas->box(canvas->context, refresh, refresh.h / 2,
                            color_mix(DARK_CHROME, DARK_HOVER, scene->hover[HIT_FRIENDS_REFRESH]));
            }

            canvas_icon(canvas, ICON_REFRESH, (Rect){refresh.x + 5, refresh.y + 5, 15, 15},
                        color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_FRIENDS_REFRESH]));
        }

        if ((friends->state == FRIENDS_LOADING || friends->state == FRIENDS_IDLE) && friends->connected &&
            friends->count == 0) {
            float list_h = rect.h - FRIENDS_LIST_TOP - 8.0f;
            float top = rect.y + FRIENDS_LIST_TOP;
            unsigned rows = list_h > 0 ? (unsigned)(list_h / FRIEND_ROW_HEIGHT) : 0;

            if (rows > 7) {
                rows = 7;
            }

            canvas->clip(canvas->context, (Rect){rect.x + 4, top, rect.w - 8, list_h > 0 ? list_h : 0}, 0);

            for (unsigned i = 0; i < rows; ++i) {
                Rect row = {rect.x + 8, top + i * FRIEND_ROW_HEIGHT + 2, rect.w - 16, FRIEND_ROW_HEIGHT - 4};
                Rect avatar = {row.x + 6, row.y + 12, 38, 38};
                float text_x = row.x + 52;
                float full_w = row.w - 64;
                float name_w = full_w * (i % 2 ? 0.38f : 0.48f);
                float track_w = full_w * (i % 3 == 0 ? 0.74f : i % 3 == 1 ? 0.62f : 0.80f);
                float ctx_w = full_w * (i % 2 ? 0.52f : 0.42f);

                skeleton_block(canvas, avatar, 19);
                skeleton_block(canvas, (Rect){text_x, row.y + 9, name_w, 11}, 4);
                skeleton_block(canvas, (Rect){row.x + row.w - 34, row.y + 9, 26, 9}, 4);
                skeleton_block(canvas, (Rect){text_x, row.y + 27, track_w, 9}, 4);
                skeleton_block(canvas, (Rect){text_x, row.y + 45, ctx_w, 9}, 4);
            }

            canvas->unclip(canvas->context);
        } else if (friends->state == FRIENDS_LOADING && !friends->connected) {
            Rect card = {rect.x + 12, rect.y + 52, rect.w - 24, 142};
            canvas->box(canvas->context, card, 8, DARK_TILE);
            panel_label(canvas, "Waiting for Spotify sign-in…",
                  (Rect){card.x + 16, card.y + 16, card.w - 32, 20}, 14, true, DARK_TEXT);
            panel_label(canvas, "Complete the sign-in in your browser to continue.",
                  (Rect){card.x + 16, card.y + 42, card.w - 32, 38}, 12, false, DARK_MUTED);

            Rect button = scene->hits[HIT_FRIENDS_CONNECT].rect;
            canvas->box(canvas->context, button, button.h / 2,
                        color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, scene->hover[HIT_FRIENDS_CONNECT]));
            canvas->text(canvas->context, "Cancel", button, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                         DARK_TEXT);
        } else if (friends->state == FRIENDS_NEEDS_LOGIN) {
            Rect card = {rect.x + 12, rect.y + 52, rect.w - 24, 196};
            canvas->box(canvas->context, card, 8, DARK_TILE);

            panel_label(canvas, "See what your friends are playing",
                  (Rect){card.x + 16, card.y + 16, card.w - 32, 40}, 15, true, DARK_TEXT);
            panel_label(canvas,
                  "Listening activity needs an extra Spotify sign-in with additional permissions to show "
                  "your friends' live playback.",
                  (Rect){card.x + 16, card.y + 62, card.w - 32, 68}, 12, false, DARK_MUTED);

            Rect button = scene->hits[HIT_FRIENDS_CONNECT].rect;
            canvas->box(canvas->context, button, button.h / 2,
                        color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, scene->hover[HIT_FRIENDS_CONNECT]));
            canvas->text(canvas->context, "Continue with Spotify", button, 13,
                         TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_BODY);
        } else if (friends->state == FRIENDS_ERROR) {
            Rect card = {rect.x + 12, rect.y + 52, rect.w - 24, friends->connected ? 168.0f : 196.0f};
            canvas->box(canvas->context, card, 8, DARK_TILE);
            panel_label(canvas, "Listening activity unavailable",
                  (Rect){card.x + 16, card.y + 16, card.w - 32, 22}, 15, true, DARK_TEXT);
            panel_label(canvas,
                  friends->error[0] ? friends->error : "Could not load listening activity right now.",
                  (Rect){card.x + 16, card.y + 44, card.w - 32, 60}, 12, false, DARK_MUTED);

            if (scene->hits[HIT_FRIENDS_CONNECT].enabled) {
                Rect button = scene->hits[HIT_FRIENDS_CONNECT].rect;
                canvas->box(canvas->context, button, button.h / 2,
                            color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, scene->hover[HIT_FRIENDS_CONNECT]));
                canvas->text(canvas->context, friends->connected ? "Try again" : "Continue with Spotify",
                             button, 13, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, DARK_TEXT);
            }
        } else if (friends->state == FRIENDS_READY) {
            if (!friends->count) {
                panel_label(canvas, "No recent friend activity", (Rect){rect.x + 16, rect.y + 68, rect.w - 32, 28},
                      15, true, DARK_TEXT);
                panel_label(canvas,
                      "Friends who share their listening activity on Spotify will appear here.",
                      (Rect){rect.x + 16, rect.y + 100, rect.w - 32, 54}, 12, false, DARK_MUTED);
            } else {
                float list_h = rect.h - FRIENDS_LIST_TOP - 8.0f;
                float top = rect.y + FRIENDS_LIST_TOP;
                float sub = scene->panel_scroll.offset - scene->panel_first * FRIEND_ROW_HEIGHT;
                uint64_t now_ms = (uint64_t)time(NULL) * 1000ULL;

                canvas->clip(canvas->context, (Rect){rect.x + 4, top, rect.w - 8, list_h > 0 ? list_h : 0},
                             0);

                for (unsigned i = 0; i < FRIENDS_VISIBLE_SLOTS && scene->panel_first + i < friends->count;
                     ++i) {
                    const FriendActivity *item = &friends->items[scene->panel_first + i];
                    HitId play_id = (HitId)(HIT_FRIEND_PLAY_FIRST + i);
                    HitId user_id = (HitId)(HIT_FRIEND_USER_FIRST + i);
                    HitId track_id = (HitId)(HIT_FRIEND_TRACK_FIRST + i);
                    HitId artist_id = (HitId)(HIT_FRIEND_ARTIST_FIRST + i);
                    HitId ctx_id = (HitId)(HIT_FRIEND_CONTEXT_FIRST + i);
                    float y = top + i * FRIEND_ROW_HEIGHT - sub;

                    if (y + FRIEND_ROW_HEIGHT <= top || y >= top + list_h) {
                        continue;
                    }

                    Rect row = {rect.x + 8, y + 2, rect.w - 16, FRIEND_ROW_HEIGHT - 4};
                    Rect avatar = {row.x + 6, row.y + 12, 38, 38};
                    const char *image = item->user_image[0] ? item->user_image : item->track_image;
                    canvas_cover(canvas, image, avatar, 19, ICON_USER);

                    if (scene->hover[play_id] > .01f && scene->hits[play_id].enabled) {
                        canvas_song_play(canvas, avatar, 19, scene->hover[play_id], true);
                    }

                    if (item->is_playing) {
                        Rect ring = {avatar.x + avatar.w - 10, avatar.y - 1, 11, 11};
                        Rect dot = {avatar.x + avatar.w - 8, avatar.y + 1, 7, 7};
                        canvas->box(canvas->context, ring, 5.5f, DARK_CHROME);
                        canvas->box(canvas->context, dot, 3.5f, DARK_ACCENT);
                    }

                    float text_x = row.x + 52;
                    float name_max_w = row.w - 58 - 44.0f;
                    float full_w = row.w - 58 - (item->is_playing ? 26.0f : 6.0f);

                    if (name_max_w < 40.0f) {
                        name_max_w = 40.0f;
                    }

                    if (full_w < 40.0f) {
                        full_w = 40.0f;
                    }

                    const char *uname = item->user_name[0] ? item->user_name : "Friend";

                    if (canvas->measure) {
                        scene->friend_user_w[i] = canvas->measure(canvas->context, uname, 13.0f);
                    }

                    float u_hover = scene->hover[user_id];
                    Color u_color = color_mix(DARK_TEXT, DARK_ACCENT_HOVER, u_hover * 0.25f);
                    panel_label(canvas, uname, (Rect){text_x, row.y + 6, name_max_w, 17}, 13.0f, true, u_color);

                    if (u_hover > .01f && scene->hits[user_id].enabled) {
                        float uw = scene->friend_user_w[i] > 0 ? scene->friend_user_w[i] : name_max_w;

                        if (uw > name_max_w) {
                            uw = name_max_w;
                        }

                        canvas->box(canvas->context, (Rect){text_x, row.y + 21.5f, uw, 1}, 0, u_color);
                    }

                    if (item->is_playing) {
                        float eq_x = row.x + row.w - 20;
                        float eq_y = row.y + 23;
                        canvas->box(canvas->context, (Rect){eq_x, eq_y + 5, 2.5f, 8}, 1, DARK_ACCENT);
                        canvas->box(canvas->context, (Rect){eq_x + 4.5f, eq_y, 2.5f, 13}, 1, DARK_ACCENT);
                        canvas->box(canvas->context, (Rect){eq_x + 9.0f, eq_y + 6, 2.5f, 7}, 1, DARK_ACCENT);
                    } else {
                        char age[16] = {0};
                        friends_format_age(item->timestamp_ms, now_ms, age, sizeof(age));
                        float age_w = canvas->measure ? canvas->measure(canvas->context, age, 11) + 4.0f
                                                      : 38.0f;

                        if (age_w > 46.0f) {
                            age_w = 46.0f;
                        }

                        canvas->text(canvas->context, age,
                                     (Rect){row.x + row.w - age_w - 4, row.y + 6, age_w, 17}, 11,
                                     TEXT_VCENTER, DARK_MUTED);
                    }

                    if (canvas->measure) {
                        scene->friend_track_w[i] = canvas->measure(canvas->context, item->track_name, 11.5f);
                        scene->friend_artist_w[i] =
                            canvas->measure(canvas->context, item->artist_name, 11.5f);
                    }

                    float sep_w = 10.0f;
                    float track_w = scene->friend_track_w[i] > 0
                                        ? scene->friend_track_w[i]
                                        : (float)strlen(item->track_name) * 5.8f;
                    float artist_w = scene->friend_artist_w[i] > 0
                                         ? scene->friend_artist_w[i]
                                         : (float)strlen(item->artist_name) * 5.8f;

                    if (track_w + (item->artist_name[0] ? sep_w + artist_w : 0) > full_w) {
                        float cap = (full_w - sep_w) * 0.62f;

                        if (track_w > cap) {
                            track_w = cap;
                        }

                        artist_w = full_w - track_w - sep_w;

                        if (artist_w < 0) {
                            artist_w = 0;
                        }
                    }

                    float t_hover = scene->hover[track_id];
                    Color t_color = color_mix(DARK_MUTED, DARK_TEXT, t_hover);
                    panel_label(canvas, item->track_name, (Rect){text_x, row.y + 24, track_w + 2, 17}, 11.5f,
                          false, t_color);

                    if (t_hover > .01f && scene->hits[track_id].enabled && track_w > 2.0f) {
                        canvas->box(canvas->context, (Rect){text_x, row.y + 39.0f, track_w, 1}, 0, t_color);
                    }

                    if (item->artist_name[0] && artist_w > 4.0f) {
                        panel_label(canvas, "·", (Rect){text_x + track_w + 2, row.y + 24, 7, 17}, 11.5f, false,
                              DARK_MUTED);

                        float a_hover = scene->hover[artist_id];
                        Color a_color = color_mix(DARK_MUTED, DARK_TEXT, a_hover);
                        float ax = text_x + track_w + sep_w;
                        panel_label(canvas, item->artist_name, (Rect){ax, row.y + 24, artist_w + 2, 17}, 11.5f,
                              false, a_color);

                        if (a_hover > .01f && scene->hits[artist_id].enabled) {
                            float ul_w = scene->friend_artist_w[i] > 0 && scene->friend_artist_w[i] < artist_w
                                             ? scene->friend_artist_w[i]
                                             : artist_w;
                            canvas->box(canvas->context, (Rect){ax, row.y + 39.0f, ul_w, 1}, 0, a_color);
                        }
                    }

                    const char *context = item->context_name[0] ? item->context_name : item->album_name;

                    if (context[0]) {
                        if (canvas->measure) {
                            scene->friend_context_w[i] = canvas->measure(canvas->context, context, 11.5f);
                        }

                        float c_hover = scene->hover[ctx_id];
                        Color c_color = color_mix(DARK_MUTED, DARK_TEXT, c_hover);
                        Icon ctx_icon = item->context_kind == ITEM_PLAYLIST ? ICON_PLAYLIST
                                        : item->context_kind == ITEM_ARTIST ? ICON_USER
                                                                            : ICON_ALBUM;
                        canvas_icon(canvas, ctx_icon, (Rect){text_x, row.y + 44, 12, 12}, c_color);

                        float ctx_max = full_w - 16.0f;
                        panel_label(canvas, context, (Rect){text_x + 16, row.y + 42, ctx_max, 17}, 11.5f, false,
                              c_color);

                        if (c_hover > .01f && scene->hits[ctx_id].enabled) {
                            float cw = scene->friend_context_w[i] > 0 && scene->friend_context_w[i] < ctx_max
                                           ? scene->friend_context_w[i]
                                           : ctx_max;
                            canvas->box(canvas->context, (Rect){text_x + 16, row.y + 56.5f, cw, 1}, 0,
                                        c_color);
                        }
                    }
                }

                canvas->unclip(canvas->context);
            }
        }
}
