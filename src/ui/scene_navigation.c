#include "scene_actions_internal.h"
#include "profile_people_scene.h"

#include <stdio.h>
#include <string.h>

void scene_record_route(Scene *scene, const SceneRoute *route) {
    if (scene->restoring_route) {
        return;
    }

    if (!scene->history_count) {
        scene->history[0] = (SceneRoute){.home = true};
        scene->history_count = 1;
    }

    SceneRoute *current = &scene->history[scene->history_index];

    if (scene->home && current->home) {
        current->home_offset = scene->main_scroll.offset;
    }

    if (current->home == route->home && current->home_page == route->home_page &&
        (route->home ||
         (current->kind == route->kind && current->filter == route->filter &&
          current->profile_playlists_full == route->profile_playlists_full &&
          !strcmp(current->query, route->query) && !strcmp(current->item.id, route->item.id)))) {
        return;
    }

    if (scene->history_index + 1 == SCENE_HISTORY_LIMIT) {
        memmove(scene->history, scene->history + 1, (SCENE_HISTORY_LIMIT - 1) * sizeof(*scene->history));
        scene->history_index -= 1;
    }

    scene->history[++scene->history_index] = *route;
    scene->history_count = scene->history_index + 1;
}

void scene_open_section_query(Scene *scene, BrowseKind kind, const char *query) {
    scene->search_due = 0;
    scene->search_history_open = false;

    if (kind != BROWSE_QUEUE && !app_browse(kind, query)) {
        return;
    }

    if (kind == BROWSE_QUEUE) {
        app_action(ACTION_QUEUE);
    }

    SceneRoute route = {.kind = kind};

    if (query) {
        copy_utf8(route.query, sizeof(route.query), query);
    }

    scene_record_route(scene, &route);
    scene->category_list = false;
    scene->profile_playlists_full = false;
    scene->home = false;
    scene->last_click = HIT_NONE;
    scene->section = kind;
    scene->collection_artwork[0] = 0;
    scene->pending_browse = !profile_people_page(kind);
    scene->first_row = 0;
    scene->main_scroll = (Scroll){0};
    scene->popular_expanded = false;
    scene->popular_selected = 0;
    scene->entrance = 1;
    scene->retain_content = false;
    app_viewport(0);
}

void scene_open_section(Scene *scene, BrowseKind kind) {
    scene_open_section_query(scene, kind, NULL);
}

void scene_search_for(Scene *scene, const char *query, SearchFilter filter) {
    if (!query[0]) {
        return;
    }

    copy_utf8(scene->query, sizeof(scene->query), query);
    scene->search_filter = filter;
    scene_search(scene);
}

void scene_search(Scene *scene) {
    scene->search_due = 0;

    if (!app_search(scene->query, scene->search_filter)) {
        return;
    }

    SceneRoute route = {.kind = BROWSE_SEARCH, .filter = scene->search_filter};
    copy_utf8(route.query, sizeof(route.query), scene->query);
    scene_record_route(scene, &route);
    scene->home = false;
    scene->profile_playlists_full = false;
    scene->section = BROWSE_SEARCH;
    scene->collection_artwork[0] = 0;
    scene->pending_browse = true;
    scene->first_row = 0;
    scene->search_scroll = 0;
    scene->main_scroll = (Scroll){0};
    scene->entrance = 1;
    scene->retain_content = false;
    app_viewport(0);
}

void scene_open_collection(Scene *scene, const CatalogItem *item) {
    scene->search_due = 0;
    scene->search_history_open = false;
    BrowseRequest request;

    if (!item_browse_request(item, &request) || !app_open_item(item)) {
        return;
    }

    scene_record_route(scene, &(SceneRoute){.kind = request.kind, .item = *item});
    snprintf(scene->collection, sizeof(scene->collection), "%s", item->title);
    snprintf(scene->collection_artwork, sizeof(scene->collection_artwork), "%s", item->artwork);
    scene->section = request.kind;
    scene->home = false;
    scene->profile_playlists_full = false;
    scene->pending_browse = true;
    scene->entrance = 1;
    scene->retain_content = false;
    app_viewport(0);
    scene->first_row = 0;
    scene->main_scroll = (Scroll){0};
    scene->popular_expanded = false;
    scene->popular_selected = 0;
    scene->last_click = HIT_NONE;
}

