#include "panel_jam.h"
#include "scene_actions_internal.h"
#include "credits_dialog.h"
#include "share_dialog.h"
#include "create_dialog.h"
#include "search_scene.h"
#include "profile_people_scene.h"

#include <string.h>

static void activate_context_menu(Scene *scene, const View *view, HitId id) {
    unsigned idx = (unsigned)(id - HIT_CTX_FIRST);
    scene->menu.open = false;

    if (idx >= scene->menu.count) {
        return;
    }

    const CatalogItem item = scene->menu.item;

    switch (scene->menu.actions[idx]) {
    case CTX_PLAY:
        if (item.kind == ITEM_PLAYLIST && !strncmp(item.id, "soundlabmix", 11)) {
            for (unsigned i = 0; i < view->custom_home_count; ++i) {
                if (!strcmp(view->custom_home[i].id, item.id) ||
                    !strcmp(view->custom_home[i].title, item.title)) {
                    scene_open_custom_mix(scene, i, &view->custom_home[i]);
                    return;
                }
            }

            return;
        }

        if (item.kind == ITEM_ALBUM || item.kind == ITEM_ARTIST || item.kind == ITEM_PLAYLIST) {
            scene_open_collection(scene, &item);
            return;
        }

        if (!scene->home && scene->section == BROWSE_SEARCH) {
            app_search_history_add(&item);
        }

        app_open_item(&item);
        return;
    case CTX_RADIO:
        if (item.kind == ITEM_TRACK) {
            scene_open_song_radio(scene, &item);
        } else {
            app_start_radio(&item);
        }
        return;
    case CTX_QUEUE:
        app_enqueue_item(&item);
        return;
    case CTX_DEQUEUE:
        app_dequeue(item.id);
        return;
    case CTX_ADD_TO_PLAYLIST:
        if (item.kind == ITEM_TRACK && spotify_id_valid(item.id)) {
            scene->playlist_picker_open = true;
            scene->playlist_picker_track = item;
        }

        return;
    case CTX_REMOVE_FROM_PLAYLIST:
        if (scene->section == BROWSE_PLAYLIST_TRACKS && spotify_id_valid(view->list.request.id)) {
            scene->confirm_remove_open = true;
            scene->confirm_kind = CONFIRM_PLAYLIST_TRACK_REMOVE;
            copy_utf8(scene->confirm_remove_id, sizeof(scene->confirm_remove_id), item.id);
            copy_utf8(scene->confirm_parent_id, sizeof(scene->confirm_parent_id), view->list.request.id);
            copy_utf8(scene->confirm_remove_title, sizeof(scene->confirm_remove_title),
                      item.title[0] ? item.title : "This song");
        } else if (scene->section == BROWSE_SONG_RADIO &&
                   !strncmp(view->list.request.id, "soundlabmix", 11)) {
            scene->confirm_remove_open = true;
            scene->confirm_kind = CONFIRM_MIX_TRACK_REMOVE;
            copy_utf8(scene->confirm_remove_id, sizeof(scene->confirm_remove_id), item.id);
            copy_utf8(scene->confirm_parent_id, sizeof(scene->confirm_parent_id), view->list.request.id);
            copy_utf8(scene->confirm_parent_title, sizeof(scene->confirm_parent_title),
                      view->list.request.title);
            copy_utf8(scene->confirm_remove_title, sizeof(scene->confirm_remove_title),
                      item.title[0] ? item.title : "This song");
        }

        return;
    case CTX_PLAYLIST_EDIT:
        if (scene->section == BROWSE_PLAYLIST_TRACKS && spotify_id_valid(view->list.request.id)) {
            scene->playlist_editing = true;
            copy_utf8(scene->playlist_rename, sizeof(scene->playlist_rename),
                      scene->collection[0] ? scene->collection : view->list.request.title);
            scene->playlist_rename_input = (InputState){0};
            scene->focus = HIT_PLAYLIST_RENAME;
            scene_select_input_all(scene);
        }

        return;
    case CTX_PLAYLIST_PRIVACY:
        if (scene->section == BROWSE_PLAYLIST_TRACKS && spotify_id_valid(view->list.request.id)) {
            app_playlist_update(view->list.request.id, NULL, view->list.playlist_public ? 0 : 1);
        }

        return;
    case CTX_PLAYLIST_ADD_SONGS:
        scene_activate(scene, view, HIT_PLAYLIST_ADD_SONG);
        return;
    case CTX_PLAYLIST_REMOVE:
        if (spotify_id_valid(item.id)) {
            scene->confirm_remove_open = true;
            scene->confirm_kind = CONFIRM_PLAYLIST_REMOVE;
            copy_utf8(scene->confirm_remove_id, sizeof(scene->confirm_remove_id), item.id);
            copy_utf8(scene->confirm_remove_title, sizeof(scene->confirm_remove_title),
                      item.title[0] ? item.title : "Playlist");
        }

        return;
    case CTX_REMOVE_HOME_MIX:
        scene->confirm_remove_open = true;
        scene->confirm_kind = CONFIRM_HOME_MIX_REMOVE;
        copy_utf8(scene->confirm_remove_id, sizeof(scene->confirm_remove_id), item.id);
        copy_utf8(scene->confirm_remove_title, sizeof(scene->confirm_remove_title),
                  item.title[0] ? item.title : "Mixtape");
        return;
    case CTX_ALBUM:
        if (spotify_id_valid(item.album_id)) {
            CatalogItem album = {.kind = ITEM_ALBUM};
            copy_utf8(album.id, sizeof(album.id), item.album_id);
            copy_utf8(album.title, sizeof(album.title), item.album_title[0] ? item.album_title : "Album");
            copy_utf8(album.artwork, sizeof(album.artwork), item.artwork);
            scene_open_collection(scene, &album);
            return;
        }

        scene_search_for(scene, item.album_title, SEARCH_ALBUMS);

        return;
    case CTX_ARTIST:
        if (spotify_id_valid(item.artist_id)) {
            CatalogItem artist = {.kind = ITEM_ARTIST};
            copy_utf8(artist.id, sizeof(artist.id), item.artist_id);
            copy_utf8(artist.title, sizeof(artist.title), item.detail[0] ? item.detail : "Artist");
            scene_open_collection(scene, &artist);
            return;
        }

        scene_search_for(scene, item.detail, SEARCH_ARTISTS);

        return;
    case CTX_LINK:
        app_open_item_link(&item);
        return;
    case CTX_CREDITS:
        credits_dialog_open(scene, &item);
        return;
    case CTX_SHARE:
        share_dialog_open(scene, view, &item);
        return;
    case CTX_PROFILE:
        scene_open_section(scene, BROWSE_PROFILE_PLAYLISTS);
        return;
    case CTX_OWNER_PROFILE:
        scene_open_section_query(scene, BROWSE_PROFILE_PLAYLISTS,
                                 strcmp(item.owner_id, view->profile.id) ? item.owner_id : NULL);
        return;
    case CTX_SETTINGS:
        scene_open_local_page(scene, BROWSE_SETTINGS);
        return;
    case CTX_LOGOUT:
        scene_activate(scene, view, HIT_ACCOUNT);
        return;
    default:
        return;
    }
}

