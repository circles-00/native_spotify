#include "app_session_internal.h"
#include "rec_provider.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

bool app_join_data_path(char path[PLATFORM_PATH_CAPACITY], const char *dir, const char *name) {
    int length = snprintf(path, PLATFORM_PATH_CAPACITY, "%s/%s", dir, name);

    return length > 0 && length < PLATFORM_PATH_CAPACITY;
}

bool app_data_file_path(const char *name, char path[PLATFORM_PATH_CAPACITY]) {
    char dir[PLATFORM_PATH_CAPACITY];

    if (!platform_data_dir(dir, sizeof(dir))) {
        return false;
    }

    return app_join_data_path(path, dir, name);
}

#define APP_ZOOM_DEFAULT 100
#define APP_ZOOM_MIN 50
#define APP_ZOOM_MAX 300

static bool zoom_valid(int percent) {
    return percent >= APP_ZOOM_MIN && percent <= APP_ZOOM_MAX;
}

void app_load_settings(void) {
    app_state.view.settings = (AppSettings){.search_radio = true,
                                            .lyrics_hide_player_bar = true,
                                            .frame_rate_mode = FRAME_RATE_SMOOTH,
                                            .zoom_percent = APP_ZOOM_DEFAULT};
    char path[PLATFORM_PATH_CAPACITY];
    char text[4096];

    if (!app_data_file_path("settings.json", path) || !platform_read_file(path, text, sizeof(text))) {
        return;
    }

    yyjson_doc *doc = yyjson_read(text, strlen(text), 0);
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *search_radio = yyjson_obj_get(root, "search_radio");
    yyjson_val *lyrics_hide_player_bar = yyjson_obj_get(root, "lyrics_hide_player_bar");
    yyjson_val *library_width = yyjson_obj_get(root, "library_width");
    yyjson_val *library_collapsed = yyjson_obj_get(root, "library_collapsed");
    yyjson_val *panel_width = yyjson_obj_get(root, "panel_width");
    yyjson_val *client_id = yyjson_obj_get(root, "client_id");
    yyjson_val *rec_provider = yyjson_obj_get(root, "rec_provider");
    yyjson_val *frame_rate = yyjson_obj_get(root, "frame_rate");
    yyjson_val *zoom_percent = yyjson_obj_get(root, "zoom_percent");

    if (yyjson_is_bool(search_radio)) {
        app_state.view.settings.search_radio = yyjson_get_bool(search_radio);
    }

    if (yyjson_is_bool(lyrics_hide_player_bar)) {
        app_state.view.settings.lyrics_hide_player_bar = yyjson_get_bool(lyrics_hide_player_bar);
    }

    if (yyjson_is_num(library_width) && yyjson_get_num(library_width) >= 0 &&
        yyjson_get_num(library_width) < 4096) {
        app_state.view.settings.library_width = (float)yyjson_get_num(library_width);
    }

    if (yyjson_is_bool(library_collapsed)) {
        app_state.view.settings.library_collapsed = yyjson_get_bool(library_collapsed);
    }

    if (yyjson_is_num(panel_width) && yyjson_get_num(panel_width) >= 0 &&
        yyjson_get_num(panel_width) < 4096) {
        app_state.view.settings.panel_width = (float)yyjson_get_num(panel_width);
    }

    if (yyjson_is_str(client_id) && client_id_valid(yyjson_get_str(client_id))) {
        snprintf(app_state.view.settings.client_id, sizeof(app_state.view.settings.client_id), "%s",
                 yyjson_get_str(client_id));
    }

    if (yyjson_is_str(rec_provider)) {
        app_state.view.settings.rec_provider = (int)rec_provider_choice_parse(yyjson_get_str(rec_provider));
    }

    if (yyjson_is_str(frame_rate) && !strcmp(yyjson_get_str(frame_rate), "low_power")) {
        app_state.view.settings.frame_rate_mode = FRAME_RATE_LOW_POWER;
    }

    if (yyjson_is_int(zoom_percent) && zoom_valid((int)yyjson_get_int(zoom_percent))) {
        app_state.view.settings.zoom_percent = (int)yyjson_get_int(zoom_percent);
    }

    yyjson_doc_free(doc);
}

