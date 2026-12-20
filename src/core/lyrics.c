#include "lyrics_internal.h"
#include "platform.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool lyrics_track(const Playback *track) {
    return !strncmp(track->uri, "spotify:track:", 14) && track->title[0] && track->artist[0] &&
           track->duration_ms > 0;
}

bool lyrics_match(const Lyrics *lyrics, const Playback *track) {
    return lyrics_track(track) && !strcmp(lyrics->uri, track->uri);
}

int lyrics_active_line(const Lyrics *lyrics, unsigned position_ms) {
    unsigned lo = 0, hi = lyrics->state == LYRICS_SYNCED ? lyrics->count : 0;

    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;

        if (lyrics->lines[mid].time_ms <= position_ms) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }

    return (int)lo - 1;
}

unsigned lyrics_line_end(const Lyrics *lyrics, unsigned index, unsigned duration_ms) {
    if (!lyrics || index >= lyrics->count) {
        return duration_ms;
    }

    const LyricLine *line = &lyrics->lines[index];

    if (line->end_ms > line->time_ms) {
        return line->end_ms;
    }

    if (index + 1 < lyrics->count && lyrics->lines[index + 1].time_ms > line->time_ms) {
        return lyrics->lines[index + 1].time_ms;
    }

    return duration_ms > line->time_ms ? duration_ms : line->time_ms + 4000;
}

float lyrics_word_progress(const LyricWord *word, unsigned position_ms) {
    if (!word) {
        return 0.0f;
    }

    if (position_ms <= word->start_ms) {
        return 0.0f;
    }

    unsigned end_ms = word->end_ms > word->start_ms ? word->end_ms : word->start_ms + 200;

    if (position_ms >= end_ms) {
        return 1.0f;
    }

    return (float)(position_ms - word->start_ms) / (float)(end_ms - word->start_ms);
}

static bool digit(char ch) {
    return ch >= '0' && ch <= '9';
}

static const char *parse_tag(const char *p, const char *end, char open, char close, unsigned *ms) {
    if (p == end || *p++ != open) {
        return NULL;
    }

    unsigned minutes = 0, digits = 0;

    while (p < end && digit(*p) && digits < 4) {
        minutes = minutes * 10 + (unsigned)(*p++ - '0');
        ++digits;
    }

    if (!digits || end - p < 4 || p[0] != ':' || !digit(p[1]) || !digit(p[2]) || p[1] > '5') {
        return NULL;
    }

    unsigned time = minutes * 60000 + (unsigned)((p[1] - '0') * 10 + p[2] - '0') * 1000;
    p += 3;

    if (*p == '.') {
        if (end - p < 2 || !digit(p[1])) {
            return NULL;
        }

        unsigned scale = 100;

        while (++p < end && digit(*p) && scale) {
            time += (unsigned)(*p - '0') * scale;
            scale /= 10;
        }
    }

    if (p == end || *p != close) {
        return NULL;
    }

    *ms = time;
    return p + 1;
}

static const char *timestamp(const char *p, const char *end, unsigned *ms) {
    return parse_tag(p, end, '[', ']', ms);
}

static const char *word_timestamp(const char *p, const char *end, unsigned *ms) {
    return parse_tag(p, end, '<', '>', ms);
}

int lyrics_compare_lines(const void *a, const void *b) {
    const LyricLine *left = a, *right = b;

    if (left->time_ms != right->time_ms) {
        return left->time_ms < right->time_ms ? -1 : 1;
    }

    return (left->text > right->text) - (left->text < right->text);
}

