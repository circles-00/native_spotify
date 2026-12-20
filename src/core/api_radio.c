#include "api_internal.h"
#include "rec_provider.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned spotify_radio_tracks_mode(Spotify *spotify, const CatalogItem *seed, CatalogItem *tracks,
                                          unsigned limit, bool discover_mode) {
    if (!seed || !tracks || !limit || !spotify_ensure_token(spotify)) {
        return 0;
    }

    RecCandidate *pool = calloc(REC_CANDIDATE_LIMIT, sizeof(*pool));

    if (!pool) {
        return 0;
    }

    unsigned pool_count = 0;
    unsigned api_limit = limit < SONG_RADIO_LIMIT ? limit : SONG_RADIO_LIMIT;

    RecRequest request = {
        .mode = discover_mode ? REC_MODE_DISCOVER : REC_MODE_RADIO,
        .seeds = seed,
        .seed_count = 1,
        .want = api_limit,
    };
    RecGatherResult gathered = rec_gather(spotify, &request, pool, &pool_count);

    RecEngine radio_cfg;
    rec_engine_default(&radio_cfg);
    radio_cfg.discovery = discover_mode ? 90 : 60;
    radio_cfg.diversity = discover_mode ? 80 : 45;
    radio_cfg.popularity = discover_mode ? 42 : 55;
    radio_cfg.era_weight = discover_mode ? 55 : 50;
    radio_cfg.track_limit = api_limit;
    radio_cfg.skip_recent = discover_mode;
    radio_cfg.allow_explicit = true;
    rec_engine_toggle_seed(&radio_cfg, seed);

    uint32_t rng = 1;
    platform_random((unsigned char *)&rng, sizeof(rng));

    // NOTE: Spotify's own station order is curated; keep it and only apply caps and song limits.
    RecContext ctx = {.recent = seed,
                      .recent_count = 1,
                      .engine = &radio_cfg,
                      .random_seed = rng,
                      .keep_order = gathered.ordered};
    RecResult *ranked = calloc(1, sizeof(*ranked));
    unsigned out_count = 0;

    if (ranked) {
        rec_rank_candidates(pool, pool_count, &ctx, ranked);

        for (unsigned i = 0; i < ranked->count && out_count < limit; ++i) {
            if (strcmp(ranked->tracks[i].id, seed->id) != 0) {
                tracks[out_count++] = ranked->tracks[i];
            }
        }

        free(ranked);
    }

    free(pool);
    return out_count;
}

unsigned spotify_radio_tracks(Spotify *spotify, const CatalogItem *seed, CatalogItem *tracks,
                              unsigned limit) {
    return spotify_radio_tracks_mode(spotify, seed, tracks, limit, false);
}

bool spotify_song_radio(Spotify *spotify, const CatalogItem *seed, SongRadio *radio) {
    if (seed->kind != ITEM_TRACK || !spotify_id_valid(seed->id)) {
        snprintf(spotify->message, sizeof(spotify->message), "Song radio requires a Spotify track.");
        return false;
    }

    bool is_daily_mix = !strncmp(seed->title, "Daily Mix ", 10);
    bool is_discover_mix =
        !strncmp(seed->title, "Discover · ", 11) || !strncmp(seed->title, "Deep Cuts · ", 12) ||
        !strncmp(seed->title, "Fresh Finds · ", 14) || !strncmp(seed->title, "Hidden Gems · ", 14) ||
        !strncmp(seed->title, "Beyond · ", 9);
    bool is_mix = is_daily_mix || is_discover_mix;

    if (is_mix) {
        CatalogItem real_seed = *seed;
        real_seed.title[0] = 0;
        radio->count =
            spotify_radio_tracks_mode(spotify, &real_seed, radio->tracks, SONG_RADIO_LIMIT, is_discover_mix);
    } else {
        radio->tracks[0] = *seed;
        radio->count =
            1 + spotify_radio_tracks_mode(spotify, seed, radio->tracks + 1, SONG_RADIO_LIMIT - 1, false);
    }

    if ((is_mix ? radio->count == 0 : radio->count == 1) && spotify->last_status >= 200 &&
        spotify->last_status < 300) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Spotify returned no recommendations or songs for this artist.");
    }

    if ((is_mix ? radio->count == 0 : radio->count == 1) &&
        (spotify->last_status < 200 || spotify->last_status >= 300)) {
        char reason[160];
        copy_utf8(reason, sizeof(reason), spotify->message);
        snprintf(spotify->message, sizeof(spotify->message), "Could not load radio songs (HTTP %d): %s",
                 spotify->last_status, reason);
    }

    return true;
}
