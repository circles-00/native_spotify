#include "api_internal.h"
#include "browse_internal.h"
#include "rec_crawl_internal.h"
#include "rec_provider.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// NOTE: The built-in provider. It rebuilds Spotify's playlist co-occurrence signal on demand: search
// playlists that feature the seed, keep the coherent ones, and pool their tracks plus artist songs.

#define RADIO_SEARCH_PAGES 6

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

// NOTE: Prefer an artist-filtered search so "R.E.M." the band never pulls in songs titled "REM".
static bool radio_song_query(const CatalogItem *seed, BrowseRequest *search, bool *by_artist) {
    *search = (BrowseRequest){.kind = BROWSE_SEARCH, .filter = SEARCH_SONGS};
    *by_artist = seed->detail[0] != 0;

    if (*by_artist) {
        return search_artist_query(search->query, seed->detail);
    }

    return seed->title[0] && search_append(search->query, seed->title, strlen(seed->title));
}

static unsigned radio_search_page_count(unsigned count, unsigned limit) {
    unsigned missing = limit > count ? limit - count : 0;
    unsigned pages = (missing + BROWSE_PAGE_SIZE - 1) / BROWSE_PAGE_SIZE;

    // NOTE: Artist filtering drops some rows, so ask for one spare page.
    if (pages) {
        ++pages;
    }

    return pages > RADIO_SEARCH_PAGES ? RADIO_SEARCH_PAGES : pages;
}

static void radio_prepare_song_pages(const BrowseRequest *search, ApiBrowseCall *calls, unsigned page_count) {
    for (unsigned i = 0; i < page_count; ++i) {
        calls[i].request = *search;
        calls[i].request.offset = i * BROWSE_PAGE_SIZE;
    }
}

static unsigned radio_merge_song_pages(const CatalogItem *seed, bool by_artist, const ApiBrowseCall *calls,
                                       unsigned page_count, CatalogItem *tracks, unsigned count,
                                       unsigned limit) {
    for (unsigned p = 0; p < page_count && count < limit; ++p) {
        if (!calls[p].ok) {
            break;
        }

        const BrowsePage *page = &calls[p].page;

        for (unsigned i = 0; i < page->count && count < limit; ++i) {
            const CatalogItem *item = &page->items[i];

            if (by_artist && !browse_track_by_artist(item, seed->detail, seed->artist_id)) {
                continue;
            }

            if (radio_track_is_new(item, seed, tracks, count)) {
                tracks[count++] = *item;
            }
        }

        if (!page->has_next) {
            break;
        }
    }

    return count;
}

static bool radio_shares_artist(const CatalogItem *track, const CatalogItem *seed) {
    bool seed_has_ids = false;

    if (spotify_id_valid(seed->artist_id)) {
        seed_has_ids = true;

        if (browse_track_by_artist(track, NULL, seed->artist_id)) {
            return true;
        }
    }

    for (unsigned i = 0; i < sizeof(seed->guest_artist_ids) / sizeof(seed->guest_artist_ids[0]); ++i) {
        if (!spotify_id_valid(seed->guest_artist_ids[i])) {
            continue;
        }

        seed_has_ids = true;

        if (browse_track_by_artist(track, NULL, seed->guest_artist_ids[i])) {
            return true;
        }
    }

    return !seed_has_ids;
}

void api_rec_fetch_artist_songs(Spotify *spotify, const char *artist_name, const char *artist_id,
                                RecCandidate *pool, unsigned *pool_count, unsigned source_flags) {
    BrowseRequest search = {.kind = BROWSE_SEARCH, .filter = SEARCH_SONGS};

    if (!search_artist_query(search.query, artist_name)) {
        return;
    }

    BrowsePage page;

    if (!spotify_browse(spotify, &search, &page)) {
        return;
    }

    for (unsigned i = 0; i < page.count; ++i) {
        if (browse_track_by_artist(&page.items[i], artist_name, artist_id)) {
            rec_candidate_pool_add(pool, pool_count, REC_CANDIDATE_LIMIT, &page.items[i], source_flags);
        }
    }
}

