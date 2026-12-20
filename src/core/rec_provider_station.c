#include "api_internal.h"
#include "spotify_bridge.h"
#include "rec_provider.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// NOTE: The Spotify provider. Seeds become Spotify radio stations fetched through the optional
// librespot bridge; the station track IDs are then resolved with the public batch tracks endpoint.

#define STATION_TRACKS 50
#define STATION_NEIGHBOR_POSITIONS 10
#define STATION_BATCH_COUNT ((REC_CANDIDATE_LIMIT + TRACK_BATCH_LIMIT - 1) / TRACK_BATCH_LIMIT)

typedef struct {
    char ids[TRACK_BATCH_LIMIT][23];
    unsigned count;
    CatalogItem items[TRACK_BATCH_LIMIT];
    unsigned found;
} StationBatch;

static bool station_available(void) {
    return bridge_built() && bridge_has_login();
}

static bool station_uri_for(const CatalogItem *seed, char *out, size_t capacity) {
    const char *kind = NULL;
    const char *id = seed->id;

    switch (seed->kind) {
    case ITEM_TRACK:
        kind = "track";

        // NOTE: A mix seed is a track with its title cleared; it stands for the artist.
        if (!seed->title[0] && spotify_id_valid(seed->artist_id)) {
            kind = "artist";
            id = seed->artist_id;
        }

        break;

    case ITEM_ARTIST:
        kind = "artist";
        break;

    case ITEM_ALBUM:
        kind = "album";
        break;

    case ITEM_PLAYLIST:
        kind = "playlist";
        break;

    default:
        return false;
    }

    if (!spotify_id_valid(id)) {
        return false;
    }

    int written = snprintf(out, capacity, "spotify:station:%s:%s", kind, id);
    return written > 0 && (size_t)written < capacity;
}

static bool id_listed(char ids[][23], unsigned count, const char *id) {
    for (unsigned i = 0; i < count; ++i) {
        if (!strcmp(ids[i], id)) {
            return true;
        }
    }

    return false;
}

static void run_station_batch(Spotify *spotify, void *context) {
    StationBatch *batch = context;
    batch->found = spotify_tracks_by_id(spotify, (const char (*)[23])batch->ids, batch->count, batch->items);
}

static unsigned resolve_tracks(Spotify *spotify, char ids[][23], unsigned id_count, StationBatch *batches) {
    unsigned batch_count = 0;
    ApiCall calls[STATION_BATCH_COUNT];

    for (unsigned i = 0; i < id_count; ++i) {
        StationBatch *batch = &batches[i / TRACK_BATCH_LIMIT];
        snprintf(batch->ids[batch->count++], sizeof(batch->ids[0]), "%s", ids[i]);
        batch_count = i / TRACK_BATCH_LIMIT + 1;
    }

    for (unsigned b = 0; b < batch_count; ++b) {
        calls[b] = (ApiCall){run_station_batch, &batches[b]};
    }

    api_run_parallel(spotify, calls, batch_count);
    return batch_count;
}

static const CatalogItem *find_resolved(const StationBatch *batches, unsigned batch_count, const char *id) {
    for (unsigned b = 0; b < batch_count; ++b) {
        for (unsigned i = 0; i < batches[b].found; ++i) {
            if (!strcmp(batches[b].items[i].id, id)) {
                return &batches[b].items[i];
            }
        }
    }

    return NULL;
}

static bool keep_for_mode(const RecRequest *request, const CatalogItem *seed, const CatalogItem *track) {
    if (!strcmp(track->id, seed->id)) {
        return false;
    }

    if (request->mode != REC_MODE_DISCOVER) {
        return true;
    }

    // NOTE: Discover mixes lead away from the seed artist.
    return !browse_track_by_artist(track, seed->detail, seed->artist_id);
}

static bool station_gather(Spotify *spotify, const RecRequest *request, RecCandidate *pool,
                           unsigned *pool_count) {
    // NOTE: Station tracks are resolved with the main session, so without it there is nothing to do.
    if (!spotify_ensure_token(spotify)) {
        return false;
    }

    unsigned seed_limit = request->mode == REC_MODE_MIX ? request->seed_count : 1;

    if (seed_limit > BRIDGE_CONTEXT_LIMIT) {
        seed_limit = BRIDGE_CONTEXT_LIMIT;
    }

    char uri_storage[BRIDGE_CONTEXT_LIMIT][96];
    const char *uris[BRIDGE_CONTEXT_LIMIT];
    unsigned seed_of[BRIDGE_CONTEXT_LIMIT];
    unsigned uri_count = 0;

    for (unsigned i = 0; i < seed_limit; ++i) {
        if (station_uri_for(&request->seeds[i], uri_storage[uri_count], sizeof(uri_storage[0]))) {
            uris[uri_count] = uri_storage[uri_count];
            seed_of[uri_count] = i;
            ++uri_count;
        }
    }

    if (!uri_count) {
        return false;
    }

    BridgeContext *contexts = calloc(uri_count, sizeof(*contexts));
    StationBatch *batches = calloc(STATION_BATCH_COUNT, sizeof(*batches));
    char (*ids)[23] = calloc(REC_CANDIDATE_LIMIT, sizeof(*ids));
    bool ok = contexts && batches && ids;
    char error[160] = {0};

    ok = ok && bridge_contexts(uris, uri_count, STATION_TRACKS, contexts, error, sizeof(error));

    unsigned id_count = 0;

    for (unsigned c = 0; ok && c < uri_count; ++c) {
        for (unsigned t = 0; t < contexts[c].count && id_count < REC_CANDIDATE_LIMIT; ++t) {
            if (!id_listed(ids, id_count, contexts[c].ids[t])) {
                snprintf(ids[id_count++], sizeof(ids[0]), "%s", contexts[c].ids[t]);
            }
        }
    }

    unsigned batch_count = ok && id_count ? resolve_tracks(spotify, ids, id_count, batches) : 0;
    unsigned before = *pool_count;

    for (unsigned c = 0; c < uri_count && batch_count; ++c) {
        const CatalogItem *seed = &request->seeds[seed_of[c]];
        unsigned seed_bit = rec_seed_bit(request, seed_of[c]);

        for (unsigned t = 0; t < contexts[c].count && *pool_count < REC_CANDIDATE_LIMIT; ++t) {
            const CatalogItem *track = find_resolved(batches, batch_count, contexts[c].ids[t]);

            if (!track || !keep_for_mode(request, seed, track)) {
                continue;
            }

            rec_candidate_pool_add_signal(pool, pool_count, REC_CANDIDATE_LIMIT, track,
                                          REC_CAND_API | REC_CAND_STATION, seed_bit,
                                          t < STATION_NEIGHBOR_POSITIONS);
        }
    }

    free(ids);
    free(batches);
    free(contexts);

    return *pool_count > before;
}

const RecProvider rec_provider_station = {
    .name = "spotify",
    .available = station_available,
    .gather = station_gather,
};
