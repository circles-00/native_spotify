#include "jam_ui.h"
#include "scene_actions_internal.h"
#include "builder_scene.h"
#include "credits_dialog.h"
#include "share_dialog.h"
#include "search_scene.h"

#include <string.h>

static void menu_add(ContextMenu *menu, ContextAction action, const char *label) {
    if (menu->count >= CONTEXT_MENU_LIMIT) {
        return;
    }

    menu->actions[menu->count] = action;
    copy_utf8(menu->labels[menu->count], sizeof(menu->labels[menu->count]), label);
    ++menu->count;
}

static void menu_share(Scene *scene, const View *view, const CatalogItem *item) {
    if (share_dialog_available(view, item)) {
        menu_add(&scene->menu, CTX_SHARE, "Share");
    }
}

static bool item_at(const Scene *scene, const View *view, float x, float y, CatalogItem *out) {
    HitId id = scene_hit(scene, x, y);

    if (id >= HIT_ROW_FIRST && id <= HIT_ROW_LAST) {
        const CatalogItem *item =
            (!scene->home && scene->section == BROWSE_SEARCH)
                ? search_scene_item(scene, view, id)
                : list_row(&view->list, scene->first_row + (unsigned)(id - HIT_ROW_FIRST));

        if (item) {
            *out = *item;
            return true;
        }
    }

    if (id >= HIT_POPULAR_FIRST && id <= HIT_POPULAR_LAST) {
        unsigned index = (unsigned)(id - HIT_POPULAR_FIRST);

        if (index < view->details.popular_count) {
            *out = view->details.popular[index];
            return true;
        }
    }

    if (id >= HIT_SEARCH_TOP && id <= HIT_SEARCH_PLAYLIST_LAST) {
        const CatalogItem *item = search_scene_item(scene, view, id);

        if (item) {
            *out = *item;
            return true;
        }
    }

    if (id >= HIT_HOME_QUICK_FIRST && id <= HIT_HOME_QUICK_LAST) {
        const CatalogItem *item = scene_home_quick_item(view, (unsigned)(id - HIT_HOME_QUICK_FIRST));

        if (item) {
            *out = *item;
            return true;
        }
    }

    if (id >= HIT_CARD_FIRST && id <= HIT_CARD_LAST) {
        const CatalogItem *item = scene_home_item(view, (unsigned)(id - HIT_CARD_FIRST));

        if (item) {
            *out = *item;
            return true;
        }
    }

    if (id >= HIT_LIBRARY_FIRST && id <= HIT_LIBRARY_LAST) {
        const CatalogItem *item =
            list_row(&view->playlists, scene->library_first + (unsigned)(id - HIT_LIBRARY_FIRST));

        if (item) {
            *out = *item;
            return true;
        }
    }

    if ((id >= HIT_FRIEND_PLAY_FIRST && id <= HIT_FRIEND_PLAY_LAST) ||
        (id >= HIT_FRIEND_TRACK_FIRST && id <= HIT_FRIEND_TRACK_LAST)) {
        unsigned slot = id >= HIT_FRIEND_TRACK_FIRST ? (unsigned)(id - HIT_FRIEND_TRACK_FIRST)
                                                     : (unsigned)(id - HIT_FRIEND_PLAY_FIRST);
        unsigned index = scene->panel_first + slot;

        if (index < view->friends.count && friends_track_item(&view->friends.items[index], out)) {
            return true;
        }
    }

    bool in_now_playing = y >= scene->player.y && x < 280;

    if (in_now_playing && !strncmp(view->playback.uri, "spotify:track:", 14) &&
        spotify_id_valid(view->playback.uri + 14)) {
        *out = (CatalogItem){.kind = ITEM_TRACK, .playable = true};
        copy_utf8(out->id, sizeof(out->id), view->playback.uri + 14);
        copy_utf8(out->title, sizeof(out->title), view->playback.title);
        copy_utf8(out->detail, sizeof(out->detail), view->playback.artist);
        copy_utf8(out->artist_id, sizeof(out->artist_id), view->playback.artist_id);
        copy_utf8(out->album_id, sizeof(out->album_id), view->playback.album_id);
        copy_utf8(out->album_title, sizeof(out->album_title), view->playback.album);
        copy_utf8(out->artwork, sizeof(out->artwork), view->playback.artwork);
        return true;
    }

    if (scene->panel == PANEL_QUEUE && !scene->panel_recent && scene_contains(scene->side_panel, x, y)) {
        float top = scene->side_panel.y + scene_queue_top(scene);

        if (y >= top && y < scene->side_panel.y + scene->side_panel.h - QUEUE_LIST_BOTTOM) {
            unsigned index =
                scene_queue_item(view, (unsigned)((y - top + scene->panel_scroll.offset) / QUEUE_ROW_HEIGHT));

            const CatalogItem *item = queue_row(&view->queue, index);

            if (item) {
                *out = *item;
                return true;
            }
        }
    }

    return false;
}

