#include "rec_provider.h"

#include <string.h>

// NOTE: Below this many candidates a curated station is too thin to stand alone; the crawl tops it up.
#define REC_STATION_MINIMUM 15

static const char *const choice_names[REC_PROVIDER_CHOICE_COUNT] = {"auto", "builtin", "spotify"};

const char *rec_provider_choice_name(RecProviderChoice choice) {
    if (choice < 0 || choice >= REC_PROVIDER_CHOICE_COUNT) {
        return choice_names[REC_PROVIDER_AUTO];
    }

    return choice_names[choice];
}

RecProviderChoice rec_provider_choice_parse(const char *name) {
    for (int i = 0; name && i < REC_PROVIDER_CHOICE_COUNT; ++i) {
        if (!strcmp(name, choice_names[i])) {
            return (RecProviderChoice)i;
        }
    }

    return REC_PROVIDER_AUTO;
}

bool rec_provider_allows_bridge(RecProviderChoice choice) {
    return choice != REC_PROVIDER_BUILTIN;
}

unsigned rec_seed_bit(const RecRequest *request, unsigned index) {
    unsigned bit = request->seed_bit_base + index;

    return 1u << (bit < 15 ? bit : 15);
}

static unsigned station_minimum(const RecRequest *request) {
    if (request->mode == REC_MODE_MIX && request->want / 2 > REC_STATION_MINIMUM) {
        return request->want / 2;
    }

    return REC_STATION_MINIMUM;
}

RecGatherResult rec_gather(Spotify *spotify, const RecRequest *request, RecCandidate *pool,
                           unsigned *pool_count) {
    RecGatherResult result = {.provider = &rec_provider_crawl};
    RecProviderChoice choice = (RecProviderChoice)spotify->rec_provider;
    bool wants_station = rec_provider_allows_bridge(choice);

    if (!wants_station || !rec_provider_station.available()) {
        result.fell_back = choice == REC_PROVIDER_SPOTIFY;
        rec_provider_crawl.gather(spotify, request, pool, pool_count);
        return result;
    }

    unsigned before = *pool_count;
    bool gathered = rec_provider_station.gather(spotify, request, pool, pool_count);
    unsigned added = *pool_count - before;

    if (gathered && added >= station_minimum(request)) {
        result.provider = &rec_provider_station;
        result.ordered = request->mode != REC_MODE_MIX;
        return result;
    }

    // NOTE: Keep whatever the station found and let the crawl fill the rest.
    result.fell_back = true;

    if (added) {
        result.provider = &rec_provider_station;
    }

    rec_provider_crawl.gather(spotify, request, pool, pool_count);
    return result;
}
