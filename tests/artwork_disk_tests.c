#include "ui/artwork_disk.h"
#include "platform.h"
#include "test_storage.h"

#include <stdint.h>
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

static unsigned url_set(const char *url) {
    unsigned char digest[32];
    CHECK(platform_sha256(url, digest));
    uint32_t hash =
        (uint32_t)digest[0] << 24 | (uint32_t)digest[1] << 16 | (uint32_t)digest[2] << 8 | digest[3];
    return hash % ARTWORK_DISK_SETS;
}

// Finds the nth URL whose set matches, so collision handling is deterministic without stubs.
static void colliding_url(char *out, size_t size, unsigned ordinal, unsigned set, const char *prefix) {
    for (unsigned i = 0;; ++i) {
        snprintf(out, size, "https://i.scdn.co/image/%s-%u", prefix, i);

        if (url_set(out) != set) {
            continue;
        }

        if (!ordinal) {
            return;
        }

        --ordinal;
    }
}

static void check_load(const char *directory, const char *url, const void *expected, size_t expected_size) {
    void *data = NULL;
    size_t size = 0;
    CHECK(artwork_disk_load(directory, url, &data, &size));
    CHECK(size == expected_size);
    CHECK(!memcmp(data, expected, size));
    free(data);
}

static void check_missing(const char *directory, const char *url) {
    void *data = (void *)1;
    size_t size = 1;
    CHECK(!artwork_disk_load(directory, url, &data, &size));
    CHECK(data == NULL && size == 0);
}

typedef struct {
    const char *directory;
    const char *url;
    unsigned char payload[8192];
    size_t size;
    bool ok;
} DiskWrite;

static void write_repeatedly(void *context) {
    DiskWrite *write = context;
    write->ok = true;

    for (unsigned i = 0; i < 8; ++i) {
        if (!artwork_disk_save(write->directory, write->url, write->payload, write->size)) {
            write->ok = false;
        }
    }
}

static void test_round_trip_and_collisions(const char *directory) {
    char urls[ARTWORK_DISK_WAYS + 1][128];
    unsigned char payloads[ARTWORK_DISK_WAYS + 1][16];
    unsigned set = url_set("https://i.scdn.co/image/cache-first");

    for (unsigned i = 0; i <= ARTWORK_DISK_WAYS; ++i) {
        colliding_url(urls[i], sizeof(urls[i]), i, set, "collision");
        CHECK(url_set(urls[i]) == set);

        for (unsigned byte = 0; byte < sizeof(payloads[i]); ++byte) {
            payloads[i][byte] = (unsigned char)(i * 31 + byte);
        }
    }

    check_missing(directory, urls[0]);

    // Every URL in the set keeps its own file, so scrolling does not re-download collisions.
    for (unsigned i = 0; i < ARTWORK_DISK_WAYS; ++i) {
        CHECK(artwork_disk_save(directory, urls[i], payloads[i], sizeof(payloads[i])));
    }

    for (unsigned i = 0; i < ARTWORK_DISK_WAYS; ++i) {
        check_load(directory, urls[i], payloads[i], sizeof(payloads[i]));
    }

    // A fifth URL in a full set replaces the first way, and the others stay cached.
    CHECK(artwork_disk_save(directory, urls[ARTWORK_DISK_WAYS], payloads[ARTWORK_DISK_WAYS],
                            sizeof(payloads[ARTWORK_DISK_WAYS])));
    check_missing(directory, urls[0]);
    check_load(directory, urls[ARTWORK_DISK_WAYS], payloads[ARTWORK_DISK_WAYS],
               sizeof(payloads[ARTWORK_DISK_WAYS]));

    for (unsigned i = 1; i < ARTWORK_DISK_WAYS; ++i) {
        check_load(directory, urls[i], payloads[i], sizeof(payloads[i]));
    }

    const char *url = urls[1];
    CHECK(artwork_disk_save(directory, url, payloads[0], sizeof(payloads[0])));
    check_load(directory, url, payloads[0], sizeof(payloads[0]));
    CHECK(!artwork_disk_save(NULL, url, payloads[0], sizeof(payloads[0])));
    CHECK(!artwork_disk_save(directory, "https://example.com/image", payloads[0], sizeof(payloads[0])));
    CHECK(!artwork_disk_save(directory, url, NULL, sizeof(payloads[0])));
    CHECK(!artwork_disk_save(directory, url, payloads[0], 0));
    CHECK(!artwork_disk_save(directory, url, payloads[0], ARTWORK_DISK_PAYLOAD_LIMIT + 1));
}