void scene_open_artist_likes(Scene *scene, const CatalogItem *artist) {
    if (!app_browse_artist_likes(artist)) {
        return;
    }

    scene_record_route(scene, &(SceneRoute){.kind = BROWSE_ARTIST_LIKES, .item = *artist});
    scene->section = BROWSE_ARTIST_LIKES;
    scene->home = false;
    scene->profile_playlists_full = false;
    scene->pending_browse = true;
    scene->first_row = 0;
    scene->main_scroll = (Scroll){0};
    scene->search_due = 0;
    scene->search_history_open = false;
    scene->retain_content = false;
    scene->entrance = 1;
}

void scene_open_local_page(Scene *scene, BrowseKind kind) {
    scene->search_due = 0;
    scene->search_history_open = false;
    scene_record_route(scene, &(SceneRoute){.kind = kind});
    scene->home = false;
    scene->profile_playlists_full = false;
    scene->last_click = HIT_NONE;
    scene->section = kind;
    scene->collection_artwork[0] = 0;
    scene->pending_browse = false;
    scene->first_row = 0;
    scene->main_scroll = (Scroll){0};
    scene->main_origin = 0;
    scene->main_row_height = 0;
    scene->main_columns = 0;
    scene->popular_expanded = false;
    scene->popular_selected = 0;
    scene->entrance = 1;
    scene->retain_content = false;
}

void scene_open_song_radio(Scene *scene, const CatalogItem *song) {
    if (!app_browse_song_radio(song)) {
        return;
    }

    scene_record_route(scene, &(SceneRoute){.kind = BROWSE_SONG_RADIO, .item = *song});
    scene->section = BROWSE_SONG_RADIO;
    scene->home = false;
    scene->profile_playlists_full = false;
    scene->pending_browse = true;
    scene->first_row = 0;
    scene->main_scroll = (Scroll){0};
    scene->search_due = 0;
    scene->search_history_open = false;
    scene->last_click = HIT_NONE;
    scene->retain_content = false;
    scene->entrance = 1;

    if (!strncmp(song->title, "Daily Mix ", 10)) {
        copy_utf8(scene->collection, sizeof(scene->collection), song->title);
    } else {
        copy_utf8(scene->collection, sizeof(scene->collection) - sizeof(" Radio") + 1,
                  song->title[0] ? song->title : "Song");
        strcat(scene->collection, " Radio");
    }
    copy_utf8(scene->collection_artwork, sizeof(scene->collection_artwork), song->artwork);
}

void scene_open_custom_mix(Scene *scene, unsigned index, const CatalogItem *item) {
    if (!app_open_custom_mix(index)) {
        return;
    }

    scene_record_route(scene, &(SceneRoute){.kind = BROWSE_SONG_RADIO, .item = *item});
    scene->section = BROWSE_SONG_RADIO;
    scene->home = false;
    scene->profile_playlists_full = false;
    scene->pending_browse = false;
    scene->first_row = 0;
    scene->main_scroll = (Scroll){0};
    scene->search_due = 0;
    scene->search_history_open = false;
    scene->last_click = HIT_NONE;
    scene->retain_content = false;
    scene->entrance = 1;
    copy_utf8(scene->collection, sizeof(scene->collection), item->title);
    copy_utf8(scene->collection_artwork, sizeof(scene->collection_artwork), item->artwork);
}

