#include "app_messages.h"
#include "app_session_internal.h"
#include "track_order.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

AppState app_state;

const CatalogItem *list_row(const ListView *list, unsigned index) {
    if (index < list->first || index - list->first >= list->rows_count) {
        return NULL;
    }

    return &list->rows[index - list->first];
}

void app_set_wake(AppWake wake) {
    platform_lock();
    app_state.wake = wake;
    platform_unlock();
}

void app_wake(void) {
    platform_lock();
    AppWake wake = app_state.wake;
    platform_unlock();

    if (wake) {
        wake();
    }
}

void app_reset_session(void) {
    platform_lock();
    app_messages_clear_locked();
    app_chat_clear_locked();
    app_jam_clear_locked();
    ++app_state.view.session_revision;
    app_state.view.authenticated = false;
    memset(&app_state.browse_cache, 0, sizeof(app_state.browse_cache));
    memset(app_state.detail_cache, 0, sizeof(app_state.detail_cache));
    app_state.view.details = (CollectionInfo){0};
    app_state.view.profile = (ProfileInfo){0};
    app_state.sync = (PlayerSync){0};
    app_state.seek = (PlayerSeek){0};
    app_state.seek_due_ms = 0;
    app_state.seek_sent_ms = 0;
    app_state.volume_due_ms = 0;
    app_state.volume_sent_ms = 0;
    app_state.has_deferred = false;
    app_state.view.playback_preparing = false;
    devices_reset(&app_state.view.devices);
    ++app_state.view.devices_revision;
    memset(&app_state.view.queue, 0, sizeof(app_state.view.queue));
    app_queue_target_locked("");
    app_state.up_next_count = 0;
    ++app_state.up_next_generation;
    app_state.shared_queue = (SharedQueue){0};

    for (unsigned i = 0; i < TRACK_CACHE_SLOTS; ++i) {
        free(app_state.track_cache[i].items);
        app_state.track_cache[i] = (TrackCacheEntry){0};
    }

    app_state.loading_snapshot[0] = 0;
    free(app_state.play_order);
    app_state.play_order = NULL;
    app_state.play_order_capacity = 0;
    app_state.play_order_count = 0;
    app_state.play_order_follow = false;
    app_state.queue_first = 0;
    app_state.handoff_id[0] = 0;
    app_state.handoff_inflight = false;
    memset(app_state.stale_handoffs, 0, sizeof(app_state.stale_handoffs));
    memset(app_state.view.library, 0, sizeof(app_state.view.library));
    memset(app_state.view.library_loaded, 0, sizeof(app_state.view.library_loaded));
    memset(app_state.view.recent, 0, sizeof(app_state.view.recent));
    app_state.view.recent_count = 0;
    app_state.view.recent_loaded = false;
    app_state.view.recent_permission_required = false;
    app_state.view.rec_preview.playlist_permission_required = false;
    app_state.library_filter[0] = 0;
    app_state.view.library_sort = LIBRARY_SORT_RECENT;
    app_state.view.library_by_you = false;
    app_state.next_content_refresh_ms = 0;
    app_state.library_synced_at = 0;
    app_state.home_synced_at = 0;
    memset(app_state.view.daily_mixes, 0, sizeof(app_state.view.daily_mixes));
    app_state.view.daily_mix_count = 0;
    memset(app_state.view.discover_mixes, 0, sizeof(app_state.view.discover_mixes));
    app_state.view.discover_mix_count = 0;
    memset(app_state.view.suggested_playlists, 0, sizeof(app_state.view.suggested_playlists));
    app_state.view.suggested_playlist_count = 0;
    memset(app_state.view.recommended_tracks, 0, sizeof(app_state.view.recommended_tracks));
    app_state.view.recommended_track_count = 0;
    app_state.view.home_refresh_mask = 0;
    free(app_state.likes);
    app_state.likes = NULL;
    app_state.likes_capacity = 0;
    app_state.likes_count = 0;
    app_state.likes_offset = 0;
    app_state.likes_ready = false;
    app_state.likes_scanning = false;
    memset(app_state.pending_likes, 0, sizeof(app_state.pending_likes));
    memset(app_state.view.additions, 0, sizeof(app_state.view.additions));
    app_state.view.addition_revision = 0;
    memset(app_state.like_status, 0, sizeof(app_state.like_status));
    app_state.like_status_next = 0;
    app_state.like_status_inflight = false;
    app_state.like_status_retry_ms = 0;
    app_liked_reset_locked();
    app_state.view.artist_liked_count = 0;
    app_state.view.artist_likes_ready = false;
    app_state.view.artist_likes_failed = false;
    app_state.queue_visible = false;
    app_state.next_queue_check_ms = 0;
    app_state.queue_track_due_ms = 0;
    app_state.connect_live = false;
    app_state.devices_visible = false;
    app_state.main_lyrics_visible = false;
    app_state.lyrics_visible = app_state.mini_lyrics_visible;
    app_state.view.lyrics = (Lyrics){0};
    app_state.view.credits = (TrackCredits){.available = credits_available()};
    memset(&app_state.view.list, 0, sizeof(app_state.view.list));
    free(app_state.collection);
    app_state.collection = NULL;
    app_state.collection_capacity = 0;
    app_state.collection_count = 0;
    free(app_state.order);
    app_state.order = NULL;
    app_state.order_capacity = 0;
    free(app_state.playlists);
    app_state.playlists = NULL;
    app_state.playlist_capacity = 0;
    memset(&app_state.view.playlists, 0, sizeof(app_state.view.playlists));
    app_profile_social_clear_locked();
    app_profile_top_clear_locked();
    ++app_state.browse_seq;
    app_state.viewport_first = 0;
    app_state.playlist_covers_generation = bridge_playlist_covers_generation();
    app_state.library_first = 0;
    app_state.view.list.selected = -1;
    app_state.view.engine_device_id[0] = 0;
    app_state.view.remote_selected = false;
    playback_reset(&app_state.view.playback);
    app_state.last_played_playlist_id[0] = 0;
    app_state.search_radio_seed = (CatalogItem){0};
    app_state.radio_guarded_uri[0] = 0;
    app_state.radio_retry_ms = 0;
    app_state.restored_radio_seed = false;
    app_state.search_transition_until_ms = 0;
    app_state.startup_home_done = false;
    app_state.startup_library_done = false;
    app_state.view.loading_intro = false;
    app_state.restored_pending = false;
    app_state.restored_controls_synced = false;
    ++app_state.view.playback_revision;
    platform_unlock();
    platform_trim_memory();
}

