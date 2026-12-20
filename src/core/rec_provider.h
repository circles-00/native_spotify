#ifndef NATIVE_REC_PROVIDER_H
#define NATIVE_REC_PROVIDER_H

#include "api.h"
#include "recommend.h"

#include <stdbool.h>

// NOTE: A provider only gathers candidate tracks for seeds. Ranking stays in rec_rank_candidates,
// so every provider honors the same sliders, artist caps and song limits.

typedef enum {
    REC_PROVIDER_AUTO,
    REC_PROVIDER_BUILTIN,
    REC_PROVIDER_SPOTIFY,
    REC_PROVIDER_CHOICE_COUNT
} RecProviderChoice;

typedef enum {
    REC_MODE_RADIO,    // one song or mix seed, listen-through radio
    REC_MODE_DISCOVER, // like radio, but away from the seed artist
    REC_MODE_MIX       // several seeds blended into one list
} RecMode;

typedef struct {
    RecMode mode;
    const CatalogItem *seeds; // tracks, artists, albums or playlists
    unsigned seed_count;
    unsigned want;            // tracks the caller will rank down to
    unsigned playlist_budget; // crawl: playlists per seed, 0 picks a default
    unsigned search_flags;    // candidate flags for artist song searches
    unsigned seed_bit_base;   // seed i gets bit (seed_bit_base + i)
} RecRequest;

typedef struct {
    const char *name;
    bool (*available)(void);
    bool (*gather)(Spotify *spotify, const RecRequest *request, RecCandidate *pool, unsigned *pool_count);
} RecProvider;

typedef struct {
    const RecProvider *provider; // the provider whose candidates came first
    bool fell_back;              // the preferred provider failed or came up short
    bool ordered;                // the pool is already in a curated order worth keeping
} RecGatherResult;

extern const RecProvider rec_provider_crawl;
extern const RecProvider rec_provider_station;

const char *rec_provider_choice_name(RecProviderChoice choice);
RecProviderChoice rec_provider_choice_parse(const char *name);
bool rec_provider_allows_bridge(RecProviderChoice choice);

// NOTE: Picks the provider for spotify->rec_provider and falls back to the crawl when the preferred
// provider fails or returns too few tracks.
RecGatherResult rec_gather(Spotify *spotify, const RecRequest *request, RecCandidate *pool,
                           unsigned *pool_count);

unsigned rec_seed_bit(const RecRequest *request, unsigned index);

#endif