void app_save_settings_locked(void) {
    char path[PLATFORM_PATH_CAPACITY];
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    if (root) {
        yyjson_mut_obj_add_bool(doc, root, "search_radio", app_state.view.settings.search_radio);
        yyjson_mut_obj_add_bool(doc, root, "lyrics_hide_player_bar",
                                app_state.view.settings.lyrics_hide_player_bar);
        yyjson_mut_obj_add_real(doc, root, "library_width", app_state.view.settings.library_width);
        yyjson_mut_obj_add_bool(doc, root, "library_collapsed", app_state.view.settings.library_collapsed);
        yyjson_mut_obj_add_real(doc, root, "panel_width", app_state.view.settings.panel_width);
        yyjson_mut_obj_add_int(doc, root, "zoom_percent", app_state.view.settings.zoom_percent);
        yyjson_mut_obj_add_str(
            doc, root, "rec_provider",
            rec_provider_choice_name((RecProviderChoice)app_state.view.settings.rec_provider));
        yyjson_mut_obj_add_str(doc, root, "frame_rate",
                               app_state.view.settings.frame_rate_mode == FRAME_RATE_LOW_POWER ? "low_power"
                                                                                              : "smooth");

        if (client_id_valid(app_state.view.settings.client_id)) {
            yyjson_mut_obj_add_str(doc, root, "client_id", app_state.view.settings.client_id);
        }
    }

    char *text = yyjson_mut_write(doc, 0, NULL);

    if (text && app_data_file_path("settings.json", path)) {
        platform_write_file(path, text);
    }

    free(text);
    yyjson_mut_doc_free(doc);
}

static uint64_t next_usage_stamp_locked(void) {
    time_t now = time(NULL);
    uint64_t stamp = now > 0 ? (uint64_t)now * 1000u : 1u;

    if (stamp <= app_state.playlist_usage_clock) {
        stamp = ++app_state.playlist_usage_clock;
    } else {
        app_state.playlist_usage_clock = stamp;
    }

    return stamp;
}

static uint64_t playlist_usage_stamp_locked(const char *id) {
    if (!id || !id[0]) {
        return 0;
    }

    for (unsigned i = 0; i < app_state.playlist_usage_count; ++i) {
        if (!strcmp(app_state.playlist_usage[i].id, id)) {
            return app_state.playlist_usage[i].last_played;
        }
    }

    return 0;
}

void app_sort_playlists_locked(CatalogItem *items, unsigned count) {
    if (!items || count < 2) {
        return;
    }

    for (unsigned i = 1; i < count; ++i) {
        CatalogItem key = items[i];
        uint64_t stamp = key.kind == ITEM_PLAYLIST ? playlist_usage_stamp_locked(key.id) : 0;
        unsigned j = i;

        while (j > 0) {
            uint64_t prev =
                items[j - 1].kind == ITEM_PLAYLIST ? playlist_usage_stamp_locked(items[j - 1].id) : 0;

            if (prev >= stamp) {
                break;
            }

            items[j] = items[j - 1];
            --j;
        }

        items[j] = key;
    }
}

static void save_playlist_usage_locked(void) {
    char path[PLATFORM_PATH_CAPACITY];
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *rows = yyjson_mut_arr(doc);
    yyjson_mut_doc_set_root(doc, rows);

    for (unsigned i = 0; rows && i < app_state.playlist_usage_count; ++i) {
        yyjson_mut_val *entry = yyjson_mut_arr(doc);

        if (entry) {
            yyjson_mut_arr_add_str(doc, entry, app_state.playlist_usage[i].id);
            yyjson_mut_arr_add_uint(doc, entry, app_state.playlist_usage[i].last_played);
            yyjson_mut_arr_append(rows, entry);
        }
    }

    char *text = yyjson_mut_write(doc, 0, NULL);

    if (text && app_data_file_path("playlist-usage.json", path)) {
        platform_write_file(path, text);
    }

    free(text);
    yyjson_mut_doc_free(doc);
}

