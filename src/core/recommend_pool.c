#include "recommend_internal.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "yyjson.h"

void normalize_primary_artist(const char *detail, char *out, size_t capacity) {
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

bool item_in_list(const CatalogItem *list, unsigned count, const CatalogItem *track) {
    for (unsigned i = 0; i < count; ++i) {
        if (same_track_identity(&list[i], track)) {
            return true;
        }
    }

    return false;
}

unsigned count_artist_affinity(const char *artist_key, const CatalogItem *list, unsigned count) {
    unsigned matches = 0;

    for (unsigned i = 0; i < count; ++i) {
        if (artist_matches_item(artist_key, &list[i])) {
            ++matches;
        }
    }

    return matches;
}

bool artist_matches_seeds(const char *artist_key, const RecEngine *engine) {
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
