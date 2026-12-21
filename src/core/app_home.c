#include "app_content_internal.h"
#include "rec_provider.h"
#include "spotify_bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static unsigned mix_random_index(unsigned bound) {
    unsigned char bytes[4] = {0};

    if (bound <= 1 || !platform_random(bytes, sizeof(bytes))) {
        return 0;
    }

    uint32_t value = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
                     ((uint32_t)bytes[3] << 24);
    return value % bound;
}

// NOTE: Discover Weekly and Release Radar.
#define WEEKLY_PICK_LIMIT 2

static CatalogItem spotify_mix_item(const BridgePlaylist *playlist) {
    CatalogItem item = {.kind = ITEM_PLAYLIST, .playable = true};
    snprintf(item.id, sizeof(item.id), "%s", playlist->id);
    copy_utf8(item.title, sizeof(item.title), playlist->name);
    copy_utf8(item.detail, sizeof(item.detail), playlist->description);
    copy_utf8(item.artwork, sizeof(item.artwork), playlist->image);
    copy_utf8(item.owner_id, sizeof(item.owner_id), "spotify");

    return item;
}

// NOTE: Spotify's personal playlist IDs keep stable prefixes even when names are localized.
static bool is_daily_mix(const BridgePlaylist *playlist) {
    return !strncmp(playlist->name, "Daily Mix", 9) || !strncmp(playlist->id, "37i9dQZF1E3", 11);
}

static bool is_weekly_pick(const BridgePlaylist *playlist) {
    return !strcmp(playlist->name, "Discover Weekly") || !strcmp(playlist->name, "Release Radar") ||
           !strncmp(playlist->id, "37i9dQZEVX", 10);
}

// NOTE: With the Spotify provider, Home shows the user's real mixes: Daily Mixes, top genre and mood
// mixes, and the weekly picks. Returns false when unavailable so the built-in mixes are used.
static bool load_spotify_mixes(Spotify *spotify, CatalogItem *daily, unsigned *daily_count, CatalogItem *top,
                               unsigned *top_count, CatalogItem *weekly, unsigned *weekly_count) {
    *daily_count = 0;
    *top_count = 0;
    *weekly_count = 0;

    if (!rec_provider_allows_bridge((RecProviderChoice)spotify->rec_provider) || !bridge_built() ||
        !bridge_has_login()) {
        return false;
    }

    // NOTE: Only with a live main session: the bridge is an add-on, never a way around signing in.
    if (!spotify_ensure_token(spotify)) {
        return false;
    }

    BridgePlaylist *found = calloc(BRIDGE_PLAYLIST_LIMIT, sizeof(*found));
    unsigned count = found ? bridge_made_for_you(found, BRIDGE_PLAYLIST_LIMIT, NULL, 0) : 0;

    for (unsigned i = 0; i < count; ++i) {
        if (is_daily_mix(&found[i])) {
            if (daily && *daily_count < BRIDGE_PLAYLIST_LIMIT) {
                daily[(*daily_count)++] = spotify_mix_item(&found[i]);
            }
        } else if (is_weekly_pick(&found[i])) {
            if (*weekly_count < WEEKLY_PICK_LIMIT) {
                weekly[(*weekly_count)++] = spotify_mix_item(&found[i]);
            }
        } else if (top && *top_count < BRIDGE_PLAYLIST_LIMIT) {
            top[(*top_count)++] = spotify_mix_item(&found[i]);
        }
    }

    free(found);
    return *daily_count > 0 || *top_count > 0;
}

static void merge_weekly_picks(const CatalogItem weekly[WEEKLY_PICK_LIMIT], unsigned weekly_count,
                               CatalogItem *playlists, unsigned *playlist_count) {
    CatalogItem merged[HOME_SUGGESTION_LIMIT];
    unsigned merged_count = 0;

    if (weekly_count > WEEKLY_PICK_LIMIT) {
        weekly_count = WEEKLY_PICK_LIMIT;
    }

    for (unsigned i = 0; i < weekly_count && merged_count < HOME_SUGGESTION_LIMIT; ++i) {
        merged[merged_count++] = weekly[i];
    }

    for (unsigned i = 0; i < *playlist_count && merged_count < HOME_SUGGESTION_LIMIT; ++i) {
        bool duplicate = false;

        for (unsigned j = 0; j < weekly_count; ++j) {
            if (!strcmp(playlists[i].id, weekly[j].id) || !strcmp(playlists[i].title, weekly[j].title)) {
                duplicate = true;
                break;
            }
        }

        if (!duplicate) {
            merged[merged_count++] = playlists[i];
        }
    }

    memcpy(playlists, merged, merged_count * sizeof(*playlists));
    *playlist_count = merged_count;
}

