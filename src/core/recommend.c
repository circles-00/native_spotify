#include "recommend.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "yyjson.h"

static void copy_text(char *out, size_t capacity, const char *value) {
    if (!capacity) {
        return;
    }

    if (!value) {
        out[0] = 0;
        return;
    }

    size_t length = strlen(value);

    if (length >= capacity) {
        length = capacity - 1;
    }

    memcpy(out, value, length);
    out[length] = 0;
}

static unsigned clamp_u(unsigned value, unsigned minimum, unsigned maximum) {
    if (value < minimum) {
        return minimum;
    }

    if (value > maximum) {
        return maximum;
    }

    return value;
}

/* Extracts the primary artist name in lowercase ASCII for deduplication and artist spacing. */
static void normalize_primary_artist(const char *detail, char *out, size_t capacity) {
    size_t pos = 0;

    if (!capacity) {
        return;
    }

    if (!detail) {
        out[0] = 0;
        return;
    }

    for (size_t i = 0; detail[i] && pos + 1 < capacity; ++i) {
        if (detail[i] == ',') {
            break;
        }

        unsigned char ch = (unsigned char)detail[i];

        if (isalnum(ch)) {
            out[pos++] = (char)tolower(ch);
        } else if (ch == ' ' && pos > 0 && out[pos - 1] != ' ') {
            out[pos++] = ' ';
        }
    }

    while (pos > 0 && out[pos - 1] == ' ') {
        --pos;
    }

    out[pos] = 0;
}

/* Strips common remaster/live suffixes in parentheses or after " - " to avoid duplicate songs. */
static void normalize_title(const char *title, char *out, size_t capacity) {
    size_t pos = 0;

    if (!capacity) {
        return;
    }

    if (!title) {
        out[0] = 0;
        return;
    }

    for (size_t i = 0; title[i] && pos + 1 < capacity; ++i) {
        if (title[i] == '(' || title[i] == '[') {
            break;
        }

        if (title[i] == ' ' && title[i + 1] == '-' && title[i + 2] == ' ') {
            break;
        }

        unsigned char ch = (unsigned char)title[i];

        if (isalnum(ch)) {
            out[pos++] = (char)tolower(ch);
        } else if (ch == ' ' && pos > 0 && out[pos - 1] != ' ') {
            out[pos++] = ' ';
        }
    }

    while (pos > 0 && out[pos - 1] == ' ') {
        --pos;
    }

    out[pos] = 0;
}

static bool same_track_identity(const CatalogItem *a, const CatalogItem *b) {
    if (a->id[0] && b->id[0] && !strcmp(a->id, b->id)) {
        return true;
    }

    char title_a[96];
    char title_b[96];
    char artist_a[96];
    char artist_b[96];

    normalize_title(a->title, title_a, sizeof(title_a));
    normalize_title(b->title, title_b, sizeof(title_b));
    normalize_primary_artist(a->detail, artist_a, sizeof(artist_a));
    normalize_primary_artist(b->detail, artist_b, sizeof(artist_b));

    if (!title_a[0] || !artist_a[0]) {
        return false;
    }

    return !strcmp(title_a, title_b) && !strcmp(artist_a, artist_b);
}

static bool artist_matches_item(const char *artist_key, const CatalogItem *item) {
    if (!artist_key[0]) {
        return false;
    }

    char item_artist[96];
    normalize_primary_artist(item->detail, item_artist, sizeof(item_artist));

    if (item_artist[0] && !strcmp(artist_key, item_artist)) {
        return true;
    }

    char item_title[96];
    normalize_primary_artist(item->title, item_title, sizeof(item_title));

    return item->kind == ITEM_ARTIST && item_title[0] && !strcmp(artist_key, item_title);
}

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

const char *rec_preset_name(unsigned preset_index) {
    static const char *names[REC_PRESET_COUNT] = {"Balanced Mix", "Fresh Discovery", "Comfort Rotation",
                                                  "Deep Cuts"};

    return preset_index < REC_PRESET_COUNT ? names[preset_index] : names[0];
}

