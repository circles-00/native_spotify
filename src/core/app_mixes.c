#include "app_content_internal.h"
#include "catalog.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "track_order.h"

static bool custom_home_path(char path[PLATFORM_PATH_CAPACITY]) {
    char dir[PLATFORM_PATH_CAPACITY];

    if (!platform_data_dir(dir, sizeof(dir))) {
        return false;
    }

    int length = snprintf(path, PLATFORM_PATH_CAPACITY, "%s/custom_home_mix.json", dir);
    return length > 0 && length < PLATFORM_PATH_CAPACITY;
}

static void save_custom_home_locked(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (!custom_home_path(path)) {
        return;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc) {
        return;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_val *mixes = yyjson_mut_arr(doc);

    for (unsigned i = 0; i < app_state.view.custom_home_count && i < HOME_SUGGESTION_LIMIT; ++i) {
        const CatalogItem *card = &app_state.view.custom_home[i];
        yyjson_mut_val *entry = yyjson_mut_obj(doc);

        if (!entry) {
            continue;
        }

        yyjson_mut_obj_add_strcpy(doc, entry, "title", card->title);
        yyjson_mut_obj_add_strcpy(doc, entry, "detail", card->detail);
        yyjson_mut_obj_add_strcpy(doc, entry, "artwork", card->artwork);

        yyjson_mut_val *tracks = yyjson_mut_arr(doc);

        if (app_state.custom_home_mixes) {
            const CustomHomeMix *mix = &app_state.custom_home_mixes[i];

            for (unsigned t = 0; t < mix->count && t < REC_RESULT_LIMIT; ++t) {
                const RecPreviewTrack *tr = &mix->tracks[t];
                yyjson_mut_val *tobj = yyjson_mut_obj(doc);

                if (!tobj) {
                    continue;
                }

                yyjson_mut_obj_add_strcpy(doc, tobj, "id", tr->id);
                yyjson_mut_obj_add_strcpy(doc, tobj, "title", tr->title);
                yyjson_mut_obj_add_strcpy(doc, tobj, "detail", tr->detail);
                yyjson_mut_obj_add_strcpy(doc, tobj, "artwork", tr->artwork);
                yyjson_mut_obj_add_uint(doc, tobj, "duration_ms", tr->duration_ms);
                yyjson_mut_obj_add_bool(doc, tobj, "playable", tr->playable);
                yyjson_mut_obj_add_bool(doc, tobj, "explicit", tr->explicit_content);
                yyjson_mut_arr_append(tracks, tobj);
            }
        }

        yyjson_mut_obj_add_val(doc, entry, "tracks", tracks);
        yyjson_mut_arr_append(mixes, entry);
    }

    yyjson_mut_obj_add_val(doc, root, "mixes", mixes);

    char *text = yyjson_mut_write(doc, 0, NULL);

    if (text) {
        platform_write_file(path, text);
        free(text);
    }

    yyjson_mut_doc_free(doc);
}

void app_load_custom_home(void) {
    char path[PLATFORM_PATH_CAPACITY];

    if (!custom_home_path(path)) {
        return;
    }

    size_t buf_limit = 131072u;
    char *text = malloc(buf_limit);

    if (!text) {
        return;
    }

    if (platform_read_file(path, text, buf_limit)) {
        yyjson_doc *doc = yyjson_read(text, strlen(text), 0);
        yyjson_val *root = yyjson_doc_get_root(doc);
        yyjson_val *mixes = yyjson_obj_get(root, "mixes");

        if (yyjson_is_arr(mixes)) {
            CatalogItem cards[HOME_SUGGESTION_LIMIT];
            CustomHomeMix *loaded_mixes = calloc(HOME_SUGGESTION_LIMIT, sizeof(*loaded_mixes));
            unsigned count = 0;

            if (loaded_mixes) {
                for (size_t i = 0; i < yyjson_arr_size(mixes) && count < HOME_SUGGESTION_LIMIT; ++i) {
                    yyjson_val *entry = yyjson_arr_get(mixes, i);
                    yyjson_val *tracks = yyjson_obj_get(entry, "tracks");

                    if (!yyjson_is_obj(entry) || !yyjson_is_arr(tracks) || yyjson_arr_size(tracks) == 0) {
                        continue;
                    }

                    CustomHomeMix *dst_mix = &loaded_mixes[count];

                    for (size_t t = 0; t < yyjson_arr_size(tracks) && dst_mix->count < REC_RESULT_LIMIT; ++t) {
                        yyjson_val *tobj = yyjson_arr_get(tracks, t);
                        const char *tid = json_str(tobj, "id");

                        if (!spotify_id_valid(tid)) {
                            continue;
                        }

                        RecPreviewTrack *tr = &dst_mix->tracks[dst_mix->count++];
                        memset(tr, 0, sizeof(*tr));
                        copy_utf8(tr->id, sizeof(tr->id), tid);
                        copy_utf8(tr->title, sizeof(tr->title), json_str(tobj, "title"));
                        copy_utf8(tr->detail, sizeof(tr->detail), json_str(tobj, "detail"));
                        copy_utf8(tr->artwork, sizeof(tr->artwork), json_str(tobj, "artwork"));
                        tr->duration_ms = (unsigned)yyjson_get_uint(yyjson_obj_get(tobj, "duration_ms"));
                        yyjson_val *pl = yyjson_obj_get(tobj, "playable");
                        tr->playable = yyjson_is_bool(pl) ? yyjson_get_bool(pl) : true;
                        tr->explicit_content = yyjson_get_bool(yyjson_obj_get(tobj, "explicit"));
                    }

                    if (dst_mix->count == 0) {
                        continue;
                    }

                    CatalogItem *card = &cards[count];
                    memset(card, 0, sizeof(*card));
                    card->kind = ITEM_PLAYLIST;
                    snprintf(card->id, sizeof(card->id), "soundlabmix00000000%02u", (count + 1) % 100u);
                    copy_utf8(card->owner_id, sizeof(card->owner_id), "soundlab");
                    copy_utf8(card->title, sizeof(card->title), json_str(entry, "title"));
                    copy_utf8(card->detail, sizeof(card->detail), json_str(entry, "detail"));
                    copy_utf8(card->artwork, sizeof(card->artwork), json_str(entry, "artwork"));

                    if (!card->title[0]) {
                        snprintf(card->title, sizeof(card->title), "Mixtape %u", count + 1);
                    }

                    ++count;
                }

                if (count > 0) {
                    platform_lock();
                    free(app_state.custom_home_mixes);
                    app_state.custom_home_mixes = loaded_mixes;
                    app_state.view.custom_home_count = count;
                    memcpy(app_state.view.custom_home, cards, count * sizeof(*cards));
                    platform_unlock();
                    loaded_mixes = NULL;
                }

                free(loaded_mixes);
            }
        }

        yyjson_doc_free(doc);
    }

    free(text);
}

static void build_mix_subtitle(const RecPreviewTrack *tracks, unsigned count, char *out, size_t capacity) {
    char artists[160] = {0};
    unsigned listed = 0;

    for (unsigned i = 0; i < count && listed < 3; ++i) {
        if (!tracks[i].detail[0]) {
            continue;
        }

        if (strstr(artists, tracks[i].detail) != NULL) {
            continue;
        }

        size_t cur = strlen(artists);

        if (listed > 0 && cur + 2 < sizeof(artists)) {
            strcat(artists, ", ");
        }

        strncat(artists, tracks[i].detail, sizeof(artists) - strlen(artists) - 1);
        ++listed;
    }

    if (artists[0]) {
        snprintf(out, capacity, "%u tracks · %s", count, artists);
    } else {
        snprintf(out, capacity, "%u tracks · Mixtape", count);
    }
}

bool app_rec_pin_home(const char *title) {
    platform_lock();

    if (!app_state.view.rec_preview.ready || !app_state.rec_preview_tracks ||
        app_state.view.rec_preview.count == 0) {
        platform_unlock();
        return false;
    }

    if (!app_state.custom_home_mixes) {
        app_state.custom_home_mixes = calloc(HOME_SUGGESTION_LIMIT, sizeof(*app_state.custom_home_mixes));

        if (!app_state.custom_home_mixes) {
            platform_unlock();
            return false;
        }
    }

    const char *mix_title = title && title[0] ? title : "Mixtape";
    unsigned track_count = app_state.view.rec_preview.count;

    if (track_count > REC_RESULT_LIMIT) {
        track_count = REC_RESULT_LIMIT;
    }

    CatalogItem card = {0};
    card.kind = ITEM_PLAYLIST;
    copy_utf8(card.owner_id, sizeof(card.owner_id), "soundlab");
    copy_utf8(card.title, sizeof(card.title), mix_title);
    build_mix_subtitle(app_state.rec_preview_tracks, track_count, card.detail, sizeof(card.detail));

    for (unsigned i = 0; i < track_count; ++i) {
        if (app_state.rec_preview_tracks[i].artwork[0]) {
            copy_utf8(card.artwork, sizeof(card.artwork), app_state.rec_preview_tracks[i].artwork);
            break;
        }
    }

    int existing = -1;

    for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
        if (!strcmp(app_state.view.custom_home[i].title, card.title)) {
            existing = (int)i;
            break;
        }
    }

    unsigned target = 0;

    if (existing >= 0) {
        target = (unsigned)existing;
    } else {
        unsigned new_count = app_state.view.custom_home_count < HOME_SUGGESTION_LIMIT
                                 ? app_state.view.custom_home_count + 1
                                 : HOME_SUGGESTION_LIMIT;

        for (unsigned i = new_count - 1; i > 0; --i) {
            app_state.view.custom_home[i] = app_state.view.custom_home[i - 1];
            app_state.custom_home_mixes[i] = app_state.custom_home_mixes[i - 1];
        }

        app_state.view.custom_home_count = new_count;
        target = 0;
    }

    app_state.view.custom_home[target] = card;
    app_state.custom_home_mixes[target].count = track_count;
    memcpy(app_state.custom_home_mixes[target].tracks, app_state.rec_preview_tracks,
           track_count * sizeof(*app_state.rec_preview_tracks));

    for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
        snprintf(app_state.view.custom_home[i].id, sizeof(app_state.view.custom_home[i].id),
                 "soundlabmix00000000%02u", (i + 1) % 100u);
    }

    app_state.view.rec_preview.pinned_home = true;
    copy_utf8(app_state.view.rec_preview.save_notice, sizeof(app_state.view.rec_preview.save_notice),
              "Pinned to Home!");
    save_custom_home_locked();
    platform_unlock();
    app_wake();
    return true;
}

