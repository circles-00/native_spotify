#ifndef NATIVE_ARTWORK_STORE_H
#define NATIVE_ARTWORK_STORE_H

#include "artwork.h"

// NOTE: At most this many covers are kept. The cover seen longest ago is replaced first, so a
// scrolled list keeps the rows nearest to where the user is.
#define ARTWORK_CACHE_LIMIT 200

// NOTE: One budget for decoded pixels and the downloaded image files kept for re-decoding.
#define ARTWORK_MEMORY_LIMIT (20 * 1024 * 1024)

typedef enum { ART_EMPTY, ART_PENDING, ART_LOADING, ART_READY, ART_ENCODED, ART_FAILED } ArtworkState;

typedef struct {
    char url[ARTWORK_IMAGE_URL_CAPACITY];
    uint32_t hash;
    ArtworkState state;

    // NOTE: Only the UI thread frees `image`; a worker that replaces a shown image parks the
    // new pixels in `incoming` until the next frame begins.
    Image image;
    unsigned side;
    unsigned want_side;
    Image incoming;
    unsigned incoming_side;

    void *encoded;
    size_t encoded_size;

    uint64_t used;
    uint64_t frame;
    uint64_t priority_frame;
    uint64_t retry_ms;
    bool retained;
} ArtworkEntry;

typedef struct {
    ArtworkEntry entries[ARTWORK_CACHE_LIMIT];
    uint64_t clock;
    uint64_t frame;
} ArtworkStore;

unsigned artwork_store_bucket(unsigned side);
void artwork_store_clear(ArtworkStore *store);
void artwork_store_pin(ArtworkStore *store, const char *url);
void artwork_store_retain(ArtworkStore *store, const char *url);
ArtworkEntry *artwork_store_request(ArtworkStore *store, const char *url, unsigned side, uint64_t now);
void artwork_store_request_priority(ArtworkStore *store, const char *url, uint64_t now);
unsigned artwork_store_next(const ArtworkStore *store);
size_t artwork_store_bytes(const ArtworkStore *store);
bool artwork_store_reserve(ArtworkStore *store, size_t bytes);
void artwork_store_promote(ArtworkStore *store);
bool artwork_store_drop_offscreen(ArtworkStore *store);

#endif
