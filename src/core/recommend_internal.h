#ifndef NATIVE_RECOMMEND_INTERNAL_H
#define NATIVE_RECOMMEND_INTERNAL_H

#include "recommend.h"

void rec_copy_text(char *out, size_t capacity, const char *value);

void rec_normalize_primary_artist(const char *detail, char *out, size_t capacity);
bool rec_item_in_list(const CatalogItem *list, unsigned count, const CatalogItem *track);
unsigned rec_count_artist_affinity(const char *artist_key, const CatalogItem *list, unsigned count);
bool rec_artist_matches_seeds(const char *artist_key, const RecEngine *engine);

#endif