void app_load_playlist_usage(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (!app_data_file_path("playlist-usage.json", path) || !platform_file_exists(path)) {
        return;
    }

    char *text = malloc(64 * 1024);

    if (!text) {
        return;
    }

    if (platform_read_file(path, text, 64 * 1024)) {
        yyjson_doc *doc = yyjson_read(text, strlen(text), 0);
        yyjson_val *rows = yyjson_doc_get_root(doc);
        size_t total = yyjson_arr_size(rows);

        if (total > 1024) {
            total = 1024;
        }

        for (size_t i = 0; i < total; ++i) {
            yyjson_val *row = yyjson_arr_get(rows, i);
            const char *id = yyjson_get_str(yyjson_arr_get(row, 0));
            yyjson_val *stamp_val = yyjson_arr_get(row, 1);
            uint64_t stamp = yyjson_is_uint(stamp_val) ? yyjson_get_uint(stamp_val) : 0;

            if (!spotify_id_valid(id) || !stamp) {
                continue;
            }

            if (app_state.playlist_usage_count == app_state.playlist_usage_capacity) {
                unsigned cap = app_state.playlist_usage_capacity ? app_state.playlist_usage_capacity * 2 : 64;
                PlaylistUsage *grown = realloc(app_state.playlist_usage, cap * sizeof(*grown));

                if (!grown) {
                    break;
                }

                app_state.playlist_usage = grown;
                app_state.playlist_usage_capacity = cap;
            }

            bool duplicate = false;

            for (unsigned j = 0; j < app_state.playlist_usage_count; ++j) {
                if (!strcmp(app_state.playlist_usage[j].id, id)) {
                    if (stamp > app_state.playlist_usage[j].last_played) {
                        app_state.playlist_usage[j].last_played = stamp;
                    }

                    duplicate = true;
                    break;
                }
            }

            if (!duplicate) {
                PlaylistUsage *entry = &app_state.playlist_usage[app_state.playlist_usage_count++];
                snprintf(entry->id, sizeof(entry->id), "%s", id);
                entry->last_played = stamp;
            }

            if (stamp > app_state.playlist_usage_clock) {
                app_state.playlist_usage_clock = stamp;
            }
        }

        yyjson_doc_free(doc);
    }

    free(text);
}

void app_record_playlist_used_locked(const char *id) {
    if (!spotify_id_valid(id)) {
        return;
    }

    uint64_t stamp = next_usage_stamp_locked();
    unsigned index = app_state.playlist_usage_count;

    for (unsigned i = 0; i < app_state.playlist_usage_count; ++i) {
        if (!strcmp(app_state.playlist_usage[i].id, id)) {
            index = i;
            break;
        }
    }

    if (index == app_state.playlist_usage_count) {
        if (app_state.playlist_usage_count >= 1024) {
            index = app_state.playlist_usage_count - 1;

            for (unsigned i = 1; i < app_state.playlist_usage_count; ++i) {
                if (app_state.playlist_usage[i].last_played < app_state.playlist_usage[index].last_played) {
                    index = i;
                }
            }
        } else {
            if (app_state.playlist_usage_count == app_state.playlist_usage_capacity) {
                unsigned cap = app_state.playlist_usage_capacity ? app_state.playlist_usage_capacity * 2 : 64;
                PlaylistUsage *grown = realloc(app_state.playlist_usage, cap * sizeof(*grown));

                if (!grown) {
                    return;
                }

                app_state.playlist_usage = grown;
                app_state.playlist_usage_capacity = cap;
            }

            index = app_state.playlist_usage_count++;
        }
    }

    snprintf(app_state.playlist_usage[index].id, sizeof(app_state.playlist_usage[index].id), "%s", id);
    app_state.playlist_usage[index].last_played = stamp;
    snprintf(app_state.last_played_playlist_id, sizeof(app_state.last_played_playlist_id), "%s", id);
    save_playlist_usage_locked();

    if (app_state.playlists && app_state.view.playlists.count > 0) {
        app_sort_playlists_locked(app_state.playlists, app_state.view.playlists.count);
        ++app_state.view.playlists.revision;
    }

    if (app_state.collection && app_state.view.list.request.kind == BROWSE_PLAYLISTS &&
        app_state.view.list.count > 0) {
        app_sort_playlists_locked(app_state.collection, app_state.view.list.count);
        ++app_state.view.list.revision;
    }
}

