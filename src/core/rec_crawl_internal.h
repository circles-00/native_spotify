#ifndef NATIVE_REC_CRAWL_INTERNAL_H
#define NATIVE_REC_CRAWL_INTERNAL_H

#include "api.h"
#include "recommend.h"

// NOTE: Searches playlists featuring the artist (and song, when given), keeps the coherent ones and
// pools their tracks. artist_id may be NULL; when valid it decides artist matches instead of the name.
void rec_crawl_cooccurring_playlists(Spotify *spotify, const char *artist_name, const char *artist_id,
                                     const char *track_title, unsigned max_playlists, RecCandidate *pool,
                                     unsigned *pool_count, unsigned source_flags, unsigned seed_bit);

#endif