static void build_daily_mixes(const CatalogItem *recent, unsigned recent_count, CatalogItem *mixes,
                              unsigned *mix_count) {
    *mix_count = 0;
    unsigned candidates[BROWSE_PAGE_SIZE];
    unsigned candidate_count = 0;

    for (unsigned i = 0; i < recent_count && candidate_count < BROWSE_PAGE_SIZE; ++i) {
        const CatalogItem *song = &recent[i];

        if (song->kind != ITEM_TRACK || !spotify_id_valid(song->id) || !song->detail[0]) {
            continue;
        }

        bool seen_artist = false;

        for (unsigned j = 0; j < candidate_count; ++j) {
            if (!strcmp(recent[candidates[j]].detail, song->detail)) {
                seen_artist = true;
                break;
            }
        }

        if (!seen_artist) {
            candidates[candidate_count++] = i;
        }
    }

    for (unsigned i = candidate_count; i > 1; --i) {
        unsigned j = mix_random_index(i);
        unsigned swap = candidates[i - 1];
        candidates[i - 1] = candidates[j];
        candidates[j] = swap;
    }

    for (unsigned i = 0; i < candidate_count && *mix_count < HOME_SUGGESTION_LIMIT; ++i) {
        CatalogItem mix = recent[candidates[i]];
        snprintf(mix.title, sizeof(mix.title), "Daily Mix %u", *mix_count + 1);
        mixes[(*mix_count)++] = mix;
    }
}

static void build_discover_mixes(const CatalogItem *recent, unsigned recent_count,
                                 const CatalogItem *daily_mixes, unsigned daily_count, CatalogItem *discover,
                                 unsigned *discover_count) {
    static const char *const prefixes[HOME_SUGGESTION_LIMIT] = {
        "Discover · ", "Fresh Finds · ", "Deep Cuts · ", "Hidden Gems · ", "Beyond · ",
    };
    *discover_count = 0;

    unsigned fresh_artists[BROWSE_PAGE_SIZE];
    unsigned fresh_count = 0;
    unsigned fallback_artists[BROWSE_PAGE_SIZE];
    unsigned fallback_count = 0;

    for (unsigned i = 0; i < recent_count; ++i) {
        const CatalogItem *song = &recent[i];

        if (song->kind != ITEM_TRACK || !spotify_id_valid(song->id) || !song->detail[0]) {
            continue;
        }

        bool seen = false;

        for (unsigned j = 0; j < fresh_count; ++j) {
            if (!strcmp(recent[fresh_artists[j]].detail, song->detail)) {
                seen = true;
                break;
            }
        }

        for (unsigned j = 0; !seen && j < fallback_count; ++j) {
            if (!strcmp(recent[fallback_artists[j]].detail, song->detail)) {
                seen = true;
                break;
            }
        }

        if (seen) {
            continue;
        }

        bool in_daily = false;

        for (unsigned d = 0; d < daily_count; ++d) {
            if (!strcmp(daily_mixes[d].detail, song->detail)) {
                in_daily = true;
                break;
            }
        }

        if (!in_daily && fresh_count < BROWSE_PAGE_SIZE) {
            fresh_artists[fresh_count++] = i;
        } else if (fallback_count < BROWSE_PAGE_SIZE) {
            fallback_artists[fallback_count++] = i;
        }
    }

    for (unsigned i = fresh_count; i > 1; --i) {
        unsigned j = mix_random_index(i);
        unsigned swap = fresh_artists[i - 1];
        fresh_artists[i - 1] = fresh_artists[j];
        fresh_artists[j] = swap;
    }

    for (unsigned i = fallback_count; i > 1; --i) {
        unsigned j = mix_random_index(i);
        unsigned swap = fallback_artists[i - 1];
        fallback_artists[i - 1] = fallback_artists[j];
        fallback_artists[j] = swap;
    }

    unsigned ordered[BROWSE_PAGE_SIZE];
    unsigned total = 0;

    for (unsigned i = 0; i < fresh_count && total < BROWSE_PAGE_SIZE; ++i) {
        ordered[total++] = fresh_artists[i];
    }

    for (unsigned i = 0; i < fallback_count && total < BROWSE_PAGE_SIZE; ++i) {
        ordered[total++] = fallback_artists[i];
    }

    for (unsigned i = 0; i < total && *discover_count < HOME_SUGGESTION_LIMIT; ++i) {
        CatalogItem mix = recent[ordered[i]];
        char artist[96];
        copy_utf8(artist, sizeof(artist), mix.detail);
        snprintf(mix.title, sizeof(mix.title), "%s%.72s", prefixes[*discover_count], artist);
        discover[(*discover_count)++] = mix;
    }
}

