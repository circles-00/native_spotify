#include "ui/artwork_store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;

#define CHECK(expression)                                                                                    \
    do {                                                                                                     \
        ++checks;                                                                                            \
        if (!(expression)) {                                                                                 \
            fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expression);                          \
            exit(1);                                                                                         \
        }                                                                                                    \
    } while (0)

static ArtworkStore store;

static void cover_url(char *out, size_t size, const char *name, unsigned index) {
    snprintf(out, size, "https://i.scdn.co/image/%s%u", name, index);
}

static void fill_ready(ArtworkEntry *entry, unsigned side, size_t encoded_size) {
    entry->state = ART_READY;
    entry->side = side;
    entry->image = (Image){side, side, malloc((size_t)side * side * sizeof(uint32_t))};
    CHECK(entry->image.pixels != NULL);

    if (encoded_size) {
        entry->encoded = malloc(encoded_size);
        CHECK(entry->encoded != NULL);
        entry->encoded_size = encoded_size;
    }
}

static void test_buckets(void) {
    CHECK(artwork_store_bucket(0) == 64);
    CHECK(artwork_store_bucket(40) == 64);
    CHECK(artwork_store_bucket(65) == 128);
    CHECK(artwork_store_bucket(96) == 128);
    CHECK(artwork_store_bucket(150) == 192);
    CHECK(artwork_store_bucket(232) == ARTWORK_SIDE_LIMIT);
    CHECK(artwork_store_bucket(4000) == ARTWORK_SIDE_LIMIT);
}

static void test_visible_entries_survive_churn(void) {
    artwork_store_clear(&store);
    store.frame = 1;

    for (unsigned i = 0; i < ARTWORK_CACHE_LIMIT; ++i) {
        char url[128];
        cover_url(url, sizeof(url), "cover", i);
        ArtworkEntry *entry = artwork_store_request(&store, url, 40, 0);
        CHECK(entry && !strcmp(entry->url, url));
        fill_ready(entry, 1, 0);
        entry->side = 64;
        entry->image.pixels[0] = i;
    }

    CHECK(!artwork_store_request(&store, "https://i.scdn.co/image/overflow", 40, 0));

    ++store.frame;
    artwork_store_pin(&store, "https://i.scdn.co/image/cover0");
    ArtworkEntry *fresh = artwork_store_request(&store, "https://i.scdn.co/image/new", 40, 0);
    CHECK(fresh && fresh->state == ART_PENDING);

    ArtworkEntry *kept = artwork_store_request(&store, "https://i.scdn.co/image/cover0", 40, 0);
    CHECK(kept && kept->state == ART_READY && kept->image.pixels[0] == 0);

    fresh->state = ART_FAILED;
    fresh->retry_ms = 30000;
    CHECK(artwork_store_request(&store, fresh->url, 40, 29999)->state == ART_FAILED);
    CHECK(artwork_store_request(&store, fresh->url, 40, 30000)->state == ART_PENDING);

    unsigned loading = artwork_store_next(&store);
    CHECK(loading < ARTWORK_CACHE_LIMIT);
    store.entries[loading].state = ART_LOADING;

    for (unsigned i = 0; i < ARTWORK_CACHE_LIMIT * 2; ++i) {
        ++store.frame;
        char url[128];
        cover_url(url, sizeof(url), "scroll", i);
        CHECK(artwork_store_request(&store, url, 40, 0));
        CHECK(store.entries[loading].state == ART_LOADING);
        CHECK(!strcmp(store.entries[artwork_store_next(&store)].url, url));
    }

    CHECK(!artwork_store_request(&store, "https://invalid.test/image/cover", 40, 0));
    artwork_store_clear(&store);
    CHECK(artwork_store_next(&store) == ARTWORK_CACHE_LIMIT);
    CHECK(artwork_store_bytes(&store) == 0);
}

