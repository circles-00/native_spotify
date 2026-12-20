#include "api_internal.h"
#include "browse_internal.h"
#include "rec_crawl_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// NOTE: Playlist co-occurrence for the built-in provider: playlists that feature the seed artist,
// filtered to coherent ones, contribute their tracks with neighbour signals around the seed.

#define COOCCUR_QUERY_LIMIT 2
#define COOCCUR_FETCH_LIMIT 8
#define COOCCUR_SPARE_PLAYLISTS 3
#define COOCCUR_ARTIST_LIMIT 64
#define COOCCUR_MIN_COHERENCE 10
#define COOCCUR_FETCH_TIMEOUT_MS 2500

typedef struct {
    uint32_t keys[COOCCUR_ARTIST_LIMIT];
    unsigned count;
} ArtistSet;

static bool cooccur_id_seen(char ids[][23], unsigned count, const char *id) {
    for (unsigned i = 0; i < count; ++i) {
        if (!strcmp(ids[i], id)) {
            return true;
        }
    }

    return false;
}

static void cooccur_add_playlist(const TrackPage *tpage, const char *artist_name, const char *artist_id,
                                 RecCandidate *pool, unsigned *pool_count, unsigned source_flags,
                                 unsigned seed_bit) {
    unsigned seed_hits[TRACKS_PAGE_SIZE];
    unsigned seed_hit_count = 0;

    for (unsigned t = 0; t < tpage->count; ++t) {
        if (browse_track_by_artist(&tpage->items[t], artist_name, artist_id)) {
            seed_hits[seed_hit_count++] = t;
        }
    }

    for (unsigned t = 0; t < tpage->count && *pool_count < REC_CANDIDATE_LIMIT; ++t) {
        bool is_neighbor = false;

        for (unsigned h = 0; h < seed_hit_count; ++h) {
            unsigned diff = t > seed_hits[h] ? t - seed_hits[h] : seed_hits[h] - t;

            if (diff > 0 && diff <= 3) {
                is_neighbor = true;
                break;
            }
        }

        rec_candidate_pool_add_signal(pool, pool_count, REC_CANDIDATE_LIMIT, &tpage->items[t], source_flags,
                                      seed_bit, is_neighbor);
    }
}

static bool cooccur_playlist_relevant(const TrackPage *tpage, const char *artist_name,
                                      const char *artist_id) {
    if (tpage->count < 4) {
        return false;
    }

    unsigned seed_hit_count = 0;

    for (unsigned t = 0; t < tpage->count; ++t) {
        if (browse_track_by_artist(&tpage->items[t], artist_name, artist_id)) {
            ++seed_hit_count;
        }
    }

    bool relevant = seed_hit_count > 0;
    bool discography = seed_hit_count * 10 > tpage->count * 7;

    return relevant && !discography;
}

static unsigned cooccur_search_playlists(Spotify *spotify, const char *artist_name, const char *track_title,
                                         unsigned want, char ids[][23]) {
    char queries[COOCCUR_QUERY_LIMIT][160];
    unsigned query_count = 0;

    if (track_title && track_title[0]) {
        snprintf(queries[query_count++], sizeof(queries[0]), "%.75s %.75s", artist_name, track_title);
    } else {
        snprintf(queries[query_count++], sizeof(queries[0]), "%.140s mix", artist_name);
    }

    snprintf(queries[query_count++], sizeof(queries[0]), "%.150s", artist_name);

    ApiBrowseCall *searches = calloc(query_count, sizeof(*searches));

    if (!searches) {
        return 0;
    }

    for (unsigned q = 0; q < query_count; ++q) {
        searches[q].request = (BrowseRequest){.kind = BROWSE_SEARCH, .filter = SEARCH_PLAYLISTS};
        search_append(searches[q].request.query, queries[q], strlen(queries[q]));
    }

    api_browse_parallel(spotify, searches, query_count);

    unsigned id_count = 0;

    for (unsigned q = 0; q < query_count && id_count < want; ++q) {
        if (!searches[q].ok) {
            continue;
        }

        for (unsigned i = 0; i < searches[q].page.count && id_count < want; ++i) {
            const CatalogItem *pl = &searches[q].page.items[i];

            if (spotify_id_valid(pl->id) && !cooccur_id_seen(ids, id_count, pl->id)) {
                snprintf(ids[id_count++], 23, "%s", pl->id);
            }
        }
    }

    free(searches);
    return id_count;
}

static uint32_t artist_key(const CatalogItem *track) {
    char name[256];
    const char *key = track->artist_id;

    if (!spotify_id_valid(key)) {
        browse_normalize_text(track->detail, name, sizeof(name));
        key = name;
    }

    uint32_t hash = 2166136261u;

    for (const char *p = key; *p; ++p) {
        hash ^= (unsigned char)*p;
        hash *= 16777619u;
    }

    return hash;
}

static bool artist_set_has(const ArtistSet *set, uint32_t key) {
    for (unsigned i = 0; i < set->count; ++i) {
        if (set->keys[i] == key) {
            return true;
        }
    }

    return false;
}

// NOTE: The seed artist is left out: every relevant playlist has it, so it says nothing about fit.
static void artist_set_build(const TrackPage *page, const char *seed_name, const char *seed_id,
                             ArtistSet *set) {
    set->count = 0;

    for (unsigned t = 0; t < page->count && set->count < COOCCUR_ARTIST_LIMIT; ++t) {
        const CatalogItem *track = &page->items[t];

        if (!track->detail[0] || browse_track_by_artist(track, seed_name, seed_id)) {
            continue;
        }

        uint32_t key = artist_key(track);

        if (!artist_set_has(set, key)) {
            set->keys[set->count++] = key;
        }
    }
}

