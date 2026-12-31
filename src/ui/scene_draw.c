#include "jam_ui.h"
#include "scene_draw_internal.h"
#include "dark_palette.h"
#include "scene_internal.h"
#include "artwork_cache.h"
#include "collection_scene.h"
#include "home_scene.h"
#include "panel_chat.h"
#include "share_dialog.h"
#include "panel_scene.h"
#include "search_scene.h"
#include "settings_scene.h"
#include "builder_scene.h"
#include "profile_people_scene.h"
#include "profile_scene.h"
#include "profile_top_scene.h"

#include <stdio.h>

static void draw_announcement(const Scene *scene, const Announcement *notice, Canvas *canvas) {
    Rect box = scene->announcement;

    if (box.w <= 0) {
        return;
    }

    const unsigned accents[] = {DARK_NOTICE_INFO, DARK_NOTICE_WARNING, DARK_NOTICE_CRITICAL};
    const unsigned backgrounds[] = {DARK_NOTICE_INFO_BG, DARK_NOTICE_WARNING_BG, DARK_NOTICE_CRITICAL_BG};
    unsigned accent = accents[notice->severity];
    const char *labels[] = {"Info", "Warning", "Critical"};
    char heading[128];
    snprintf(heading, sizeof(heading), "%s  ·  %s", labels[notice->severity], notice->title);

    canvas->box(canvas->context, box, 12, backgrounds[notice->severity]);
    canvas->box(canvas->context, (Rect){box.x + 10, box.y + 11, 3, box.h - 22}, 1.5f, accent);

    float width = box.w - (notice->dismissible ? 70 : 38);
    Rect title = {box.x + 24, box.y + 7, width, 19};
    Rect message = {title.x, box.y + 27, width, box.h - 32};

    canvas->text(canvas->context, heading, title, 13, TEXT_BOLD | TEXT_VCENTER, accent);
    canvas->text(canvas->context, notice->message, message, 13, 0, DARK_TEXT);

    if (notice->dismissible) {
        Rect close = scene->hits[HIT_DISMISS_ANNOUNCEMENT].rect;
        float hover = scene->hover[HIT_DISMISS_ANNOUNCEMENT];
        canvas_icon(canvas, ICON_CLOSE, (Rect){close.x + 10, close.y + 10, 16, 16},
                    color_mix(DARK_MUTED, DARK_TEXT, hover));
    }
}