void scene_open_profile_playlists(Scene *scene, const View *view) {
    if (view->list.request.kind != BROWSE_PROFILE_PLAYLISTS) {
        return;
    }

    SceneRoute route = {.kind = BROWSE_PROFILE_PLAYLISTS, .profile_playlists_full = true};

    if (view->list.request.query[0]) {
        copy_utf8(route.query, sizeof(route.query), view->list.request.query);
    }

    scene_record_route(scene, &route);
    scene->category_list = false;
    scene->search_due = 0;
    scene->search_history_open = false;
    scene->profile_playlists_full = true;
    scene->home = false;
    scene->pending_browse = false;
    scene->last_click = HIT_NONE;
    scene->section = BROWSE_PROFILE_PLAYLISTS;
    scene->collection_artwork[0] = 0;
    scene->first_row = 0;
    scene->main_scroll = (Scroll){0};
    scene->main_origin = 0;
    scene->main_row_height = 0;
    scene->main_columns = 0;
    scene->entrance = 1;
    scene->retain_content = false;
    app_viewport(0);
}

static void reset_library_scroll(Scene *scene) {
    scene->library_scroll = (Scroll){0};
    scene->library_first = 0;
}

static void reset_library_filter(Scene *scene) {
    scene->library_filter[0] = 0;
    scene->library_filter_input = (InputState){0};
    reset_library_scroll(scene);
}

void scene_activate_navigation(Scene *scene, const View *view, HitId id) {
    switch (id) {
    case HIT_ARTIST_LIKES: {
        CatalogItem artist = view->details.item;

        if (!spotify_id_valid(artist.id)) {
            artist.kind = ITEM_ARTIST;
            copy_utf8(artist.id, sizeof(artist.id), view->list.request.id);
            copy_utf8(artist.title, sizeof(artist.title), view->list.request.title);
            copy_utf8(artist.artwork, sizeof(artist.artwork), view->list.request.artwork);
        }

        scene_open_artist_likes(scene, &artist);
        return;
    }
    case HIT_HOME_HISTORY:
        app_connect();
        return;
    case HIT_TOP_HOME:
        scene->search_due = 0;
        app_action(ACTION_HOME);

        if (scene->home && !scene->home_page && !scene->pending_browse) {
            return;
        }

        scene_record_route(scene, &(SceneRoute){.home = true});
        scene->home_page = 0;
        scene->profile_playlists_full = false;
        scene->home = true;
        scene->pending_browse = false;
        scene->main_scroll = (Scroll){0};
        scene->home_scroll = 0;
        scene->entrance = 1;
        scene->retain_content = false;
        return;
    case HIT_TRACKS:
        scene_open_section(scene, BROWSE_SAVED_TRACKS);
        return;
    case HIT_ARTISTS:
        scene_open_section(scene, BROWSE_FOLLOWED_ARTISTS);
        return;
    case HIT_ALBUMS:
        scene_open_section(scene, BROWSE_SAVED_ALBUMS);
        return;
    case HIT_PLAYLISTS:
        scene_open_section(scene, BROWSE_PLAYLISTS);
        return;
    case HIT_LIBRARY_COLLAPSE:
        scene->library_collapsed = !scene->library_collapsed;
        scene_save_layout(scene);
        return;
    case HIT_LIBRARY_SEARCH_TOGGLE:
        scene->library_search_open = !scene->library_search_open;

        if (scene->library_search_open) {
            scene->focus = HIT_LIBRARY_FILTER;
        } else {
            reset_library_filter(scene);

            if (scene->focus == HIT_LIBRARY_FILTER) {
                scene->focus = HIT_NONE;
            }

            app_library_filter("");
        }

        return;
    case HIT_LIBRARY_FILTER_CLEAR:
        if (scene->library_filter[0]) {
            reset_library_filter(scene);
            app_library_filter("");
        } else {
            scene->library_search_open = false;

            if (scene->focus == HIT_LIBRARY_FILTER) {
                scene->focus = HIT_NONE;
            }
        }

        return;
    case HIT_LIBRARY_SORT:
        reset_library_scroll(scene);
        app_library_sort((LibrarySort)((view->library_sort + 1) % 3));
        return;
    case HIT_LIBRARY_BY_YOU:
        reset_library_scroll(scene);
        app_library_by_you(!view->library_by_you);
        return;
    default:
        return;
    }
}