bool app_open_custom_mix(unsigned index) {
    SongRadio *radio = calloc(1, sizeof(*radio));

    if (!radio) {
        return false;
    }

    platform_lock();

    if (!app_state.custom_home_mixes || index >= app_state.view.custom_home_count ||
        app_state.custom_home_mixes[index].count == 0) {
        platform_unlock();
        free(radio);
        return false;
    }

    const CatalogItem *card = &app_state.view.custom_home[index];
    const CustomHomeMix *mix = &app_state.custom_home_mixes[index];
    BrowseRequest req = {.kind = BROWSE_SONG_RADIO};
    copy_utf8(req.id, sizeof(req.id), card->id);
    copy_utf8(req.title, sizeof(req.title), card->title);
    copy_utf8(req.artwork, sizeof(req.artwork), card->artwork);

    radio->count = mix->count < SONG_RADIO_LIMIT ? mix->count : SONG_RADIO_LIMIT;

    for (unsigned i = 0; i < radio->count; ++i) {
        const RecPreviewTrack *src = &mix->tracks[i];
        CatalogItem *dst = &radio->tracks[i];
        memset(dst, 0, sizeof(*dst));
        dst->kind = ITEM_TRACK;
        copy_utf8(dst->id, sizeof(dst->id), src->id);
        copy_utf8(dst->title, sizeof(dst->title), src->title);
        copy_utf8(dst->detail, sizeof(dst->detail), src->detail);
        copy_utf8(dst->artwork, sizeof(dst->artwork), src->artwork);
        dst->duration_ms = src->duration_ms;
        dst->duration_known = src->duration_ms > 0;
        dst->playable = src->playable;
        dst->explicit_content = src->explicit_content;
        dst->liked = src->liked || app_song_liked(src->id);
    }

    ++app_state.browse_seq;
    bool stored = app_collection_store_radio(&req, radio);
    app_state.view.list.loading = false;
    app_state.view.status[0] = 0;
    platform_unlock();

    free(radio);
    app_wake();
    return stored;
}

