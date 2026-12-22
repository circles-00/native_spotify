#include "artwork_store.h"

#include <stdlib.h>
#include <string.h>

static uint32_t url_hash(const char *url) {
    uint32_t hash = 2166136261u;

    for (const unsigned char *at = (const unsigned char *)url; *at; ++at) {
        hash ^= *at;
        hash *= 16777619u;
    }

    return hash;
}

static size_t image_bytes(const Image *image) {
    if (!image->pixels) {
        return 0;
    }

    return (size_t)image->width * image->height * sizeof(uint32_t);
}

static size_t entry_bytes(const ArtworkEntry *entry) {
    return image_bytes(&entry->image) + image_bytes(&entry->incoming) + entry->encoded_size;
}

static void entry_free(ArtworkEntry *entry) {
    free(entry->image.pixels);
    free(entry->incoming.pixels);
    free(entry->encoded);
    *entry = (ArtworkEntry){0};
}

static void entry_free_pixels(ArtworkEntry *entry) {
    free(entry->image.pixels);
    free(entry->incoming.pixels);
    entry->image = (Image){0};
    entry->incoming = (Image){0};
    entry->side = 0;
    entry->incoming_side = 0;
    entry->state = ART_ENCODED;
}

static ArtworkEntry *find(ArtworkStore *store, const char *url) {
    uint32_t hash = url_hash(url);

    for (unsigned i = 0; i < ARTWORK_CACHE_LIMIT; ++i) {
        ArtworkEntry *entry = &store->entries[i];

        if (entry->state != ART_EMPTY && entry->hash == hash && !strcmp(entry->url, url)) {
            return entry;
        }
    }

    return NULL;
}

static bool evictable(const ArtworkStore *store, const ArtworkEntry *entry) {
    return entry->state != ART_EMPTY && entry->state != ART_LOADING && entry->frame != store->frame;
}

unsigned artwork_store_bucket(unsigned side) {
    if (side <= 64) {
        return 64;
    }

    if (side <= 128) {
        return 128;
    }

    if (side <= 192) {
        return 192;
    }

    return ARTWORK_SIDE_LIMIT;
}

void artwork_store_clear(ArtworkStore *store) {
    for (unsigned i = 0; i < ARTWORK_CACHE_LIMIT; ++i) {
        entry_free(&store->entries[i]);
    }

    memset(store, 0, sizeof(*store));
}

void artwork_store_pin(ArtworkStore *store, const char *url) {
    ArtworkEntry *entry = find(store, url);

    if (entry) {
        entry->frame = store->frame;
    }
}

void artwork_store_retain(ArtworkStore *store, const char *url) {
    ArtworkEntry *entry = find(store, url);

    if (entry) {
        entry->retained = true;
    }
}

static void want(ArtworkEntry *entry, unsigned side, uint64_t now) {
    unsigned bucket = artwork_store_bucket(side);

    if (bucket > entry->want_side) {
        entry->want_side = bucket;
    }

    if (entry->state == ART_FAILED && now >= entry->retry_ms) {
        entry->state = ART_PENDING;
    }

    if (entry->state == ART_ENCODED) {
        entry->state = ART_PENDING;
    }

    // NOTE: A cover first drawn small and now drawn larger is decoded again at the larger size.
    bool larger = entry->side < entry->want_side && entry->incoming_side < entry->want_side;

    if (entry->state == ART_READY && larger && now >= entry->retry_ms) {
        entry->state = ART_PENDING;
    }
}

ArtworkEntry *artwork_store_request(ArtworkStore *store, const char *url, unsigned side, uint64_t now) {
    if (!artwork_image_url_valid(url)) {
        return NULL;
    }

    ArtworkEntry *entry = find(store, url);

    if (entry) {
        entry->used = ++store->clock;
        entry->frame = store->frame;
        want(entry, side, now);
        return entry;
    }

    ArtworkEntry *victim = NULL;

    for (unsigned i = 0; i < ARTWORK_CACHE_LIMIT; ++i) {
        ArtworkEntry *candidate = &store->entries[i];

        if (candidate->state == ART_EMPTY) {
            victim = candidate;
            break;
        }

        if (!evictable(store, candidate)) {
            continue;
        }

        if (!victim || (victim->retained && !candidate->retained) ||
            (candidate->retained == victim->retained && candidate->used < victim->used)) {
            victim = candidate;
        }
    }

    if (!victim) {
        return NULL;
    }

    entry_free(victim);
    victim->state = ART_PENDING;
    victim->hash = url_hash(url);
    victim->used = ++store->clock;
    victim->frame = store->frame;
    victim->want_side = artwork_store_bucket(side);
    memcpy(victim->url, url, strlen(url) + 1);
    return victim;
}

