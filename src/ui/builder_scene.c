#include "builder_scene_internal.h"
#include "builder_scene.h"
#include "scene_internal.h"
#include "dark_palette.h"
#include "platform.h"
#include "skeleton.h"

#include <math.h>
#include <stdio.h>
#include <string.h>


void builder_scene_search_changed(Scene *scene) {
    if (!scene->builder_search[0]) {
        scene->builder_search_due = 0;
        app_rec_seed_search("", scene->builder_search_filter);
        return;
    }

    scene->builder_search_due = platform_milliseconds() + 260;
}

void builder_scene_search_submit(Scene *scene) {
    scene->builder_search_due = 0;
    app_rec_seed_search(scene->builder_search, scene->builder_search_filter);
}

void builder_scene_tick(Scene *scene, uint64_t now) {
    if (scene->builder_search_due && now >= scene->builder_search_due) {
        scene->builder_search_due = 0;
        app_rec_seed_search(scene->builder_search, scene->builder_search_filter);
    }
}

bool builder_scene_drag_slider(Scene *scene, HitId slider, float x) {
    if (slider != HIT_BUILDER_SLIDER_DISCOVERY && slider != HIT_BUILDER_SLIDER_DIVERSITY &&
        slider != HIT_BUILDER_SLIDER_POPULARITY && slider != HIT_BUILDER_SLIDER_ERA) {
        return false;
    }

    Rect r = scene->hits[slider].rect;

    if (r.w <= 1.0f) {
        return false;
    }

    float frac = (x - r.x) / r.w;

    if (frac < 0.0f) {
        frac = 0.0f;
    }

    if (frac > 1.0f) {
        frac = 1.0f;
    }

    unsigned val = (unsigned)(frac * 100.0f + 0.5f);

    if (slider == HIT_BUILDER_SLIDER_DISCOVERY) {
        scene->builder_draft.discovery = val;
    } else if (slider == HIT_BUILDER_SLIDER_DIVERSITY) {
        scene->builder_draft.diversity = val;
    } else if (slider == HIT_BUILDER_SLIDER_POPULARITY) {
        scene->builder_draft.popularity = val;
    } else {
        scene->builder_draft.era_weight = val;
    }

    return true;
}