unsigned rec_parse_year(const char *release_date) {
    if (!release_date || !isdigit((unsigned char)release_date[0]) ||
        !isdigit((unsigned char)release_date[1]) || !isdigit((unsigned char)release_date[2]) ||
        !isdigit((unsigned char)release_date[3])) {
        return 0;
    }

    unsigned year = (unsigned)(release_date[0] - '0') * 1000u + (unsigned)(release_date[1] - '0') * 100u +
                    (unsigned)(release_date[2] - '0') * 10u + (unsigned)(release_date[3] - '0');
    return year >= 1900 && year <= 2100 ? year : 0;
}

static unsigned popcount_u(unsigned mask) {
    unsigned bits = 0;

    while (mask) {
        bits += mask & 1u;
        mask >>= 1;
    }

    return bits;
}

void rec_engine_default(RecEngine *engine) {
    memset(engine, 0, sizeof(*engine));
    copy_text(engine->name, sizeof(engine->name), "My Custom Mix");
    engine->sources = REC_SOURCE_RECENT | REC_SOURCE_LIKED;
    engine->discovery = 55;
    engine->diversity = 65;
    engine->popularity = 50;
    engine->era_weight = 40;
    engine->track_limit = 25;
    engine->allow_explicit = true;
    engine->skip_recent = false;
    engine->prefer_unheard = false;
}

void rec_engine_preset(RecEngine *engine, unsigned preset_index) {
    rec_engine_default(engine);
    copy_text(engine->name, sizeof(engine->name), rec_preset_name(preset_index));

    switch (preset_index) {
    case 0:
        engine->sources = REC_SOURCE_RECENT | REC_SOURCE_LIKED;
        engine->discovery = 50;
        engine->diversity = 65;
        engine->popularity = 50;
        engine->track_limit = 25;
        engine->skip_recent = true;
        engine->prefer_unheard = false;
        break;

    case 1:
        engine->sources = REC_SOURCE_RECENT | REC_SOURCE_SEEDS;
        engine->discovery = 85;
        engine->diversity = 80;
        engine->popularity = 35;
        engine->track_limit = 25;
        engine->skip_recent = true;
        engine->prefer_unheard = true;
        break;

    case 2:
        engine->sources = REC_SOURCE_LIKED | REC_SOURCE_RECENT | REC_SOURCE_PLAYLISTS;
        engine->discovery = 20;
        engine->diversity = 50;
        engine->popularity = 65;
        engine->track_limit = 25;
        engine->skip_recent = false;
        engine->prefer_unheard = false;
        break;

    case 3:
        engine->sources = REC_SOURCE_LIKED | REC_SOURCE_ALBUMS;
        engine->discovery = 70;
        engine->diversity = 75;
        engine->popularity = 20;
        engine->track_limit = 25;
        engine->skip_recent = true;
        engine->prefer_unheard = false;
        break;

    default:
        break;
    }
}

void rec_engine_normalize(RecEngine *engine) {
    if (!engine->name[0]) {
        copy_text(engine->name, sizeof(engine->name), "My Custom Mix");
    }

    engine->sources &= REC_SOURCE_ALL;

    if (!engine->sources) {
        engine->sources = REC_SOURCE_RECENT;
    }

    if (engine->seed_count > REC_SEED_LIMIT) {
        engine->seed_count = REC_SEED_LIMIT;
    }

    engine->discovery = clamp_u(engine->discovery, 0, 100);
    engine->diversity = clamp_u(engine->diversity, 0, 100);
    engine->popularity = clamp_u(engine->popularity, 0, 100);
    engine->era_weight = clamp_u(engine->era_weight, 0, 100);
    engine->track_limit = clamp_u(engine->track_limit, 10, REC_RESULT_LIMIT);
}

bool rec_engine_has_seed(const RecEngine *engine, const char *id) {
    if (!engine || !id || !id[0]) {
        return false;
    }

    for (unsigned i = 0; i < engine->seed_count && i < REC_SEED_LIMIT; ++i) {
        if (!strcmp(engine->seeds[i].id, id)) {
            return true;
        }
    }

    return false;
}

