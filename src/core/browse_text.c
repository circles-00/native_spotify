#include "browse_internal.h"
#include "catalog.h"
#include "core.h"
#include "yyjson.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static char fold_latin1(unsigned char b) {
    if (b >= 0xa0) {
        b -= 0x20;
    }

    if (b >= 0x80 && b <= 0x85) {
        return 'a';
    }

    if (b == 0x87) {
        return 'c';
    }

    if (b >= 0x88 && b <= 0x8b) {
        return 'e';
    }

    if (b >= 0x8c && b <= 0x8f) {
        return 'i';
    }

    if (b == 0x90) {
        return 'd';
    }

    if (b == 0x91) {
        return 'n';
    }

    if ((b >= 0x92 && b <= 0x96) || b == 0x98) {
        return 'o';
    }

    if (b >= 0x99 && b <= 0x9c) {
        return 'u';
    }

    if (b == 0x9d || b == 0x9f) {
        return 'y';
    }

    return 0;
}

static char fold_latin_ext(unsigned char c1, unsigned char c2) {
    unsigned code = ((unsigned)(c1 & 0x1f) << 6) | (unsigned)(c2 & 0x3f);

    if (code <= 0x105) {
        return 'a';
    }

    if (code <= 0x10d) {
        return 'c';
    }

    if (code <= 0x111) {
        return 'd';
    }

    if (code <= 0x11b) {
        return 'e';
    }

    if (code <= 0x123) {
        return 'g';
    }

    if (code <= 0x127) {
        return 'h';
    }

    if (code <= 0x131) {
        return 'i';
    }

    if (code <= 0x135) {
        return 'j';
    }

    if (code <= 0x138) {
        return 'k';
    }

    if (code <= 0x142) {
        return 'l';
    }

    if (code <= 0x14b) {
        return 'n';
    }

    if (code <= 0x151) {
        return 'o';
    }

    if (code >= 0x154 && code <= 0x159) {
        return 'r';
    }

    if (code <= 0x161) {
        return 's';
    }

    if (code <= 0x167) {
        return 't';
    }

    if (code <= 0x173) {
        return 'u';
    }

    if (code <= 0x175) {
        return 'w';
    }

    if (code <= 0x178) {
        return 'y';
    }

    if (code <= 0x17e) {
        return 'z';
    }

    return 0;
}

void normalize_text(const char *src, char *out, size_t capacity) {
    if (!capacity) {
        return;
    }

    if (!src) {
        out[0] = 0;
        return;
    }

    size_t pos = 0;
    bool pending_space = false;

    for (const unsigned char *p = (const unsigned char *)src; *p && pos + 1 < capacity;) {
        if (*p < 0x80) {
            unsigned char c = *p++;

            if (c >= 'A' && c <= 'Z') {
                c = (unsigned char)(c + 32);
            }

            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
                if (pending_space && pos) {
                    out[pos++] = ' ';
                }

                pending_space = false;

                if (pos + 1 < capacity) {
                    out[pos++] = (char)c;
                }
            } else if (c != '\'') {
                pending_space = pos > 0;
            }

            continue;
        }

        if (p[0] == 0xc3 && p[1] >= 0x80 && p[1] <= 0xbf) {
            unsigned char b = p[1];
            p += 2;

            if (b == 0x9f) {
                if (pending_space && pos && pos + 1 < capacity) {
                    out[pos++] = ' ';
                }

                pending_space = false;

                if (pos + 1 < capacity) {
                    out[pos++] = 's';
                }

                continue;
            }

            if (b == 0x86 || b == 0xa6) {
                if (pending_space && pos && pos + 1 < capacity) {
                    out[pos++] = ' ';
                }

                pending_space = false;

                if (pos + 2 < capacity) {
                    out[pos++] = 'a';
                    out[pos++] = 'e';
                }

                continue;
            }

            char folded = fold_latin1(b);

            if (folded) {
                if (pending_space && pos) {
                    out[pos++] = ' ';
                }

                pending_space = false;

                if (pos + 1 < capacity) {
                    out[pos++] = folded;
                }
            } else {
                pending_space = pos > 0;
            }

            continue;
        }

        if ((p[0] == 0xc4 || p[0] == 0xc5) && (p[1] & 0xc0) == 0x80) {
            char folded = fold_latin_ext(p[0], p[1]);
            p += 2;

            if (folded) {
                if (pending_space && pos) {
                    out[pos++] = ' ';
                }

                pending_space = false;

                if (pos + 1 < capacity) {
                    out[pos++] = folded;
                }
            }

            continue;
        }

        if (p[0] == 0xe2 && p[1] == 0x80 && (p[2] >= 0x90 && p[2] <= 0x99)) {
            unsigned char third = p[2];
            p += 3;

            if (third != 0x98 && third != 0x99) {
                pending_space = pos > 0;
            }

            continue;
        }

        size_t len = (p[0] & 0xe0) == 0xc0 ? 2 : (p[0] & 0xf0) == 0xe0 ? 3 : (p[0] & 0xf8) == 0xf0 ? 4 : 1;

        for (size_t k = 1; k < len; ++k) {
            if ((p[k] & 0xc0) != 0x80) {
                len = 1;
                break;
            }
        }

        if (pending_space && pos && pos + 1 < capacity) {
            out[pos++] = ' ';
        }

        pending_space = false;

        for (size_t k = 0; k < len && pos + 1 < capacity; ++k) {
            out[pos++] = (char)*p++;
        }
    }

    out[pos] = 0;
}