static bool remove_custom_mix_locked(unsigned index) {
    if (index >= app_state.view.custom_home_count) {
        return false;
    }

    for (unsigned i = index + 1; i < app_state.view.custom_home_count; ++i) {
        app_state.view.custom_home[i - 1] = app_state.view.custom_home[i];

        if (app_state.custom_home_mixes) {
            app_state.custom_home_mixes[i - 1] = app_state.custom_home_mixes[i];
        }
    }

    --app_state.view.custom_home_count;
    memset(&app_state.view.custom_home[app_state.view.custom_home_count], 0,
           sizeof(app_state.view.custom_home[0]));

    if (app_state.custom_home_mixes) {
        memset(&app_state.custom_home_mixes[app_state.view.custom_home_count], 0,
               sizeof(app_state.custom_home_mixes[0]));
    }

    for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
        snprintf(app_state.view.custom_home[i].id, sizeof(app_state.view.custom_home[i].id),
                 "soundlabmix00000000%02u", (i + 1) % 100u);
    }

    app_state.view.rec_preview.pinned_home = false;
    save_custom_home_locked();
    return true;
}

bool app_remove_custom_mix(unsigned index) {
    platform_lock();
    bool removed = remove_custom_mix_locked(index);
    platform_unlock();

    if (removed) {
        app_wake();
    }

    return removed;
}

