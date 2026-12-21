#ifndef NATIVE_CACHE_TTL_H
#define NATIVE_CACHE_TTL_H

#include <stdbool.h>
#include <stdint.h>

// NOTE: How long the sidebar playlists, Home and an opened playlist's songs are shown from the cache
// without asking Spotify. Edits and an explicit refresh replace them sooner.
#define CONTENT_CACHE_TTL_SECONDS (60 * 60)

// saved_at and now are Unix seconds; a time ahead of now (a clock change) counts as stale.
static inline bool content_cache_fresh(int64_t saved_at, int64_t now) {
    return saved_at > 0 && now >= saved_at && now - saved_at < CONTENT_CACHE_TTL_SECONDS;
}

#endif