static void test_scrolled_away_covers_stay_cached(void) {
    artwork_store_clear(&store);
    store.frame = 1;
    const unsigned playlist = 300;

    // NOTE: Each frame shows a window of 30 rows, like a scrolling track list.
    for (unsigned first = 0; first + 30 <= playlist; first += 10) {
        ++store.frame;

        for (unsigned i = first; i < first + 30; ++i) {
            char url[128];
            cover_url(url, sizeof(url), "row", i);
            ArtworkEntry *entry = artwork_store_request(&store, url, 80, 0);
            CHECK(entry != NULL);

            if (entry->state == ART_PENDING) {
                CHECK(artwork_store_reserve(&store, 128 * 128 * sizeof(uint32_t) + 30 * 1024));
                fill_ready(entry, 128, 30 * 1024);
            }

            CHECK(artwork_store_bytes(&store) <= ARTWORK_MEMORY_LIMIT);
        }
    }

    // NOTE: The covers nearest the bottom stay cached; the ones furthest back were replaced first.
    ++store.frame;
    unsigned cached = 0;

    for (unsigned i = 0; i < playlist; ++i) {
        char url[128];
        cover_url(url, sizeof(url), "row", i);

        for (unsigned slot = 0; slot < ARTWORK_CACHE_LIMIT; ++slot) {
            const ArtworkEntry *entry = &store.entries[slot];

            if (entry->state != ART_EMPTY && !strcmp(entry->url, url)) {
                CHECK(entry->encoded != NULL);
                CHECK(i >= playlist - ARTWORK_CACHE_LIMIT);
                ++cached;
            }
        }
    }

    CHECK(cached == ARTWORK_CACHE_LIMIT);

    // NOTE: Scrolling back over the cached rows finds every cover without another download.
    for (unsigned i = playlist - 30; i < playlist; ++i) {
        char url[128];
        cover_url(url, sizeof(url), "row", i);
        ArtworkEntry *entry = artwork_store_request(&store, url, 80, 0);
        CHECK(entry && entry->encoded != NULL);
        CHECK(entry->state == ART_READY || entry->state == ART_PENDING);
    }

    CHECK(artwork_store_bytes(&store) <= ARTWORK_MEMORY_LIMIT);
}

static void test_budget_drops_pixels_before_files(void) {
    artwork_store_clear(&store);
    store.frame = 1;
    const size_t tile = (size_t)ARTWORK_SIDE_LIMIT * ARTWORK_SIDE_LIMIT * sizeof(uint32_t);
    unsigned count = 0;

    for (;; ++count) {
        if (artwork_store_bytes(&store) + tile + 40 * 1024 > ARTWORK_MEMORY_LIMIT) {
            break;
        }

        char url[128];
        cover_url(url, sizeof(url), "budget", count);
        ArtworkEntry *entry = artwork_store_request(&store, url, ARTWORK_SIDE_LIMIT, 0);
        CHECK(entry != NULL);
        fill_ready(entry, ARTWORK_SIDE_LIMIT, 40 * 1024);
    }

    CHECK(count > 10);

    // NOTE: A new frame leaves the old covers off screen; one more tile must not grow the total.
    ++store.frame;
    CHECK(artwork_store_reserve(&store, tile));
    CHECK(artwork_store_bytes(&store) + tile <= ARTWORK_MEMORY_LIMIT);

    ArtworkEntry *oldest = artwork_store_request(&store, "https://i.scdn.co/image/budget0", 64, 0);
    CHECK(oldest && oldest->encoded != NULL && oldest->image.pixels == NULL);
    CHECK(oldest->state == ART_PENDING);

    CHECK(!artwork_store_reserve(&store, ARTWORK_MEMORY_LIMIT + 1));
    artwork_store_clear(&store);
}

static void test_visible_covers_are_never_evicted(void) {
    artwork_store_clear(&store);
    store.frame = 1;
    const size_t tile = (size_t)ARTWORK_SIDE_LIMIT * ARTWORK_SIDE_LIMIT * sizeof(uint32_t);
    unsigned count = 0;

    for (; count < ARTWORK_CACHE_LIMIT; ++count) {
        char url[128];
        cover_url(url, sizeof(url), "shown", count);
        ArtworkEntry *entry = artwork_store_request(&store, url, ARTWORK_SIDE_LIMIT, 0);
        CHECK(entry != NULL);

        if (!artwork_store_reserve(&store, tile)) {
            break;
        }

        fill_ready(entry, ARTWORK_SIDE_LIMIT, 0);
    }

    CHECK(count < ARTWORK_CACHE_LIMIT);

    for (unsigned i = 0; i < count; ++i) {
        char url[128];
        cover_url(url, sizeof(url), "shown", i);
        ArtworkEntry *entry = artwork_store_request(&store, url, ARTWORK_SIDE_LIMIT, 0);
        CHECK(entry && entry->image.pixels != NULL);
    }

    CHECK(artwork_store_bytes(&store) <= ARTWORK_MEMORY_LIMIT);
    artwork_store_clear(&store);
}