static bool extract_enhanced_words(Lyrics *lyrics, const char *line, const char *end, char *clean,
                                   size_t clean_cap, size_t *clean_len, uint16_t *word_start,
                                   uint16_t *word_count) {
    const char *scan = line;
    bool found_tag = false;

    while (scan < end) {
        unsigned dummy = 0;

        if (*scan == '<' && word_timestamp(scan, end, &dummy)) {
            found_tag = true;
            break;
        }

        ++scan;
    }

    if (!found_tag) {
        return false;
    }

    unsigned first_word = lyrics->word_count;
    unsigned count = 0;
    size_t out = 0;
    const char *p = line;

    while (p < end) {
        unsigned word_ms = 0;
        const char *after = word_timestamp(p, end, &word_ms);

        if (!after) {
            if (out + 1 < clean_cap) {
                clean[out++] = *p;
            }

            ++p;
            continue;
        }

        p = after;
        const char *seg_start = p;

        while (p < end) {
            unsigned next_ms = 0;

            if (*p == '<' && word_timestamp(p, end, &next_ms)) {
                break;
            }

            ++p;
        }

        size_t seg_len = (size_t)(p - seg_start);

        if (seg_len == 0) {
            continue;
        }

        if (out + seg_len >= clean_cap) {
            seg_len = clean_cap - 1 - out;
        }

        if (lyrics->word_count < LYRICS_WORD_LIMIT && seg_len > 0) {
            lyrics->words[lyrics->word_count++] = (LyricWord){
                .start_ms = word_ms,
                .end_ms = 0,
                .offset = (uint16_t)out,
                .length = (uint16_t)seg_len,
            };
            ++count;
        }

        memcpy(clean + out, seg_start, seg_len);
        out += seg_len;
    }

    while (out > 0 && (clean[out - 1] == ' ' || clean[out - 1] == '\t')) {
        --out;
    }

    clean[out] = 0;

    if (count > 0) {
        LyricWord *last = &lyrics->words[first_word + count - 1];

        if ((unsigned)last->offset + last->length > out) {
            last->length = out > last->offset ? (uint16_t)(out - last->offset) : 0;
        }

        for (unsigned i = 0; i < count; ++i) {
            LyricWord *w = &lyrics->words[first_word + i];

            if (i + 1 < count && lyrics->words[first_word + i + 1].start_ms > w->start_ms) {
                w->end_ms = lyrics->words[first_word + i + 1].start_ms;
            } else {
                w->end_ms = w->start_ms + 350;
            }
        }
    }

    *clean_len = out;
    *word_start = (uint16_t)first_word;
    *word_count = (uint16_t)count;
    return true;
}

static bool parse_lines(Lyrics *lyrics, const char *source, bool synced, unsigned duration_ms) {
    unsigned used = 0;
    bool has_text = false;
    long offset = 0;
    lyrics->count = 0;
    lyrics->word_count = 0;
    lyrics->word_synced = false;

    for (const char *p = source; p && *p && lyrics->count < LYRICS_LINE_LIMIT;) {
        const char *line = p;
        const char *end = strchr(p, '\n');
        p = end ? end + 1 : NULL;
        end = end ? end : line + strlen(line);

        if (end - line >= 3 && !memcmp(line, "\xef\xbb\xbf", 3)) {
            line += 3;
        }

        unsigned first = lyrics->count;

        if (synced) {
            if (end - line > 8 && !memcmp(line, "[offset:", 8)) {
                char *tail;
                long value = strtol(line + 8, &tail, 10);

                if (tail > line + 8 && tail < end && *tail == ']' && value >= -600000 && value <= 600000) {
                    offset = value;
                }
            }

            unsigned ms;
            const char *tag;

            while (lyrics->count < LYRICS_LINE_LIMIT && (tag = timestamp(line, end, &ms))) {
                lyrics->lines[lyrics->count++] = (LyricLine){.time_ms = ms, .text = used};
                line = tag;
            }

            if (lyrics->count == first) {
                continue;
            }
        } else {
            lyrics->lines[lyrics->count++] = (LyricLine){.time_ms = 0, .text = used};
        }

        while (line < end && (*line == ' ' || *line == '\t')) {
            ++line;
        }

        while (end > line && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t')) {
            --end;
        }

        char enhanced[1024];
        size_t length = (size_t)(end - line);
        const char *copy_src = line;
        uint16_t w_start = 0;
        uint16_t w_count = 0;

        if (synced && lyrics->count - first == 1 &&
            extract_enhanced_words(lyrics, line, end, enhanced, sizeof(enhanced), &length, &w_start,
                                   &w_count)) {
            copy_src = enhanced;

            if (w_count > 0) {
                lyrics->lines[first].word_start = w_start;
                lyrics->lines[first].word_count = w_count;
                lyrics->word_synced = true;
            }
        }

        if (length >= sizeof(lyrics->text) - used) {
            lyrics->count = first;
            break;
        }

        memcpy(lyrics->text + used, copy_src, length);
        lyrics->text[used + length] = 0;
        used += (unsigned)length + 1;
    }

    unsigned kept = 0;

    for (unsigned i = 0; i < lyrics->count; ++i) {
        LyricLine line = lyrics->lines[i];
        int64_t ms = (int64_t)line.time_ms - offset;

        if (synced && ms > duration_ms) {
            continue;
        }

        line.time_ms = ms < 0 ? 0 : (unsigned)ms;

        if (offset != 0 && line.word_count > 0) {
            for (unsigned w = 0; w < line.word_count; ++w) {
                LyricWord *word = &lyrics->words[line.word_start + w];
                int64_t w_start = (int64_t)word->start_ms - offset;
                int64_t w_end = (int64_t)word->end_ms - offset;
                word->start_ms = w_start < 0 ? 0 : (unsigned)w_start;
                word->end_ms = w_end < 0 ? 0 : (unsigned)w_end;
            }
        }

        has_text |= lyrics->text[line.text] != 0;
        lyrics->lines[kept++] = line;
    }

    lyrics->count = kept;

    if (synced) {
        qsort(lyrics->lines, lyrics->count, sizeof(*lyrics->lines), lyrics_compare_lines);
    }

    return has_text;
}