bool rec_engine_toggle_seed(RecEngine *engine, const CatalogItem *item) {
    if (!engine || !item || !spotify_id_valid(item->id)) {
        return false;
    }

    for (unsigned i = 0; i < engine->seed_count && i < REC_SEED_LIMIT; ++i) {
        if (!strcmp(engine->seeds[i].id, item->id)) {
            for (unsigned j = i + 1; j < engine->seed_count; ++j) {
                engine->seeds[j - 1] = engine->seeds[j];
            }

            --engine->seed_count;
            return true;
        }
    }

    if (engine->seed_count >= REC_SEED_LIMIT) {
        return false;
    }

    RecSeed *slot = &engine->seeds[engine->seed_count++];
    memset(slot, 0, sizeof(*slot));
    slot->kind = item->kind;
    copy_text(slot->id, sizeof(slot->id), item->id);
    copy_text(slot->title, sizeof(slot->title), item->title);
    copy_text(slot->detail, sizeof(slot->detail), item->detail);
    slot->year = rec_parse_year(item->release_date);
    engine->sources |= REC_SOURCE_SEEDS;
    return true;
}

unsigned rec_max_per_artist(unsigned diversity) {
    if (diversity >= 80) {
        return 1;
    }

    if (diversity >= 55) {
        return 2;
    }

    if (diversity >= 30) {
        return 3;
    }

    return 4;
}

void rec_candidate_pool_add_signal(RecCandidate *pool, unsigned *count, unsigned limit,
                                   const CatalogItem *track, unsigned source_flag, unsigned seed_bit,
                                   bool is_neighbor) {
    if (!pool || !count || !limit || !track || track->kind != ITEM_TRACK || !spotify_id_valid(track->id)) {
        return;
    }

    for (unsigned i = 0; i < *count; ++i) {
        if (same_track_identity(&pool[i].track, track)) {
            pool[i].source_flags |= source_flag;
            ++pool[i].occurrences;
            pool[i].seed_mask |= seed_bit;

            if (is_neighbor) {
                ++pool[i].neighbor_hits;
            }

            if (track->liked) {
                pool[i].track.liked = true;
            }

            if (!pool[i].track.popularity && track->popularity) {
                pool[i].track.popularity = track->popularity;
            }

            if (!pool[i].track.release_date[0] && track->release_date[0]) {
                copy_text(pool[i].track.release_date, sizeof(pool[i].track.release_date), track->release_date);
            }

            if (!pool[i].track.artwork[0] && track->artwork[0]) {
                copy_text(pool[i].track.artwork, sizeof(pool[i].track.artwork), track->artwork);
            }

            return;
        }
    }

    if (*count >= limit) {
        return;
    }

    pool[*count].track = *track;
    pool[*count].source_flags = source_flag;
    pool[*count].occurrences = 1;
    pool[*count].seed_mask = seed_bit;
    pool[*count].neighbor_hits = is_neighbor ? 1 : 0;
    ++(*count);
}

void rec_candidate_pool_add(RecCandidate *pool, unsigned *count, unsigned limit, const CatalogItem *track,
                            unsigned source_flag) {
    rec_candidate_pool_add_signal(pool, count, limit, track, source_flag, 0, false);
}

static bool item_in_list(const CatalogItem *list, unsigned count, const CatalogItem *track) {
    for (unsigned i = 0; i < count; ++i) {
        if (same_track_identity(&list[i], track)) {
            return true;
        }
    }

    return false;
}

static unsigned count_artist_affinity(const char *artist_key, const CatalogItem *list, unsigned count) {
    unsigned matches = 0;

    for (unsigned i = 0; i < count; ++i) {
        if (artist_matches_item(artist_key, &list[i])) {
            ++matches;
        }
    }

    return matches;
}