void scene_activate(Scene *scene, const View *view, HitId id) {
    if (panel_jam_activate(scene, view, id)) {
        return;
    }

    if (id == HIT_CREATE || scene->create_mode != CREATE_CLOSED) {
        create_activate(scene, view, id);
        return;
    }

    // A like button whose state is not known yet ignores clicks and keys until the answer arrives.
    if (scene_song_heart_unknown(scene, view, id)) {
        return;
    }

    if (id >= HIT_LYRIC_FIRST && id <= HIT_LYRIC_LAST) {
        unsigned index = (unsigned)(id - HIT_LYRIC_FIRST);

        if (scene->panel == PANEL_LYRICS && scene->hits[id].enabled && view->lyrics.state == LYRICS_SYNCED &&
            index < view->lyrics.count && !strcmp(scene->lyric_uri, view->playback.uri) &&
            lyrics_match(&view->lyrics, &view->playback)) {
            if (app_seek_lyric(view->lyrics.uri, view->lyrics.lines[index].time_ms)) {
                scene->lyrics_follow = true;
                scene->lyric_active = -2;
            }
        }

        return;
    }

    if (id >= HIT_HISTORY_REMOVE_FIRST && id <= HIT_HISTORY_REMOVE_LAST) {
        unsigned index = (unsigned)(id - HIT_HISTORY_REMOVE_FIRST);

        if (index < view->search_history_count) {
            app_search_history_remove(view->search_history[index].id);
            scene->focus = HIT_SEARCH;
        }

        return;
    }

    if (id >= HIT_HISTORY_FIRST && id <= HIT_HISTORY_LAST) {
        unsigned index = (unsigned)(id - HIT_HISTORY_FIRST);

        if (index < view->search_history_count) {
            scene->search_history_open = false;
            scene->search_due = 0;
            scene->focus = HIT_NONE;
            app_play_search_history(&view->search_history[index]);
        }

        return;
    }

    const CatalogItem *song = scene_like_item(scene, view, id);

    if (song && song->kind == ITEM_TRACK) {
        app_toggle_song_like(song);
        return;
    }

    if (id >= HIT_CTX_FIRST && id <= HIT_CTX_LAST) {
        activate_context_menu(scene, view, id);
        return;
    }

    if (id >= HIT_HOME_QUICK_FIRST && id <= HIT_HOME_QUICK_LAST) {
        unsigned index = (unsigned)(id - HIT_HOME_QUICK_FIRST);

        const CatalogItem *item = scene_home_quick_item(view, index);

        if (item) {
            scene_open_collection(scene, item);
            return;
        }

        if (index > 0 && (view->library[2].count || index > 3)) {
            return;
        }

        if (index == 3) {
            scene->focus = HIT_SEARCH;
            scene_select_input_all(scene);
            scene->search_history_open = true;
            return;
        }

        static const BrowseKind shortcuts[] = {BROWSE_SAVED_TRACKS, BROWSE_SAVED_ALBUMS, BROWSE_PLAYLISTS};

        if (index < 3) {
            scene_open_section(scene, shortcuts[index]);
        }

        return;
    }

    if (id >= HIT_SEARCH_ALL && id <= HIT_SEARCH_PLAYLISTS) {
        scene->search_filter = (SearchFilter)(id - HIT_SEARCH_ALL);
        scene_search(scene);
        return;
    }

    if (id >= HIT_SEARCH_TOP && id <= HIT_SEARCH_PLAYLIST_LAST) {
        const CatalogItem *item = search_scene_item(scene, view, id);

        if (item && (item->kind == ITEM_ALBUM || item->kind == ITEM_ARTIST || item->kind == ITEM_PLAYLIST)) {
            scene_open_collection(scene, item);
            return;
        }

        if (item) {
            app_search_history_add(item);
            app_open_item(item);
        }

        return;
    }

    if (id >= HIT_LIBRARY_FIRST && id <= HIT_LIBRARY_LAST) {
        unsigned index = scene->library_first + (unsigned)(id - HIT_LIBRARY_FIRST);
        const CatalogItem *item = list_row(&view->playlists, index);

        if (item) {
            scene_open_collection(scene, item);
        }

        return;
    }

    if (id >= HIT_ROW_FIRST && id <= HIT_ROW_LAST) {
        unsigned index = scene->first_row + (unsigned)(id - HIT_ROW_FIRST);

        if (profile_people_page(scene->section)) {
            const ProfilePerson *person = profile_person_row(&view->profile_people, index);

            if (person &&
                (person->kind == PROFILE_PERSON_ARTIST || person->kind == PROFILE_PERSON_PLAYLIST)) {
                CatalogItem item = {.kind =
                                        person->kind == PROFILE_PERSON_ARTIST ? ITEM_ARTIST : ITEM_PLAYLIST};
                copy_utf8(item.id, sizeof(item.id), person->user);
                copy_utf8(item.title, sizeof(item.title), person->name);
                copy_utf8(item.artwork, sizeof(item.artwork), person->image);
                scene_open_collection(scene, &item);
            } else if (person) {
                scene_open_section_query(scene, BROWSE_PROFILE_PLAYLISTS, person->user);
            }

            return;
        }

        const CatalogItem *item = list_row(&view->list, index);

        if (!item || !app_select((int)index)) {
            return;
        }

        if (scene->section == BROWSE_SEARCH && view->list.request.kind == BROWSE_SEARCH) {
            app_search_history_add(item);
        }

        if (item->kind == ITEM_ALBUM || item->kind == ITEM_PLAYLIST || item->kind == ITEM_ARTIST) {
            scene_open_collection(scene, item);
        }

        return;
    }

    if (id >= HIT_ROW_REMOVE_FIRST && id <= HIT_ROW_REMOVE_LAST) {
        unsigned slot = (unsigned)(id - HIT_ROW_REMOVE_FIRST);
        const CatalogItem *item = list_row(&view->list, scene->first_row + slot);

        if (item && scene->section == BROWSE_SONG_RADIO &&
            !strncmp(view->list.request.id, "soundlabmix", 11)) {
            scene->confirm_remove_open = true;
            scene->confirm_kind = CONFIRM_MIX_TRACK_REMOVE;
            copy_utf8(scene->confirm_remove_id, sizeof(scene->confirm_remove_id), item->id);
            copy_utf8(scene->confirm_parent_id, sizeof(scene->confirm_parent_id), view->list.request.id);
            copy_utf8(scene->confirm_parent_title, sizeof(scene->confirm_parent_title),
                      view->list.request.title);
            copy_utf8(scene->confirm_remove_title, sizeof(scene->confirm_remove_title),
                      item->title[0] ? item->title : "This song");
        }

        return;
    }

    if (id == HIT_CATEGORY_GRID || id == HIT_CATEGORY_LIST) {
        bool list = id == HIT_CATEGORY_LIST;

        if (scene->category_list == list) {
            return;
        }

        scene->category_list = list;
        scene->main_scroll = (Scroll){0};
        scene->first_row = 0;

        if (scene->history_count) {
            scene->history[scene->history_index].category_list = scene->category_list;
        }

        return;
    }

    if (id >= HIT_HOME_ALL_FIRST && id <= HIT_HOME_ALL_LAST) {
        unsigned shelf = (unsigned)(id - HIT_HOME_ALL_FIRST);

        if (shelf == 7) {
            scene_open_section(scene, BROWSE_SAVED_ALBUMS);
        } else if (shelf == 6 && !scene_home_made_for_you(view)) {
            scene_open_section(scene, BROWSE_PLAYLISTS);
        } else {
            scene_record_route(scene, &(SceneRoute){.home = true, .home_page = shelf + 1});
            scene->home_page = shelf + 1;
            scene->category_list = false;
            scene->main_scroll = (Scroll){0};
            scene->entrance = 1;
        }

        return;
    }

    if (id >= HIT_CARD_FIRST && id <= HIT_CARD_LAST) {
        unsigned card_index = (unsigned)(id - HIT_CARD_FIRST);
        const CatalogItem *item = scene_home_item(view, card_index);

        if (item) {
            unsigned shelf = card_index / HOME_SHELF_COLUMNS;

            if (shelf == 0) {
                scene_open_custom_mix(scene, card_index % HOME_SHELF_COLUMNS, item);
            } else if ((shelf == 1 || shelf == 2) && item->kind != ITEM_PLAYLIST) {
                scene_open_song_radio(scene, item);
            } else if (item->kind == ITEM_TRACK) {
                app_play_track(item);
            } else {
                scene_open_collection(scene, item);
            }
        }

        return;
    }

    if (id >= HIT_PANEL_RECENT_FIRST && id <= HIT_PANEL_RECENT_LAST) {
        unsigned index = (unsigned)(id - HIT_PANEL_RECENT_FIRST);

        if (index < view->recent_count) {
            if (view->recent[index].kind == ITEM_TRACK) {
                app_play_track(&view->recent[index]);
            } else {
                scene_open_collection(scene, &view->recent[index]);
            }
        }

        return;
    }

    if (id >= HIT_POPULAR_FIRST && id <= HIT_POPULAR_LAST) {
        unsigned index = (unsigned)(id - HIT_POPULAR_FIRST);
        scene->popular_selected = index;

        if (scene->double_click) {
            app_play_popular(index);
        }

        return;
    }

    if (id >= HIT_DISC_ALL && id <= HIT_DISC_SINGLES) {
        static const char *groups[] = {NULL, "album", "single"};
        app_filter_discography(groups[id - HIT_DISC_ALL]);
        return;
    }

    if (id >= HIT_DEVICE_FIRST && id <= HIT_DEVICE_LAST) {
        app_transfer_to((int)(id - HIT_DEVICE_FIRST));
        return;
    }

    switch (id) {
    case HIT_BACK:
    case HIT_FORWARD: {
        if ((id == HIT_BACK && !scene->history_index) ||
            (id == HIT_FORWARD && scene->history_index + 1 >= scene->history_count)) {
            return;
        }

        unsigned next = id == HIT_BACK ? scene->history_index - 1 : scene->history_index + 1;
        if (scene->home) {
            scene->history[scene->history_index].home_offset = scene->main_scroll.offset;
        }

        const SceneRoute *route = &scene->history[next];
        scene->restoring_route = true;

        if (route->home) {
            scene->home = true;
            scene->profile_playlists_full = false;
            scene->pending_browse = false;
            scene->search_due = 0;
            scene->home_page = route->home_page;
            scene->main_scroll = (Scroll){.offset = route->home_offset, .target = route->home_offset};
            scene->retain_content = false;
            scene->entrance = 1;
        } else if (route->kind == BROWSE_SEARCH) {
            copy_utf8(scene->query, sizeof(scene->query), route->query);
            scene->search_filter = route->filter;
            scene_search(scene);
        } else if (route->kind == BROWSE_ARTIST_LIKES) {
            scene_open_artist_likes(scene, &route->item);
        } else if (route->kind == BROWSE_SONG_RADIO) {
            scene_open_song_radio(scene, &route->item);
        } else if (route->kind == BROWSE_SETTINGS) {
            scene_open_local_page(scene, BROWSE_SETTINGS);
        } else if (route->kind == BROWSE_MIX_BUILDER) {
            scene_open_mix_builder(scene, view);
        } else if (profile_people_page(route->kind)) {
            scene_open_section_query(scene, route->kind, route->query[0] ? route->query : NULL);
        } else if (route->kind == BROWSE_PROFILE_PLAYLISTS && route->profile_playlists_full) {
            scene_open_section_query(scene, route->kind, route->query[0] ? route->query : NULL);
            scene->profile_playlists_full = true;
        } else if (route->kind == BROWSE_PROFILE_PLAYLISTS && route->query[0]) {
            scene_open_section_query(scene, route->kind, route->query);
        } else if (route->kind == BROWSE_TOP_ARTISTS || route->kind == BROWSE_TOP_TRACKS) {
            scene_open_section(scene, route->kind);
        } else if (route->item.id[0]) {
            scene_open_collection(scene, &route->item);
        } else {
            scene_open_section(scene, route->kind);
        }

        scene->category_list = route->category_list;
        scene->restoring_route = false;
        scene->history_index = next;
        return;
    }
    case HIT_OPEN:
        if (!scene->home && app_list_arrangeable(scene->section)) {
            bool arranged = view->list.sort != LIST_SORT_NONE || view->list.filter[0];

            if (scene->section == BROWSE_PLAYLIST_TRACKS && !arranged) {
                app_play_collection();
                return;
            }

            app_play_list();
            return;
        }

        if (scene->home) {
            if (view->authenticated) {
                app_action(ACTION_REFRESH);
            }

            if (!view->authenticated) {
                scene_activate(scene, view, HIT_ACCOUNT);
            }
        }

        if (!scene->home && scene->section == BROWSE_PLAYLIST_TRACKS && view->list.selected < 0) {
            app_play_collection();
            return;
        }

        if (!scene->home) {
            app_activate();
        }

        return;
    default:
        scene_activate_controls(scene, view, id);
        return;
    }
}
