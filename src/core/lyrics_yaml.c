#include "lyrics_internal.h"

#include <stdlib.h>
#include <string.h>

static const char *skip_spaces(const char *p, const char *end) {
    while (p < end && (*p == ' ' || *p == '\t')) {
        ++p;
    }

    return p;
}

static size_t trim_end(const char *start, const char *end) {
    while (end > start && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t')) {
        --end;
    }

    return (size_t)(end - start);
}

static int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }

    if (ch >= 'a' && ch <= 'f') {
        return 10 + (ch - 'a');
    }

    if (ch >= 'A' && ch <= 'F') {
        return 10 + (ch - 'A');
    }

    return -1;
}

static size_t encode_utf8(uint32_t code, char *out, size_t cap) {
    if (code < 0x80 && cap >= 1) {
        out[0] = (char)code;
        return 1;
    }

    if (code < 0x800 && cap >= 2) {
        out[0] = (char)(0xc0 | (code >> 6));
        out[1] = (char)(0x80 | (code & 0x3f));
        return 2;
    }

    if (code < 0x10000 && cap >= 3) {
        out[0] = (char)(0xe0 | (code >> 12));
        out[1] = (char)(0x80 | ((code >> 6) & 0x3f));
        out[2] = (char)(0x80 | (code & 0x3f));
        return 3;
    }

    if (code <= 0x10ffff && cap >= 4) {
        out[0] = (char)(0xf0 | (code >> 18));
        out[1] = (char)(0x80 | ((code >> 12) & 0x3f));
        out[2] = (char)(0x80 | ((code >> 6) & 0x3f));
        out[3] = (char)(0x80 | (code & 0x3f));
        return 4;
    }

    return 0;
}

