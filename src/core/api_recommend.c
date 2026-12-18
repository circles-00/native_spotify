#include "api_internal.h"
#include "catalog.h"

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

void spotify_home_suggestions(Spotify *spotify, const CatalogItem *recent, unsigned recent_count,
                              const char *const *skip_playlists, unsigned skip_count, unsigned mask,
                              CatalogItem *playlists, unsigned *playlist_count, CatalogItem *tracks,
                              unsigned *track_count, unsigned limit) {
    *playlist_count = 0;
    *track_count = 0;

    if (!recent || !recent_count || !limit || !mask || !api_ensure_token(spotify)) {
        return;
    }

    const char *artists[BROWSE_PAGE_SIZE] = {0};
    unsigned artist_count = 0;

    for (unsigned i = 0; i < recent_count && artist_count < BROWSE_PAGE_SIZE; ++i) {
        if (!recent[i].detail[0]) {
            continue;
        }

        bool seen = false;

        for (unsigned j = 0; j < artist_count; ++j) {
            if (!strcmp(artists[j], recent[i].detail)) {
                seen = true;
                break;
            }
        }

        if (!seen) {
            artists[artist_count++] = recent[i].detail;
        }
    }

    for (unsigned i = artist_count; i > 1; --i) {
        unsigned j = random_index(i);
        const char *swap = artists[i - 1];
        artists[i - 1] = artists[j];
        artists[j] = swap;
    }

    if (artist_count > 3) {
        artist_count = 3;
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

    for (unsigned a = 0; a < artist_count; ++a) {
        if (pool) {
            api_rec_fetch_cooccurring_playlists(spotify, artists[a], NULL, 2, pool, &pool_count,
                                            REC_CAND_PLAYLIST, 1u << a);
        }

        BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_SONGS};

        if (!search_append(search.query, artists[a], strlen(artists[a]))) {
            continue;
        }

        BrowsePage page;

        if (!spotify_browse(spotify, &search, &page)) {
            continue;
        }

        for (unsigned i = 0; i < page.count; ++i) {
            const CatalogItem *item = &page.items[i];

            if (!item->playable || !spotify_id_valid(item->id)) {
                continue;
            }

            if (pool) {
                rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, item,
                                       REC_CAND_RECENT_ARTIST | REC_CAND_SEARCH);
            } else if (*track_count < limit && !id_in_catalog(recent, recent_count, item->id) &&
                       !id_in_catalog(tracks, *track_count, item->id)) {
                tracks[(*track_count)++] = *item;
            }
        }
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

        RecContext ctx = {.recent = recent,
                          .recent_count = recent_count,
                          .engine = &home_cfg,
                          .random_seed = rng};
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

static void rec_fetch_artist_search(Spotify *spotify, const char *query, RecCandidate *pool,
                                    unsigned *pool_count, unsigned source_flags) {
    if (!query || !query[0]) {
        return;
    }

    BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_SONGS};

    if (!search_append(search.query, query, strlen(query))) {
        return;
    }

    BrowsePage page;

    if (!spotify_browse(spotify, &search, &page)) {
        return;
    }

    for (unsigned i = 0; i < page.count; ++i) {
        rec_candidate_pool_add(pool, pool_count, REC_CANDIDATE_LIMIT, &page.items[i], source_flags);
    }
}

bool spotify_build_recommendations(Spotify *spotify, const RecEngine *engine, const CatalogItem *recent,
                                   unsigned recent_count, const CatalogItem *liked, unsigned liked_count,
                                   const CatalogItem *playlists, unsigned playlist_count,
                                   const CatalogItem *albums, unsigned album_count, RecResult *result) {
    memset(result, 0, sizeof(*result));

    if (!engine || !api_ensure_token(spotify)) {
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
        for (unsigned i = 0; i < cfg.seed_count && i < REC_SEED_LIMIT; ++i) {
            const RecSeed *seed = &cfg.seeds[i];

            if (!spotify_id_valid(seed->id)) {
                continue;
            }

            unsigned seed_bit = 1u << (i < 16 ? i : 15);

            if (seed->kind == ITEM_PLAYLIST) {
                BrowseRequest req = {.kind = BROWSE_PLAYLIST_TRACKS};
                snprintf(req.id, sizeof(req.id), "%s", seed->id);
                TrackPage *tpage = calloc(1, sizeof(*tpage));

                if (tpage && spotify_tracks_page(spotify, &req, tpage)) {
                    for (unsigned t = 0; t < tpage->count; ++t) {
                        rec_candidate_pool_add_signal(pool, &pool_count, REC_CANDIDATE_LIMIT,
                                                      &tpage->items[t], REC_CAND_SEED | REC_CAND_PLAYLIST,
                                                      seed_bit, false);
                    }
                }

                free(tpage);
            } else if (seed->kind == ITEM_ALBUM) {
                BrowseRequest req = {.kind = BROWSE_ALBUM_TRACKS};
                snprintf(req.id, sizeof(req.id), "%s", seed->id);
                BrowsePage page;

                if (spotify_browse(spotify, &req, &page)) {
                    for (unsigned t = 0; t < page.count; ++t) {
                        rec_candidate_pool_add_signal(pool, &pool_count, REC_CANDIDATE_LIMIT, &page.items[t],
                                                      REC_CAND_SEED | REC_CAND_ALBUM, seed_bit, false);
                    }
                }
            }

            const char *query = seed->kind == ITEM_ARTIST ? seed->title : seed->detail;
            const char *song_title = seed->kind == ITEM_TRACK ? seed->title : NULL;

            if ((seed->kind == ITEM_TRACK || seed->kind == ITEM_ARTIST) && query[0]) {
                unsigned pl_budget = cfg.seed_count <= 2 ? 3 : 2;
                api_rec_fetch_cooccurring_playlists(spotify, query, song_title, pl_budget, pool, &pool_count,
                                                REC_CAND_PLAYLIST, seed_bit);
                rec_fetch_artist_search(spotify, query, pool, &pool_count, REC_CAND_SEED | REC_CAND_SEARCH);
            }
        }
    }

    if ((cfg.sources & REC_SOURCE_RECENT) && recent && recent_count > 0) {
        const char *artists[BROWSE_PAGE_SIZE] = {0};
        unsigned artist_count = 0;

        for (unsigned i = 0; i < recent_count; ++i) {
            rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &recent[i],
                                   REC_CAND_RECENT_ARTIST);

            if (recent[i].detail[0] && artist_count < BROWSE_PAGE_SIZE) {
                bool seen = false;

                for (unsigned j = 0; j < artist_count; ++j) {
                    if (!strcmp(artists[j], recent[i].detail)) {
                        seen = true;
                        break;
                    }
                }

                if (!seen) {
                    artists[artist_count++] = recent[i].detail;
                }
            }
        }

        for (unsigned i = artist_count; i > 1; --i) {
            unsigned j = random_index(i);
            const char *swap = artists[i - 1];
            artists[i - 1] = artists[j];
            artists[j] = swap;
        }

        unsigned search_artists = artist_count > 3 ? 3 : artist_count;

        for (unsigned a = 0; a < search_artists; ++a) {
            api_rec_fetch_cooccurring_playlists(spotify, artists[a], NULL, 2, pool, &pool_count,
                                            REC_CAND_PLAYLIST, 1u << a);
            rec_fetch_artist_search(spotify, artists[a], pool, &pool_count,
                                    REC_CAND_RECENT_ARTIST | REC_CAND_SEARCH);
        }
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
                    rec_fetch_artist_search(spotify, like_items[pick].detail, pool, &pool_count,
                                            REC_CAND_SEARCH);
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