static void pin_frame_artwork(const Scene *scene, const View *view) {
    const char *priority_art[DESKTOP_SEARCH_HISTORY_LIMIT + 1];
    unsigned priority_count = 0;

    if (view->playback.artwork[0]) {
        priority_art[priority_count++] = view->playback.artwork;
    }

    if (scene->search_history_open && scene->search_history_panel.w > 0) {
        for (unsigned i = 0; i < view->search_history_count && i < DESKTOP_SEARCH_HISTORY_LIMIT; ++i) {
            if (scene->hits[HIT_HISTORY_FIRST + i].rect.w > 0 && view->search_history[i].artwork[0]) {
                priority_art[priority_count++] = view->search_history[i].artwork;
            }
        }
    }

    artwork_begin_frame(priority_art, priority_count);
    artwork_pin(view->profile.artwork);
    artwork_retain(view->profile.artwork);
    artwork_retain(view->viewed_profile.artwork);

    if (scene->credits_open) {
        artwork_pin(view->credits.track_artwork);
    }

    if (scene->share_open) {
        share_dialog_pin(scene);
    }

    if (!scene->home) {
        if (profile_people_page(scene->section)) {
            profile_people_scene_pin(scene, view);
        } else if (profile_page(scene->section)) {
            profile_scene_pin(scene, view);
        } else if (profile_top_page(scene->section)) {
            profile_top_scene_pin(scene, view);
        } else if (collection_page(scene->section)) {
            artwork_pin(view->details.item.artwork);
            artwork_pin(view->details.artist.artwork);
            artwork_retain(view->details.item.artwork);
            artwork_retain(view->details.artist.artwork);

            for (unsigned i = 0; i < view->details.popular_count; ++i) {
                artwork_pin(view->details.popular[i].artwork);
            }
        } else if (scene->section != BROWSE_SEARCH && scene->section != BROWSE_SETTINGS &&
                   scene->section != BROWSE_MIX_BUILDER) {
            artwork_pin(scene->collection_artwork);
        }

        if (scene->section == BROWSE_MIX_BUILDER) {
            RecSeedItem seed_items[12];
            unsigned seed_count = app_rec_seed_items(seed_items, 12);

            for (unsigned i = 0; i < seed_count; ++i) {
                if (scene->hits[HIT_BUILDER_RESULT_FIRST + i].enabled) {
                    artwork_pin(seed_items[i].artwork);
                }
            }

            if (view->rec_preview.ready) {
                RecPreviewTrack preview_tracks[REC_RESULT_LIMIT];
                unsigned count = app_rec_preview_tracks(preview_tracks, REC_RESULT_LIMIT);

                for (unsigned i = 0; i < count && i < REC_RESULT_LIMIT; ++i) {
                    if (scene->hits[HIT_BUILDER_PREVIEW_FIRST + i].enabled) {
                        artwork_pin(preview_tracks[i].artwork);
                    }
                }
            }
        }
    }

    if (scene->panel == PANEL_QUEUE && scene->panel_recent) {
        for (unsigned i = 0; i < view->recent_count; ++i) {
            artwork_pin(view->recent[i].artwork);
        }
    } else if (scene->panel == PANEL_QUEUE) {
        for (unsigned i = 0; i < QUEUE_VISIBLE_SLOTS; ++i) {
            const CatalogItem *item = queue_row(&view->queue, scene->panel_first + i);

            if (item) {
                artwork_pin(item->artwork);
            }
        }
    } else if (scene->panel == PANEL_MESSAGES) {
        panel_chat_pin();
    } else if (scene->panel == PANEL_FRIENDS && view->friends.state == FRIENDS_READY) {
        for (unsigned i = 0; i < FRIENDS_VISIBLE_SLOTS && scene->panel_first + i < view->friends.count; ++i) {
            const FriendActivity *item = &view->friends.items[scene->panel_first + i];
            const char *image = item->user_image[0] ? item->user_image : item->track_image;
            artwork_pin(image);
        }
    }

    if (!scene->home && scene->section == BROWSE_SEARCH && scene->search_filter == SEARCH_ALL) {
        for (unsigned i = 0; i < view->search_artist_count; ++i) {
            artwork_pin(view->search_artists[i].artwork);
        }

        for (unsigned i = 0; i < view->search_album_count; ++i) {
            artwork_pin(view->search_albums[i].artwork);
        }

        for (unsigned i = 0; i < view->search_playlist_count; ++i) {
            artwork_pin(view->search_playlists[i].artwork);
        }
    }

    for (unsigned i = 0; scene->home && i < HOME_SHELF_COUNT * HOME_SHELF_COLUMNS; ++i) {
        const CatalogItem *item = scene_home_item(view, i);

        if (item && scene->hits[HIT_CARD_FIRST + i].enabled) {
            artwork_pin(item->artwork);
        }
    }

    for (unsigned i = 1; scene->home && i <= HIT_HOME_QUICK_LAST - HIT_HOME_QUICK_FIRST; ++i) {
        const CatalogItem *item = scene_home_quick_item(view, i);

        if (item && scene->hits[HIT_HOME_QUICK_FIRST + i].enabled) {
            artwork_pin(item->artwork);
        }
    }

    for (unsigned i = 0; i < 24; ++i) {
        const CatalogItem *item = list_row(&view->playlists, scene->library_first + i);

        if (item && scene->hits[HIT_LIBRARY_FIRST + i].enabled) {
            artwork_pin(item->artwork);
        }
    }

    for (unsigned slot = 0; slot < ROW_SLOTS; ++slot) {
        const CatalogItem *item = list_row(&view->list, scene->first_row + slot);

        if (scene->hits[HIT_ROW_FIRST + slot].rect.w > 0 && item) {
            artwork_pin(item->artwork);
        }
    }
}