static void test_larger_draw_upgrades_and_promotes(void) {
    artwork_store_clear(&store);
    store.frame = 1;
    const char *url = "https://i.scdn.co/image/header";

    ArtworkEntry *entry = artwork_store_request(&store, url, 48, 0);
    CHECK(entry && entry->want_side == 64);
    fill_ready(entry, 64, 1024);

    CHECK(artwork_store_request(&store, url, 48, 0)->state == ART_READY);
    CHECK(artwork_store_request(&store, url, 232, 0)->state == ART_PENDING);
    CHECK(entry->want_side == ARTWORK_SIDE_LIMIT);
    CHECK(entry->image.pixels != NULL);

    entry->incoming = (Image){ARTWORK_SIDE_LIMIT, ARTWORK_SIDE_LIMIT,
                              malloc((size_t)ARTWORK_SIDE_LIMIT * ARTWORK_SIDE_LIMIT * sizeof(uint32_t))};
    CHECK(entry->incoming.pixels != NULL);
    entry->incoming_side = ARTWORK_SIDE_LIMIT;
    entry->state = ART_READY;
    CHECK(artwork_store_request(&store, url, 232, 0)->state == ART_READY);

    artwork_store_promote(&store);
    CHECK(entry->side == ARTWORK_SIDE_LIMIT && entry->image.width == ARTWORK_SIDE_LIMIT);
    CHECK(entry->incoming.pixels == NULL);

    entry->state = ART_READY;
    entry->side = 64;
    entry->retry_ms = 5000;
    CHECK(artwork_store_request(&store, url, 232, 4999)->state == ART_READY);
    CHECK(artwork_store_request(&store, url, 232, 5000)->state == ART_PENDING);
    artwork_store_clear(&store);
}

static void test_leaving_view_drops_offscreen(void) {
    artwork_store_clear(&store);
    store.frame = 1;

    for (unsigned i = 0; i < 40; ++i) {
        char url[128];
        cover_url(url, sizeof(url), "old", i);
        fill_ready(artwork_store_request(&store, url, 40, 0), 64, 2048);
    }

    ++store.frame;
    ArtworkEntry *player = artwork_store_request(&store, "https://i.scdn.co/image/old3", 40, 0);
    ArtworkEntry *loading = artwork_store_request(&store, "https://i.scdn.co/image/old4", 40, 0);
    loading->frame = 0;
    loading->state = ART_LOADING;

    CHECK(artwork_store_drop_offscreen(&store));
    CHECK(player->state == ART_READY && player->image.pixels != NULL && player->encoded != NULL);
    CHECK(loading->state == ART_LOADING);

    unsigned remaining = 0;

    for (unsigned i = 0; i < ARTWORK_CACHE_LIMIT; ++i) {
        remaining += store.entries[i].state != ART_EMPTY;
    }

    CHECK(remaining == 2);
    CHECK(!artwork_store_drop_offscreen(&store));
    artwork_store_clear(&store);
}

static void test_priority_order(void) {
    artwork_store_clear(&store);
    store.frame = 1;

    ArtworkEntry *offscreen = artwork_store_request(&store, "https://i.scdn.co/image/offscreen", 40, 0);
    CHECK(offscreen != NULL);

    ++store.frame;
    ArtworkEntry *visible = artwork_store_request(&store, "https://i.scdn.co/image/visible", 40, 0);
    ArtworkEntry *visible_later = artwork_store_request(&store, "https://i.scdn.co/image/later", 40, 0);
    CHECK(&store.entries[artwork_store_next(&store)] == visible_later);

    artwork_store_request_priority(&store, "https://i.scdn.co/image/history", 0);
    ArtworkEntry *history = artwork_store_request(&store, "https://i.scdn.co/image/history", 40, 0);
    CHECK(&store.entries[artwork_store_next(&store)] == history);

    history->state = ART_LOADING;
    visible_later->state = ART_LOADING;
    CHECK(&store.entries[artwork_store_next(&store)] == visible);

    visible->state = ART_LOADING;
    CHECK(&store.entries[artwork_store_next(&store)] == offscreen);
    artwork_store_clear(&store);
}

static void test_retained_entries_survive_leave(void) {
    artwork_store_clear(&store);
    store.frame = 1;

    ArtworkEntry *avatar = artwork_store_request(&store, "https://i.scdn.co/image/avatar", 84, 0);
    CHECK(avatar != NULL);
    fill_ready(avatar, 128, 0);
    artwork_store_retain(&store, "https://i.scdn.co/image/avatar");

    ArtworkEntry *cover = artwork_store_request(&store, "https://i.scdn.co/image/cover", 300, 0);
    CHECK(cover != NULL);
    fill_ready(cover, 192, 0);

    ++store.frame;
    CHECK(artwork_store_drop_offscreen(&store));
    CHECK(artwork_store_request(&store, "https://i.scdn.co/image/avatar", 84, 0)->state == ART_READY);
    ArtworkEntry *reloaded = artwork_store_request(&store, "https://i.scdn.co/image/cover", 300, 0);
    CHECK(reloaded && reloaded->state == ART_PENDING);
    artwork_store_clear(&store);
}

int main(void) {
    test_buckets();
    test_visible_entries_survive_churn();
    test_scrolled_away_covers_stay_cached();
    test_budget_drops_pixels_before_files();
    test_visible_covers_are_never_evicted();
    test_larger_draw_upgrades_and_promotes();
    test_leaving_view_drops_offscreen();
    test_retained_entries_survive_leave();
    test_priority_order();
    printf("PASS: %u artwork store checks (view cache, 20 MB budget, size buckets, upgrades and retries)\n",
           checks);
    return 0;
}
