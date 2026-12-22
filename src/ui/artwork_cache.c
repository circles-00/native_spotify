#include "artwork_cache.h"
#include "artwork_disk.h"
#include "artwork_store.h"
#include "canvas.h"
#include "dark_palette.h"
#include "platform.h"
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ARTWORK_WORKERS 4

static ArtworkStore store;
static unsigned revision;
static unsigned workers;

typedef struct {
    unsigned slot;
    unsigned generation;
    unsigned side;
    char url[ARTWORK_IMAGE_URL_CAPACITY];
    void *encoded;
    size_t encoded_size;
} ArtworkJob;

static bool claim_job(ArtworkJob *job) {
    unsigned slot = artwork_store_next(&store);

    if (slot == ARTWORK_CACHE_LIMIT) {
        return false;
    }

    ArtworkEntry *entry = &store.entries[slot];
    entry->state = ART_LOADING;
    job->slot = slot;
    job->generation = revision;
    job->side = entry->want_side;
    job->encoded = NULL;
    job->encoded_size = 0;
    memcpy(job->url, entry->url, sizeof(job->url));

    // NOTE: A private copy keeps the decode safe if a session reset clears the store meanwhile.
    if (entry->encoded) {
        job->encoded = malloc(entry->encoded_size);

        if (job->encoded) {
            memcpy(job->encoded, entry->encoded, entry->encoded_size);
            job->encoded_size = entry->encoded_size;
        }
    }

    return true;
}

static void install(ArtworkEntry *entry, const ArtworkJob *job, void **downloaded, Image *image) {
    if (!image->pixels) {
        entry->state = entry->image.pixels ? ART_READY : ART_FAILED;
        return;
    }

    size_t incoming = (size_t)image->width * image->height * sizeof(uint32_t);

    if (!artwork_store_reserve(&store, incoming)) {
        entry->state = entry->image.pixels ? ART_READY : ART_FAILED;
        return;
    }

    if (entry->image.pixels) {
        free(entry->incoming.pixels);
        entry->incoming = *image;
        entry->incoming_side = job->side;
    } else {
        entry->image = *image;
        entry->side = job->side;
    }

    *image = (Image){0};
    entry->state = ART_READY;

    if (*downloaded && !entry->encoded && artwork_store_reserve(&store, job->encoded_size)) {
        entry->encoded = *downloaded;
        entry->encoded_size = job->encoded_size;
        *downloaded = NULL;
    }
}

static bool disk_directory(char out[PLATFORM_PATH_CAPACITY]) {
    static char cached[PLATFORM_PATH_CAPACITY];
    static int state;

    platform_lock();

    if (!state) {
        char data[PLATFORM_PATH_CAPACITY];
        int length = platform_data_dir(data, sizeof(data))
                         ? snprintf(cached, sizeof(cached), "%s/artwork-v1", data)
                         : 0;
        state = length > 0 && length < (int)sizeof(cached) ? 1 : -1;
    }

    bool ready = state > 0;

    if (ready) {
        memcpy(out, cached, sizeof(cached));
    }

    platform_unlock();
    return ready;
}

static void load_artwork(void *argument) {
    (void)argument;

    for (;;) {
        ArtworkJob job;
        platform_lock();

        if (!claim_job(&job)) {
            --workers;
            platform_unlock();
            return;
        }

        platform_unlock();

        char disk_dir[PLATFORM_PATH_CAPACITY];
        bool use_disk = disk_directory(disk_dir);
        void *downloaded = NULL;
        unsigned retry_after = 0;
        bool from_disk = false;

        if (!job.encoded && use_disk) {
            from_disk = artwork_disk_load(disk_dir, job.url, &downloaded, &job.encoded_size);
            job.encoded = downloaded;
        }

        Image image = {0};
        bool ok = job.encoded && artwork_decode(job.encoded, job.encoded_size, job.side, &image);

        if (!ok && from_disk) {
            free(downloaded);
            downloaded = NULL;
            job.encoded = NULL;
            job.encoded_size = 0;
        }

        if (!job.encoded) {
            ok = artwork_download(job.url, &downloaded, &job.encoded_size, &retry_after);
            job.encoded = downloaded;
            ok = ok && artwork_decode(job.encoded, job.encoded_size, job.side, &image);

            if (ok && use_disk) {
                artwork_disk_save(disk_dir, job.url, downloaded, job.encoded_size);
            }
        }

        if (job.encoded != downloaded) {
            free(job.encoded);
        }

        platform_lock();
        ArtworkEntry *entry = &store.entries[job.slot];

        if (job.generation == revision && entry->state == ART_LOADING && !strcmp(entry->url, job.url)) {
            if (ok) {
                install(entry, &job, &downloaded, &image);
            } else {
                entry->state = entry->image.pixels ? ART_READY : ART_FAILED;
            }

            entry->retry_ms = 0;

            if (!ok || entry->state == ART_FAILED) {
                uint64_t retry = retry_after > 30 ? (uint64_t)retry_after * 1000 : 30000;
                entry->retry_ms = platform_milliseconds() + retry;
            }
        }

        platform_unlock();
        free(downloaded);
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
    artwork_store_promote(&store);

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

void artwork_retain(const char *url) {
    if (!url || !url[0]) {
        return;
    }

    platform_lock();
    artwork_store_retain(&store, url);
    platform_unlock();
}

void artwork_leave_view(void) {
    platform_lock();
    bool dropped = artwork_store_drop_offscreen(&store);
    platform_unlock();

    if (dropped) {
        platform_trim_memory();
    }
}

bool artwork_visit(const char *url, unsigned side, void (*paint)(void *, const Image *), void *context) {
    if (!artwork_image_url_valid(url)) {
        return false;
    }

    platform_lock();
    ArtworkEntry *entry = artwork_store_request(&store, url, side, platform_milliseconds());

    if (!entry) {
        platform_unlock();
        return false;
    }

    Image image = entry->image;
    bool start = workers < ARTWORK_WORKERS && entry->state == ART_PENDING;

    if (start) {
        ++workers;
    }

    platform_unlock();

    if (image.pixels) {
        paint(context, &image);
    }

    if (start && !platform_start_thread(load_artwork, NULL)) {
        platform_lock();
        --workers;
        platform_unlock();
    }

    return image.pixels != NULL;
}

uint32_t artwork_backdrop(uint32_t average) {
    unsigned red = (average >> 16) & 255;
    unsigned green = (average >> 8) & 255;
    unsigned blue = average & 255;

    if (green >= red && green >= blue && green - (red < blue ? red : blue) > green * 15 / 100) {
        return DARK_ART_TINT;
    }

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
    return artwork_visit(url, 0, average_color, color);
}