void artwork_store_request_priority(ArtworkStore *store, const char *url, uint64_t now) {
    ArtworkEntry *entry = artwork_store_request(store, url, 0, now);

    if (entry) {
        entry->priority_frame = store->frame;
    }
}

unsigned artwork_store_next(const ArtworkStore *store) {
    unsigned slot = ARTWORK_CACHE_LIMIT;

    for (unsigned i = 0; i < ARTWORK_CACHE_LIMIT; ++i) {
        const ArtworkEntry *entry = &store->entries[i];

        if (entry->state != ART_PENDING) {
            continue;
        }

        if (slot == ARTWORK_CACHE_LIMIT) {
            slot = i;
            continue;
        }

        const ArtworkEntry *selected = &store->entries[slot];
        bool priority = entry->priority_frame == store->frame;
        bool selected_priority = selected->priority_frame == store->frame;
        bool visible = entry->frame == store->frame;
        bool selected_visible = selected->frame == store->frame;

        if (priority != selected_priority) {
            slot = priority ? i : slot;
            continue;
        }

        if (visible != selected_visible) {
            slot = visible ? i : slot;
            continue;
        }

        if (entry->used > selected->used) {
            slot = i;
        }
    }

    return slot;
}

size_t artwork_store_bytes(const ArtworkStore *store) {
    size_t total = 0;

    for (unsigned i = 0; i < ARTWORK_CACHE_LIMIT; ++i) {
        total += entry_bytes(&store->entries[i]);
    }

    return total;
}

static ArtworkEntry *oldest(ArtworkStore *store, bool with_pixels, bool allow_retained) {
    ArtworkEntry *victim = NULL;

    for (unsigned i = 0; i < ARTWORK_CACHE_LIMIT; ++i) {
        ArtworkEntry *entry = &store->entries[i];

        if (!evictable(store, entry) || (!allow_retained && entry->retained)) {
            continue;
        }

        if (with_pixels && !entry->image.pixels && !entry->incoming.pixels) {
            continue;
        }

        if (!with_pixels && !entry_bytes(entry)) {
            continue;
        }

        if (!victim || entry->used < victim->used) {
            victim = entry;
        }
    }

    return victim;
}

bool artwork_store_reserve(ArtworkStore *store, size_t bytes) {
    if (bytes > ARTWORK_MEMORY_LIMIT) {
        return false;
    }

    size_t total = artwork_store_bytes(store);

    // NOTE: Off-screen covers first lose their pixels, which a local decode restores without
    // a download. Only then are their downloaded files dropped.
    for (unsigned pass = 0; total + bytes > ARTWORK_MEMORY_LIMIT && pass < 2; ++pass) {
        while (total + bytes > ARTWORK_MEMORY_LIMIT) {
            ArtworkEntry *victim = oldest(store, true, pass == 1);

            if (!victim) {
                break;
            }

            total -= image_bytes(&victim->image) + image_bytes(&victim->incoming);
            entry_free_pixels(victim);

            if (!victim->encoded) {
                entry_free(victim);
            }
        }
    }

    for (unsigned pass = 0; total + bytes > ARTWORK_MEMORY_LIMIT && pass < 2; ++pass) {
        while (total + bytes > ARTWORK_MEMORY_LIMIT) {
            ArtworkEntry *victim = oldest(store, false, pass == 1);

            if (!victim) {
                break;
            }

            total -= entry_bytes(victim);
            entry_free(victim);
        }
    }

    return total + bytes <= ARTWORK_MEMORY_LIMIT;
}

void artwork_store_promote(ArtworkStore *store) {
    for (unsigned i = 0; i < ARTWORK_CACHE_LIMIT; ++i) {
        ArtworkEntry *entry = &store->entries[i];

        if (!entry->incoming.pixels) {
            continue;
        }

        free(entry->image.pixels);
        entry->image = entry->incoming;
        entry->side = entry->incoming_side;
        entry->incoming = (Image){0};
        entry->incoming_side = 0;
    }
}

bool artwork_store_drop_offscreen(ArtworkStore *store) {
    bool dropped = false;

    for (unsigned i = 0; i < ARTWORK_CACHE_LIMIT; ++i) {
        ArtworkEntry *entry = &store->entries[i];

        if (!evictable(store, entry) || entry->retained) {
            continue;
        }

        dropped = dropped || entry_bytes(entry) > 0;
        entry_free(entry);
    }

    return dropped;
}