static bool artist_matches_seeds(const char *artist_key, const RecEngine *engine) {
    if (!artist_key[0] || !engine) {
        return false;
    }

    for (unsigned i = 0; i < engine->seed_count && i < REC_SEED_LIMIT; ++i) {
        char seed_artist[96];
        const char *text =
            engine->seeds[i].kind == ITEM_ARTIST ? engine->seeds[i].title : engine->seeds[i].detail;
        normalize_primary_artist(text, seed_artist, sizeof(seed_artist));

        if (seed_artist[0] && !strcmp(artist_key, seed_artist)) {
            return true;
        }
    }

    return false;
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
    unsigned capped_count = candidate_count < REC_CANDIDATE_LIMIT ? candidate_count : REC_CANDIDATE_LIMIT;

    float discovery = (float)cfg.discovery / 100.0f;
    float target_pop = (float)cfg.popularity;
    float era_factor = (float)cfg.era_weight / 100.0f;

    /* Compute target release year from seeds (or recent tracks as fallback). */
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

    float target_year = year_count > 0 ? (float)year_sum / (float)year_count : 0.0f;

    for (unsigned i = 0; i < capped_count; ++i) {
        const RecCandidate *cand = &candidates[i];
        const CatalogItem *track = &cand->track;

        if (track->kind != ITEM_TRACK || !track->playable || !spotify_id_valid(track->id)) {
            continue;
        }

        if (!cfg.allow_explicit && track->explicit_content) {
            continue;
        }

        bool is_recent = item_in_list(context->recent, context->recent_count, track);

        if (cfg.skip_recent && is_recent) {
            continue;
        }

        bool is_liked = track->liked || (cand->source_flags & REC_CAND_LIKED) != 0 ||
                        item_in_list(context->liked, context->liked_count, track);

        if (cfg.prefer_unheard && is_liked) {
            continue;
        }

        char artist_key[96];
        normalize_primary_artist(track->detail, artist_key, sizeof(artist_key));

        unsigned recent_artist_hits = count_artist_affinity(artist_key, context->recent, context->recent_count);
        unsigned liked_artist_hits = count_artist_affinity(artist_key, context->liked, context->liked_count);
        bool seed_artist_match = artist_matches_seeds(artist_key, &cfg);

        float score = 50.0f;

        /* Multi-source co-occurrence: tracks surfaced by several signals rank higher. */
        unsigned extra_hits = cand->occurrences > 1 ? cand->occurrences - 1 : 0;

        if (extra_hits > 4) {
            extra_hits = 4;
        }

        score += (float)extra_hits * 7.5f;

        /* Cross-seed intersection: tracks bridging 2+ distinct seeds get a major relevance boost. */
        unsigned seed_bridges = popcount_u(cand->seed_mask);

        if (seed_bridges >= 2) {
            score += (float)(seed_bridges - 1) * 18.0f;
        }

        /* Playlist neighborhood proximity: tracks sequenced right next to a seed in playlists. */
        unsigned prox = cand->neighbor_hits > 4 ? 4 : cand->neighbor_hits;
        score += (float)prox * 8.0f;

        /* Release-era alignment when both seed era and track release year are known. */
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

        /* Explicit API / custom seed relevance bonus. */
        if (cand->source_flags & REC_CAND_API) {
            score += 12.0f;
        }

        if ((cand->source_flags & REC_CAND_SEED) || seed_artist_match) {
            score += 14.0f;
        }

        /* Familiarity vs. discovery trade-off. */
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

        /* Low discovery rewards familiarity; high discovery rewards novel artists and unheard tracks. */
        score += (1.0f - discovery) * familiarity * 15.0f;
        score += discovery * (2.2f - familiarity) * 11.0f;

        if (is_recent && !cfg.skip_recent) {
            score -= discovery * 14.0f;
        }

        /* Popularity alignment + gentle dampening of generic mega-hits when exploring. */
        if (track->popularity > 0) {
            float diff = fabsf((float)track->popularity - target_pop);
            score += (1.0f - diff / 100.0f) * 18.0f;

            if (track->popularity > 82 && discovery > 0.65f && cfg.popularity < 65) {
                score -= (discovery - 0.65f) * 18.0f;
            }
        }

        /* Guest collaborations add organic cross-artist discovery when discovery is high. */
        if (track->guest_artists[0]) {
            score += discovery * 5.0f;
        }

        /* Small deterministic tie-breaker jitter so regenerations feel fresh without breaking ranking. */
        uint32_t h = mix_hash(context->random_seed, track->id);
        float jitter = (float)(h & 1023u) / 1023.0f;
        score += jitter * 4.5f;

        scored[eligible].index = i;
        scored[eligible].score = score;
        copy_text(scored[eligible].artist_key, sizeof(scored[eligible].artist_key), artist_key);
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

    /* Greedy diversity-aware selection with artist spacing; relax artist cap only if pool runs short. */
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

                /* Penalize consecutive or near-consecutive tracks by the same artist. */
                if (scored[i].artist_key[0]) {
                    if (!strcmp(scored[i].artist_key, prev_artist_1)) {
                        adjusted -= 22.0f;
                    } else if (!strcmp(scored[i].artist_key, prev_artist_2)) {
                        adjusted -= 10.0f;
                    }

                    /* Slight diminishing return per repeat of the same artist when diversity is high. */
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

            copy_text(prev_artist_2, sizeof(prev_artist_2), prev_artist_1);
            copy_text(prev_artist_1, sizeof(prev_artist_1), scored[best].artist_key);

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
                    copy_text(picked_artists[unique_artists], sizeof(picked_artists[unique_artists]),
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

static ItemKind parse_seed_kind(const char *value) {
    if (!value) {
        return ITEM_ARTIST;
    }

    if (!strcmp(value, "track")) {
        return ITEM_TRACK;
    }

    if (!strcmp(value, "playlist")) {
        return ITEM_PLAYLIST;
    }

    if (!strcmp(value, "album")) {
        return ITEM_ALBUM;
    }

    return ITEM_ARTIST;
}

static const char *seed_kind_name(ItemKind kind) {
    switch (kind) {
    case ITEM_TRACK:
        return "track";

    case ITEM_PLAYLIST:
        return "playlist";

    case ITEM_ALBUM:
        return "album";

    case ITEM_ARTIST:
    default:
        return "artist";
    }
}

bool rec_engines_parse(const char *json, RecEngine *engines, unsigned *count, unsigned limit) {
    if (!count) {
        return false;
    }

    *count = 0;

    if (!json || !engines || !limit) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);

    if (!doc) {
        return false;
    }

    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *arr = yyjson_obj_get(root, "engines");

    if (!yyjson_is_arr(arr)) {
        yyjson_doc_free(doc);
        return false;
    }

    for (size_t i = 0; i < yyjson_arr_size(arr) && *count < limit; ++i) {
        yyjson_val *entry = yyjson_arr_get(arr, i);

        if (!yyjson_is_obj(entry)) {
            continue;
        }

        RecEngine engine;
        rec_engine_default(&engine);

        yyjson_val *v = NULL;

        if ((v = yyjson_obj_get(entry, "id")) && yyjson_is_str(v)) {
            copy_text(engine.id, sizeof(engine.id), yyjson_get_str(v));
        }

        if ((v = yyjson_obj_get(entry, "name")) && yyjson_is_str(v)) {
            copy_text(engine.name, sizeof(engine.name), yyjson_get_str(v));
        }

        if ((v = yyjson_obj_get(entry, "sources")) && yyjson_is_uint(v)) {
            engine.sources = (unsigned)yyjson_get_uint(v);
        }

        if ((v = yyjson_obj_get(entry, "discovery")) && yyjson_is_uint(v)) {
            engine.discovery = (unsigned)yyjson_get_uint(v);
        }

        if ((v = yyjson_obj_get(entry, "diversity")) && yyjson_is_uint(v)) {
            engine.diversity = (unsigned)yyjson_get_uint(v);
        }

        if ((v = yyjson_obj_get(entry, "popularity")) && yyjson_is_uint(v)) {
            engine.popularity = (unsigned)yyjson_get_uint(v);
        }

        if ((v = yyjson_obj_get(entry, "track_limit")) && yyjson_is_uint(v)) {
            engine.track_limit = (unsigned)yyjson_get_uint(v);
        }

        if ((v = yyjson_obj_get(entry, "allow_explicit")) && yyjson_is_bool(v)) {
            engine.allow_explicit = yyjson_get_bool(v);
        }

        if ((v = yyjson_obj_get(entry, "skip_recent")) && yyjson_is_bool(v)) {
            engine.skip_recent = yyjson_get_bool(v);
        }

        if ((v = yyjson_obj_get(entry, "prefer_unheard")) && yyjson_is_bool(v)) {
            engine.prefer_unheard = yyjson_get_bool(v);
        }

        yyjson_val *seeds = yyjson_obj_get(entry, "seeds");

        if (yyjson_is_arr(seeds)) {
            for (size_t s = 0; s < yyjson_arr_size(seeds) && engine.seed_count < REC_SEED_LIMIT; ++s) {
                yyjson_val *seed = yyjson_arr_get(seeds, s);
                yyjson_val *sid = yyjson_obj_get(seed, "id");

                if (!yyjson_is_str(sid) || !spotify_id_valid(yyjson_get_str(sid))) {
                    continue;
                }

                RecSeed *dst = &engine.seeds[engine.seed_count++];
                memset(dst, 0, sizeof(*dst));
                dst->kind = parse_seed_kind(yyjson_get_str(yyjson_obj_get(seed, "kind")));
                copy_text(dst->id, sizeof(dst->id), yyjson_get_str(sid));
                copy_text(dst->title, sizeof(dst->title), yyjson_get_str(yyjson_obj_get(seed, "title")));
                copy_text(dst->detail, sizeof(dst->detail), yyjson_get_str(yyjson_obj_get(seed, "detail")));
            }
        }

        if (!engine.id[0]) {
            snprintf(engine.id, sizeof(engine.id), "engine-%u", *count + 1);
        }

        rec_engine_normalize(&engine);
        engines[(*count)++] = engine;
    }

    yyjson_doc_free(doc);
    return true;
}

char *rec_engines_serialize(const RecEngine *engines, unsigned count) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc) {
        return NULL;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_val *arr = yyjson_mut_arr(doc);

    for (unsigned i = 0; i < count && i < REC_ENGINE_LIMIT; ++i) {
        const RecEngine *e = &engines[i];
        yyjson_mut_val *obj = yyjson_mut_obj(doc);

        if (!obj) {
            continue;
        }

        yyjson_mut_obj_add_strcpy(doc, obj, "id", e->id);
        yyjson_mut_obj_add_strcpy(doc, obj, "name", e->name);
        yyjson_mut_obj_add_uint(doc, obj, "sources", e->sources);
        yyjson_mut_obj_add_uint(doc, obj, "discovery", e->discovery);
        yyjson_mut_obj_add_uint(doc, obj, "diversity", e->diversity);
        yyjson_mut_obj_add_uint(doc, obj, "popularity", e->popularity);
        yyjson_mut_obj_add_uint(doc, obj, "track_limit", e->track_limit);
        yyjson_mut_obj_add_bool(doc, obj, "allow_explicit", e->allow_explicit);
        yyjson_mut_obj_add_bool(doc, obj, "skip_recent", e->skip_recent);
        yyjson_mut_obj_add_bool(doc, obj, "prefer_unheard", e->prefer_unheard);

        yyjson_mut_val *seeds = yyjson_mut_arr(doc);

        for (unsigned s = 0; s < e->seed_count && s < REC_SEED_LIMIT; ++s) {
            yyjson_mut_val *seed = yyjson_mut_obj(doc);

            if (!seed) {
                continue;
            }

            yyjson_mut_obj_add_strcpy(doc, seed, "kind", seed_kind_name(e->seeds[s].kind));
            yyjson_mut_obj_add_strcpy(doc, seed, "id", e->seeds[s].id);
            yyjson_mut_obj_add_strcpy(doc, seed, "title", e->seeds[s].title);
            yyjson_mut_obj_add_strcpy(doc, seed, "detail", e->seeds[s].detail);
            yyjson_mut_arr_append(seeds, seed);
        }

        yyjson_mut_obj_add_val(doc, obj, "seeds", seeds);
        yyjson_mut_arr_append(arr, obj);
    }

    yyjson_mut_obj_add_val(doc, root, "engines", arr);
    char *text = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);
    return text;
}
