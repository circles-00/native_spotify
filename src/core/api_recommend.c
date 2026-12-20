#include "api_internal.h"
#include "rec_provider.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool id_in_catalog(const CatalogItem *items, unsigned count, const char *id) {
    for (unsigned i = 0; i < count; ++i) {
        if (!strcmp(items[i].id, id)) {
            return true;
        }
    }

    return false;
}

static bool id_in_list(const char *const *ids, unsigned count, const char *id) {
    for (unsigned i = 0; i < count; ++i) {
        if (!strcmp(ids[i], id)) {
            return true;
        }
    }

    return false;
}

static unsigned random_index(unsigned bound) {
    unsigned char bytes[4] = {0};

    if (bound <= 1 || !platform_random(bytes, sizeof(bytes))) {
        return 0;
    }

    uint32_t value = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
                     ((uint32_t)bytes[3] << 24);
    return value % bound;
}

// NOTE: Up to `limit` distinct recent artists in random order, as artist seeds with IDs when known.
static unsigned recent_artist_seeds(const CatalogItem *recent, unsigned recent_count, CatalogItem *out,
                                    unsigned limit) {
    const CatalogItem *firsts[BROWSE_PAGE_SIZE];
    unsigned count = 0;

    for (unsigned i = 0; i < recent_count && count < BROWSE_PAGE_SIZE; ++i) {
        if (!recent[i].detail[0]) {
            continue;
        }

        bool seen = false;

        for (unsigned j = 0; j < count; ++j) {
            if (!strcmp(firsts[j]->detail, recent[i].detail)) {
                seen = true;
                break;
            }
        }

        if (!seen) {
            firsts[count++] = &recent[i];
        }
    }

    for (unsigned i = count; i > 1; --i) {
        unsigned j = random_index(i);
        const CatalogItem *swap = firsts[i - 1];
        firsts[i - 1] = firsts[j];
        firsts[j] = swap;
    }

    unsigned used = count < limit ? count : limit;

    for (unsigned a = 0; a < used; ++a) {
        out[a] = (CatalogItem){.kind = ITEM_ARTIST};
        copy_utf8(out[a].title, sizeof(out[a].title), firsts[a]->detail);
        copy_utf8(out[a].detail, sizeof(out[a].detail), firsts[a]->detail);

        if (spotify_id_valid(firsts[a]->artist_id)) {
            snprintf(out[a].id, sizeof(out[a].id), "%s", firsts[a]->artist_id);
        }
    }

    return used;
}

static unsigned engine_seed_items(const RecEngine *cfg, CatalogItem *out) {
    unsigned count = 0;

    for (unsigned i = 0; i < cfg->seed_count && i < REC_SEED_LIMIT; ++i) {
        const RecSeed *seed = &cfg->seeds[i];

        if (!spotify_id_valid(seed->id)) {
            continue;
        }

        out[count] = (CatalogItem){.kind = seed->kind};
        snprintf(out[count].id, sizeof(out[count].id), "%s", seed->id);
        copy_utf8(out[count].title, sizeof(out[count].title), seed->title);
        copy_utf8(out[count].detail, sizeof(out[count].detail), seed->detail);
        ++count;
    }

    return count;
}