bool app_remove_custom_mix_by_id(const char *id, const char *title) {
    platform_lock();
    int found = -1;

    if (id && id[0]) {
        for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
            if (!strcmp(app_state.view.custom_home[i].id, id)) {
                found = (int)i;
                break;
            }
        }
    }

    if (found < 0 && title && title[0]) {
        for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
            if (!strcmp(app_state.view.custom_home[i].title, title)) {
                found = (int)i;
                break;
            }
        }
    }

    bool removed = found >= 0 && remove_custom_mix_locked((unsigned)found);
    platform_unlock();

    if (removed) {
        app_wake();
    }

    return removed;
}

bool app_custom_mix_remove_track(const char *mix_id, const char *mix_title, const char *track_id) {
    if (!track_id || !track_id[0]) {
        return false;
    }

    platform_lock();
    int found = -1;

    if (mix_id && mix_id[0]) {
        for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
            if (!strcmp(app_state.view.custom_home[i].id, mix_id)) {
                found = (int)i;
                break;
            }
        }
    }

    if (found < 0 && mix_title && mix_title[0]) {
        for (unsigned i = 0; i < app_state.view.custom_home_count; ++i) {
            if (!strcmp(app_state.view.custom_home[i].title, mix_title)) {
                found = (int)i;
                break;
            }
        }
    }

    if (found < 0 || !app_state.custom_home_mixes) {
        platform_unlock();
        return false;
    }

    CustomHomeMix *mix = &app_state.custom_home_mixes[found];
    bool removed = false;

    for (unsigned i = 0; i < mix->count; ++i) {
        if (!strcmp(mix->tracks[i].id, track_id)) {
            for (unsigned j = i + 1; j < mix->count; ++j) {
                mix->tracks[j - 1] = mix->tracks[j];
            }

            --mix->count;
            removed = true;
            break;
        }
    }

    if (removed) {
        CatalogItem *card = &app_state.view.custom_home[found];
        build_mix_subtitle(mix->tracks, mix->count, card->detail, sizeof(card->detail));
        card->artwork[0] = 0;

        for (unsigned i = 0; i < mix->count; ++i) {
            if (mix->tracks[i].artwork[0]) {
                copy_utf8(card->artwork, sizeof(card->artwork), mix->tracks[i].artwork);
                break;
            }
        }

        save_custom_home_locked();

        if (app_state.view.list.request.kind == BROWSE_SONG_RADIO &&
            !strncmp(app_state.view.list.request.id, "soundlabmix", 11) && app_state.collection) {
            for (unsigned i = 0; i < app_state.collection_count; ++i) {
                if (!strcmp(app_state.collection[i].id, track_id)) {
                    for (unsigned j = i + 1; j < app_state.collection_count; ++j) {
                        app_state.collection[j - 1] = app_state.collection[j];
                    }

                    --app_state.collection_count;
                    app_state.view.list.total = app_state.collection_count;
                    app_state.view.list.selected = -1;
                    ++app_state.view.list.revision;
                    app_arrange_list_locked();
                    break;
                }
            }
        }
    }

    platform_unlock();

    if (removed) {
        app_wake();
    }

    return removed;
}
