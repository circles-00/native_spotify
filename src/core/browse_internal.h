#ifndef NATIVE_BROWSE_INTERNAL_H
#define NATIVE_BROWSE_INTERNAL_H

#include "browse.h"

#define SEARCH_TOKEN_LIMIT 12
#define SEARCH_WORD_LIMIT 32

typedef struct {
    char clean[SEARCH_CAPACITY];
    const char *tokens[SEARCH_TOKEN_LIMIT];
    char storage[SEARCH_CAPACITY];
    unsigned count;
    bool op_artist;
    bool op_album;
    bool op_track;
    bool op_playlist;
    bool op_catalog;
    bool hint_playlist;
    bool hint_album;
    bool hint_track;
} SearchContext;

unsigned browse_maximum_offset(BrowseKind kind);

void browse_normalize_text(const char *src, char *out, size_t capacity);
void browse_normalize_core_title(const char *title, char *out, size_t capacity);
unsigned browse_split_words(char *text, const char **words, unsigned limit);
void browse_parse_query_context(const char *query, SearchContext *ctx);

#endif
