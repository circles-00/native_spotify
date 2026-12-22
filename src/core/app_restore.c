#include "app_session_internal.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool valid_saved_media_uri(const char *uri) {
    if (!strncmp(uri, "spotify:track:", 14) && spotify_id_valid(uri + 14)) {
        return true;
    }

    return !strncmp(uri, "spotify:episode:", 16) && spotify_id_valid(uri + 16);
}

void app_sync_startup_intro_locked(void) {
    if (app_state.startup_home_done && app_state.startup_library_done) {
        app_state.view.loading_intro = false;
    }
}

void app_save_playback_locked(bool force) {
    uint64_t now = platform_milliseconds();

    if (!force && app_state.playback_saved_ms && now - app_state.playback_saved_ms < 5000) {
        return;
    }

    const Playback *pb = &app_state.view.playback;

    if (!pb->uri[0] && !app_state.view.queue.count && !app_state.up_next_count && pb->volume_percent < 0 &&
        !pb->shuffle && pb->repeat == REPEAT_OFF) {
        return;
    }

    char path[PLATFORM_PATH_CAPACITY];

    if (!app_data_file_path("session-playback.json", path)) {
        return;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    if (!root) {
        yyjson_mut_doc_free(doc);
        return;
    }

    uint64_t elapsed =
        now >= app_state.view.playback_received_ms ? now - app_state.view.playback_received_ms : 0;
    unsigned pos = player_position(pb, elapsed);

    yyjson_mut_obj_add_str(doc, root, "uri", pb->uri);
    yyjson_mut_obj_add_str(doc, root, "context_uri", pb->context_uri);
    yyjson_mut_obj_add_str(doc, root, "title", pb->title);
    yyjson_mut_obj_add_str(doc, root, "artist", pb->artist);
    yyjson_mut_obj_add_str(doc, root, "artist_id", pb->artist_id);
    yyjson_mut_obj_add_str(doc, root, "album", pb->album);
    yyjson_mut_obj_add_str(doc, root, "album_id", pb->album_id);
    yyjson_mut_obj_add_str(doc, root, "artwork", pb->artwork);
    yyjson_mut_obj_add_uint(doc, root, "position_ms", pos);
    yyjson_mut_obj_add_uint(doc, root, "duration_ms", pb->duration_ms);
    yyjson_mut_obj_add_bool(doc, root, "shuffle", pb->shuffle);
    yyjson_mut_obj_add_uint(doc, root, "repeat", (unsigned)pb->repeat);
    yyjson_mut_obj_add_sint(doc, root, "volume_percent", pb->volume_percent);

    if (spotify_id_valid(app_state.search_radio_seed.id)) {
        yyjson_mut_val *seed = yyjson_mut_obj(doc);
        if (seed) {
            yyjson_mut_obj_add_str(doc, seed, "id", app_state.search_radio_seed.id);
            yyjson_mut_obj_add_str(doc, seed, "title", app_state.search_radio_seed.title);
            yyjson_mut_obj_add_str(doc, seed, "detail", app_state.search_radio_seed.detail);
            yyjson_mut_obj_add_str(doc, seed, "artwork", app_state.search_radio_seed.artwork);
            yyjson_mut_obj_add_val(doc, root, "search_radio_seed", seed);
        }
    }

    app_up_next_save_locked(doc, root);
    app_queue_playlist_save_locked(doc, root);
    yyjson_mut_val *qarr = yyjson_mut_arr(doc);

    if (qarr) {
        for (unsigned i = 0; i < app_state.view.queue.count && i < QUEUE_LIMIT; ++i) {
            const CatalogItem *item = &app_state.view.queue.items[i];

            if (!spotify_id_valid(item->id)) {
                continue;
            }

            yyjson_mut_val *entry = yyjson_mut_obj(doc);

            if (!entry) {
                continue;
            }

            yyjson_mut_obj_add_uint(doc, entry, "kind", (unsigned)item->kind);
            yyjson_mut_obj_add_str(doc, entry, "id", item->id);
            yyjson_mut_obj_add_str(doc, entry, "title", item->title);
            yyjson_mut_obj_add_str(doc, entry, "detail", item->detail);
            yyjson_mut_obj_add_str(doc, entry, "artist_id", item->artist_id);
            yyjson_mut_obj_add_str(doc, entry, "album_id", item->album_id);
            yyjson_mut_obj_add_str(doc, entry, "album_title", item->album_title);
            yyjson_mut_obj_add_str(doc, entry, "artwork", item->artwork);
            yyjson_mut_obj_add_uint(doc, entry, "duration_ms", item->duration_ms);
            yyjson_mut_obj_add_bool(doc, entry, "duration_known", item->duration_known);
            yyjson_mut_obj_add_bool(doc, entry, "playable", item->playable);
            yyjson_mut_obj_add_bool(doc, entry, "explicit", item->explicit_content);
            yyjson_mut_arr_append(qarr, entry);
        }

        yyjson_mut_obj_add_val(doc, root, "queue", qarr);
    }

    char *text = yyjson_mut_write(doc, 0, NULL);

    if (text && platform_write_file(path, text)) {
        app_state.playback_saved_ms = now;
    }

    free(text);
    yyjson_mut_doc_free(doc);
}

void app_clear_saved_playback(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (app_data_file_path("session-playback.json", path)) {
        platform_write_file(path, "{}");
    }
}

void app_load_saved_playback_locked(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (!app_data_file_path("session-playback.json", path) || !platform_file_exists(path)) {
        return;
    }

    char *text = malloc(128 * 1024);

    if (!text) {
        return;
    }

    if (platform_read_file(path, text, 128 * 1024)) {
        yyjson_doc *doc = yyjson_read(text, strlen(text), 0);
        yyjson_val *root = yyjson_doc_get_root(doc);

        if (yyjson_is_obj(root)) {
            app_up_next_restore_locked(root);
            app_queue_playlist_restore_locked(root);
            Playback pb;
            playback_reset(&pb);
            const char *uri = yyjson_get_str(yyjson_obj_get(root, "uri"));
            const char *ctx = yyjson_get_str(yyjson_obj_get(root, "context_uri"));
            const char *title = yyjson_get_str(yyjson_obj_get(root, "title"));
            const char *artist = yyjson_get_str(yyjson_obj_get(root, "artist"));
            const char *artist_id = yyjson_get_str(yyjson_obj_get(root, "artist_id"));
            const char *album = yyjson_get_str(yyjson_obj_get(root, "album"));
            const char *album_id = yyjson_get_str(yyjson_obj_get(root, "album_id"));
            const char *artwork = yyjson_get_str(yyjson_obj_get(root, "artwork"));
            yyjson_val *pos_v = yyjson_obj_get(root, "position_ms");
            yyjson_val *dur_v = yyjson_obj_get(root, "duration_ms");
            yyjson_val *rep_v = yyjson_obj_get(root, "repeat");
            yyjson_val *vol_v = yyjson_obj_get(root, "volume_percent");

            if (uri && valid_saved_media_uri(uri)) {
                copy_utf8(pb.uri, sizeof(pb.uri), uri);
            }

            if (ctx) {
                copy_utf8(pb.context_uri, sizeof(pb.context_uri), ctx);
            }

            if (pb.uri[0] && title) {
                copy_utf8(pb.title, sizeof(pb.title), title);
            }

            if (pb.uri[0] && artist) {
                copy_utf8(pb.artist, sizeof(pb.artist), artist);
            }

            if (artist_id && spotify_id_valid(artist_id)) {
                copy_utf8(pb.artist_id, sizeof(pb.artist_id), artist_id);
            }

            if (pb.uri[0] && album) {
                copy_utf8(pb.album, sizeof(pb.album), album);
            }

            if (album_id && spotify_id_valid(album_id)) {
                copy_utf8(pb.album_id, sizeof(pb.album_id), album_id);
            }

            if (artwork && artwork_url_valid(artwork)) {
                copy_utf8(pb.artwork, sizeof(pb.artwork), artwork);
            }

            pb.duration_ms = yyjson_is_uint(dur_v) && yyjson_get_uint(dur_v) <= UINT32_MAX
                                 ? (unsigned)yyjson_get_uint(dur_v)
                                 : 0;
            pb.position_ms = yyjson_is_uint(pos_v) && yyjson_get_uint(pos_v) <= UINT32_MAX
                                 ? (unsigned)yyjson_get_uint(pos_v)
                                 : 0;

            if (pb.duration_ms > 0 && pb.position_ms > pb.duration_ms) {
                pb.position_ms = pb.duration_ms;
            }

            pb.position_known = pb.uri[0] && pb.duration_ms > 0;
            pb.shuffle = yyjson_is_true(yyjson_obj_get(root, "shuffle"));

            if (yyjson_is_uint(rep_v) && yyjson_get_uint(rep_v) <= (uint64_t)REPEAT_TRACK) {
                pb.repeat = (RepeatMode)yyjson_get_uint(rep_v);
            }

            if (yyjson_is_int(vol_v) && yyjson_get_sint(vol_v) >= 0 && yyjson_get_sint(vol_v) <= 100) {
                pb.volume_percent = (int)yyjson_get_sint(vol_v);
            }

            Queue restored_q = {0};
            yyjson_val *qarr = yyjson_obj_get(root, "queue");

            for (size_t i = 0; i < yyjson_arr_size(qarr) && restored_q.count < QUEUE_LIMIT; ++i) {
                yyjson_val *entry = yyjson_arr_get(qarr, i);
                const char *id = yyjson_get_str(yyjson_obj_get(entry, "id"));
                const char *qtitle = yyjson_get_str(yyjson_obj_get(entry, "title"));

                if (!spotify_id_valid(id) || !qtitle) {
                    continue;
                }

                CatalogItem *item = &restored_q.items[restored_q.count++];
                *item = (CatalogItem){0};
                yyjson_val *k_v = yyjson_obj_get(entry, "kind");
                item->kind =
                    yyjson_is_uint(k_v) && yyjson_get_uint(k_v) == ITEM_EPISODE ? ITEM_EPISODE : ITEM_TRACK;
                snprintf(item->id, sizeof(item->id), "%s", id);
                copy_utf8(item->title, sizeof(item->title), qtitle);
                const char *qd = yyjson_get_str(yyjson_obj_get(entry, "detail"));
                const char *qaid = yyjson_get_str(yyjson_obj_get(entry, "artist_id"));
                const char *qalbid = yyjson_get_str(yyjson_obj_get(entry, "album_id"));
                const char *qalbt = yyjson_get_str(yyjson_obj_get(entry, "album_title"));
                const char *qart = yyjson_get_str(yyjson_obj_get(entry, "artwork"));
                copy_utf8(item->detail, sizeof(item->detail), qd ? qd : "");
                if (qaid && spotify_id_valid(qaid)) {
                    snprintf(item->artist_id, sizeof(item->artist_id), "%s", qaid);
                }
                if (qalbid && spotify_id_valid(qalbid)) {
                    snprintf(item->album_id, sizeof(item->album_id), "%s", qalbid);
                }
                copy_utf8(item->album_title, sizeof(item->album_title), qalbt ? qalbt : "");
                if (qart && artwork_url_valid(qart)) {
                    copy_utf8(item->artwork, sizeof(item->artwork), qart);
                }
                yyjson_val *qdur = yyjson_obj_get(entry, "duration_ms");
                item->duration_ms = yyjson_is_uint(qdur) && yyjson_get_uint(qdur) <= UINT32_MAX
                                        ? (unsigned)yyjson_get_uint(qdur)
                                        : 0;
                item->duration_known = yyjson_is_true(yyjson_obj_get(entry, "duration_known"));
                item->playable = !yyjson_is_false(yyjson_obj_get(entry, "playable"));
                item->explicit_content = yyjson_is_true(yyjson_obj_get(entry, "explicit"));
            }

            restored_q.received = restored_q.count;

            yyjson_val *seed = yyjson_obj_get(root, "search_radio_seed");
            const char *sid = yyjson_get_str(yyjson_obj_get(seed, "id"));

            if (spotify_id_valid(sid)) {
                app_state.restored_radio_seed = true;
                app_state.search_radio_seed = (CatalogItem){.kind = ITEM_TRACK, .playable = true};
                copy_utf8(app_state.search_radio_seed.id, sizeof(app_state.search_radio_seed.id), sid);
                const char *st = yyjson_get_str(yyjson_obj_get(seed, "title"));
                const char *sd = yyjson_get_str(yyjson_obj_get(seed, "detail"));
                const char *sa = yyjson_get_str(yyjson_obj_get(seed, "artwork"));
                copy_utf8(app_state.search_radio_seed.title, sizeof(app_state.search_radio_seed.title),
                          st ? st : "");
                copy_utf8(app_state.search_radio_seed.detail, sizeof(app_state.search_radio_seed.detail),
                          sd ? sd : "");
                copy_utf8(app_state.search_radio_seed.artwork, sizeof(app_state.search_radio_seed.artwork),
                          sa ? sa : "");
            }

            bool meaningful = pb.uri[0] || restored_q.count > 0 || pb.shuffle || pb.repeat != REPEAT_OFF ||
                              pb.volume_percent >= 0;

            if (meaningful) {
                app_state.view.playback = pb;
                app_state.view.playback_received_ms = platform_milliseconds();
                ++app_state.view.playback_revision;
                // Queues saved before repeats were trimmed can still hold one song over and over.
                queue_trim_repeats(&restored_q);
                app_state.view.queue = restored_q;
                app_state.restored_pending = true;
                app_state.restored_controls_synced = false;
            }
        }

        yyjson_doc_free(doc);
    }

    free(text);
}
