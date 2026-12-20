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

bool artwork_fetch(const char *url, Image *image, unsigned *retry_after) {
    *image = (Image){0};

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

    bool ok = fetched && response.status == 200 && response.size <= ARTWORK_HTTP_LIMIT &&
              platform_image_decode(response.body, response.size, image);
    free(response.body);

    if (!ok) {
        free(image->pixels);
        *image = (Image){0};
    }

    return ok;
}