// NOTE: Percent of a playlist's artists that also appear in another fetched playlist. Keyword-stuffed
// playlists padded with promoted filler share almost no artists with real fan playlists.
static unsigned playlist_coherence(const ArtistSet *sets, const unsigned *members, unsigned member_count,
                                   unsigned index) {
    const ArtistSet *own = &sets[members[index]];

    if (!own->count) {
        return 0;
    }

    unsigned shared = 0;

    for (unsigned a = 0; a < own->count; ++a) {
        for (unsigned m = 0; m < member_count; ++m) {
            if (m != index && artist_set_has(&sets[members[m]], own->keys[a])) {
                ++shared;
                break;
            }
        }
    }

    return shared * 100 / own->count;
}

static unsigned cooccur_pick_playlists(const ApiTracksCall *fetches, unsigned fetch_count,
                                       const char *artist_name, const char *artist_id, unsigned max_playlists,
                                       unsigned *picked) {
    unsigned relevant[COOCCUR_FETCH_LIMIT];
    unsigned relevant_count = 0;

    for (unsigned i = 0; i < fetch_count; ++i) {
        if (fetches[i].ok && cooccur_playlist_relevant(&fetches[i].page, artist_name, artist_id)) {
            relevant[relevant_count++] = i;
        }
    }

    if (relevant_count < 3) {
        for (unsigned i = 0; i < relevant_count && i < max_playlists; ++i) {
            picked[i] = relevant[i];
        }

        return relevant_count < max_playlists ? relevant_count : max_playlists;
    }

    ArtistSet *sets = calloc(fetch_count, sizeof(*sets));

    if (!sets) {
        return 0;
    }

    for (unsigned r = 0; r < relevant_count; ++r) {
        artist_set_build(&fetches[relevant[r]].page, artist_name, artist_id, &sets[relevant[r]]);
    }

    unsigned coherence[COOCCUR_FETCH_LIMIT];
    unsigned coherent = 0;

    for (unsigned r = 0; r < relevant_count; ++r) {
        coherence[r] = playlist_coherence(sets, relevant, relevant_count, r);
        coherent += coherence[r] >= COOCCUR_MIN_COHERENCE;
    }

    free(sets);

    // NOTE: Stable selection by coherence keeps search order among equals. Incoherent playlists
    // are only used when fewer than two coherent ones exist.
    unsigned count = 0;
    bool used[COOCCUR_FETCH_LIMIT] = {false};

    while (count < max_playlists) {
        int best = -1;

        for (unsigned r = 0; r < relevant_count; ++r) {
            if (used[r] || (coherent >= 2 && coherence[r] < COOCCUR_MIN_COHERENCE)) {
                continue;
            }

            if (best < 0 || coherence[r] > coherence[best]) {
                best = (int)r;
            }
        }

        if (best < 0) {
            break;
        }

        used[best] = true;
        picked[count++] = relevant[best];
    }

    return count;
}

void rec_crawl_cooccurring_playlists(Spotify *spotify, const char *artist_name, const char *artist_id,
                                     const char *track_title, unsigned max_playlists, RecCandidate *pool,
                                     unsigned *pool_count, unsigned source_flags, unsigned seed_bit) {
    if (!artist_name || !artist_name[0] || !max_playlists || *pool_count >= REC_CANDIDATE_LIMIT) {
        return;
    }

    // NOTE: Two parallel rounds: playlist searches, then their track lists. Spare playlists cover
    // irrelevant, incoherent or slow ones without a third round.
    unsigned want = max_playlists + COOCCUR_SPARE_PLAYLISTS;

    if (want > COOCCUR_FETCH_LIMIT) {
        want = COOCCUR_FETCH_LIMIT;
    }

    char ids[COOCCUR_FETCH_LIMIT][23];
    unsigned id_count = cooccur_search_playlists(spotify, artist_name, track_title, want, ids);

    if (!id_count) {
        return;
    }

    ApiTracksCall *fetches = calloc(id_count, sizeof(*fetches));

    if (!fetches) {
        return;
    }

    for (unsigned i = 0; i < id_count; ++i) {
        fetches[i].request = (BrowseRequest){.kind = BROWSE_PLAYLIST_TRACKS};
        memcpy(fetches[i].request.id, ids[i], sizeof(fetches[i].request.id));
    }

    // NOTE: A slow playlist is dropped instead of stalling the round; spares fill its place.
    unsigned timeout_ms = spotify->timeout_ms;
    spotify->timeout_ms = COOCCUR_FETCH_TIMEOUT_MS;
    api_tracks_parallel(spotify, fetches, id_count);
    spotify->timeout_ms = timeout_ms;

    unsigned picked[COOCCUR_FETCH_LIMIT];
    unsigned picked_count =
        cooccur_pick_playlists(fetches, id_count, artist_name, artist_id, max_playlists, picked);

    for (unsigned i = 0; i < picked_count && *pool_count < REC_CANDIDATE_LIMIT; ++i) {
        cooccur_add_playlist(&fetches[picked[i]].page, artist_name, artist_id, pool, pool_count, source_flags,
                             seed_bit);
    }

    free(fetches);
}
