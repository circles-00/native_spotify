#ifndef NATIVE_RECOMMEND_H
#define NATIVE_RECOMMEND_H

#include <stdbool.h>
#include <stdint.h>

#include "browse.h"

#define REC_ENGINE_LIMIT 8
#define REC_SEED_LIMIT 10
#define REC_RESULT_LIMIT SONG_RADIO_LIMIT
#define REC_CANDIDATE_LIMIT 256
#define REC_PRESET_COUNT 4

#define REC_SOURCE_RECENT (1u << 0)
#define REC_SOURCE_LIKED (1u << 1)
#define REC_SOURCE_PLAYLISTS (1u << 2)
#define REC_SOURCE_ALBUMS (1u << 3)
#define REC_SOURCE_SEEDS (1u << 4)
#define REC_SOURCE_ALL                                                                                       \
    (REC_SOURCE_RECENT | REC_SOURCE_LIKED | REC_SOURCE_PLAYLISTS | REC_SOURCE_ALBUMS | REC_SOURCE_SEEDS)

#define REC_CAND_API (1u << 0)
#define REC_CAND_SEED (1u << 1)
#define REC_CAND_RECENT_ARTIST (1u << 2)
#define REC_CAND_LIKED (1u << 3)
#define REC_CAND_PLAYLIST (1u << 4)
#define REC_CAND_ALBUM (1u << 5)
#define REC_CAND_SEARCH (1u << 6)
#define REC_CAND_STATION (1u << 7)

typedef struct {
    ItemKind kind;
    char id[23];
    char title[80];
    char detail[80];
    unsigned year;
} RecSeed;

typedef struct {
    char id[32];
    char name[64];
    unsigned sources;
    RecSeed seeds[REC_SEED_LIMIT];
    unsigned seed_count;
    unsigned discovery;
    unsigned diversity;
    unsigned popularity;
    unsigned era_weight;
    unsigned track_limit;
    bool allow_explicit;
    bool skip_recent;
    bool prefer_unheard;
} RecEngine;

typedef struct {
    CatalogItem track;
    unsigned source_flags;
    unsigned occurrences;
    unsigned seed_mask;
    unsigned neighbor_hits;
} RecCandidate;

typedef struct {
    const CatalogItem *recent;
    unsigned recent_count;
    const CatalogItem *liked;
    unsigned liked_count;
    const RecEngine *engine;
    uint32_t random_seed;
    bool keep_order; // candidates arrive in a curated order: rank by position, keep caps and limits
} RecContext;

typedef struct {
    CatalogItem tracks[REC_RESULT_LIMIT];
    unsigned count;
    unsigned candidates_evaluated;
    unsigned unique_artists;
    unsigned average_popularity;
} RecResult;

void rec_engine_default(RecEngine *engine);
void rec_engine_preset(RecEngine *engine, unsigned preset_index);
const char *rec_preset_name(unsigned preset_index);
void rec_engine_normalize(RecEngine *engine);
bool rec_engine_has_seed(const RecEngine *engine, const char *id);
bool rec_engine_toggle_seed(RecEngine *engine, const CatalogItem *item);
unsigned rec_max_per_artist(unsigned diversity);

void rec_candidate_pool_add(RecCandidate *pool, unsigned *count, unsigned limit, const CatalogItem *track,
                            unsigned source_flag);
void rec_candidate_pool_add_signal(RecCandidate *pool, unsigned *count, unsigned limit,
                                   const CatalogItem *track, unsigned source_flag, unsigned seed_bit,
                                   bool is_neighbor);
unsigned rec_parse_year(const char *release_date);
void rec_rank_candidates(const RecCandidate *candidates, unsigned candidate_count, const RecContext *context,
                         RecResult *result);

bool rec_engines_parse(const char *json, RecEngine *engines, unsigned *count, unsigned limit);
char *rec_engines_serialize(const RecEngine *engines, unsigned count);

#endif
