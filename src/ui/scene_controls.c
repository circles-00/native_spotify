#include "scene_actions_internal.h"
#include "builder_scene.h"
#include "panel_chat.h"
#include "panel_scene.h"
#include "platform.h"
#include "profile_scene.h"
#include "ui.h"

#include <string.h>

void scene_open_mix_builder(Scene *scene, const View *view) {
    scene_open_local_page(scene, BROWSE_MIX_BUILDER);
    builder_scene_ensure_draft(scene, view);
}

static void open_player_artist(Scene *scene, const View *view) {
    scene->lyrics_fullscreen = false;
    scene->player_bar_reveal = 1.0f;
    scene->player_bar_hide_at = 0;

    if (spotify_id_valid(view->playback.artist_id)) {
        CatalogItem artist = {.kind = ITEM_ARTIST};
        copy_utf8(artist.id, sizeof(artist.id), view->playback.artist_id);
        copy_utf8(artist.title, sizeof(artist.title), view->playback.artist);
        scene_open_collection(scene, &artist);
        return;
    }

    scene_search_for(scene, view->playback.artist, SEARCH_ARTISTS);
}

static void open_player_album(Scene *scene, const View *view) {
    scene->lyrics_fullscreen = false;
    scene->player_bar_reveal = 1.0f;
    scene->player_bar_hide_at = 0;

    if (spotify_id_valid(view->playback.album_id)) {
        CatalogItem album = {.kind = ITEM_ALBUM};
        copy_utf8(album.id, sizeof(album.id), view->playback.album_id);
        copy_utf8(album.title, sizeof(album.title),
                  view->playback.album[0] ? view->playback.album : view->playback.title);
        copy_utf8(album.detail, sizeof(album.detail), view->playback.artist);
        copy_utf8(album.artwork, sizeof(album.artwork), view->playback.artwork);
        scene_open_collection(scene, &album);
        return;
    }

    scene_search_for(scene, view->playback.album, SEARCH_ALBUMS);
}

static void open_preview_person(Scene *scene, const View *view, ProfilePeopleKind kind, unsigned index) {
    const char *target = profile_scene_target(view);
    ProfilePerson people[6];
    unsigned count = app_profile_previews_people(kind, target, people, 6);

    if (index >= count) {
        return;
    }

    const ProfilePerson *person = &people[index];

    if (person->kind == PROFILE_PERSON_ARTIST || person->kind == PROFILE_PERSON_PLAYLIST) {
        CatalogItem item = {.kind = person->kind == PROFILE_PERSON_ARTIST ? ITEM_ARTIST : ITEM_PLAYLIST};
        copy_utf8(item.id, sizeof(item.id), person->user);
        copy_utf8(item.title, sizeof(item.title), person->name);
        copy_utf8(item.artwork, sizeof(item.artwork), person->image);
        scene_open_collection(scene, &item);
        return;
    }

    scene_open_section_query(scene, BROWSE_PROFILE_PLAYLISTS, person->user);
}