static const PendingLike *latest_pending_like(const char *id) {
    const PendingLike *latest = NULL;

    for (unsigned i = 0; i < LANE_CAPACITY + 1; ++i) {
        const PendingLike *pending = &app_state.pending_likes[i];

        if (pending->ticket && (!latest || pending->ticket > latest->ticket) && !strcmp(pending->id, id)) {
            latest = pending;
        }
    }

    return latest;
}

bool app_visible_song_like(const char *id, bool confirmed) {
    const PendingLike *latest = latest_pending_like(id);
    return latest ? latest->liked : confirmed;
}

// Fills in a song's heart: liked, not liked, or unknown while no answer has arrived. A like or unlike
// the user just made is always known. Songs in Liked Songs itself are liked.
void app_resolve_song_like_locked(CatalogItem *item, bool in_liked_songs) {
    if (item->kind != ITEM_TRACK) {
        item->liked = false;
        item->like_unknown = false;
        return;
    }

    bool confirmed = in_liked_songs || app_song_liked(item->id, item->isrc);
    bool known = in_liked_songs || latest_pending_like(item->id) || app_song_like_known(item->id, item->isrc);

    item->liked = app_visible_song_like(item->id, confirmed);
    item->like_unknown = !known;
}

void app_library_filter(const char *text) {
    platform_lock();
    copy_utf8(app_state.library_filter, sizeof(app_state.library_filter), text ? text : "");
    app_state.library_first = 0;
    ++app_state.view.playlists.revision;
    platform_unlock();
    app_wake();
}

void app_library_sort(LibrarySort sort) {
    platform_lock();
    app_state.view.library_sort = sort;
    app_state.library_first = 0;
    ++app_state.view.playlists.revision;
    platform_unlock();
    app_wake();
}

void app_library_by_you(bool enabled) {
    platform_lock();
    app_state.view.library_by_you = enabled;
    app_state.library_first = 0;
    ++app_state.view.playlists.revision;
    platform_unlock();
    app_wake();
}

static int compare_library_alpha(const void *left, const void *right) {
    unsigned a = *(const unsigned *)left;
    unsigned b = *(const unsigned *)right;
    int cmp = track_compare_text(app_state.playlists[a].title, app_state.playlists[b].title);
    return cmp ? cmp : (a > b) - (a < b);
}

static int compare_library_creator(const void *left, const void *right) {
    unsigned a = *(const unsigned *)left;
    unsigned b = *(const unsigned *)right;
    int cmp = track_compare_text(app_state.playlists[a].detail, app_state.playlists[b].detail);

    if (!cmp) {
        cmp = track_compare_text(app_state.playlists[a].title, app_state.playlists[b].title);
    }

    return cmp ? cmp : (a > b) - (a < b);
}

void app_dismiss_status(const View *shown) {
    platform_lock();

    bool current = shown->session_revision == app_state.view.session_revision &&
                   !strcmp(shown->status, app_state.view.status);

    if (current) {
        app_state.view.status[0] = 0;
    }

    platform_unlock();

    if (current) {
        app_wake();
    }
}

