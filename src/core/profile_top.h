#ifndef NATIVE_PROFILE_TOP_H
#define NATIVE_PROFILE_TOP_H

#include "browse.h"

#include <stdbool.h>
#include <stdint.h>

#define PROFILE_TOP_LIMIT 50
#define PROFILE_TOP_PREVIEW 6

// NOTE: The item arrays stay in the core instead of View so snapshots remain small.
// Use app_profile_top_artist/track for the current items; the returned pointer is valid
// until the next call for the same kind on the same thread.
typedef struct {
    bool loading;
    bool loaded;
    unsigned revision;
    char error[160];
    unsigned artist_count;
    unsigned track_count;
    uint64_t fetched_ms;
    uint64_t retry_ms;
} ProfileTopState;

void app_profile_top_request(void);
void app_profile_top_open(BrowseKind kind);
const CatalogItem *app_profile_top_artist(unsigned i);
const CatalogItem *app_profile_top_track(unsigned i);
void app_profile_top_clear_locked(void);

#endif