static size_t parse_yaml_string(const char *p, const char *end, char *out, size_t cap) {
    if (!cap) {
        return 0;
    }

    p = skip_spaces(p, end);
    size_t raw_len = trim_end(p, end);
    end = p + raw_len;

    if (p >= end) {
        out[0] = 0;
        return 0;
    }

    size_t used = 0;

    if (*p == '"') {
        ++p;

        while (p < end && *p != '"' && used + 1 < cap) {
            if (*p == '\\' && p + 1 < end) {
                ++p;
                char esc = *p++;

                if (esc == 'n') {
                    out[used++] = ' ';
                } else if (esc == 't') {
                    out[used++] = '\t';
                } else if (esc == 'r') {
                    continue;
                } else if (esc == 'u' && end - p >= 4) {
                    int h0 = hex_value(p[0]);
                    int h1 = hex_value(p[1]);
                    int h2 = hex_value(p[2]);
                    int h3 = hex_value(p[3]);

                    if (h0 >= 0 && h1 >= 0 && h2 >= 0 && h3 >= 0) {
                        uint32_t code = (uint32_t)((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
                        used += encode_utf8(code, out + used, cap - 1 - used);
                        p += 4;
                    }
                } else {
                    out[used++] = esc;
                }
            } else {
                out[used++] = *p++;
            }
        }

        out[used] = 0;
        return used;
    }

    if (*p == '\'') {
        ++p;

        while (p < end && used + 1 < cap) {
            if (*p == '\'') {
                if (p + 1 < end && p[1] == '\'') {
                    out[used++] = '\'';
                    p += 2;
                    continue;
                }

                break;
            }

            out[used++] = *p++;
        }

        out[used] = 0;
        return used;
    }

    if (raw_len == 4 && !memcmp(p, "null", 4)) {
        out[0] = 0;
        return 0;
    }

    if (raw_len >= cap) {
        raw_len = cap - 1;
    }

    memcpy(out, p, raw_len);
    out[raw_len] = 0;
    return raw_len;
}

static bool parse_yaml_uint(const char *p, const char *end, unsigned *out) {
    p = skip_spaces(p, end);

    if (p >= end || *p < '0' || *p > '9') {
        return false;
    }

    uint64_t value = 0;

    while (p < end && *p >= '0' && *p <= '9') {
        value = value * 10 + (uint64_t)(*p++ - '0');

        if (value > 0xffffffffULL) {
            value = 0xffffffffULL;
        }
    }

    *out = (unsigned)value;
    return true;
}

static bool parse_yaml_bool(const char *p, const char *end, bool *out) {
    p = skip_spaces(p, end);
    size_t len = trim_end(p, end);

    if (len == 4 && !memcmp(p, "true", 4)) {
        *out = true;
        return true;
    }

    if (len == 5 && !memcmp(p, "false", 5)) {
        *out = false;
        return true;
    }

    return false;
}

static bool match_key(const char *p, const char *end, const char *key, const char **value) {
    size_t key_len = strlen(key);

    if ((size_t)(end - p) <= key_len || memcmp(p, key, key_len) != 0 || p[key_len] != ':') {
        return false;
    }

    *value = p + key_len + 1;
    return true;
}

typedef struct {
    char text[512];
    unsigned start_ms;
    unsigned end_ms;
    bool has_start;
    bool has_end;
    bool background;
    char voice[32];
    unsigned word_start;
    unsigned word_count;
} YamlLine;

typedef struct {
    char text[128];
    unsigned start_ms;
    unsigned end_ms;
    bool has_start;
    bool has_end;
} YamlWord;

static void flush_word(YamlLine *line, YamlWord *word, bool *in_word, YamlWord *word_buf,
                       unsigned *word_total, unsigned max_words) {
    if (!*in_word) {
        return;
    }

    *in_word = false;

    if (!word->has_start || !word->text[0] || *word_total >= max_words) {
        return;
    }

    if (line->word_count == 0) {
        line->word_start = *word_total;
    }

    word_buf[(*word_total)++] = *word;
    ++line->word_count;
}

static void flush_line(Lyrics *lyrics, YamlLine *line, bool *in_line, const YamlWord *word_buf,
                       unsigned *text_used, unsigned duration_ms, char primary_voice[32]) {
    if (!*in_line) {
        return;
    }

    *in_line = false;

    if (!line->has_start || lyrics->count >= LYRICS_LINE_LIMIT) {
        return;
    }

    if (duration_ms > 0 && line->start_ms > duration_ms) {
        return;
    }

    char assembled[1024];
    size_t assembled_len = 0;
    unsigned out_word_start = lyrics->word_count;
    unsigned out_word_count = 0;

    if (line->word_count > 0) {
        for (unsigned i = 0; i < line->word_count && lyrics->word_count < LYRICS_WORD_LIMIT; ++i) {
            const YamlWord *w = &word_buf[line->word_start + i];
            size_t len = strlen(w->text);

            if (assembled_len + len >= sizeof(assembled)) {
                break;
            }

            LyricWord *dst = &lyrics->words[lyrics->word_count++];
            dst->start_ms = w->start_ms;
            dst->end_ms = w->has_end ? w->end_ms : 0;
            dst->offset = (uint16_t)assembled_len;
            dst->length = (uint16_t)len;
            memcpy(assembled + assembled_len, w->text, len);
            assembled_len += len;
            ++out_word_count;
        }

        assembled[assembled_len] = 0;

        while (assembled_len > 0 &&
               (assembled[assembled_len - 1] == ' ' || assembled[assembled_len - 1] == '\t')) {
            --assembled_len;
            assembled[assembled_len] = 0;
        }

        if (out_word_count > 0) {
            LyricWord *last = &lyrics->words[out_word_start + out_word_count - 1];

            if ((unsigned)last->offset + last->length > assembled_len) {
                last->length = assembled_len > last->offset ? (uint16_t)(assembled_len - last->offset) : 0;
            }
        }

        for (unsigned i = 0; i < out_word_count; ++i) {
            LyricWord *w = &lyrics->words[out_word_start + i];

            if (w->end_ms > w->start_ms) {
                continue;
            }

            if (i + 1 < out_word_count && lyrics->words[out_word_start + i + 1].start_ms > w->start_ms) {
                w->end_ms = lyrics->words[out_word_start + i + 1].start_ms;
            } else if (line->has_end && line->end_ms > w->start_ms) {
                w->end_ms = line->end_ms;
            } else {
                w->end_ms = w->start_ms + 350;
            }
        }
    } else {
        assembled_len = trim_end(line->text, line->text + strlen(line->text));

        if (assembled_len >= sizeof(assembled)) {
            assembled_len = sizeof(assembled) - 1;
        }

        memcpy(assembled, line->text, assembled_len);
        assembled[assembled_len] = 0;
    }

    if (*text_used + assembled_len + 1 > sizeof(lyrics->text)) {
        lyrics->word_count = out_word_start;
        return;
    }

    unsigned line_end = line->has_end ? line->end_ms : 0;

    if (out_word_count > 0) {
        unsigned last_end = lyrics->words[out_word_start + out_word_count - 1].end_ms;

        if (last_end > line_end) {
            line_end = last_end;
        }

        lyrics->word_synced = true;
    }

    uint8_t flags = 0;

    if (line->background) {
        flags |= LYRIC_LINE_BACKGROUND;
    }

    if (line->voice[0]) {
        if (!primary_voice[0]) {
            copy_utf8(primary_voice, 32, line->voice);
        } else if (strcmp(primary_voice, line->voice) != 0) {
            flags |= LYRIC_LINE_OPPOSITE;
        }
    }

    memcpy(lyrics->text + *text_used, assembled, assembled_len);
    lyrics->text[*text_used + assembled_len] = 0;

    lyrics->lines[lyrics->count++] = (LyricLine){
        .time_ms = line->start_ms,
        .end_ms = line_end,
        .text = *text_used,
        .word_start = (uint16_t)out_word_start,
        .word_count = (uint16_t)out_word_count,
        .flags = flags,
    };
    *text_used += (unsigned)assembled_len + 1;
}

bool lyrics_parse_yaml(Lyrics *lyrics, const char *source, unsigned duration_ms) {
    if (!source || !*source) {
        return false;
    }

    YamlWord *word_buf = calloc(LYRICS_WORD_LIMIT, sizeof(*word_buf));

    if (!word_buf) {
        return false;
    }

    lyrics->count = 0;
    lyrics->word_count = 0;
    lyrics->word_synced = false;

    unsigned text_used = 0;
    unsigned word_total = 0;
    bool in_lines = false;
    int line_indent = -1;
    bool in_words = false;
    int word_indent = -1;
    bool in_line = false;
    bool in_word = false;
    YamlLine current_line = {0};
    YamlWord current_word = {0};
    char primary_voice[32] = {0};

    const char *p = source;

    if (p[0] == '\xef' && p[1] == '\xbb' && p[2] == '\xbf') {
        p += 3;
    }

    while (*p) {
        const char *line = p;
        const char *nl = strchr(p, '\n');
        const char *end = nl ? nl : line + strlen(line);
        p = nl ? nl + 1 : end;

        while (end > line && end[-1] == '\r') {
            --end;
        }

        const char *trimmed = skip_spaces(line, end);

        if (trimmed >= end || *trimmed == '#') {
            continue;
        }

        int indent = (int)(trimmed - line);

        if (!in_lines) {
            const char *val = NULL;

            if (indent == 0 && match_key(trimmed, end, "lines", &val)) {
                in_lines = true;
            }

            continue;
        }

        if (indent == 0 && *trimmed != '-') {
            break;
        }

        if (in_words && indent <= line_indent && *trimmed == '-') {
            flush_word(&current_line, &current_word, &in_word, word_buf, &word_total, LYRICS_WORD_LIMIT);
            in_words = false;
            word_indent = -1;
        }

        if (in_words && word_indent >= 0 && indent < word_indent && *trimmed != '-') {
            flush_word(&current_line, &current_word, &in_word, word_buf, &word_total, LYRICS_WORD_LIMIT);
            in_words = false;
            word_indent = -1;
        }

        if (!in_words && *trimmed == '-' && (line_indent < 0 || indent <= line_indent)) {
            flush_word(&current_line, &current_word, &in_word, word_buf, &word_total, LYRICS_WORD_LIMIT);
            flush_line(lyrics, &current_line, &in_line, word_buf, &text_used, duration_ms, primary_voice);
            line_indent = indent;
            in_line = true;
            current_line = (YamlLine){0};
            trimmed = skip_spaces(trimmed + 1, end);

            if (trimmed >= end) {
                continue;
            }
        } else if (in_words && *trimmed == '-') {
            flush_word(&current_line, &current_word, &in_word, word_buf, &word_total, LYRICS_WORD_LIMIT);
            word_indent = indent;
            in_word = true;
            current_word = (YamlWord){0};
            trimmed = skip_spaces(trimmed + 1, end);

            if (trimmed >= end) {
                continue;
            }
        }

        const char *val = NULL;

        if (in_words && in_word) {
            if (match_key(trimmed, end, "text", &val)) {
                parse_yaml_string(val, end, current_word.text, sizeof(current_word.text));
            } else if (match_key(trimmed, end, "start_ms", &val)) {
                current_word.has_start = parse_yaml_uint(val, end, &current_word.start_ms);
            } else if (match_key(trimmed, end, "end_ms", &val)) {
                current_word.has_end = parse_yaml_uint(val, end, &current_word.end_ms);
            }

            continue;
        }

        if (!in_line) {
            continue;
        }

        if (match_key(trimmed, end, "words", &val)) {
            in_words = true;
            word_indent = -1;
        } else if (match_key(trimmed, end, "text", &val)) {
            parse_yaml_string(val, end, current_line.text, sizeof(current_line.text));
        } else if (match_key(trimmed, end, "start_ms", &val)) {
            current_line.has_start = parse_yaml_uint(val, end, &current_line.start_ms);
        } else if (match_key(trimmed, end, "end_ms", &val)) {
            current_line.has_end = parse_yaml_uint(val, end, &current_line.end_ms);
        } else if (match_key(trimmed, end, "background", &val)) {
            parse_yaml_bool(val, end, &current_line.background);
        } else if (match_key(trimmed, end, "voice", &val)) {
            parse_yaml_string(val, end, current_line.voice, sizeof(current_line.voice));
        }
    }

    flush_word(&current_line, &current_word, &in_word, word_buf, &word_total, LYRICS_WORD_LIMIT);
    flush_line(lyrics, &current_line, &in_line, word_buf, &text_used, duration_ms, primary_voice);
    free(word_buf);

    if (lyrics->count == 0) {
        return false;
    }

    qsort(lyrics->lines, lyrics->count, sizeof(*lyrics->lines), lyrics_compare_lines);

    bool has_text = false;

    for (unsigned i = 0; i < lyrics->count; ++i) {
        if (lyrics->text[lyrics->lines[i].text] != 0) {
            has_text = true;
            break;
        }
    }

    return has_text;
}
