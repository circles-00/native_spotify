#ifndef NATIVE_ARTWORK_H
#define NATIVE_ARTWORK_H

#include "yyjson.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ARTWORK_URL_CAPACITY 256
// NOTE: Room for signed Facebook CDN profile pictures; used by profile headers,
// avatars and the image loader while catalog structs keep the smaller capacity.
#define ARTWORK_IMAGE_URL_CAPACITY 1024
#define ARTWORK_SIDE_LIMIT 300
#define ARTWORK_SOURCE_LIMIT 2048
#define ARTWORK_HTTP_LIMIT (1024 * 1024)

typedef struct {
    unsigned width;
    unsigned height;
    uint32_t *pixels;
} Image;

bool artwork_url_valid(const char *url);
bool artwork_image_url_valid(const char *url);
void artwork_url_parse(yyjson_val *images, char out[ARTWORK_URL_CAPACITY]);
bool image_dimensions_valid(unsigned width, unsigned height);
bool platform_image_decode(const void *data, size_t size, Image *image);
bool artwork_download(const char *url, void **body, size_t *size, unsigned *retry_after);
bool artwork_image_scale(Image *image, unsigned side);
bool artwork_decode(const void *data, size_t size, unsigned side, Image *image);
bool artwork_fetch(const char *url, Image *image, unsigned *retry_after);

#endif