static void test_malformed_entry(const char *directory) {
    const char *url = "https://i.scdn.co/image/cache-malformed";
    const unsigned char payload[] = {1, 2, 3, 4};
    CHECK(artwork_disk_save(directory, url, payload, sizeof(payload)));

    // A fresh directory puts the first URL in way 0 of its set.
    char path[PLATFORM_PATH_CAPACITY];
    int length = snprintf(path, sizeof(path), "%s/%03x-0.img", directory, url_set(url));
    CHECK(length > 0 && length < (int)sizeof(path));

    void *file = NULL;
    size_t size = 0;
    CHECK(platform_read_bytes(path, &file, &size, 1024));
    CHECK(size > sizeof(payload));
    memset(file, 0, 4);
    CHECK(platform_write_bytes(path, file, size));
    free(file);
    check_missing(directory, url);

    // Re-saving repairs the corrupt way instead of spending a second one.
    CHECK(artwork_disk_save(directory, url, payload, sizeof(payload)));
    check_load(directory, url, payload, sizeof(payload));
    char spare[PLATFORM_PATH_CAPACITY];
    length = snprintf(spare, sizeof(spare), "%s/%03x-1.img", directory, url_set(url));
    CHECK(length > 0 && length < (int)sizeof(spare));
    CHECK(!platform_file_exists(spare));
}

static void test_concurrent_atomic_writes(const char *directory) {
    const char *url = "https://i.scdn.co/image/cache-atomic";
    DiskWrite writes[4] = {0};
    void *arguments[4];

    for (unsigned i = 0; i < 4; ++i) {
        writes[i].directory = directory;
        writes[i].url = url;
        writes[i].size = 1024 * (i + 1);
        memset(writes[i].payload, (i + 1) * 37, writes[i].size);
        arguments[i] = &writes[i];
    }

    platform_run_parallel(write_repeatedly, arguments, 4);

    for (unsigned i = 0; i < 4; ++i) {
        CHECK(writes[i].ok);
    }

    void *data = NULL;
    size_t size = 0;
    CHECK(artwork_disk_load(directory, url, &data, &size));
    const DiskWrite *matching = NULL;

    for (unsigned i = 0; i < 4; ++i) {
        if (writes[i].size == size) {
            matching = &writes[i];
        }
    }

    CHECK(matching != NULL);

    if (matching) {
        CHECK(!memcmp(data, matching->payload, size));
    }

    free(data);
}

int main(void) {
    CHECK(test_storage_init());
    char base[PLATFORM_PATH_CAPACITY];
    CHECK(platform_data_dir(base, sizeof(base)));

    char directory[PLATFORM_PATH_CAPACITY];
    int length = snprintf(directory, sizeof(directory), "%s/artwork-disk-tests", base);
    CHECK(length > 0 && length < (int)sizeof(directory));

    test_round_trip_and_collisions(directory);

    char malformed[PLATFORM_PATH_CAPACITY];
    length = snprintf(malformed, sizeof(malformed), "%s-malformed", directory);
    CHECK(length > 0 && length < (int)sizeof(malformed));
    test_malformed_entry(malformed);

    test_concurrent_atomic_writes(directory);
    printf("PASS: %u artwork disk checks (binary round trips, collisions, validation and atomic writes)\n",
           checks);
    return 0;
}