void scene_activate_controls(Scene *scene, const View *view, HitId id) {
    if (id >= HIT_PROFILE_TOP_ARTIST_FIRST && id <= HIT_PROFILE_TOP_ARTIST_LAST) {
        unsigned index = (unsigned)(id - HIT_PROFILE_TOP_ARTIST_FIRST);
        const CatalogItem *item = app_profile_top_artist(index);

        if (item) {
            scene_open_collection(scene, item);
        }

        return;
    }

    if (id >= HIT_PROFILE_TOP_TRACK_FIRST && id <= HIT_PROFILE_TOP_TRACK_LAST) {
        unsigned index = (unsigned)(id - HIT_PROFILE_TOP_TRACK_FIRST);
        const CatalogItem *item = app_profile_top_track(index);

        if (item) {
            app_open_item(item);
        }

        return;
    }

    if (id >= HIT_PROFILE_PLAYLIST_FIRST && id <= HIT_PROFILE_PLAYLIST_LAST) {
        unsigned index = (unsigned)(id - HIT_PROFILE_PLAYLIST_FIRST);
        const CatalogItem *item = index < view->list.count ? list_row(&view->list, index) : NULL;

        if (item) {
            app_select((int)index);
            scene_open_collection(scene, item);
        }

        return;
    }

    if (id >= HIT_PROFILE_FOLLOWER_FIRST && id <= HIT_PROFILE_FOLLOWER_LAST) {
        open_preview_person(scene, view, PROFILE_PEOPLE_FOLLOWERS,
                            (unsigned)(id - HIT_PROFILE_FOLLOWER_FIRST));
        return;
    }

    if (id >= HIT_PROFILE_FOLLOWING_FIRST && id <= HIT_PROFILE_FOLLOWING_LAST) {
        open_preview_person(scene, view, PROFILE_PEOPLE_FOLLOWING,
                            (unsigned)(id - HIT_PROFILE_FOLLOWING_FIRST));
        return;
    }

    switch (id) {
    case HIT_DISMISS_ANNOUNCEMENT:
        app_dismiss_announcement(view->announcement.key);
        return;

    case HIT_DISMISS_STATUS:
        app_dismiss_status(view);
        return;

    case HIT_SEARCH:
        scene->search_history_open = true;
        return;
    case HIT_SEARCH_CLEAR:
        scene->query[0] = 0;
        scene->search_input = (InputState){0};
        scene->select_all = false;
        scene->input_click_pending = false;
        scene->focus = HIT_SEARCH;
        scene_query_changed(scene);
        scene->search_history_open = true;
        return;
    case HIT_PLAYER_LIKE:
        if (!strncmp(view->playback.uri, "spotify:track:", 14)) {
            CatalogItem song = {.kind = ITEM_TRACK, .liked = view->playback_liked, .playable = true};
            copy_utf8(song.id, sizeof(song.id), view->playback.uri + 14);
            copy_utf8(song.title, sizeof(song.title), view->playback.title);
            copy_utf8(song.detail, sizeof(song.detail), view->playback.artist);
            copy_utf8(song.artwork, sizeof(song.artwork), view->playback.artwork);
            app_toggle_song_like(&song);
        }

        return;
    case HIT_DETAIL_PLAY:
        app_play_collection();
        return;
    case HIT_DETAIL_SHUFFLE:
        app_action(ACTION_SHUFFLE);
        return;
    case HIT_DETAIL_SAVE:
        if (view->details.permission_required) {
            app_connect();
            return;
        }

        app_toggle_collection_saved();
        return;
    case HIT_DETAIL_LINK:
        app_open_collection_link();
        return;
    case HIT_DETAIL_ARTIST:
        scene_open_collection(scene, &view->details.artist);
        return;
    case HIT_PROFILE_FOLLOWERS:
    case HIT_PROFILE_FOLLOWING: {
        const char *target =
            view->list.request.kind == BROWSE_PROFILE_PLAYLISTS && view->list.request.query[0]
                ? view->list.request.query
                : NULL;
        scene_open_section_query(
            scene, id == HIT_PROFILE_FOLLOWERS ? BROWSE_PROFILE_FOLLOWERS : BROWSE_PROFILE_FOLLOWING, target);
        return;
    }
    case HIT_PROFILE_FILTER_ALL:
    case HIT_PROFILE_FILTER_ARTISTS:
    case HIT_PROFILE_FILTER_FRIENDS: {
        ProfilePeopleFilter filter = id == HIT_PROFILE_FILTER_ARTISTS   ? PROFILE_PEOPLE_FILTER_ARTISTS
                                     : id == HIT_PROFILE_FILTER_FRIENDS ? PROFILE_PEOPLE_FILTER_FRIENDS
                                                                        : PROFILE_PEOPLE_FILTER_ALL;

        if (app_profile_people_set_filter(filter)) {
            scene->main_scroll = (Scroll){0};
            scene->first_row = 0;
            app_viewport(0);
        }

        return;
    }
    case HIT_PROFILE_COUNT_PLAYLISTS: {
        uint64_t now = platform_milliseconds();
        scroll_to(&scene->main_scroll, scene->profile_playlists_y, now, true);
        scene->last_ms = now;

        if (scene->main_scroll.active) {
            scene->animating = true;
        }

        return;
    }
    case HIT_PROFILE_SHOW_ALL_TOP_ARTISTS:
        scene_open_section(scene, BROWSE_TOP_ARTISTS);
        return;
    case HIT_PROFILE_SHOW_ALL_TOP_TRACKS:
        scene_open_section(scene, BROWSE_TOP_TRACKS);
        return;
    case HIT_PROFILE_SHOW_ALL_PLAYLISTS:
        scene_open_profile_playlists(scene, view);
        return;
    case HIT_PROFILE_SHOW_ALL_FOLLOWERS:
    case HIT_PROFILE_SHOW_ALL_FOLLOWING: {
        const char *target =
            view->list.request.kind == BROWSE_PROFILE_PLAYLISTS && view->list.request.query[0]
                ? view->list.request.query
                : NULL;
        scene_open_section_query(
            scene, id == HIT_PROFILE_SHOW_ALL_FOLLOWERS ? BROWSE_PROFILE_FOLLOWERS : BROWSE_PROFILE_FOLLOWING,
            target);
        return;
    }
    case HIT_DETAIL_ALL:
        scene->popular_expanded = !scene->popular_expanded;
        return;
    case HIT_QUEUE:
        panel_scene_toggle(scene, PANEL_QUEUE);
        return;
    case HIT_DEVICES:
        panel_scene_toggle(scene, PANEL_DEVICES);
        return;
    case HIT_PLAYING_ON:
        if (scene->panel != PANEL_DEVICES) {
            panel_scene_toggle(scene, PANEL_DEVICES);
        }

        return;
    case HIT_MUTE: {
        unsigned restore = scene->unmute_volume ? scene->unmute_volume : 50;

        if (scene->draft.volume > 0) {
            scene->unmute_volume = scene->draft.volume;
        }

        scene->draft.volume = scene->draft.volume > 0 ? 0 : restore;
        app_volume(scene->draft.volume);
        return;
    }
    case HIT_FRIENDS:
        panel_scene_toggle(scene, PANEL_FRIENDS);
        return;
    case HIT_CHAT:
        panel_scene_toggle(scene, PANEL_MESSAGES);
        return;
    case HIT_FRIENDS_CONNECT:
        if (view->friends.state == FRIENDS_LOADING && !view->friends.connected) {
            app_friends_cancel_login();
        } else if (view->friends.connected) {
            app_friends_refresh();
        } else {
            app_friends_login();
        }

        return;
    case HIT_FRIENDS_REFRESH:
        app_friends_refresh();
        return;
    case HIT_FRIENDS_DISCONNECT:
        scene->confirm_remove_open = true;
        scene->confirm_kind = CONFIRM_FRIENDS_DISCONNECT;
        return;
    case HIT_SETTING_FRIENDS:
        if (view->friends.state == FRIENDS_LOADING && !view->friends.connected) {
            app_friends_cancel_login();
        } else if (view->friends.connected) {
            scene->confirm_remove_open = true;
            scene->confirm_kind = CONFIRM_FRIENDS_DISCONNECT;
        } else {
            app_friends_login();
        }

        return;
    case HIT_MINI_PLAYER:
        scene->mini_player_open = !scene->mini_player_open;
        return;
    case HIT_LYRICS:
        panel_scene_toggle(scene, PANEL_LYRICS);
        return;
    case HIT_LYRICS_FULLSCREEN:
        scene->lyrics_fullscreen = !scene->lyrics_fullscreen;
        scene->lyric_layout_width = 0;
        scene->search_history_open = false;
        scene->search_due = 0;

        if (scene->lyrics_fullscreen && view->settings.lyrics_hide_player_bar) {
            scene->lyrics_hide_bar_enabled = true;
            scene->player_bar_hover = false;

            uint64_t now = scene->last_ms ? scene->last_ms : platform_milliseconds();
            scene->player_bar_hide_at = now + LYRICS_CHROME_IDLE_MS;
            scene->last_ms = now;
            scene->animating = true;
        } else {
            scene->player_bar_reveal = 1.0f;
            scene->player_bar_hide_at = 0;
            scene->player_bar_hover = false;
        }

        return;
    case HIT_LYRICS_FOLLOW:
        scene->lyrics_follow = true;
        scene->lyric_active = -2;
        return;
    case HIT_PANEL_CLOSE:
        panel_scene_toggle(scene, scene->panel);
        return;
    case HIT_PANEL_QUEUE:
        panel_scene_toggle(scene, PANEL_QUEUE);
        scene_open_section(scene, BROWSE_QUEUE);
        return;
    case HIT_PANEL_QUEUE_TAB:
    case HIT_PANEL_RECENT_TAB:
        scene->panel_recent = id == HIT_PANEL_RECENT_TAB;
        return;
    case HIT_PANEL_PLAY:
        app_action(ACTION_TOGGLE_PLAYBACK);
        return;
    case HIT_QUEUE_CLEAR:
        // Clearing removes songs other people may have added, so it asks first, as Spotify does.
        scene->confirm_remove_open = true;
        scene->confirm_kind = CONFIRM_QUEUE_CLEAR;
        scene->confirm_remove_id[0] = 0;
        scene->confirm_remove_title[0] = 0;
        return;
    case HIT_PANEL_PREVIOUS:
        app_action(ACTION_PREVIOUS);
        return;
    case HIT_PANEL_NEXT:
        app_action(ACTION_NEXT);
        return;
    case HIT_PLAYER_ARTIST:
        open_player_artist(scene, view);
        return;
    case HIT_PLAYER_SONG:
        open_player_album(scene, view);
        return;
    case HIT_ACCOUNT:
        if (view->authenticated) {
            scene->confirm_remove_open = true;
            scene->confirm_kind = CONFIRM_DISCONNECT;
            scene->confirm_remove_id[0] = 0;
            scene->confirm_remove_title[0] = 0;
            return;
        }

        if (app_set_client_id(scene->client_id)) {
            app_connect();
        }

        return;
    case HIT_DEV_DASHBOARD:
        app_open_developer_dashboard();
        return;
    case HIT_DEV_GUIDE:
        app_open_setup_guide();
        return;
    case HIT_COPY_REDIRECT:
        snprintf(scene->clipboard, sizeof(scene->clipboard), "%s", REDIRECT_URI);
        scene->clipboard_pending = true;
        scene->redirect_copied = true;
        return;
    case HIT_REFRESH:
        scene->refreshing = true;

        if (scene->refresh_spin == 0.0f) {
            scene->refresh_spin = 0.01f;
        }
        scene->animating = true;
        app_action(ACTION_REFRESH);
        return;
    case HIT_PREVIOUS:
        app_action(ACTION_PREVIOUS);
        return;
    case HIT_PLAY:
        app_action(ACTION_TOGGLE_PLAYBACK);
        return;
    case HIT_SHUFFLE:
        app_action(ACTION_SHUFFLE);
        return;
    case HIT_REPEAT:
        app_action(ACTION_REPEAT);
        return;
    case HIT_NEXT:
        app_action(ACTION_NEXT);
        return;
    case HIT_LIST_FILTER_CLEAR:
        scene->list_filter[0] = 0;
        scene->filter_input = (InputState){0};
        scene->select_all = false;
        scene->input_click_pending = false;
        scene->focus = HIT_LIST_FILTER;
        app_list_filter("");
        return;
    case HIT_SORT_INDEX:
    case HIT_SORT_TITLE:
    case HIT_SORT_ALBUM:
    case HIT_SORT_DURATION: {
        static const ListSort columns[] = {LIST_SORT_NONE, LIST_SORT_TITLE, LIST_SORT_ALBUM,
                                           LIST_SORT_DURATION};
        ListSort sort = columns[id - HIT_SORT_INDEX];

        if (sort != view->list.sort) {
            app_list_sort(sort, false);
            return;
        }

        app_list_sort(view->list.sort_descending ? LIST_SORT_NONE : sort, true);
        return;
    }
    case HIT_SETTING_SEARCH_RADIO:
        app_set_search_radio(!view->settings.search_radio);
        return;
    case HIT_SETTING_LYRICS_HIDE_BAR:
        app_set_lyrics_hide_player_bar(!view->settings.lyrics_hide_player_bar);
        return;
    case HIT_SETTING_FRAME_RATE_SMOOTH:
        app_set_frame_rate_mode(FRAME_RATE_SMOOTH);
        return;
    case HIT_SETTING_FRAME_RATE_LOW_POWER:
        app_set_frame_rate_mode(FRAME_RATE_LOW_POWER);
        return;
    case HIT_SETTING_REGEN_MIXES:
        app_regenerate_home_suggestions(HOME_CACHE_MIXES);
        return;
    case HIT_SETTING_REGEN_PLAYLISTS:
        app_regenerate_home_suggestions(HOME_CACHE_PLAYLISTS);
        return;
    case HIT_SETTING_REGEN_TRACKS:
        app_regenerate_home_suggestions(HOME_CACHE_TRACKS);
        return;
    case HIT_SETTING_REGEN_ALL:
        app_regenerate_home_suggestions(HOME_CACHE_ALL);
        return;
    case HIT_SETTING_SOURCE_AUTO:
    case HIT_SETTING_SOURCE_BUILTIN:
    case HIT_SETTING_SOURCE_SPOTIFY:
        app_set_rec_provider((int)(id - HIT_SETTING_SOURCE_AUTO));
        return;
    case HIT_LINK:
        app_open_link();
        return;
    case HIT_TRANSFER:
        if (view->engine != ENGINE_READY) {
            scene->setup_popup = true;
            return;
        }

        app_transfer();
        return;
    case HIT_SETUP_KEY:
        app_engine_dashboard();
        return;
    case HIT_SETUP_PASTE:
        ui_paste_engine_key();
        return;
    case HIT_SETUP_FORGET:
        app_engine_forget();
        return;
    case HIT_MIX_BUILDER:
        scene_open_mix_builder(scene, view);
        return;
    default:
        if (id >= HIT_FRIEND_PLAY_FIRST && id <= HIT_FRIEND_PLAY_LAST) {
            unsigned idx = scene->panel_first + (unsigned)(id - HIT_FRIEND_PLAY_FIRST);
            app_friends_play(idx);
            return;
        }

        if (id >= HIT_FRIEND_USER_FIRST && id <= HIT_FRIEND_USER_LAST) {
            unsigned idx = scene->panel_first + (unsigned)(id - HIT_FRIEND_USER_FIRST);

            if (idx < view->friends.count) {
                char uid[128];

                if (friends_profile_id(&view->friends.items[idx], uid, sizeof(uid))) {
                    scene_open_section_query(scene, BROWSE_PROFILE_PLAYLISTS,
                                             strcmp(uid, view->profile.id) ? uid : NULL);
                }
            }

            return;
        }

        if (id >= HIT_FRIEND_TRACK_FIRST && id <= HIT_FRIEND_TRACK_LAST) {
            unsigned idx = scene->panel_first + (unsigned)(id - HIT_FRIEND_TRACK_FIRST);

            if (idx < view->friends.count) {
                CatalogItem album = {0};

                if (friends_album_item(&view->friends.items[idx], &album)) {
                    scene_open_collection(scene, &album);
                } else {
                    app_friends_play(idx);
                }
            }

            return;
        }

        if (id >= HIT_FRIEND_ARTIST_FIRST && id <= HIT_FRIEND_ARTIST_LAST) {
            unsigned idx = scene->panel_first + (unsigned)(id - HIT_FRIEND_ARTIST_FIRST);

            if (idx < view->friends.count) {
                CatalogItem artist = {0};

                if (friends_artist_item(&view->friends.items[idx], &artist)) {
                    scene_open_collection(scene, &artist);
                }
            }

            return;
        }

        if (id >= HIT_FRIEND_CONTEXT_FIRST && id <= HIT_FRIEND_CONTEXT_LAST) {
            unsigned idx = scene->panel_first + (unsigned)(id - HIT_FRIEND_CONTEXT_FIRST);

            if (idx < view->friends.count) {
                CatalogItem ctx = {0};

                if (friends_context_item(&view->friends.items[idx], &ctx)) {
                    scene_open_collection(scene, &ctx);
                }
            }

            return;
        }

        if (panel_chat_activate(scene, view, id)) {
            return;
        }

        scene_activate_dialogs(scene, view, id);
        return;
    }
}
