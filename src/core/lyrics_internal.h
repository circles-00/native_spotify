#ifndef NATIVE_LYRICS_INTERNAL_H
#define NATIVE_LYRICS_INTERNAL_H

#include "lyrics.h"

bool lyrics_parse_yaml(Lyrics *lyrics, const char *source, unsigned duration_ms);
int lyrics_compare_lines(const void *a, const void *b);

#endif