static void radio_drop_seed_artist(const CatalogItem *seed, const char *artist_query, RecCandidate *pool,
                                   unsigned *pool_count) {
    unsigned kept = 0;
    const char *artist_id = seed->detail[0] ? seed->artist_id : NULL;

    for (unsigned i = 0; i < *pool_count; ++i) {
        if (!browse_track_by_artist(&pool[i].track, artist_query, artist_id)) {
            if (kept != i) {
                pool[kept] = pool[i];
            }

            ++kept;
        }
    }

    if (kept >= 20) {
        *pool_count = kept;
    }
}

static void radio_add_searches(Spotify *spotify, const CatalogItem *seed, bool need_songs,
                               unsigned song_target, RecCandidate *pool, unsigned *pool_count) {
    BrowseRequest search = {0};
    bool by_artist = false;
    unsigned page_count = need_songs ? radio_search_page_count(0, song_target) : 0;

    if (page_count && !radio_song_query(seed, &search, &by_artist)) {
        page_count = 0;
    }

    bool need_guests = seed->guest_artists[0] && *pool_count < REC_CANDIDATE_LIMIT;
    unsigned call_count = page_count + (need_guests ? 1 : 0);

    if (!call_count) {
        return;
    }

    // NOTE: Song pages and the guest-artist search are independent, so they share one round.
    ApiBrowseCall *calls = calloc(call_count, sizeof(*calls));

    if (!calls) {
        return;
    }

    radio_prepare_song_pages(&search, calls, page_count);

    ApiBrowseCall *guest = need_guests ? &calls[page_count] : NULL;

    if (guest) {
        guest->request = (BrowseRequest){.kind = BROWSE_SEARCH, .filter = SEARCH_SONGS};
        search_append(guest->request.query, seed->guest_artists, strlen(seed->guest_artists));
    }

    api_browse_parallel(spotify, calls, call_count);

    CatalogItem *songs = page_count ? calloc(SONG_RADIO_LIMIT, sizeof(*songs)) : NULL;

    if (songs) {
        unsigned target = song_target < SONG_RADIO_LIMIT ? song_target : SONG_RADIO_LIMIT;
        unsigned song_count = radio_merge_song_pages(seed, by_artist, calls, page_count, songs, 0, target);

        for (unsigned i = 0; i < song_count; ++i) {
            rec_candidate_pool_add(pool, pool_count, REC_CANDIDATE_LIMIT, &songs[i],
                                   REC_CAND_SEED | REC_CAND_SEARCH);
        }

        free(songs);
    }

    if (guest && guest->ok) {
        for (unsigned i = 0; i < guest->page.count; ++i) {
            const CatalogItem *item = &guest->page.items[i];

            if (strcmp(item->id, seed->id) != 0 && radio_shares_artist(item, seed)) {
                rec_candidate_pool_add(pool, pool_count, REC_CANDIDATE_LIMIT, item, REC_CAND_SEARCH);
            }
        }
    }

    free(calls);
}

static void crawl_radio_seed(Spotify *spotify, const CatalogItem *seed, bool discover_mode, unsigned want,
                             RecCandidate *pool, unsigned *pool_count) {
    unsigned api_limit = want < SONG_RADIO_LIMIT ? want : SONG_RADIO_LIMIT;
    const char *artist_query = seed->detail[0] ? seed->detail : seed->title;
    const char *artist_id = seed->detail[0] ? seed->artist_id : NULL;
    const char *song_title = (!discover_mode && seed->kind == ITEM_TRACK) ? seed->title : NULL;

    if (artist_query[0]) {
        rec_crawl_cooccurring_playlists(spotify, artist_query, artist_id, song_title, discover_mode ? 6 : 4,
                                        pool, pool_count, REC_CAND_PLAYLIST, 1u);
    }

    if (discover_mode && artist_query[0] && *pool_count >= 25) {
        radio_drop_seed_artist(seed, artist_query, pool, pool_count);
    }

    bool need_songs = (!discover_mode && *pool_count < api_limit * 2) || (discover_mode && *pool_count < 15);
    unsigned song_target = *pool_count < api_limit ? api_limit : 12;
    radio_add_searches(spotify, seed, need_songs, song_target, pool, pool_count);
}