bool app_set_search_radio(bool enabled) {
    platform_lock();
    bool changed = app_state.view.settings.search_radio != enabled;
    app_state.view.settings.search_radio = enabled;
    app_save_settings_locked();
    platform_unlock();

    if (changed) {
        app_wake();
    }

    return true;
}

bool app_set_lyrics_hide_player_bar(bool enabled) {
    platform_lock();
    bool changed = app_state.view.settings.lyrics_hide_player_bar != enabled;
    app_state.view.settings.lyrics_hide_player_bar = enabled;
    app_save_settings_locked();
    platform_unlock();

    if (changed) {
        app_wake();
    }

    return true;
}

bool app_set_rec_provider(int choice) {
    if (choice < 0 || choice >= REC_PROVIDER_CHOICE_COUNT) {
        return false;
    }

    platform_lock();
    RecProviderChoice previous = (RecProviderChoice)app_state.view.settings.rec_provider;
    bool changed = previous != (RecProviderChoice)choice;
    bool authenticated = app_state.view.authenticated;
    app_state.view.settings.rec_provider = choice;
    app_save_settings_locked();
    platform_unlock();

    if (changed) {
        if (authenticated &&
            rec_provider_allows_bridge(previous) != rec_provider_allows_bridge((RecProviderChoice)choice)) {
            app_regenerate_home_suggestions(HOME_CACHE_MIXES | HOME_CACHE_PLAYLISTS);
        }

        app_wake();
    }

    return true;
}

int app_frame_rate_mode(void) {
    platform_lock();
    int mode = app_state.view.settings.frame_rate_mode;
    platform_unlock();

    return mode == FRAME_RATE_LOW_POWER ? FRAME_RATE_LOW_POWER : FRAME_RATE_SMOOTH;
}

bool app_set_frame_rate_mode(int mode) {
    if (mode != FRAME_RATE_SMOOTH && mode != FRAME_RATE_LOW_POWER) {
        return false;
    }

    platform_lock();
    bool changed = app_state.view.settings.frame_rate_mode != mode;
    app_state.view.settings.frame_rate_mode = mode;
    app_save_settings_locked();
    platform_unlock();

    if (changed) {
        app_wake();
    }

    return true;
}

void app_set_layout(float library_width, bool library_collapsed, float panel_width) {
    platform_lock();
    AppSettings *settings = &app_state.view.settings;
    bool changed = settings->library_width != library_width ||
                   settings->library_collapsed != library_collapsed || settings->panel_width != panel_width;

    settings->library_width = library_width;
    settings->library_collapsed = library_collapsed;
    settings->panel_width = panel_width;

    if (changed) {
        app_save_settings_locked();
    }

    platform_unlock();
}

int app_zoom_percent(void) {
    platform_lock();
    int percent = app_state.view.settings.zoom_percent;
    platform_unlock();

    return zoom_valid(percent) ? percent : APP_ZOOM_DEFAULT;
}

void app_set_zoom_percent(int percent) {
    if (!zoom_valid(percent)) {
        return;
    }

    platform_lock();
    bool changed = app_state.view.settings.zoom_percent != percent;
    app_state.view.settings.zoom_percent = percent;

    if (changed) {
        app_save_settings_locked();
    }

    platform_unlock();
}

