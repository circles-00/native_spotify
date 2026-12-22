#include "artwork_disk.h"
#include "artwork.h"
#include "platform.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Magic, little-endian payload size and the URL's SHA-256, followed by encoded image bytes.
#define ARTWORK_DISK_HEADER_SIZE 40

static bool cache_path(const char *directory, const unsigned char digest[32], unsigned way,
                       char out[PLATFORM_PATH_CAPACITY]) {
    if (!directory || !directory[0] || way >= ARTWORK_DISK_WAYS) {
        return false;
    }

    uint32_t hash =
        (uint32_t)digest[0] << 24 | (uint32_t)digest[1] << 16 | (uint32_t)digest[2] << 8 | digest[3];
    unsigned set = hash % ARTWORK_DISK_SETS;
    int length = snprintf(out, PLATFORM_PATH_CAPACITY, "%s/%03x-%u.img", directory, set, way);

    return length > 0 && length < PLATFORM_PATH_CAPACITY;
}

static uint32_t payload_size(const unsigned char *header) {
    return (uint32_t)header[4] | (uint32_t)header[5] << 8 | (uint32_t)header[6] << 16 |
           (uint32_t)header[7] << 24;
}

typedef enum { CACHE_FILE_INVALID, CACHE_FILE_OTHER, CACHE_FILE_MATCH } CacheFileResult;

static CacheFileResult cache_file_load(const char *path, const unsigned char digest[32], void **data,
                                       size_t *size) {
    *data = NULL;
    *size = 0;
    void *file = NULL;
    size_t file_size = 0;

    if (!platform_read_bytes(path, &file, &file_size,
                             ARTWORK_DISK_HEADER_SIZE + ARTWORK_DISK_PAYLOAD_LIMIT)) {
        return CACHE_FILE_INVALID;
    }

    const unsigned char *bytes = file;
    size_t encoded_size = file_size >= ARTWORK_DISK_HEADER_SIZE ? payload_size(bytes) : 0;
    bool valid = file_size >= ARTWORK_DISK_HEADER_SIZE && !memcmp(bytes, "NSA1", 4) && encoded_size > 0 &&
                 encoded_size <= ARTWORK_DISK_PAYLOAD_LIMIT &&
                 encoded_size == file_size - ARTWORK_DISK_HEADER_SIZE;

    if (!valid) {
        free(file);
        return CACHE_FILE_INVALID;
    }

    if (memcmp(bytes + 8, digest, 32)) {
        free(file);
        return CACHE_FILE_OTHER;
    }

    memmove(file, bytes + ARTWORK_DISK_HEADER_SIZE, encoded_size);
    *data = file;
    *size = encoded_size;
    return CACHE_FILE_MATCH;
}

bool artwork_disk_load(const char *directory, const char *url, void **data, size_t *size) {
    *data = NULL;
    *size = 0;

    if (!artwork_image_url_valid(url)) {
        return false;
    }

    unsigned char digest[32];

    if (!platform_sha256(url, digest)) {
        return false;
    }

    for (unsigned way = 0; way < ARTWORK_DISK_WAYS; ++way) {
        char path[PLATFORM_PATH_CAPACITY];

        if (cache_path(directory, digest, way, path) &&
            cache_file_load(path, digest, data, size) == CACHE_FILE_MATCH) {
            return true;
        }
    }

    return false;
}

bool artwork_disk_save(const char *directory, const char *url, const void *data, size_t size) {
    if (!directory || !directory[0] || !artwork_image_url_valid(url) || !data || !size ||
        size > ARTWORK_DISK_PAYLOAD_LIMIT || !platform_make_dir(directory)) {
        return false;
    }

    unsigned char digest[32];

    if (!platform_sha256(url, digest)) {
        return false;
    }

    unsigned selected = ARTWORK_DISK_WAYS;
    unsigned available = ARTWORK_DISK_WAYS;
    unsigned invalid = ARTWORK_DISK_WAYS;

    for (unsigned way = 0; way < ARTWORK_DISK_WAYS; ++way) {
        char path[PLATFORM_PATH_CAPACITY];

        if (!cache_path(directory, digest, way, path)) {
            return false;
        }

        if (!platform_file_exists(path)) {
            if (available == ARTWORK_DISK_WAYS) {
                available = way;
            }

            continue;
        }

        void *existing = NULL;
        size_t existing_size = 0;
        CacheFileResult result = cache_file_load(path, digest, &existing, &existing_size);
        free(existing);

        if (result == CACHE_FILE_MATCH) {
            selected = way;
            break;
        }

        if (result == CACHE_FILE_INVALID && invalid == ARTWORK_DISK_WAYS) {
            invalid = way;
        }
    }

    // Prefer the URL's own file, then repair a corrupt file, then use a free way, and only
    // replace another URL's valid entry when the whole four-way set is full.
    if (selected == ARTWORK_DISK_WAYS) {
        selected = invalid < ARTWORK_DISK_WAYS ? invalid : available < ARTWORK_DISK_WAYS ? available : 0;
    }

    char path[PLATFORM_PATH_CAPACITY];

    if (!cache_path(directory, digest, selected, path)) {
        return false;
    }

    unsigned char *file = malloc(ARTWORK_DISK_HEADER_SIZE + size);

    if (!file) {
        return false;
    }

    memcpy(file, "NSA1", 4);
    file[4] = size & 255;
    file[5] = size >> 8 & 255;
    file[6] = size >> 16 & 255;
    file[7] = size >> 24 & 255;
    memcpy(file + 8, digest, sizeof(digest));
    memcpy(file + ARTWORK_DISK_HEADER_SIZE, data, size);

    bool ok = platform_write_bytes(path, file, ARTWORK_DISK_HEADER_SIZE + size);
    free(file);
    return ok;
}