void scene_draw(Scene *scene, const View *view, Canvas *canvas) {
    scene->eq_damage = (Rect){0};
    pin_frame_artwork(scene, view);
    canvas->box(canvas->context, (Rect){0, 0, scene->width, scene->height}, 0, DARK_BODY);

    if (scene->intro_screen) {
        scene_draw_intro(scene, view, canvas);
        return;
    }

    if (scene->login_screen) {
        scene_draw_login(scene, view, canvas);
        return;
    }

    if (scene->lyrics_fullscreen) {
        panel_scene_draw(scene, view, canvas);
        scene_scrollbars(scene, canvas);

        if (!scene->lyrics_hide_bar_enabled || scene->player_bar_reveal > 0.01f) {
            scene_draw_lyrics_controls(scene, view, canvas);
        }

        scene_draw_setup(scene, view, canvas);
        scene_draw_dialogs(scene, view, canvas);
        return;
    }

    scene_draw_sidebar(scene, view, canvas);
    scene_draw_header(scene, view, canvas);
    draw_announcement(scene, &view->announcement, canvas);
    canvas->clip(canvas->context, scene->content, 0);

    if (scene->home) {
        home_scene_draw(scene, view, canvas);
    }

    if (!scene->home && scene->section == BROWSE_SEARCH) {
        search_scene_draw(scene, view, canvas);
    }

    if (!scene->home && collection_page(scene->section) && !profile_page(scene->section)) {
        collection_scene_draw(scene, view, canvas);
    }

    if (!scene->home && profile_people_page(scene->section)) {
        profile_people_scene_draw(scene, view, canvas);
    }

    if (!scene->home && profile_page(scene->section)) {
        profile_scene_draw(scene, view, canvas);
    }

    if (!scene->home && profile_top_page(scene->section)) {
        profile_top_scene_draw(scene, view, canvas);
    }

    if (!scene->home && scene->section == BROWSE_SETTINGS) {
        settings_scene_draw(scene, view, canvas);
    }

    if (!scene->home && scene->section == BROWSE_MIX_BUILDER) {
        builder_scene_draw(scene, view, canvas);
    }

    if (!scene->home && scene->section != BROWSE_SEARCH && scene->section != BROWSE_SETTINGS &&
        scene->section != BROWSE_MIX_BUILDER && !collection_page(scene->section) &&
        !profile_people_page(scene->section) && !profile_page(scene->section) &&
        !profile_top_page(scene->section)) {
        scene_draw_content(scene, view, canvas);
    }

    if (!scene->home && scene->section != BROWSE_SETTINGS && scene->section != BROWSE_MIX_BUILDER) {
        scene_draw_list_hearts(scene, view, canvas, HIT_TOP_LIKE + 1, HIT_POPULAR_LIKE_LAST);
    }

    canvas->unclip(canvas->context);
    scene_draw_player(scene, view, canvas);
    jam_ui_draw_bar(scene, view, canvas);
    scene_draw_song_heart(scene, canvas, HIT_PLAYER_LIKE,
                          (SongHeart){view->playback_liked, view->playback_like_unknown}, 18);
    panel_scene_draw(scene, view, canvas);
    scene_draw_resize_edge(scene, canvas, HIT_LIBRARY_RESIZE, scene->sidebar.x + scene->sidebar.w);
    scene_draw_resize_edge(scene, canvas, HIT_PANEL_RESIZE, scene->side_panel.x);

    if (view->status[0]) {
        if (canvas->measure) {
            scene_layout_notice(scene, canvas->measure(canvas->context, view->status, 13));
        }

        Rect notice = scene->hits[HIT_DISMISS_STATUS].rect;
        float hover = scene->hover[HIT_DISMISS_STATUS];
        canvas->box(canvas->context, notice, 10, DARK_CONTROL);
        canvas->box(canvas->context, (Rect){notice.x + 1, notice.y + 1, notice.w - 2, notice.h - 2}, 9,
                    color_mix(DARK_TILE, DARK_HOVER, hover));

        Rect message = {notice.x + 14, notice.y + 10, notice.w - 54, notice.h - 20};
        canvas->text(canvas->context, view->status, message, 13, notice.h > 38 ? 0 : TEXT_VCENTER, DARK_TEXT);
        canvas_icon(canvas, ICON_CLOSE, (Rect){notice.x + notice.w - 28, notice.y + notice.h / 2 - 8, 16, 16},
                    color_mix(DARK_MUTED, DARK_TEXT, hover));
    }
    scene_draw_search_history(scene, view, canvas);
    scene_scrollbars(scene, canvas);
    scene_draw_setup(scene, view, canvas);

    scene_draw_dialogs(scene, view, canvas);
    scene_draw_like_tooltip(scene, view, canvas);
}