void spotify_home_suggestions(Spotify *spotify, const CatalogItem *recent, unsigned recent_count,
                              const char *const *skip_playlists, unsigned skip_count, unsigned mask,
                              CatalogItem *playlists, unsigned *playlist_count, CatalogItem *tracks,
                              unsigned *track_count, unsigned limit) {
    *playlist_count = 0;
    *track_count = 0;

    if (!recent || !recent_count || !limit || !mask || !spotify_ensure_token(spotify)) {
        return;
    }

    CatalogItem artist_seeds[3];
    unsigned artist_count = recent_artist_seeds(recent, recent_count, artist_seeds, 3);
    const char *artists[3];

    for (unsigned a = 0; a < artist_count; ++a) {
        artists[a] = artist_seeds[a].title;
    }

    if (mask & 2u) {
        static const char *const featured_names[2] = {"Discover Weekly", "Release Radar"};

        for (unsigned f = 0; f < 2 && *playlist_count < limit; ++f) {
            BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_PLAYLISTS};

            if (!search_append(search.query, featured_names[f], strlen(featured_names[f]))) {
                continue;
            }

            BrowsePage page;

            if (!spotify_browse(spotify, &search, &page)) {
                continue;
            }

            for (unsigned i = 0; i < page.count; ++i) {
                const CatalogItem *item = &page.items[i];

                if (!spotify_id_valid(item->id) || strcmp(item->owner_id, "spotify") != 0 ||
                    strcmp(item->title, featured_names[f]) != 0 ||
                    id_in_catalog(playlists, *playlist_count, item->id)) {
                    continue;
                }

                playlists[(*playlist_count)++] = *item;
                break;
            }
        }
    }

    unsigned per_artist = artist_count > 1 ? (limit + artist_count - 1) / artist_count : limit;

    for (unsigned a = 0; (mask & 2u) && a < artist_count && *playlist_count < limit; ++a) {
        BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_PLAYLISTS};

        if (!search_append(search.query, artists[a], strlen(artists[a]))) {
            continue;
        }

        BrowsePage page;

        if (!spotify_browse(spotify, &search, &page)) {
            continue;
        }

        unsigned added = 0;

        for (unsigned i = 0; i < page.count && *playlist_count < limit && added < per_artist; ++i) {
            const CatalogItem *item = &page.items[i];

            if (!spotify_id_valid(item->id) || id_in_list(skip_playlists, skip_count, item->id) ||
                id_in_catalog(playlists, *playlist_count, item->id)) {
                continue;
            }

            playlists[(*playlist_count)++] = *item;
            ++added;
        }
    }

    if (!(mask & 4u)) {
        return;
    }

    RecCandidate *pool = calloc(REC_CANDIDATE_LIMIT, sizeof(*pool));
    unsigned pool_count = 0;

    if (pool && artist_count) {
        RecRequest request = {
            .mode = REC_MODE_MIX,
            .seeds = artist_seeds,
            .seed_count = artist_count,
            .want = limit,
            .playlist_budget = 2,
            .search_flags = REC_CAND_RECENT_ARTIST | REC_CAND_SEARCH,
        };
        rec_gather(spotify, &request, pool, &pool_count);
    }

    if (pool && pool_count > 0) {
        RecEngine home_cfg;
        rec_engine_default(&home_cfg);
        home_cfg.discovery = 65;
        home_cfg.diversity = 85;
        home_cfg.popularity = 55;
        home_cfg.track_limit = limit < 10 ? 10 : limit;
        home_cfg.skip_recent = true;

        uint32_t rng = 1;
        platform_random((unsigned char *)&rng, sizeof(rng));

        RecContext ctx = {
            .recent = recent, .recent_count = recent_count, .engine = &home_cfg, .random_seed = rng};
        RecResult *ranked = calloc(1, sizeof(*ranked));

        if (ranked) {
            rec_rank_candidates(pool, pool_count, &ctx, ranked);

            for (unsigned i = 0; i < ranked->count && *track_count < limit; ++i) {
                tracks[(*track_count)++] = ranked->tracks[i];
            }

            free(ranked);
        }
    }

    free(pool);
}

