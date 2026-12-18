#ifndef NATIVE_RECOMMEND_INTERNAL_H
#define NATIVE_RECOMMEND_INTERNAL_H

#include "recommend.h"

void copy_text(char *out, size_t capacity, const char *value);

void normalize_primary_artist(const char *detail, char *out, size_t capacity);
bool item_in_list(const CatalogItem *list, unsigned count, const CatalogItem *track);
unsigned count_artist_affinity(const char *artist_key, const CatalogItem *list, unsigned count);
bool artist_matches_seeds(const char *artist_key, const RecEngine *engine);

#endif