void scene_context_press(Scene *scene, const View *view, float x, float y) {
    scene->menu = (ContextMenu){0};

    if (scene->create_mode != CREATE_CLOSED || scene->login_screen || scene->setup_popup) {
        return;
    }

    CatalogItem item = {0};

    if (!item_at(scene, view, x, y, &item)) {
        return;
    }

    scene->menu.item = item;

    if (item.kind == ITEM_TRACK || item.kind == ITEM_EPISODE) {
        if (item.playable) {
            menu_add(&scene->menu, CTX_PLAY, "Play");
            bool queued = scene_queued(view, item.id);
            // During a Jam the song goes to the shared queue that everyone sees.
            const char *add = jam_ui_visible(view) ? "Add to Jam queue" : "Add to queue";
            menu_add(&scene->menu, queued ? CTX_DEQUEUE : CTX_QUEUE, queued ? "Remove from queue" : add);
        }

        if (item.kind == ITEM_TRACK && spotify_id_valid(item.id)) {
            menu_add(&scene->menu, CTX_RADIO, "Go to song radio");
        }

        if (item.album_id[0] || item.album_title[0]) {
            menu_add(&scene->menu, CTX_ALBUM, "Go to album");
        }

        if (item.artist_id[0] || item.detail[0]) {
            menu_add(&scene->menu, CTX_ARTIST, "Go to artist");
        }

        if (scene->section == BROWSE_PLAYLIST_TRACKS && spotify_id_valid(view->list.request.id)) {
            menu_add(&scene->menu, CTX_REMOVE_FROM_PLAYLIST, "Remove from playlist");
        } else if (scene->section == BROWSE_SONG_RADIO &&
                   !strncmp(view->list.request.id, "soundlabmix", 11)) {
            menu_add(&scene->menu, CTX_REMOVE_FROM_PLAYLIST, "Remove from Mixtape");
        } else {
            menu_add(&scene->menu, CTX_ADD_TO_PLAYLIST, "Add to playlist");
        }

        if (item.kind == ITEM_TRACK && spotify_id_valid(item.id)) {
            menu_add(&scene->menu, CTX_CREDITS, "Show credits");
        }

        menu_share(scene, view, &item);
        menu_add(&scene->menu, CTX_LINK, "Open in Spotify");
    } else if (item.kind == ITEM_ALBUM) {
        menu_add(&scene->menu, CTX_PLAY, "Open album");

        if (item.artist_id[0] || item.detail[0]) {
            menu_add(&scene->menu, CTX_ARTIST, "Go to artist");
        }

        menu_add(&scene->menu, CTX_RADIO, "Go to artist radio");
        menu_share(scene, view, &item);
        menu_add(&scene->menu, CTX_LINK, "Open in Spotify");
    } else if (item.kind == ITEM_ARTIST) {
        menu_add(&scene->menu, CTX_PLAY, "Open artist");
        menu_add(&scene->menu, CTX_RADIO, "Go to artist radio");
        menu_share(scene, view, &item);
        menu_add(&scene->menu, CTX_LINK, "Open in Spotify");
    } else if (item.kind == ITEM_PLAYLIST) {
        if (!strncmp(item.id, "soundlabmix", 11)) {
            menu_add(&scene->menu, CTX_PLAY, "Open Mixtape");
            menu_add(&scene->menu, CTX_REMOVE_HOME_MIX, "Remove from Home");
        } else {
            menu_add(&scene->menu, CTX_PLAY, "Open playlist");

            if (browse_user_id_valid(item.owner_id)) {
                menu_add(&scene->menu, CTX_OWNER_PROFILE, "Open owner's profile");
            }

            menu_add(&scene->menu, CTX_PLAYLIST_REMOVE, "Remove playlist");
            menu_share(scene, view, &item);
            menu_add(&scene->menu, CTX_LINK, "Open in Spotify");
        }
    }

    if (!scene->menu.count) {
        return;
    }

    float w = 208;
    float h = 12 + scene->menu.count * 34.0f;
    float mx = x + w > scene->width - 12 ? scene->width - w - 12 : x;
    float my = y + h > scene->height - 12 ? scene->height - h - 12 : y;
    scene->menu.rect = (Rect){mx < 12 ? 12 : mx, my < 12 ? 12 : my, w, h};
    scene->menu.open = true;
}