bool spotify_build_recommendations(Spotify *spotify, const RecEngine *engine, const CatalogItem *recent,
                                   unsigned recent_count, const CatalogItem *liked, unsigned liked_count,
                                   const CatalogItem *playlists, unsigned playlist_count,
                                   const CatalogItem *albums, unsigned album_count, RecResult *result) {
    memset(result, 0, sizeof(*result));

    if (!engine || !spotify_ensure_token(spotify)) {
        return false;
    }

    RecEngine cfg = *engine;
    rec_engine_normalize(&cfg);

    RecCandidate *pool = calloc(REC_CANDIDATE_LIMIT, sizeof(*pool));

    if (!pool) {
        snprintf(spotify->message, sizeof(spotify->message), "Out of memory while building mix.");
        return false;
    }

    unsigned pool_count = 0;

    if ((cfg.sources & REC_SOURCE_SEEDS) && cfg.seed_count > 0) {
        CatalogItem seeds[REC_SEED_LIMIT];
        RecRequest request = {
            .mode = REC_MODE_MIX,
            .seeds = seeds,
            .seed_count = engine_seed_items(&cfg, seeds),
            .want = cfg.track_limit,
            .search_flags = REC_CAND_SEED | REC_CAND_SEARCH,
        };
        rec_gather(spotify, &request, pool, &pool_count);
    }

    if ((cfg.sources & REC_SOURCE_RECENT) && recent && recent_count > 0) {
        for (unsigned i = 0; i < recent_count; ++i) {
            rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &recent[i],
                                   REC_CAND_RECENT_ARTIST);
        }

        CatalogItem artist_seeds[3];
        RecRequest request = {
            .mode = REC_MODE_MIX,
            .seeds = artist_seeds,
            .seed_count = recent_artist_seeds(recent, recent_count, artist_seeds, 3),
            .want = cfg.track_limit,
            .playlist_budget = 2,
            .search_flags = REC_CAND_RECENT_ARTIST | REC_CAND_SEARCH,
        };
        rec_gather(spotify, &request, pool, &pool_count);
    }

    if (cfg.sources & REC_SOURCE_LIKED) {
        TrackPage *fetched_likes = NULL;
        const CatalogItem *like_items = liked;
        unsigned like_total = liked_count;

        if (!like_items || !like_total) {
            fetched_likes = calloc(1, sizeof(*fetched_likes));
            BrowseRequest req = {.kind = BROWSE_SAVED_TRACKS};

            if (fetched_likes && spotify_tracks_page(spotify, &req, fetched_likes)) {
                like_items = fetched_likes->items;
                like_total = fetched_likes->count;
            }
        }

        for (unsigned i = 0; i < like_total; ++i) {
            CatalogItem item = like_items[i];
            item.liked = true;
            rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &item, REC_CAND_LIKED);
        }

        if (like_total > 0 && cfg.discovery >= 40) {
            unsigned searches = like_total > 2 ? 2 : like_total;

            for (unsigned s = 0; s < searches; ++s) {
                unsigned pick = random_index(like_total);

                if (like_items[pick].detail[0]) {
                    api_rec_fetch_artist_songs(spotify, like_items[pick].detail, like_items[pick].artist_id,
                                               pool, &pool_count, REC_CAND_SEARCH);
                }
            }
        }

        free(fetched_likes);
    }

    if ((cfg.sources & REC_SOURCE_PLAYLISTS) && playlists && playlist_count > 0) {
        unsigned sample = playlist_count > 2 ? 2 : playlist_count;
        unsigned picked[2] = {0, 0};

        for (unsigned s = 0; s < sample; ++s) {
            unsigned idx = random_index(playlist_count);

            if (s == 1 && idx == picked[0] && playlist_count > 1) {
                idx = (idx + 1) % playlist_count;
            }

            picked[s] = idx;

            if (!spotify_id_valid(playlists[idx].id)) {
                continue;
            }

            BrowseRequest req = {.kind = BROWSE_PLAYLIST_TRACKS};
            snprintf(req.id, sizeof(req.id), "%s", playlists[idx].id);
            TrackPage *tpage = calloc(1, sizeof(*tpage));

            if (tpage && spotify_tracks_page(spotify, &req, tpage)) {
                for (unsigned t = 0; t < tpage->count; ++t) {
                    rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &tpage->items[t],
                                           REC_CAND_PLAYLIST);
                }
            }

            free(tpage);
        }
    }

    if ((cfg.sources & REC_SOURCE_ALBUMS) && albums && album_count > 0) {
        unsigned sample = album_count > 2 ? 2 : album_count;
        unsigned picked[2] = {0, 0};

        for (unsigned s = 0; s < sample; ++s) {
            unsigned idx = random_index(album_count);

            if (s == 1 && idx == picked[0] && album_count > 1) {
                idx = (idx + 1) % album_count;
            }

            picked[s] = idx;

            if (!spotify_id_valid(albums[idx].id)) {
                continue;
            }

            BrowseRequest req = {.kind = BROWSE_ALBUM_TRACKS};
            snprintf(req.id, sizeof(req.id), "%s", albums[idx].id);
            BrowsePage page;

            if (spotify_browse(spotify, &req, &page)) {
                for (unsigned t = 0; t < page.count; ++t) {
                    rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &page.items[t],
                                           REC_CAND_ALBUM);
                }
            }
        }
    }

    uint32_t rng = 1;
    platform_random((unsigned char *)&rng, sizeof(rng));

    RecContext ctx = {.recent = recent,
                      .recent_count = recent_count,
                      .liked = liked,
                      .liked_count = liked_count,
                      .engine = &cfg,
                      .random_seed = rng};
    rec_rank_candidates(pool, pool_count, &ctx, result);
    free(pool);

    if (result->count == 0) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "No tracks matched these rules. Try enabling more sources or relaxing filters.");
        return false;
    }

    return true;
}
