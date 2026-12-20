#include "artwork.h"
#include "platform.h"

#include <stdlib.h>
#include <string.h>

static const char *const spotify_hosts[] = {".scdn.co", ".spotifycdn.com"};

// NOTE: Friend profile pictures linked from Facebook are served from Facebook's CDNs.
static const char *const profile_hosts[] = {".fbcdn.net", ".fbsbx.com"};

static bool host_chars_valid(const char *host, size_t len) {
    if (!len || len >= 128 || host[0] == '.' || host[0] == '-' || host[len - 1] == '.' ||
        host[len - 1] == '-') {
        return false;
    }

    for (size_t i = 0; i < len; ++i) {
        unsigned char ch = (unsigned char)host[i];
        bool ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '.';

        if (!ok || (ch == '.' && i + 1 < len && host[i + 1] == '.')) {
            return false;
        }
    }

    return true;
}

static bool host_matches(const char *host, size_t len, const char *const *suffixes, size_t count) {
    if (!host_chars_valid(host, len)) {
        return false;
    }

    for (size_t i = 0; i < count; ++i) {
        size_t slen = strlen(suffixes[i]);

        if (len > slen && !memcmp(host + len - slen, suffixes[i], slen)) {
            return true;
        }
    }

    return false;
}

static bool unreserved(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' ||
           ch == '_' || ch == '.' || ch == '~';
}

static bool path_valid(const char *path, size_t plen) {
    if (!plen || path[plen - 1] == '/') {
        return false;
    }

    const char *seg = path;

    for (size_t i = 0; i <= plen; ++i) {
        char ch = i < plen ? path[i] : 0;

        if (ch == '/' || ch == 0) {
            size_t slen = (size_t)(&path[i] - seg);

            if (!slen || (slen == 1 && seg[0] == '.') || (slen == 2 && seg[0] == '.' && seg[1] == '.')) {
                return false;
            }

            seg = &path[i + 1];
            continue;
        }

        if (!unreserved(ch)) {
            return false;
        }
    }

    return true;
}

static bool query_valid(const char *query) {
    if (!query[0]) {
        return false;
    }

    for (const char *ch = query; *ch; ++ch) {
        bool ok = unreserved(*ch) || *ch == '&' || *ch == '=' || *ch == '%' || *ch == '+' || *ch == ',';

        if (!ok) {
            return false;
        }
    }

    return true;
}

static const char *url_host(const char *url, size_t capacity, const char **slash) {
    static const char https[] = "https://";

    if (!url || strlen(url) >= capacity || strncmp(url, https, sizeof(https) - 1)) {
        return NULL;
    }

    const char *host = url + sizeof(https) - 1;
    *slash = strchr(host, '/');

    if (!*slash) {
        return NULL;
    }

    return host;
}

bool artwork_url_valid(const char *url) {
    const char *slash = NULL;
    const char *host = url_host(url, ARTWORK_URL_CAPACITY, &slash);

    if (!host) {
        return false;
    }

    size_t host_len = (size_t)(slash - host);
    size_t count = sizeof(spotify_hosts) / sizeof(spotify_hosts[0]);

    if (!host_matches(host, host_len, spotify_hosts, count)) {
        return false;
    }

    const char *path = slash + 1;
    return path_valid(path, strlen(path));
}

bool artwork_image_url_valid(const char *url) {
    if (artwork_url_valid(url)) {
        return true;
    }

    const char *slash = NULL;
    const char *host = url_host(url, ARTWORK_IMAGE_URL_CAPACITY, &slash);

    if (!host) {
        return false;
    }

    size_t host_len = (size_t)(slash - host);
    size_t count = sizeof(profile_hosts) / sizeof(profile_hosts[0]);

    if (!host_matches(host, host_len, profile_hosts, count)) {
        return false;
    }

    const char *path = slash + 1;
    const char *query = strchr(path, '?');

    if (!query) {
        return path_valid(path, strlen(path));
    }

    return path_valid(path, (size_t)(query - path)) && query_valid(query + 1);
}

void artwork_url_parse(yyjson_val *images, char out[ARTWORK_URL_CAPACITY]) {
    out[0] = 0;
    uint64_t best = UINT64_MAX;
    size_t index, count;
    yyjson_val *value;

    yyjson_arr_foreach(images, index, count, value) {
        yyjson_val *url = yyjson_obj_get(value, "url");

        if (!yyjson_is_str(url) || strlen(yyjson_get_str(url)) != yyjson_get_len(url) ||
            !artwork_url_valid(yyjson_get_str(url))) {
            continue;
        }

        yyjson_val *width = yyjson_obj_get(value, "width");
        uint64_t side = yyjson_is_uint(width) ? yyjson_get_uint(width) : 0;
        uint64_t score = side >= 300 ? side - 300 : 10300 - side;

        if (score < best) {
            best = score;
            memcpy(out, yyjson_get_str(url), yyjson_get_len(url) + 1);
        }
    }
}