static bool history_path(char path[PLATFORM_PATH_CAPACITY]) {
    return app_data_file_path("search-history.json", path);
}

void app_load_search_history(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (!history_path(path) || !platform_file_exists(path)) {
        return;
    }

    char *text = malloc(32 * 1024);

    if (!text) {
        return;
    }

    if (platform_read_file(path, text, 32 * 1024)) {
        yyjson_doc *doc = yyjson_read(text, strlen(text), 0);
        yyjson_val *rows = yyjson_doc_get_root(doc);
        View *view = &app_state.view;

        for (size_t i = 0; i < yyjson_arr_size(rows) && view->search_history_count < SEARCH_HISTORY_LIMIT;
             ++i) {
            yyjson_val *row = yyjson_arr_get(rows, i);
            const char *id = yyjson_get_str(yyjson_arr_get(row, 0));
            const char *title = yyjson_get_str(yyjson_arr_get(row, 1));
            const char *artist = yyjson_get_str(yyjson_arr_get(row, 2));
            const char *art = yyjson_get_str(yyjson_arr_get(row, 3));
            bool duplicate = false;

            for (unsigned j = 0; id && j < view->search_history_count; ++j) {
                duplicate = duplicate || !strcmp(id, view->search_history[j].id);
            }

            if (!duplicate && spotify_id_valid(id) && title && artist && art) {
                CatalogItem *item = &view->search_history[view->search_history_count++];
                *item = (CatalogItem){.kind = ITEM_TRACK, .playable = true};
                copy_utf8(item->id, sizeof(item->id), id);
                copy_utf8(item->title, sizeof(item->title), title);
                copy_utf8(item->detail, sizeof(item->detail), artist);
                copy_utf8(item->artwork, sizeof(item->artwork), art);
            }
        }

        yyjson_doc_free(doc);
    }

    free(text);
}

static void save_search_history(void) {
    char path[PLATFORM_PATH_CAPACITY];
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *rows = yyjson_mut_arr(doc);
    yyjson_mut_doc_set_root(doc, rows);

    for (unsigned i = 0; rows && i < app_state.view.search_history_count; ++i) {
        const CatalogItem *item = &app_state.view.search_history[i];
        const char *fields[] = {item->id, item->title, item->detail, item->artwork};
        yyjson_mut_arr_append(rows, yyjson_mut_arr_with_str(doc, fields, 4));
    }

    char *text = yyjson_mut_write(doc, 0, NULL);

    if (text && history_path(path)) {
        platform_write_file(path, text);
    }

    free(text);
    yyjson_mut_doc_free(doc);
}

void app_search_history_add(const CatalogItem *item) {
    if (!item || item->kind != ITEM_TRACK || !spotify_id_valid(item->id)) {
        return;
    }

    platform_lock();
    View *view = &app_state.view;

    for (unsigned i = 0; i < view->search_history_count; ++i) {
        if (!strcmp(item->id, view->search_history[i].id)) {
            platform_unlock();
            return;
        }
    }

    if (view->search_history_count == SEARCH_HISTORY_LIMIT) {
        --view->search_history_count;
    }

    memmove(view->search_history + 1, view->search_history,
            view->search_history_count * sizeof(*view->search_history));
    view->search_history[0] = *item;
    ++view->search_history_count;
    save_search_history();
    platform_unlock();
    app_wake();
}

void app_search_history_remove(const char *id) {
    platform_lock();
    View *view = &app_state.view;

    for (unsigned i = 0; i < view->search_history_count; ++i) {
        if (!strcmp(id, view->search_history[i].id)) {
            --view->search_history_count;
            memmove(view->search_history + i, view->search_history + i + 1,
                    (view->search_history_count - i) * sizeof(*view->search_history));
            save_search_history();
            break;
        }
    }

    platform_unlock();
    app_wake();
}
