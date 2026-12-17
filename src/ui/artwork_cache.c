#include "artwork_cache.h"
#include "artwork_store.h"
#include "canvas.h"
#include "dark_palette.h"
#include "platform.h"
#include "ui.h"

#include <stdlib.h>
#include <string.h>

static ArtworkStore store;
static unsigned revision;
static unsigned workers;

static void load_artwork(void *argument) {
    (void)argument;

    for (;;) {
        platform_lock();
        unsigned slot = artwork_store_next(&store);

        if (slot == ARTWORK_CACHE_LIMIT) {
            --workers;
            platform_unlock();
            return;
        }

        store.entries[slot].state = ART_LOADING;
        unsigned generation = revision;
        char url[ARTWORK_URL_CAPACITY];
        memcpy(url, store.entries[slot].url, sizeof(url));
        platform_unlock();

        Image image = {0};
        unsigned retry_after = 0;
        bool ok = artwork_fetch(url, &image, &retry_after);

        platform_lock();

        if (generation == revision && store.entries[slot].state == ART_LOADING &&
            !strcmp(store.entries[slot].url, url)) {
            store.entries[slot].budget_failed = false;

            if (ok && image.pixels) {
                free(store.entries[slot].image.pixels);
                store.entries[slot].image = (Image){0};
                size_t incoming = (size_t)image.width * image.height * sizeof(uint32_t);

                bool priority = store.entries[slot].priority_frame == store.frame;

                if (artwork_store_evict_budget(&store, incoming, priority)) {
                    store.entries[slot].image = image;
                    store.entries[slot].state = ART_READY;
                    image.pixels = NULL;
                } else {
                    store.entries[slot].state = ART_FAILED;
                    store.entries[slot].budget_failed = !priority;
                }
            } else {
                store.entries[slot].state = ART_FAILED;
            }

            uint64_t retry = retry_after > 30 ? (uint64_t)retry_after * 1000 : 30000;
            store.entries[slot].retry_ms = platform_milliseconds() + retry;
        }

        platform_unlock();
        free(image.pixels);
        ui_wake();
    }
}

void artwork_reset(unsigned session_revision) {
    platform_lock();

    if (revision != session_revision) {
        revision = session_revision;
        artwork_store_clear(&store);
    }

    platform_unlock();
}

void artwork_begin_frame(const char *const *priority_urls, unsigned count) {
    platform_lock();
    ++store.frame;

    for (unsigned i = 0; i < count; ++i) {
        artwork_store_pin(&store, priority_urls[i]);
    }

    for (unsigned i = 0; i < count; ++i) {
        artwork_store_request_priority(&store, priority_urls[i], platform_milliseconds());
    }

    platform_unlock();
}

void artwork_pin(const char *url) {
    if (!url || !url[0]) {
        return;
    }

    platform_lock();
    artwork_store_pin(&store, url);
    platform_unlock();
}

void artwork_prune(bool aggressive) {
    uint64_t keep = aggressive ? 1 : 8;
    size_t target = aggressive ? ARTWORK_IDLE_BYTES_LIMIT / 2 : ARTWORK_IDLE_BYTES_LIMIT;

    platform_lock();
    bool pruned = artwork_store_prune_stale(&store, keep, target);
    platform_unlock();

    if (pruned) {
        platform_trim_memory();
    }
}

bool artwork_visit(const char *url, void (*paint)(void *, const Image *), void *context) {
    if (!artwork_url_valid(url)) {
        return false;
    }

    platform_lock();
    ArtworkEntry *entry = artwork_store_request(&store, url, platform_milliseconds());

    if (!entry) {
        platform_unlock();
        return false;
    }

    bool ready = entry->state == ART_READY;
    Image image = ready ? entry->image : (Image){0};
    bool start = workers < 2 && entry->state == ART_PENDING;

    if (start) {
        ++workers;
    }

    platform_unlock();

    if (ready) {
        paint(context, &image);
    }

    if (start && !platform_start_thread(load_artwork, NULL)) {
        platform_lock();
        --workers;
        platform_unlock();
    }

    return ready;
}

uint32_t artwork_backdrop(uint32_t average) {
    unsigned red = (average >> 16) & 255;
    unsigned green = (average >> 8) & 255;
    unsigned blue = average & 255;

    if (green >= red && green >= blue && green - (red < blue ? red : blue) > green * 15 / 100) {
        return DARK_ART_TINT;
    }

    // Bound the gradient behind header text even for all-white or all-black covers.
    return color_mix(DARK_BODY, average, .30f);
}

static void average_color(void *context, const Image *image) {
    uint64_t red = 0;
    uint64_t green = 0;
    uint64_t blue = 0;
    unsigned count = 0;
    unsigned step_x = image->width / 8 + 1;
    unsigned step_y = image->height / 8 + 1;

    for (unsigned y = 0; y < image->height; y += step_y) {
        for (unsigned x = 0; x < image->width; x += step_x) {
            uint32_t pixel = image->pixels[y * image->width + x];
            red += pixel >> 16 & 255;
            green += pixel >> 8 & 255;
            blue += pixel & 255;
            ++count;
        }
    }

    uint32_t *color = context;
    uint32_t average =
        (uint32_t)(red / count) << 16 | (uint32_t)(green / count) << 8 | (uint32_t)(blue / count);
    *color = artwork_backdrop(average);
}

bool artwork_color(const char *url, uint32_t *color) {
    return artwork_visit(url, average_color, color);
}