static LyricsState parse_record(yyjson_val *record, const Playback *track, Lyrics *lyrics) {
    const char *yaml = yyjson_get_str(yyjson_obj_get(record, "lyricsfile"));
    const char *timed = yyjson_get_str(yyjson_obj_get(record, "syncedLyrics"));
    const char *plain = yyjson_get_str(yyjson_obj_get(record, "plainLyrics"));
    bool has_word_sync = yyjson_is_true(yyjson_obj_get(record, "hasWordSync"));

    if (yaml && has_word_sync && lyrics_parse_yaml(lyrics, yaml, track->duration_ms) && lyrics->word_synced) {
        return LYRICS_SYNCED;
    }

    if (yaml && lyrics_parse_yaml(lyrics, yaml, track->duration_ms) && lyrics->word_synced) {
        return LYRICS_SYNCED;
    }

    if (parse_lines(lyrics, timed, true, track->duration_ms)) {
        return LYRICS_SYNCED;
    }

    if (yaml && lyrics_parse_yaml(lyrics, yaml, track->duration_ms)) {
        return LYRICS_SYNCED;
    }

    if (parse_lines(lyrics, plain, false, track->duration_ms)) {
        return LYRICS_PLAIN;
    }

    lyrics->count = 0;
    lyrics->word_count = 0;
    lyrics->word_synced = false;
    return yyjson_is_true(yyjson_obj_get(record, "instrumental")) ? LYRICS_INSTRUMENTAL : LYRICS_MISSING;
}

static bool same_name(const char *a, const char *b) {
    if (!a || !b) {
        return false;
    }

    while (*a && *b) {
        unsigned char x = (unsigned char)*a++, y = (unsigned char)*b++;

        if ((x >= 'A' && x <= 'Z' ? x + 32 : x) != (y >= 'A' && y <= 'Z' ? y + 32 : y)) {
            return false;
        }
    }

    return *a == *b;
}

static bool same_artist(const char *track_artist, const char *record_artist) {
    if (same_name(track_artist, record_artist)) {
        return true;
    }

    if (!track_artist || !record_artist) {
        return false;
    }

    const char *comma = strchr(track_artist, ',');

    if (!comma) {
        return false;
    }

    size_t primary_len = (size_t)(comma - track_artist);

    while (primary_len > 0 && track_artist[primary_len - 1] == ' ') {
        --primary_len;
    }

    if (primary_len == 0) {
        return false;
    }

    size_t rec_len = strlen(record_artist);
    const char *rec_sep = strchr(record_artist, ',');

    if (rec_sep && (size_t)(rec_sep - record_artist) < rec_len) {
        rec_len = (size_t)(rec_sep - record_artist);
    }

    const char *amp = strstr(record_artist, " & ");

    if (amp && (size_t)(amp - record_artist) < rec_len) {
        rec_len = (size_t)(amp - record_artist);
    }

    while (rec_len > 0 && record_artist[rec_len - 1] == ' ') {
        --rec_len;
    }

    if (primary_len != rec_len) {
        return false;
    }

    for (size_t i = 0; i < primary_len; ++i) {
        unsigned char x = (unsigned char)track_artist[i];
        unsigned char y = (unsigned char)record_artist[i];

        if ((x >= 'A' && x <= 'Z' ? x + 32 : x) != (y >= 'A' && y <= 'Z' ? y + 32 : y)) {
            return false;
        }
    }

    return true;
}

bool lyrics_parse(const char *json, size_t size, const Playback *track, bool search, Lyrics *lyrics) {
    yyjson_doc *doc = yyjson_read(json, size, 0);
    yyjson_val *root = yyjson_doc_get_root(doc);
    bool ok = search ? yyjson_is_arr(root) : yyjson_is_obj(root);

    if (ok && !search) {
        lyrics->state = parse_record(root, track, lyrics);
    }

    if (ok && search) {
        Lyrics *candidate = malloc(sizeof(*candidate));

        if (!candidate) {
            yyjson_doc_free(doc);
            return false;
        }

        size_t i, count;
        yyjson_val *record;
        double best_score = 0;
        bool had_synced = lyrics->state == LYRICS_SYNCED;
        bool had_word_sync = had_synced && lyrics->word_synced;
        bool had_plain = lyrics->state == LYRICS_PLAIN;

        yyjson_arr_foreach(root, i, count, record) {
            if (!same_name(track->title, yyjson_get_str(yyjson_obj_get(record, "trackName"))) ||
                !same_artist(track->artist, yyjson_get_str(yyjson_obj_get(record, "artistName")))) {
                continue;
            }

            double duration = yyjson_get_num(yyjson_obj_get(record, "duration"));
            double delta = duration - track->duration_ms / 1000.0;

            if (duration <= 0 || delta < -2 || delta > 2) {
                continue;
            }

            memset(candidate, 0, sizeof(*candidate));
            candidate->state = parse_record(record, track, candidate);

            if (candidate->state != LYRICS_SYNCED && candidate->state != LYRICS_PLAIN) {
                continue;
            }

            if (had_word_sync && !candidate->word_synced) {
                continue;
            }

            if (had_synced && !had_word_sync && !candidate->word_synced) {
                continue;
            }

            if (had_plain && candidate->state == LYRICS_PLAIN && best_score == 0) {
                continue;
            }

            bool album = same_name(track->album, yyjson_get_str(yyjson_obj_get(record, "albumName")));
            double tier = candidate->word_synced ? 32 : candidate->state == LYRICS_SYNCED ? 16 : 8;
            double score = tier + (album ? 4 : 0) + 3 - (delta < 0 ? -delta : delta);

            if (score > best_score) {
                best_score = score;
                *lyrics = *candidate;
            }
        }

        free(candidate);
    }

    copy_utf8(lyrics->uri, sizeof(lyrics->uri), track->uri);
    yyjson_doc_free(doc);
    return ok;
}