bool builder_scene_activate(Scene *scene, const View *view, HitId id) {
    builder_scene_ensure_draft(scene, view);

    if (id == HIT_BUILDER_SEARCH_CLEAR) {
        scene->builder_search[0] = 0;
        scene->builder_search_input = (InputState){0};
        scene->builder_search_due = 0;
        app_rec_seed_search("", scene->builder_search_filter);
        return true;
    }

    if (id == HIT_BUILDER_TAB_SONGS || id == HIT_BUILDER_TAB_PLAYLISTS || id == HIT_BUILDER_TAB_ALBUMS) {
        scene->builder_search_filter = id == HIT_BUILDER_TAB_PLAYLISTS ? SEARCH_PLAYLISTS
                                       : id == HIT_BUILDER_TAB_ALBUMS  ? SEARCH_ALBUMS
                                                                       : SEARCH_SONGS;
        scene->builder_search_due = 0;
        app_rec_seed_search(scene->builder_search, scene->builder_search_filter);
        return true;
    }

    if (id == HIT_BUILDER_SEED_BACK) {
        scene->builder_search_due = 0;
        app_rec_seed_search(scene->builder_search, scene->builder_search_filter);
        return true;
    }

    if (id >= HIT_BUILDER_REMOVE_SEED_FIRST && id <= HIT_BUILDER_REMOVE_SEED_LAST) {
        unsigned idx = (unsigned)(id - HIT_BUILDER_REMOVE_SEED_FIRST);

        if (idx < scene->builder_draft.seed_count) {
            for (unsigned j = idx + 1; j < scene->builder_draft.seed_count; ++j) {
                scene->builder_draft.seeds[j - 1] = scene->builder_draft.seeds[j];
            }

            --scene->builder_draft.seed_count;
        }

        return true;
    }

    if (id >= HIT_BUILDER_RESULT_FIRST && id <= HIT_BUILDER_RESULT_LAST) {
        if (!scene->hits[id].enabled || scene->builder_search_due || view->rec_seed_browser.loading) {
            return false;
        }

        unsigned idx = (unsigned)(id - HIT_BUILDER_RESULT_FIRST);
        RecSeedItem items[BUILDER_RESULT_SLOTS];
        unsigned count = builder_collect_browser_items(scene, view, items, BUILDER_RESULT_SLOTS);

        if (idx < count) {
            const RecSeedItem *picked = &items[idx];

            if (picked->kind == ITEM_PLAYLIST || picked->kind == ITEM_ALBUM) {
                app_rec_seed_open(picked);
            } else {
                CatalogItem seed = {.kind = ITEM_TRACK, .playable = picked->playable};
                snprintf(seed.id, sizeof(seed.id), "%s", picked->id);
                snprintf(seed.title, sizeof(seed.title), "%s", picked->title);
                snprintf(seed.detail, sizeof(seed.detail), "%s", picked->detail);
                snprintf(seed.release_date, sizeof(seed.release_date), "%s", picked->release_date);
                float before = builder_selected_songs_height(scene->builder_draft.seed_count);

                if (rec_engine_toggle_seed(&scene->builder_draft, &seed)) {
                    float delta = builder_selected_songs_height(scene->builder_draft.seed_count) - before;

                    if (delta != 0) {
                        LabMetrics metrics = builder_compute_metrics(scene, view, count);
                        float offset = scene->main_scroll.offset + delta;
                        scroll_layout(&scene->main_scroll, metrics.total_height, scene->content.h);
                        scroll_to(&scene->main_scroll, offset, 0, false);
                    }
                }
            }
        }

        return true;
    }

    if (id == HIT_BUILDER_ADVANCED_TOGGLE) {
        scene->builder_advanced_open = !scene->builder_advanced_open;
        return true;
    }

    if (id >= HIT_BUILDER_LEN_FIRST && id <= HIT_BUILDER_LEN_LAST) {
        static const unsigned lengths[4] = {15, 25, 40, 50};
        scene->builder_draft.track_limit = lengths[(unsigned)(id - HIT_BUILDER_LEN_FIRST)];
        return true;
    }

    if (id == HIT_BUILDER_TOGGLE_SKIP_RECENT) {
        scene->builder_draft.skip_recent = !scene->builder_draft.skip_recent;
        return true;
    }

    if (id == HIT_BUILDER_TOGGLE_EXPLICIT) {
        scene->builder_draft.allow_explicit = !scene->builder_draft.allow_explicit;
        return true;
    }

    if (id == HIT_BUILDER_GENERATE) {
        scene->builder_draft.sources =
            scene->builder_draft.seed_count > 0 ? REC_SOURCE_SEEDS
                                                : (REC_SOURCE_RECENT | REC_SOURCE_LIKED);
        app_rec_generate(&scene->builder_draft);
        return true;
    }

    if (id == HIT_BUILDER_PLAY) {
        app_rec_play_preview(0);
        return true;
    }

    if (id == HIT_BUILDER_SAVE_PLAYLIST || id == HIT_BUILDER_PIN_HOME) {
        char name[64] = "Mixtape";

        if (scene->builder_draft.seed_count && scene->builder_draft.seeds[0].title[0]) {
            char title[49];
            copy_utf8(title, sizeof(title), scene->builder_draft.seeds[0].title);
            snprintf(name, sizeof(name), "Mixtape · %s", title);
        }

        if (id == HIT_BUILDER_PIN_HOME) {
            app_rec_pin_home(name);
        } else {
            app_rec_save_playlist(name);
        }

        return true;
    }

    if (id == HIT_BUILDER_RECONNECT) {
        app_connect();
        return true;
    }

    if (id == HIT_BUILDER_OPEN_PLAYLIST) {
        if (spotify_id_valid(view->rec_preview.saved_playlist_id)) {
            CatalogItem playlist = {.kind = ITEM_PLAYLIST};
            snprintf(playlist.id, sizeof(playlist.id), "%s", view->rec_preview.saved_playlist_id);
            snprintf(playlist.title, sizeof(playlist.title), "%s",
                     view->rec_preview.saved_playlist_name[0] ? view->rec_preview.saved_playlist_name
                                                              : "Mixtape");
            scene_open_collection(scene, &playlist);
        }

        return true;
    }

    if (id >= HIT_BUILDER_PREVIEW_FIRST && id <= HIT_BUILDER_PREVIEW_LAST) {
        unsigned idx = (unsigned)(id - HIT_BUILDER_PREVIEW_FIRST);
        app_rec_play_preview(idx);
        return true;
    }

    if (id >= HIT_BUILDER_PREVIEW_LIKE_FIRST && id <= HIT_BUILDER_PREVIEW_LIKE_LAST) {
        unsigned idx = (unsigned)(id - HIT_BUILDER_PREVIEW_LIKE_FIRST);
        RecPreviewTrack tracks[REC_RESULT_LIMIT];
        unsigned track_count = app_rec_preview_tracks(tracks, REC_RESULT_LIMIT);

        if (idx < track_count) {
            const RecPreviewTrack *src = &tracks[idx];
            CatalogItem item = {.kind = ITEM_TRACK, .playable = src->playable, .liked = src->liked};
            snprintf(item.id, sizeof(item.id), "%s", src->id);
            snprintf(item.title, sizeof(item.title), "%s", src->title);
            snprintf(item.detail, sizeof(item.detail), "%s", src->detail);
            app_toggle_song_like(&item);
        }

        return true;
    }

    if (id >= HIT_BUILDER_PREVIEW_REMOVE_FIRST && id <= HIT_BUILDER_PREVIEW_REMOVE_LAST) {
        unsigned idx = (unsigned)(id - HIT_BUILDER_PREVIEW_REMOVE_FIRST);
        app_rec_remove_preview_track(idx);
        return true;
    }

    return false;
}
