#include "api_internal.h"
#include "catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool radio_track_is_new(const CatalogItem *track, const CatalogItem *seed, const CatalogItem *tracks,
                              unsigned count) {
    if (track->kind != ITEM_TRACK || !item_can_play(track) || !strcmp(track->id, seed->id)) {
        return false;
    }

    for (unsigned i = 0; i < count; ++i) {
        if (!strcmp(track->id, tracks[i].id)) {
            return false;
        }
    }

    return true;
}

static unsigned radio_fill_from_search(Spotify *spotify, const CatalogItem *seed, CatalogItem *tracks,
                                       unsigned count, unsigned limit) {
    BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_SONGS};
    const char *query = seed->detail[0] ? seed->detail : seed->title;

    if (!query[0] || !search_append(search.query, query, strlen(query))) {
        return count;
    }

    for (unsigned attempt = 0; attempt < 12 && count < limit; ++attempt) {
        BrowsePage page;

        if (!spotify_browse(spotify, &search, &page)) {
            break;
        }

        for (unsigned i = 0; i < page.count && count < limit; ++i) {
            if (radio_track_is_new(&page.items[i], seed, tracks, count)) {
                tracks[count++] = page.items[i];
            }
        }

        if (!page.has_next || !page.limit) {
            break;
        }

        search.offset = page.offset + page.limit;
    }

    return count;
}

static bool ascii_contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle || !needle[0]) {
        return false;
    }

    size_t nlen = strlen(needle);

    for (size_t i = 0; haystack[i]; ++i) {
        size_t j = 0;

        while (j < nlen && haystack[i + j]) {
            unsigned char a = (unsigned char)haystack[i + j];
            unsigned char b = (unsigned char)needle[j];

            if ((a >= 'A' && a <= 'Z' ? a + 32 : a) != (b >= 'A' && b <= 'Z' ? b + 32 : b)) {
                break;
            }

            ++j;
        }

        if (j == nlen) {
            return true;
        }
    }

    return false;
}

void api_rec_fetch_cooccurring_playlists(Spotify *spotify, const char *artist_name,
                                            const char *track_title, unsigned max_playlists,
                                            RecCandidate *pool, unsigned *pool_count, unsigned source_flags,
                                            unsigned seed_bit) {
    if (!artist_name || !artist_name[0] || !max_playlists || *pool_count >= REC_CANDIDATE_LIMIT) {
        return;
    }

    char queries[2][160];
    unsigned query_count = 0;

    if (track_title && track_title[0]) {
        snprintf(queries[query_count++], sizeof(queries[0]), "%.75s %.75s", artist_name, track_title);
    } else {
        snprintf(queries[query_count++], sizeof(queries[0]), "%.140s mix", artist_name);
    }

    snprintf(queries[query_count++], sizeof(queries[0]), "%.150s", artist_name);

    char seen_ids[8][23];
    unsigned seen_count = 0;
    unsigned fetched = 0;

    for (unsigned q = 0; q < query_count && fetched < max_playlists && *pool_count < REC_CANDIDATE_LIMIT; ++q) {
        BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_PLAYLISTS};

        if (!search_append(search.query, queries[q], strlen(queries[q]))) {
            continue;
        }

        BrowsePage page;

        if (!spotify_browse(spotify, &search, &page)) {
            continue;
        }

        for (unsigned i = 0; i < page.count && fetched < max_playlists && *pool_count < REC_CANDIDATE_LIMIT;
             ++i) {
            const CatalogItem *pl = &page.items[i];

            if (!spotify_id_valid(pl->id)) {
                continue;
            }

            bool already = false;

            for (unsigned s = 0; s < seen_count; ++s) {
                if (!strcmp(seen_ids[s], pl->id)) {
                    already = true;
                    break;
                }
            }

            if (already) {
                continue;
            }

            if (seen_count < 8) {
                snprintf(seen_ids[seen_count++], 23, "%s", pl->id);
            }

            BrowseRequest req = {.kind = BROWSE_PLAYLIST_TRACKS};
            snprintf(req.id, sizeof(req.id), "%s", pl->id);
            TrackPage *tpage = calloc(1, sizeof(*tpage));

            if (tpage && spotify_tracks_page(spotify, &req, tpage) && tpage->count >= 4) {
                unsigned seed_hits[TRACKS_PAGE_SIZE];
                unsigned seed_hit_count = 0;

                for (unsigned t = 0; t < tpage->count; ++t) {
                    if (ascii_contains_ci(tpage->items[t].detail, artist_name)) {
                        seed_hits[seed_hit_count++] = t;
                    }
                }

                bool relevant = seed_hit_count > 0;
                bool discography = seed_hit_count * 10 > tpage->count * 7;

                if (relevant && !discography) {
                    ++fetched;

                    for (unsigned t = 0; t < tpage->count && *pool_count < REC_CANDIDATE_LIMIT; ++t) {
                        bool is_neighbor = false;

                        for (unsigned h = 0; h < seed_hit_count; ++h) {
                            unsigned diff = t > seed_hits[h] ? t - seed_hits[h] : seed_hits[h] - t;

                            if (diff > 0 && diff <= 3) {
                                is_neighbor = true;
                                break;
                            }
                        }

                        rec_candidate_pool_add_signal(pool, pool_count, REC_CANDIDATE_LIMIT,
                                                      &tpage->items[t], source_flags, seed_bit, is_neighbor);
                    }
                }
            }

            free(tpage);
        }
    }
}