static int request(const char *url, HttpResponse *response, uint64_t *next_request_ms) {
    uint64_t now = platform_milliseconds();

    if (*next_request_ms > now) {
        platform_sleep((unsigned)(*next_request_ms - now));
    }

    bool ok = platform_http("GET", url, NULL, NULL, false, response);
    now = platform_milliseconds();
    *next_request_ms = now + 250;

    if (ok && response->status == 429) {
        unsigned char jitter = 0;
        platform_random(&jitter, sizeof(jitter));
        *next_request_ms = now + (response->retry_after ? response->retry_after : 60) * 1000ULL + jitter * 4;
    }

    return ok ? response->status : 0;
}

void lyrics_fetch(const Playback *track, Lyrics *lyrics, uint64_t *next_request_ms) {
    char title[sizeof(track->title) * 3], artist[sizeof(track->artist) * 3], album[sizeof(track->album) * 3];
    char url[sizeof(title) + sizeof(artist) + sizeof(album) + 128];
    memset(lyrics, 0, sizeof(*lyrics));
    lyrics->state = LYRICS_ERROR;
    copy_utf8(lyrics->uri, sizeof(lyrics->uri), track->uri);

    if (!url_encode(track->title, title, sizeof(title)) ||
        !url_encode(track->artist, artist, sizeof(artist)) ||
        !url_encode(track->album, album, sizeof(album))) {
        return;
    }

    int size =
        snprintf(url, sizeof(url), "https://lrclib.net/api/get?track_name=%s&artist_name=%s&album_name=%s",
                 title, artist, album);
    unsigned duration = (unsigned)(((uint64_t)track->duration_ms + 500) / 1000);

    if (duration && duration <= 3600) {
        snprintf(url + size, sizeof(url) - (size_t)size, "&duration=%u", duration);
    }

    HttpResponse response = {0};
    int status = request(url, &response, next_request_ms);

    if (status == 200) {
        lyrics_parse(response.body, response.size, track, false, lyrics);
    }

    if (status == 404) {
        lyrics->state = LYRICS_MISSING;
    }

    free(response.body);

    bool upgrade_search = lyrics->state == LYRICS_MISSING || lyrics->state == LYRICS_PLAIN ||
                          (lyrics->state == LYRICS_SYNCED && !lyrics->word_synced);

    if (!upgrade_search) {
        return;
    }

    char primary_artist[sizeof(track->artist)];
    const char *comma = strchr(track->artist, ',');

    if (comma && comma > track->artist) {
        size_t len = (size_t)(comma - track->artist);

        if (len >= sizeof(primary_artist)) {
            len = sizeof(primary_artist) - 1;
        }

        memcpy(primary_artist, track->artist, len);
        primary_artist[len] = 0;

        if (url_encode(primary_artist, artist, sizeof(artist))) {
            snprintf(url, sizeof(url), "https://lrclib.net/api/search?track_name=%s&artist_name=%s", title,
                     artist);
        } else {
            snprintf(url, sizeof(url), "https://lrclib.net/api/search?track_name=%s&artist_name=%s", title,
                     artist);
        }
    } else {
        snprintf(url, sizeof(url), "https://lrclib.net/api/search?track_name=%s&artist_name=%s", title,
                 artist);
    }
    response = (HttpResponse){0};
    status = request(url, &response, next_request_ms);

    if ((status != 200 || !lyrics_parse(response.body, response.size, track, true, lyrics)) &&
        lyrics->state == LYRICS_MISSING) {
        lyrics->state = LYRICS_ERROR;
    }

    free(response.body);
}
