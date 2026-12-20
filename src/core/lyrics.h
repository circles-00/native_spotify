#ifndef NATIVE_LYRICS_H
#define NATIVE_LYRICS_H

#include "core.h"

#define LYRICS_LINE_LIMIT 512
#define LYRICS_WORD_LIMIT 4096
#define LYRICS_TEXT_LIMIT 16384

enum { LYRIC_LINE_BACKGROUND = 1, LYRIC_LINE_OPPOSITE = 2 };

typedef enum {
    LYRICS_IDLE,
    LYRICS_LOADING,
    LYRICS_SYNCED,
    LYRICS_PLAIN,
    LYRICS_INSTRUMENTAL,
    LYRICS_MISSING,
    LYRICS_ERROR
} LyricsState;

typedef struct {
    unsigned start_ms;
    unsigned end_ms;
    uint16_t offset;
    uint16_t length;
} LyricWord;

typedef struct {
    unsigned time_ms;
    unsigned end_ms;
    unsigned text;
    uint16_t word_start;
    uint16_t word_count;
    uint8_t flags;
} LyricLine;

typedef struct {
    LyricsState state;
    bool word_synced;
    unsigned count;
    unsigned word_count;
    char uri[128];
    LyricLine lines[LYRICS_LINE_LIMIT];
    LyricWord words[LYRICS_WORD_LIMIT];
    char text[LYRICS_TEXT_LIMIT];
} Lyrics;

bool lyrics_track(const Playback *track);
bool lyrics_match(const Lyrics *lyrics, const Playback *track);
int lyrics_active_line(const Lyrics *lyrics, unsigned position_ms);
unsigned lyrics_line_end(const Lyrics *lyrics, unsigned index, unsigned duration_ms);
float lyrics_word_progress(const LyricWord *word, unsigned position_ms);
bool lyrics_parse(const char *json, size_t size, const Playback *track, bool search, Lyrics *lyrics);
void lyrics_fetch(const Playback *track, Lyrics *lyrics, uint64_t *next_request_ms);

#endif