static void finish_home_refresh(unsigned session, unsigned mask) {
    if (!mask) {
        return;
    }

    platform_lock();

    if (session == app_state.view.session_revision) {
        app_state.view.home_refresh_mask &= ~mask;

        if (!app_state.view.home_refresh_mask &&
            !strcmp(app_state.view.status, "Regenerating Home suggestions…")) {
            app_state.view.status[0] = 0;
        }
    }

    platform_unlock();
    app_wake();
}

static void populate_home_suggestions(Spotify *spotify, const Job *job, const CatalogItem *recent,
                                      unsigned recent_count, unsigned mask) {
    if (!mask) {
        return;
    }

    char skip_buf[BROWSE_PAGE_SIZE][23];
    const char *skip_playlists[BROWSE_PAGE_SIZE];
    unsigned skip_count = 0;
    CatalogItem *mixes = calloc(2 * BRIDGE_PLAYLIST_LIMIT, sizeof(*mixes));

    if (!mixes) {
        return;
    }

    CatalogItem *discover = mixes + BRIDGE_PLAYLIST_LIMIT;
    CatalogItem playlists[HOME_SUGGESTION_LIMIT];
    CatalogItem tracks[HOME_SUGGESTION_LIMIT];
    unsigned mix_count = 0;
    unsigned discover_count = 0;
    unsigned playlist_count = 0;
    unsigned track_count = 0;

    platform_lock();
    bool current = job->session == app_state.view.session_revision;

    if (current) {
        const BrowsePage *mine = &app_state.view.library[2];

        for (unsigned i = 0; i < mine->count && skip_count < BROWSE_PAGE_SIZE; ++i) {
            if (spotify_id_valid(mine->items[i].id)) {
                snprintf(skip_buf[skip_count], 23, "%s", mine->items[i].id);
                skip_playlists[skip_count] = skip_buf[skip_count];
                ++skip_count;
            }
        }

        if (!(mask & HOME_CACHE_MIXES)) {
            mix_count = app_state.view.daily_mix_count;
            memcpy(mixes, app_state.view.daily_mixes, mix_count * sizeof(*mixes));
            discover_count = app_state.view.discover_mix_count;
            memcpy(discover, app_state.view.discover_mixes, discover_count * sizeof(*discover));
        }

        if (!(mask & HOME_CACHE_PLAYLISTS)) {
            playlist_count = app_state.view.suggested_playlist_count;
            memcpy(playlists, app_state.view.suggested_playlists, playlist_count * sizeof(*playlists));
        }

        if (!(mask & HOME_CACHE_TRACKS)) {
            track_count = app_state.view.recommended_track_count;
            memcpy(tracks, app_state.view.recommended_tracks, track_count * sizeof(*tracks));
        }
    }

    platform_unlock();

    if (!current) {
        free(mixes);
        return;
    }

    CatalogItem weekly[WEEKLY_PICK_LIMIT] = {0};
    unsigned weekly_count = 0;

    if (mask & (HOME_CACHE_MIXES | HOME_CACHE_PLAYLISTS)) {
        unsigned daily_count = 0;
        unsigned top_count = 0;
        bool loaded = load_spotify_mixes(spotify, (mask & HOME_CACHE_MIXES) ? mixes : NULL, &daily_count,
                                         (mask & HOME_CACHE_MIXES) ? discover : NULL, &top_count, weekly,
                                         &weekly_count);

        if (loaded && (mask & HOME_CACHE_MIXES)) {
            mix_count = daily_count;
            discover_count = top_count;
        } else if (!loaded && (mask & HOME_CACHE_MIXES) && recent_count > 0) {
            build_daily_mixes(recent, recent_count, mixes, &mix_count);
            build_discover_mixes(recent, recent_count, mixes, mix_count, discover, &discover_count);
        }
    }

    if (recent_count > 0 && (mask & (HOME_CACHE_PLAYLISTS | HOME_CACHE_TRACKS))) {
        CatalogItem fresh_playlists[HOME_SUGGESTION_LIMIT];
        CatalogItem fresh_tracks[HOME_SUGGESTION_LIMIT];
        unsigned fresh_playlist_count = 0;
        unsigned fresh_track_count = 0;

        spotify_home_suggestions(spotify, recent, recent_count, skip_playlists, skip_count, mask,
                                 fresh_playlists, &fresh_playlist_count, fresh_tracks, &fresh_track_count,
                                 HOME_SUGGESTION_LIMIT);

        if (mask & HOME_CACHE_PLAYLISTS) {
            playlist_count = fresh_playlist_count;
            memcpy(playlists, fresh_playlists, playlist_count * sizeof(*playlists));
        }

        if (mask & HOME_CACHE_TRACKS) {
            track_count = fresh_track_count;
            memcpy(tracks, fresh_tracks, track_count * sizeof(*tracks));
        }
    }

    if (weekly_count) {
        merge_weekly_picks(weekly, weekly_count, playlists, &playlist_count);
    }

    content_save_home_suggestions_cache(mixes, mix_count, discover, discover_count, playlists, playlist_count,
                                        tracks, track_count);

    platform_lock();

    if (job->session == app_state.view.session_revision) {
        if (mix_count > 0) {
            app_state.view.daily_mix_count = mix_count;
            memcpy(app_state.view.daily_mixes, mixes, mix_count * sizeof(*mixes));
        }

        if (discover_count > 0) {
            app_state.view.discover_mix_count = discover_count;
            memcpy(app_state.view.discover_mixes, discover, discover_count * sizeof(*discover));
        }

        if (playlist_count > 0) {
            app_state.view.suggested_playlist_count = playlist_count;
            memcpy(app_state.view.suggested_playlists, playlists, playlist_count * sizeof(*playlists));
        }

        if (track_count > 0) {
            app_state.view.recommended_track_count = track_count;
            memcpy(app_state.view.recommended_tracks, tracks, track_count * sizeof(*tracks));
        }

        if (!strcmp(app_state.view.status, "Regenerating Home suggestions…")) {
            app_state.view.status[0] = 0;
        }
    }

    platform_unlock();
    free(mixes);
    app_wake();
}