static unsigned spotify_radio_tracks_mode(Spotify *spotify, const CatalogItem *seed, CatalogItem *tracks,
                                          unsigned limit, bool discover_mode) {
    if (!seed || !tracks || !limit || !api_ensure_token(spotify)) {
        return 0;
    }

    RecCandidate *pool = calloc(REC_CANDIDATE_LIMIT, sizeof(*pool));

    if (!pool) {
        return radio_fill_from_search(spotify, seed, tracks, 0, limit);
    }

    unsigned pool_count = 0;
    unsigned api_limit = limit < SONG_RADIO_LIMIT ? limit : SONG_RADIO_LIMIT;

    const char *artist_query = seed->detail[0] ? seed->detail : seed->title;
    const char *song_title = (!discover_mode && seed->kind == ITEM_TRACK) ? seed->title : NULL;

    if (artist_query[0] && pool_count < REC_CANDIDATE_LIMIT) {
        api_rec_fetch_cooccurring_playlists(spotify, artist_query, song_title, discover_mode ? 6 : 4, pool,
                                        &pool_count, REC_CAND_PLAYLIST, 1u);
    }

    if (discover_mode && artist_query[0] && pool_count >= 25) {
        unsigned kept = 0;

        for (unsigned i = 0; i < pool_count; ++i) {
            if (!pool[i].track.detail[0] || !ascii_contains_ci(pool[i].track.detail, artist_query)) {
                if (kept != i) {
                    pool[kept] = pool[i];
                }

                ++kept;
            }
        }

        if (kept >= 20) {
            pool_count = kept;
        }
    }

    if ((!discover_mode && pool_count < api_limit * 2) || (discover_mode && pool_count < 15)) {
        CatalogItem search_tracks[SONG_RADIO_LIMIT];
        unsigned search_target = pool_count < api_limit ? api_limit : 12;
        unsigned search_count = radio_fill_from_search(spotify, seed, search_tracks, 0, search_target);

        for (unsigned i = 0; i < search_count; ++i) {
            rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &search_tracks[i],
                                   REC_CAND_SEED | REC_CAND_SEARCH);
        }
    }

    if (seed->guest_artists[0] && pool_count < REC_CANDIDATE_LIMIT) {
        BrowseRequest guest_search = {.kind = BROWSE_SEARCH, .filter = SEARCH_SONGS};

        if (search_append(guest_search.query, seed->guest_artists, strlen(seed->guest_artists))) {
            BrowsePage page;

            if (spotify_browse(spotify, &guest_search, &page)) {
                for (unsigned i = 0; i < page.count; ++i) {
                    if (strcmp(page.items[i].id, seed->id) != 0) {
                        rec_candidate_pool_add(pool, &pool_count, REC_CANDIDATE_LIMIT, &page.items[i],
                                               REC_CAND_SEARCH);
                    }
                }
            }
        }
    }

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

    RecContext ctx = {.recent = seed, .recent_count = 1, .engine = &radio_cfg, .random_seed = rng};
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

unsigned spotify_radio_tracks(Spotify *spotify, const CatalogItem *seed, CatalogItem *tracks, unsigned limit) {
    return spotify_radio_tracks_mode(spotify, seed, tracks, limit, false);
}

bool spotify_song_radio(Spotify *spotify, const CatalogItem *seed, SongRadio *radio) {
    if (seed->kind != ITEM_TRACK || !spotify_id_valid(seed->id)) {
        snprintf(spotify->message, sizeof(spotify->message), "Song radio requires a Spotify track.");
        return false;
    }

    bool is_daily_mix = !strncmp(seed->title, "Daily Mix ", 10);
    bool is_discover_mix = !strncmp(seed->title, "Discover · ", 11) ||
                           !strncmp(seed->title, "Deep Cuts · ", 12) ||
                           !strncmp(seed->title, "Fresh Finds · ", 14) ||
                           !strncmp(seed->title, "Hidden Gems · ", 14) ||
                           !strncmp(seed->title, "Beyond · ", 9);
    bool is_mix = is_daily_mix || is_discover_mix;

    if (is_mix) {
        CatalogItem real_seed = *seed;
        real_seed.title[0] = 0;
        radio->count = spotify_radio_tracks_mode(spotify, &real_seed, radio->tracks, SONG_RADIO_LIMIT,
                                                 is_discover_mix);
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