static void crawl_collection_seed(Spotify *spotify, const CatalogItem *seed, unsigned seed_bit,
                                  RecCandidate *pool, unsigned *pool_count) {
    if (seed->kind == ITEM_PLAYLIST) {
        BrowseRequest request = {.kind = BROWSE_PLAYLIST_TRACKS};
        snprintf(request.id, sizeof(request.id), "%s", seed->id);
        TrackPage *page = calloc(1, sizeof(*page));

        if (page && spotify_tracks_page(spotify, &request, page)) {
            for (unsigned t = 0; t < page->count; ++t) {
                rec_candidate_pool_add_signal(pool, pool_count, REC_CANDIDATE_LIMIT, &page->items[t],
                                              REC_CAND_SEED | REC_CAND_PLAYLIST, seed_bit, false);
            }
        }

        free(page);
        return;
    }

    BrowseRequest request = {.kind = BROWSE_ALBUM_TRACKS};
    snprintf(request.id, sizeof(request.id), "%s", seed->id);
    BrowsePage page;

    if (spotify_browse(spotify, &request, &page)) {
        for (unsigned t = 0; t < page.count; ++t) {
            rec_candidate_pool_add_signal(pool, pool_count, REC_CANDIDATE_LIMIT, &page.items[t],
                                          REC_CAND_SEED | REC_CAND_ALBUM, seed_bit, false);
        }
    }
}

static void crawl_mix_seed(Spotify *spotify, const RecRequest *request, unsigned index, RecCandidate *pool,
                           unsigned *pool_count) {
    const CatalogItem *seed = &request->seeds[index];
    unsigned seed_bit = rec_seed_bit(request, index);

    if (!spotify_id_valid(seed->id) && seed->kind != ITEM_ARTIST) {
        return;
    }

    if (seed->kind == ITEM_PLAYLIST || seed->kind == ITEM_ALBUM) {
        crawl_collection_seed(spotify, seed, seed_bit, pool, pool_count);
        return;
    }

    bool is_artist = seed->kind == ITEM_ARTIST;
    const char *query = is_artist ? seed->title : seed->detail;
    const char *artist_id = is_artist && spotify_id_valid(seed->id) ? seed->id : NULL;
    const char *song_title = is_artist ? NULL : seed->title;

    if (!query[0]) {
        return;
    }

    unsigned budget = request->playlist_budget;

    if (!budget) {
        budget = request->seed_count <= 2 ? 3 : 2;
    }

    rec_crawl_cooccurring_playlists(spotify, query, artist_id, song_title, budget, pool, pool_count,
                                    REC_CAND_PLAYLIST, seed_bit);
    api_rec_fetch_artist_songs(spotify, query, artist_id, pool, pool_count,
                               request->search_flags ? request->search_flags
                                                     : REC_CAND_SEED | REC_CAND_SEARCH);
}

static bool crawl_available(void) {
    return true;
}

static bool crawl_gather(Spotify *spotify, const RecRequest *request, RecCandidate *pool,
                         unsigned *pool_count) {
    unsigned before = *pool_count;

    if (!request->seed_count) {
        return false;
    }

    if (request->mode != REC_MODE_MIX) {
        crawl_radio_seed(spotify, &request->seeds[0], request->mode == REC_MODE_DISCOVER, request->want, pool,
                         pool_count);
    } else {
        for (unsigned i = 0; i < request->seed_count && *pool_count < REC_CANDIDATE_LIMIT; ++i) {
            crawl_mix_seed(spotify, request, i, pool, pool_count);
        }
    }

    return *pool_count > before;
}

const RecProvider rec_provider_crawl = {
    .name = "builtin",
    .available = crawl_available,
    .gather = crawl_gather,
};