bool image_dimensions_valid(unsigned width, unsigned height) {
    return width > 0 && height > 0 && width <= ARTWORK_SOURCE_LIMIT && height <= ARTWORK_SOURCE_LIMIT;
}

bool artwork_download(const char *url, void **body, size_t *size, unsigned *retry_after) {
    *body = NULL;
    *size = 0;

    if (retry_after) {
        *retry_after = 0;
    }

    if (!artwork_image_url_valid(url)) {
        return false;
    }

    HttpResponse response = {0};
    bool fetched = platform_http("GET", url, NULL, NULL, false, &response);

    if (retry_after) {
        *retry_after = response.retry_after;
    }

    if (!fetched || response.status != 200 || !response.body || !response.size ||
        response.size > ARTWORK_HTTP_LIMIT) {
        free(response.body);
        return false;
    }

    *body = response.body;
    *size = response.size;
    return true;
}

static void average_block(const Image *source, unsigned x0, unsigned x1, unsigned y0, unsigned y1,
                          uint32_t *out) {
    uint64_t sums[4] = {0};
    uint64_t count = 0;

    for (unsigned y = y0; y < y1; ++y) {
        const uint32_t *row = source->pixels + (size_t)y * source->width;

        for (unsigned x = x0; x < x1; ++x) {
            uint32_t pixel = row[x];
            sums[0] += pixel >> 24 & 255;
            sums[1] += pixel >> 16 & 255;
            sums[2] += pixel >> 8 & 255;
            sums[3] += pixel & 255;
            ++count;
        }
    }

    *out = (uint32_t)(sums[0] / count) << 24 | (uint32_t)(sums[1] / count) << 16 |
           (uint32_t)(sums[2] / count) << 8 | (uint32_t)(sums[3] / count);
}

bool artwork_image_scale(Image *image, unsigned side) {
    if (!image->pixels || !image->width || !image->height || !side) {
        return false;
    }

    unsigned shorter = image->width < image->height ? image->width : image->height;

    if (shorter <= side) {
        return true;
    }

    // NOTE: The shorter edge keeps `side` pixels, so a cover crop still fills a square of that size.
    unsigned width = (unsigned)((uint64_t)image->width * side / shorter);
    unsigned height = (unsigned)((uint64_t)image->height * side / shorter);

    if (!width) {
        width = 1;
    }

    if (!height) {
        height = 1;
    }

    uint32_t *pixels = malloc((size_t)width * height * sizeof(uint32_t));

    if (!pixels) {
        return false;
    }

    for (unsigned y = 0; y < height; ++y) {
        unsigned y0 = (unsigned)((uint64_t)y * image->height / height);
        unsigned y1 = (unsigned)((uint64_t)(y + 1) * image->height / height);

        if (y1 <= y0) {
            y1 = y0 + 1;
        }

        for (unsigned x = 0; x < width; ++x) {
            unsigned x0 = (unsigned)((uint64_t)x * image->width / width);
            unsigned x1 = (unsigned)((uint64_t)(x + 1) * image->width / width);

            if (x1 <= x0) {
                x1 = x0 + 1;
            }

            average_block(image, x0, x1, y0, y1, &pixels[(size_t)y * width + x]);
        }
    }

    free(image->pixels);
    image->pixels = pixels;
    image->width = width;
    image->height = height;
    return true;
}

bool artwork_decode(const void *data, size_t size, unsigned side, Image *image) {
    *image = (Image){0};

    if (!platform_image_decode(data, size, image)) {
        free(image->pixels);
        *image = (Image){0};
        return false;
    }

    if (!artwork_image_scale(image, side)) {
        free(image->pixels);
        *image = (Image){0};
        return false;
    }

    return true;
}

bool artwork_fetch(const char *url, Image *image, unsigned *retry_after) {
    *image = (Image){0};
    void *body = NULL;
    size_t size = 0;

    if (!artwork_download(url, &body, &size, retry_after)) {
        return false;
    }

    bool ok = artwork_decode(body, size, ARTWORK_SIDE_LIMIT, image);
    free(body);
    return ok;
}