void app_snapshot_into(View *out) {
    if (!out) {
        return;
    }

    platform_lock();
    *out = app_state.view;
    out->seeking = app_state.seek.pending && app_state.seek.local;
    app_compose_queue_locked(&app_state.view.queue, &out->queue,
                             app_state.queue_first > 8 ? app_state.queue_first - 8 : 0);
    unsigned first = app_state.viewport_first > 16 ? app_state.viewport_first - 16 : 0;

    if (first > out->list.count) {
        first = out->list.count;
    }

    unsigned rows = out->list.count - first < LIST_WINDOW ? out->list.count - first : LIST_WINDOW;

    for (unsigned i = 0; i < rows; ++i) {
        out->list.rows[i] = *app_list_item(first + i);
    }

    out->list.first = first;
    out->list.rows_count = rows;

    unsigned people_total = out->profile_people.loaded ? out->profile_people.filtered_total : 0;
    unsigned people_first = app_state.viewport_first;

    if (people_first > people_total) {
        people_first = people_total;
    }

    unsigned people_rows = 0;

    if (people_total && app_state.profile_people_items) {
        people_rows = app_profile_people_visible_rows_locked(out->profile_people.rows, people_first,
                                                             PROFILE_PEOPLE_WINDOW);
    }

    out->profile_people.first = people_rows ? people_first : 0;
    out->profile_people.rows_count = people_rows;

    bool in_liked_songs = out->list.request.kind == BROWSE_SAVED_TRACKS;

    for (unsigned i = 0; i < rows; ++i) {
        app_resolve_song_like_locked(&out->list.rows[i], in_liked_songs);
    }

    for (unsigned i = 0; i < out->queue.count; ++i) {
        app_resolve_song_like_locked(&out->queue.items[i], false);
    }

    for (unsigned i = 0; i < out->details.popular_count; ++i) {
        app_resolve_song_like_locked(&out->details.popular[i], false);
    }

    for (unsigned i = 0; i < out->search_history_count; ++i) {
        app_resolve_song_like_locked(&out->search_history[i], false);
    }

    out->playback_liked = false;
    out->playback_like_unknown = false;

    if (!strncmp(out->playback.uri, "spotify:track:", 14)) {
        CatalogItem playing = {.kind = ITEM_TRACK};
        copy_utf8(playing.id, sizeof(playing.id), out->playback.uri + 14);
        copy_utf8(playing.isrc, sizeof(playing.isrc), out->playback.isrc);
        app_resolve_song_like_locked(&playing, false);

        out->playback_liked = playing.liked;
        out->playback_like_unknown = playing.like_unknown;
    }

    bool custom_library = app_state.library_filter[0] || app_state.view.library_by_you ||
                          app_state.view.library_sort != LIBRARY_SORT_RECENT;

    if (custom_library && app_state.playlists) {
        unsigned total = app_state.view.playlists.count;
        unsigned *indices = total ? malloc(total * sizeof(*indices)) : NULL;
        unsigned matched = 0;

        if (indices) {
            const char *me = app_state.view.profile.id;

            for (unsigned i = 0; i < total; ++i) {
                const CatalogItem *pl = &app_state.playlists[i];

                if (app_state.library_filter[0] &&
                    !track_filter_matches(pl->title, pl->detail, "", app_state.library_filter)) {
                    continue;
                }

                if (app_state.view.library_by_you && me[0] && strcmp(pl->owner_id, me) != 0) {
                    continue;
                }

                indices[matched++] = i;
            }

            if (matched > 1 && app_state.view.library_sort == LIBRARY_SORT_ALPHA) {
                qsort(indices, matched, sizeof(*indices), compare_library_alpha);
            } else if (matched > 1 && app_state.view.library_sort == LIBRARY_SORT_CREATOR) {
                qsort(indices, matched, sizeof(*indices), compare_library_creator);
            }
        }

        unsigned library_start = app_state.library_first > 16 ? app_state.library_first - 16 : 0;

        if (library_start > matched) {
            library_start = matched;
        }

        unsigned copied = 0;

        for (unsigned i = library_start; indices && i < matched && copied < LIST_WINDOW; ++i) {
            out->playlists.rows[copied++] = app_state.playlists[indices[i]];
        }

        free(indices);
        out->playlists.count = matched;
        out->playlists.first = library_start;
        out->playlists.rows_count = copied;
    } else {
        unsigned library_start = app_state.library_first > 16 ? app_state.library_first - 16 : 0;

        if (library_start > app_state.view.playlists.count) {
            library_start = app_state.view.playlists.count;
        }

        unsigned library_rows = app_state.view.playlists.count - library_start;

        if (library_rows > LIST_WINDOW) {
            library_rows = LIST_WINDOW;
        }

        if (library_rows) {
            memcpy(out->playlists.rows, app_state.playlists + library_start,
                   library_rows * sizeof(*app_state.playlists));
        }

        out->playlists.first = library_start;
        out->playlists.rows_count = library_rows;
    }

    platform_unlock();

    app_request_like_status(out);
    app_request_liked_sync();

    uint64_t now = platform_milliseconds();
    if (!out->changing_track && !out->seeking) {
        out->playback.position_ms = player_position(
            &out->playback, now >= out->playback_received_ms ? now - out->playback_received_ms : 0);
    }
}

View app_snapshot(void) {
    View snapshot;
    app_snapshot_into(&snapshot);
    return snapshot;
}