static bool has_edition_keyword(const char *suffix) {
    char norm[256];
    normalize_text(suffix, norm, sizeof(norm));

    static const char *keywords[] = {
        "remaster", "remastered", "deluxe", "live",   "acoustic", "version",  "edit",        "mix",
        "remix",    "feat",       "ft",     "mono",   "stereo",   "explicit", "anniversary", "expanded",
        "bonus",    "edition",    "radio",  "single", "sped up",  "slowed",   "instrumental"};

    for (unsigned i = 0; i < sizeof(keywords) / sizeof(keywords[0]); ++i) {
        if (strstr(norm, keywords[i])) {
            return true;
        }
    }

    for (const char *p = norm; *p; ++p) {
        if (((p[0] == '1' && p[1] == '9') || (p[0] == '2' && p[1] == '0')) && p[2] >= '0' && p[2] <= '9' &&
            p[3] >= '0' && p[3] <= '9') {
            return true;
        }
    }

    return false;
}

void normalize_core_title(const char *title, char *out, size_t capacity) {
    char trimmed[256];
    copy_utf8(trimmed, sizeof(trimmed), title);

    const char *cut = NULL;
    const char *markers[] = {" - ", " \xe2\x80\x93 ", " (", " ["};

    for (unsigned i = 0; i < sizeof(markers) / sizeof(markers[0]); ++i) {
        const char *found = strstr(trimmed, markers[i]);

        if (found && found > trimmed && has_edition_keyword(found)) {
            if (!cut || found < cut) {
                cut = found;
            }
        }
    }

    if (cut) {
        trimmed[cut - trimmed] = 0;
    }

    normalize_text(trimmed, out, capacity);
}

unsigned split_words(char *text, const char **words, unsigned limit) {
    unsigned count = 0;

    for (char *p = text; *p && count < limit;) {
        while (*p == ' ') {
            ++p;
        }

        if (!*p) {
            break;
        }

        words[count++] = p;

        while (*p && *p != ' ') {
            ++p;
        }

        if (*p) {
            *p++ = 0;
        }
    }

    return count;
}

static bool has_prefix_ci(const char *text, const char *prefix, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        unsigned char a = (unsigned char)text[i];
        unsigned char b = (unsigned char)prefix[i];

        if (!a) {
            return false;
        }

        if (a >= 'A' && a <= 'Z') {
            a = (unsigned char)(a + 32);
        }

        if (a != b) {
            return false;
        }
    }

    return true;
}

static void append_clean_words(SearchContext *ctx, const char *raw) {
    char norm[SEARCH_CAPACITY];
    normalize_text(raw, norm, sizeof(norm));

    if (!norm[0]) {
        return;
    }

    size_t used = strlen(ctx->clean);

    if (used && used + 1 < sizeof(ctx->clean)) {
        ctx->clean[used++] = ' ';
    }

    copy_utf8(ctx->clean + used, sizeof(ctx->clean) - used, norm);
}

void parse_query_context(const char *query, SearchContext *ctx) {
    memset(ctx, 0, sizeof(*ctx));

    if (!query || !query[0]) {
        return;
    }

    for (const char *p = query; *p;) {
        while (*p == ' ' || *p == '\t') {
            ++p;
        }

        if (!*p) {
            break;
        }

        char piece[SEARCH_CAPACITY];
        size_t len = 0;
        bool in_quotes = false;

        while (*p && (in_quotes || (*p != ' ' && *p != '\t'))) {
            if (*p == '"') {
                in_quotes = !in_quotes;
                ++p;
                continue;
            }

            if (len + 1 < sizeof(piece)) {
                piece[len++] = *p;
            }

            ++p;
        }

        piece[len] = 0;

        if (has_prefix_ci(piece, "artist:", 7)) {
            ctx->op_artist = true;
            append_clean_words(ctx, piece + 7);
        } else if (has_prefix_ci(piece, "album:", 6)) {
            ctx->op_album = true;
            append_clean_words(ctx, piece + 6);
        } else if (has_prefix_ci(piece, "track:", 6)) {
            ctx->op_track = true;
            append_clean_words(ctx, piece + 6);
        } else if (has_prefix_ci(piece, "playlist:", 9)) {
            ctx->op_playlist = true;
            append_clean_words(ctx, piece + 9);
        } else if (has_prefix_ci(piece, "label:", 6) || has_prefix_ci(piece, "year:", 5) ||
                   has_prefix_ci(piece, "genre:", 6) || has_prefix_ci(piece, "tag:", 4) ||
                   has_prefix_ci(piece, "isrc:", 5) || has_prefix_ci(piece, "upc:", 4)) {
            ctx->op_catalog = true;
        } else {
            append_clean_words(ctx, piece);
        }
    }

    copy_utf8(ctx->storage, sizeof(ctx->storage), ctx->clean);
    ctx->count = split_words(ctx->storage, ctx->tokens, SEARCH_TOKEN_LIMIT);

    if (ctx->count > 1) {
        for (unsigned i = 0; i < ctx->count; ++i) {
            if (!strcmp(ctx->tokens[i], "playlist") || !strcmp(ctx->tokens[i], "playlists")) {
                ctx->hint_playlist = true;
            } else if (!strcmp(ctx->tokens[i], "album") || !strcmp(ctx->tokens[i], "ep")) {
                ctx->hint_album = true;
            } else if (!strcmp(ctx->tokens[i], "song") || !strcmp(ctx->tokens[i], "track")) {
                ctx->hint_track = true;
            }
        }
    }
}
