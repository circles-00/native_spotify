#include "recommend_internal.h"

#include <math.h>
#include <string.h>

static uint32_t mix_hash(uint32_t seed, const char *text) {
    uint32_t h = seed ^ 2166136261u;

    for (size_t i = 0; text && text[i]; ++i) {
        h ^= (unsigned char)text[i];
        h *= 16777619u;
    }

    h ^= h >> 16;
    h *= 2246822519u;
    h ^= h >> 13;
    return h;
}

static unsigned popcount_u(unsigned mask) {
    unsigned bits = 0;

    while (mask) {
        bits += mask & 1u;
        mask >>= 1;
    }

    return bits;
}

typedef struct {
    unsigned index;
    float score;
    char artist_key[96];
    bool picked;
} ScoredCandidate;

void rec_rank_candidates(const RecCandidate *candidates, unsigned candidate_count, const RecContext *context,
                         RecResult *result) {
    memset(result, 0, sizeof(*result));

    if (!candidates || !candidate_count || !context || !context->engine) {
        return;
    }

    RecEngine cfg = *context->engine;
    rec_engine_normalize(&cfg);

    ScoredCandidate scored[REC_CANDIDATE_LIMIT];
    unsigned eligible = 0;
    const unsigned capped_count =
        candidate_count < REC_CANDIDATE_LIMIT ? candidate_count : REC_CANDIDATE_LIMIT;

    const float discovery = (float)cfg.discovery / 100.0f;
    const float target_pop = (float)cfg.popularity;
    const float era_factor = (float)cfg.era_weight / 100.0f;

    unsigned year_sum = 0;
    unsigned year_count = 0;

    for (unsigned i = 0; i < cfg.seed_count && i < REC_SEED_LIMIT; ++i) {
        if (cfg.seeds[i].year > 0) {
            year_sum += cfg.seeds[i].year;
            ++year_count;
        }
    }

    if (!year_count && context->recent) {
        for (unsigned i = 0; i < context->recent_count; ++i) {
            unsigned y = rec_parse_year(context->recent[i].release_date);

            if (y > 0) {
                year_sum += y;
                ++year_count;
            }
        }
    }

    const float target_year = year_count > 0 ? (float)year_sum / (float)year_count : 0.0f;

    for (unsigned i = 0; i < capped_count; ++i) {
        const RecCandidate *cand = &candidates[i];
        const CatalogItem *track = &cand->track;

        if (track->kind != ITEM_TRACK || !track->playable || !spotify_id_valid(track->id)) {
            continue;
        }

        if (!cfg.allow_explicit && track->explicit_content) {
            continue;
        }

        const bool is_recent = rec_item_in_list(context->recent, context->recent_count, track);

        if (cfg.skip_recent && is_recent) {
            continue;
        }

        const bool is_liked = track->liked || (cand->source_flags & REC_CAND_LIKED) != 0 ||
                              rec_item_in_list(context->liked, context->liked_count, track);

        if (cfg.prefer_unheard && is_liked) {
            continue;
        }

        char artist_key[96];
        rec_normalize_primary_artist(track->detail, artist_key, sizeof(artist_key));

        unsigned recent_artist_hits =
            rec_count_artist_affinity(artist_key, context->recent, context->recent_count);
        unsigned liked_artist_hits =
            rec_count_artist_affinity(artist_key, context->liked, context->liked_count);
        bool seed_artist_match = rec_artist_matches_seeds(artist_key, &cfg);

        float score = 50.0f;

        unsigned extra_hits = cand->occurrences > 1 ? cand->occurrences - 1 : 0;

        if (extra_hits > 4) {
            extra_hits = 4;
        }

        score += (float)extra_hits * 7.5f;

        unsigned seed_bridges = popcount_u(cand->seed_mask);

        if (seed_bridges >= 2) {
            score += (float)(seed_bridges - 1) * 18.0f;
        }

        unsigned prox = cand->neighbor_hits > 4 ? 4 : cand->neighbor_hits;
        score += (float)prox * 8.0f;

        if (target_year > 0.0f && era_factor > 0.01f) {
            unsigned track_year = rec_parse_year(track->release_date);

            if (track_year > 0) {
                float ydiff = fabsf((float)track_year - target_year);
                float closeness = 1.0f - ydiff / 25.0f;

                if (closeness < 0.0f) {
                    closeness = 0.0f;
                }

                score += closeness * era_factor * 20.0f;
            }
        }

        if (cand->source_flags & REC_CAND_API) {
            score += 12.0f;
        }

        if ((cand->source_flags & REC_CAND_SEED) || seed_artist_match) {
            score += 14.0f;
        }

        float familiarity = 0.0f;

        if (is_liked) {
            familiarity += 1.0f;
        }

        if (recent_artist_hits > 0) {
            familiarity += recent_artist_hits > 3 ? 0.9f : (float)recent_artist_hits * 0.3f;
        }

        if (liked_artist_hits > 0) {
            familiarity += liked_artist_hits > 3 ? 0.9f : (float)liked_artist_hits * 0.3f;
        }

        if (familiarity > 2.2f) {
            familiarity = 2.2f;
        }

        score += (1.0f - discovery) * familiarity * 15.0f;
        score += discovery * (2.2f - familiarity) * 11.0f;

        if (is_recent && !cfg.skip_recent) {
            score -= discovery * 14.0f;
        }

        if (track->popularity > 0) {
            float diff = fabsf((float)track->popularity - target_pop);
            score += (1.0f - diff / 100.0f) * 18.0f;

            if (track->popularity > 82 && discovery > 0.65f && cfg.popularity < 65) {
                score -= (discovery - 0.65f) * 18.0f;
            }
        }

        if (track->guest_artists[0]) {
            score += discovery * 5.0f;
        }

        uint32_t h = mix_hash(context->random_seed, track->id);
        float jitter = (float)(h & 1023u) / 1023.0f;
        score += jitter * 4.5f;

        scored[eligible].index = i;
        scored[eligible].score = score;
        rec_copy_text(scored[eligible].artist_key, sizeof(scored[eligible].artist_key), artist_key);
        scored[eligible].picked = false;
        ++eligible;
    }

    result->candidates_evaluated = capped_count;

    unsigned max_per_artist = rec_max_per_artist(cfg.diversity);
    unsigned target_count = cfg.track_limit;

    if (target_count > REC_RESULT_LIMIT) {
        target_count = REC_RESULT_LIMIT;
    }

    char picked_artists[REC_RESULT_LIMIT][96];
    unsigned artist_counts[REC_RESULT_LIMIT];
    unsigned unique_artists = 0;
    unsigned popularity_sum = 0;
    unsigned popularity_items = 0;
    char prev_artist_1[96] = {0};
    char prev_artist_2[96] = {0};

    for (unsigned pass = 0; pass < 2 && result->count < target_count; ++pass) {
        bool enforce_cap = pass == 0;

        while (result->count < target_count) {
            int best = -1;
            float best_score = -1e9f;

            for (unsigned i = 0; i < eligible; ++i) {
                if (scored[i].picked) {
                    continue;
                }

                unsigned used = 0;

                for (unsigned a = 0; a < unique_artists; ++a) {
                    if (!strcmp(picked_artists[a], scored[i].artist_key)) {
                        used = artist_counts[a];
                        break;
                    }
                }

                if (enforce_cap && scored[i].artist_key[0] && used >= max_per_artist) {
                    continue;
                }

                float adjusted = scored[i].score;

                if (scored[i].artist_key[0]) {
                    if (!strcmp(scored[i].artist_key, prev_artist_1)) {
                        adjusted -= 22.0f;
                    } else if (!strcmp(scored[i].artist_key, prev_artist_2)) {
                        adjusted -= 10.0f;
                    }

                    adjusted -= (float)used * ((float)cfg.diversity / 100.0f) * 6.0f;
                }

                if (adjusted > best_score) {
                    best_score = adjusted;
                    best = (int)i;
                }
            }

            if (best < 0) {
                break;
            }

            scored[best].picked = true;
            const CatalogItem *chosen = &candidates[scored[best].index].track;
            result->tracks[result->count++] = *chosen;

            if (chosen->popularity > 0) {
                popularity_sum += chosen->popularity;
                ++popularity_items;
            }

            rec_copy_text(prev_artist_2, sizeof(prev_artist_2), prev_artist_1);
            rec_copy_text(prev_artist_1, sizeof(prev_artist_1), scored[best].artist_key);

            if (scored[best].artist_key[0]) {
                bool found = false;

                for (unsigned a = 0; a < unique_artists; ++a) {
                    if (!strcmp(picked_artists[a], scored[best].artist_key)) {
                        ++artist_counts[a];
                        found = true;
                        break;
                    }
                }

                if (!found && unique_artists < REC_RESULT_LIMIT) {
                    rec_copy_text(picked_artists[unique_artists], sizeof(picked_artists[unique_artists]),
                                  scored[best].artist_key);
                    artist_counts[unique_artists] = 1;
                    ++unique_artists;
                }
            }
        }
    }

    result->unique_artists = unique_artists;
    result->average_popularity = popularity_items > 0 ? popularity_sum / popularity_items : 0;
}