void content_handle_home(Spotify *spotify, const Job *job) {
    unsigned force_mask = job->value & HOME_CACHE_ALL;
    CatalogItem cached_mixes[BRIDGE_PLAYLIST_LIMIT];
    CatalogItem cached_discover[BRIDGE_PLAYLIST_LIMIT];
    CatalogItem cached_playlists[HOME_SUGGESTION_LIMIT];
    CatalogItem cached_tracks[HOME_SUGGESTION_LIMIT];
    unsigned cached_mix_count = 0;
    unsigned cached_discover_count = 0;
    unsigned cached_playlist_count = 0;
    unsigned cached_track_count = 0;
    bool legacy_mixes = false;
    bool cache_hit = !force_mask && content_load_home_suggestions_cache(
                                        cached_mixes, &cached_mix_count, cached_discover,
                                        &cached_discover_count, cached_playlists, &cached_playlist_count,
                                        cached_tracks, &cached_track_count, &legacy_mixes);

    BrowsePage page;
    bool ok = spotify_recent_albums(spotify, &page);

    if (cache_hit && (!cached_mix_count || !cached_discover_count) && ok && page.count > 0) {
        if (!cached_mix_count) {
            build_daily_mixes(page.items, page.count, cached_mixes, &cached_mix_count);
        }

        if (!cached_discover_count) {
            build_discover_mixes(page.items, page.count, cached_mixes, cached_mix_count, cached_discover,
                                 &cached_discover_count);
        }

        content_save_home_suggestions_cache(cached_mixes, cached_mix_count, cached_discover,
                                            cached_discover_count, cached_playlists, cached_playlist_count,
                                            cached_tracks, cached_track_count);
    }

    platform_lock();
    bool need_profile = !app_state.view.profile.loaded;

    if (job->session == app_state.view.session_revision) {
        app_state.view.recent_loaded = true;
        app_state.view.recent_permission_required = !ok && spotify->last_status == 403;

        if (ok) {
            app_state.home_synced_at = (int64_t)time(NULL);
            unsigned visible_recent = page.count < BROWSE_PAGE_SIZE ? page.count : BROWSE_PAGE_SIZE;
            app_state.view.recent_count = visible_recent;
            memcpy(app_state.view.recent, page.items, visible_recent * sizeof(*app_state.view.recent));
        }

        if (cache_hit) {
            app_state.view.daily_mix_count = cached_mix_count;
            memcpy(app_state.view.daily_mixes, cached_mixes, cached_mix_count * sizeof(*cached_mixes));
            app_state.view.discover_mix_count = cached_discover_count;
            memcpy(app_state.view.discover_mixes, cached_discover,
                   cached_discover_count * sizeof(*cached_discover));
            app_state.view.suggested_playlist_count = cached_playlist_count;
            memcpy(app_state.view.suggested_playlists, cached_playlists,
                   cached_playlist_count * sizeof(*cached_playlists));
            app_state.view.recommended_track_count = cached_track_count;
            memcpy(app_state.view.recommended_tracks, cached_tracks,
                   cached_track_count * sizeof(*cached_tracks));
        }
    }

    platform_unlock();

    bool wants_spotify_mixes = rec_provider_allows_bridge((RecProviderChoice)spotify->rec_provider) &&
                               bridge_built() && bridge_has_login();
    bool stale_mix_source =
        cache_hit &&
        ((legacy_mixes && wants_spotify_mixes) ||
         (cached_mix_count > 0 && ((cached_mixes[0].kind == ITEM_PLAYLIST) != wants_spotify_mixes)));
    unsigned regen_mask =
        force_mask ? force_mask : (!cache_hit ? HOME_CACHE_ALL : (stale_mix_source ? HOME_CACHE_MIXES : 0));

    if (!need_profile) {
        platform_lock();

        if (job->session == app_state.view.session_revision) {
            app_state.startup_home_done = true;
            app_sync_startup_intro_locked();
        }

        platform_unlock();
        app_wake();
        app_save_startup_cache();

        if (regen_mask && ((ok && page.count > 0) || (regen_mask & HOME_CACHE_MIXES))) {
            populate_home_suggestions(spotify, job, ok ? page.items : NULL, ok ? page.count : 0, regen_mask);
        }

        finish_home_refresh(job->session, force_mask | regen_mask);
        return;
    }

    ProfileInfo profile = {0};

    if (!spotify_profile(spotify, &profile)) {
        platform_lock();

        if (job->session == app_state.view.session_revision) {
            app_state.startup_home_done = true;
            app_sync_startup_intro_locked();
        }

        platform_unlock();
        app_wake();
        app_save_startup_cache();

        if (regen_mask && ((ok && page.count > 0) || (regen_mask & HOME_CACHE_MIXES))) {
            populate_home_suggestions(spotify, job, ok ? page.items : NULL, ok ? page.count : 0, regen_mask);
        }

        finish_home_refresh(job->session, force_mask | regen_mask);
        return;
    }

    platform_lock();

    if (job->session == app_state.view.session_revision && !app_state.view.profile.loaded) {
        app_state.view.profile = profile;
    }

    if (job->session == app_state.view.session_revision) {
        app_state.startup_home_done = true;
        app_sync_startup_intro_locked();
    }

    platform_unlock();
    app_wake();
    app_save_startup_cache();

    if (regen_mask && ((ok && page.count > 0) || (regen_mask & HOME_CACHE_MIXES))) {
        populate_home_suggestions(spotify, job, ok ? page.items : NULL, ok ? page.count : 0, regen_mask);
    }

    finish_home_refresh(job->session, force_mask | regen_mask);
}