void scene_activate_dialogs(Scene *scene, const View *view, HitId id) {
    switch (id) {
    case HIT_PROFILE:
        scene->menu = (ContextMenu){0};
        menu_add(&scene->menu, CTX_PROFILE, "Profile");
        menu_add(&scene->menu, CTX_SETTINGS, "Settings");
        menu_add(&scene->menu, CTX_LOGOUT, view->authenticated ? "Log out" : "Log in");
        scene->menu.rect =
            (Rect){scene->hits[HIT_PROFILE].rect.x - 120, 42, 152, 12 + scene->menu.count * 34.0f};
        scene->menu.open = true;
        return;
    case HIT_PLAYLIST_EDIT:
        if (scene->section != BROWSE_PLAYLIST_TRACKS || !spotify_id_valid(view->list.request.id)) {
            return;
        }

        scene->playlist_editing = false;

        if (scene->playlist_rename[0]) {
            copy_utf8(scene->collection, sizeof(scene->collection), scene->playlist_rename);
            app_playlist_update(view->list.request.id, scene->playlist_rename, -1);
        }

        return;
    case HIT_PLAYLIST_MORE: {
        bool is_custom_mix =
            scene->section == BROWSE_SONG_RADIO && !strncmp(view->list.request.id, "soundlabmix", 11);

        if (!is_custom_mix &&
            (scene->section != BROWSE_PLAYLIST_TRACKS || !spotify_id_valid(view->list.request.id))) {
            return;
        }

        memset(&scene->menu, 0, sizeof(scene->menu));
        scene->menu.item.kind = ITEM_PLAYLIST;
        copy_utf8(scene->menu.item.id, sizeof(scene->menu.item.id), view->list.request.id);
        copy_utf8(scene->menu.item.title, sizeof(scene->menu.item.title),
                  scene->collection[0] ? scene->collection : view->list.request.title);

        if (is_custom_mix) {
            menu_add(&scene->menu, CTX_REMOVE_HOME_MIX, "Remove from Home");
        } else {
            menu_add(&scene->menu, CTX_PLAYLIST_ADD_SONGS, "Add songs");
            menu_add(&scene->menu, CTX_PLAYLIST_EDIT, "Edit name");
            menu_add(&scene->menu, CTX_PLAYLIST_PRIVACY,
                     view->list.playlist_public ? "Make private" : "Make public");
            menu_add(&scene->menu, CTX_PLAYLIST_REMOVE, "Remove playlist");
        }

        Rect btn = scene->hits[HIT_PLAYLIST_MORE].rect;
        float w = 188.0f;
        float h = 12.0f + scene->menu.count * 34.0f;
        float mx = btn.x + w > scene->width - 12 ? scene->width - w - 12 : btn.x;
        float my = btn.y + btn.h + 6;

        if (my + h > scene->height - 12) {
            my = btn.y - h - 6;
        }

        scene->menu.rect = (Rect){mx < 12 ? 12 : mx, my < 12 ? 12 : my, w, h};
        scene->menu.open = true;
        return;
    }
    case HIT_PLAYLIST_SHUFFLE:
        if (view->list.count) {
            if (!view->playback.shuffle) {
                app_action(ACTION_SHUFFLE);
            }

            app_play_collection();
        }

        return;
    case HIT_PLAYLIST_ADD_SONG:
        if (scene->section == BROWSE_PLAYLIST_TRACKS && spotify_id_valid(view->list.request.id)) {
            scene->add_song_open = true;
            scene->add_song_revision = view->addition_revision;
            copy_utf8(scene->add_song_playlist_id, sizeof(scene->add_song_playlist_id),
                      view->list.request.id);
            copy_utf8(scene->add_song_playlist_title, sizeof(scene->add_song_playlist_title),
                      scene->collection[0] ? scene->collection : view->list.request.title);
            scene->add_song_query[0] = 0;
            scene->add_song_input = (InputState){0};
            scene->add_song_due = 0;
            scene->focus = HIT_ADD_SONG_SEARCH;
            app_rec_seed_search("", SEARCH_SONGS);
        }

        return;
    case HIT_PICKER_CLOSE:
        scene->playlist_picker_open = false;
        return;
    case HIT_ADD_SONG_CLOSE:
        scene->add_song_open = false;
        scene->add_song_due = 0;
        scene->focus = HIT_NONE;
        return;
    case HIT_CONFIRM_CANCEL:
        scene->confirm_remove_open = false;
        scene->confirm_kind = CONFIRM_NONE;
        return;
    case HIT_CONFIRM_REMOVE: {
        ConfirmKind kind = scene->confirm_kind;
        char remove_id[23];
        char parent_id[23];
        char parent_title[128];
        char remove_title[128];
        copy_utf8(remove_id, sizeof(remove_id), scene->confirm_remove_id);
        copy_utf8(parent_id, sizeof(parent_id), scene->confirm_parent_id);
        copy_utf8(parent_title, sizeof(parent_title), scene->confirm_parent_title);
        copy_utf8(remove_title, sizeof(remove_title), scene->confirm_remove_title);
        scene->confirm_remove_open = false;
        scene->confirm_kind = CONFIRM_NONE;
        scene->playlist_editing = false;

        switch (kind) {
        case CONFIRM_PLAYLIST_REMOVE:
            if (spotify_id_valid(remove_id)) {
                app_playlist_remove(remove_id);
                scene_open_section_query(scene, BROWSE_PROFILE_PLAYLISTS, "");
            }
            break;
        case CONFIRM_QUEUE_CLEAR:
            app_clear_queue();
            break;
        case CONFIRM_HOME_MIX_REMOVE:
            app_remove_custom_mix_by_id(remove_id, remove_title);

            if (!scene->home && scene->section == BROWSE_SONG_RADIO &&
                !strncmp(view->list.request.id, "soundlabmix", 11)) {
                scene_record_route(scene, &(SceneRoute){.home = true});
                scene->home_page = 0;
                scene->home = true;
                scene->pending_browse = false;
                app_action(ACTION_HOME);
            }
            break;
        case CONFIRM_PLAYLIST_TRACK_REMOVE:
            if (spotify_id_valid(parent_id) && spotify_id_valid(remove_id)) {
                app_playlist_remove_track(parent_id, remove_id);
            }
            break;
        case CONFIRM_MIX_TRACK_REMOVE:
            app_custom_mix_remove_track(parent_id, parent_title, remove_id);
            break;
        case CONFIRM_DISCONNECT:
            app_action(ACTION_DISCONNECT);
            break;
        case CONFIRM_FRIENDS_DISCONNECT:
            app_friends_logout();
            break;
        default:
            break;
        }

        return;
    }
    case HIT_CLOSE_SETUP:
        scene->setup_popup = false;
        return;
    default:
        if (id >= HIT_PICKER_ROW_FIRST && id <= HIT_PICKER_ROW_LAST) {
            unsigned idx = (unsigned)(id - HIT_PICKER_ROW_FIRST);

            if (idx < view->library[2].count && spotify_id_valid(scene->playlist_picker_track.id)) {
                app_playlist_add_track(view->library[2].items[idx].id, scene->playlist_picker_track.id);
            }

            scene->playlist_picker_open = false;
            return;
        }

        if (id >= HIT_ADD_SONG_ROW_FIRST && id <= HIT_ADD_SONG_ROW_LAST) {
            unsigned idx = (unsigned)(id - HIT_ADD_SONG_ROW_FIRST);

            if (scene->add_song_open && scene->hits[id].enabled && idx < scene->add_song_count &&
                !scene->add_song_due && (!scene->add_song_query[0] || !view->rec_seed_browser.loading)) {
                app_playlist_add_track(scene->add_song_playlist_id, scene->add_song_items[idx].id);
            }

            return;
        }

        if (id >= HIT_CREDITS_CLOSE && id <= HIT_CREDITS_ARTIST_LAST) {
            credits_dialog_activate(scene, view, id);
            return;
        }

        if (id >= HIT_SHARE_CLOSE && id <= HIT_SHARE_ROW_LAST) {
            share_dialog_activate(scene, id);
            return;
        }

        if (id >= HIT_BUILDER_SEARCH && id <= HIT_BUILDER_PREVIEW_REMOVE_LAST) {
            builder_scene_activate(scene, view, id);
            return;
        }

        scene_activate_navigation(scene, view, id);

        return;
    }
}
