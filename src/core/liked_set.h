#ifndef NATIVE_LIKED_SET_H
#define NATIVE_LIKED_SET_H

#include <stdbool.h>
#include <stdint.h>

// The account's Liked Songs as a set of track IDs, each with the ISRC of its recording when Spotify
// reported one. The ISRC lets another release of the same recording (single, album, deluxe, regional
// copy) show as liked. Entries are sorted by ID, and the ISRCs are kept in a second sorted index.

#define LIKED_SET_LIMIT 100000u
#define LIKED_ISRC_CAPACITY 13
#define LIKED_SET_VERSION 1u

typedef struct {
    char id[23];
    char isrc[LIKED_ISRC_CAPACITY];
} LikedEntry;

typedef struct {
    LikedEntry *entries;
    char (*isrcs)[LIKED_ISRC_CAPACITY];
    unsigned count;
    unsigned capacity;
    unsigned isrc_count;
    unsigned isrc_capacity;
    char account[64];
    // The Liked Songs total Spotify reported at the last sync.
    unsigned total;
    // Unix seconds of the last complete scan; zero when the set was never complete.
    int64_t full_at;
} LikedSet;

bool liked_isrc_valid(const char *isrc);

bool liked_set_has_id(const LikedSet *set, const char *id);
bool liked_set_has_isrc(const LikedSet *set, const char *isrc);

// Copies the IDs of every entry with this ISRC into ids, and returns how many there were.
unsigned liked_set_ids_for_isrc(const LikedSet *set, const char *isrc, char ids[][23], unsigned limit);

// Adds one song in sorted position. An ID already present only gains the ISRC if it had none.
bool liked_set_insert(LikedSet *set, const char *id, const char *isrc);
void liked_set_remove(LikedSet *set, const char *id);

// Builds a set quickly: append in any order, then call liked_set_finish once to sort it and drop
// duplicate IDs. Lookups are only valid after liked_set_finish.
bool liked_set_append(LikedSet *set, const char *id, const char *isrc);
void liked_set_finish(LikedSet *set);

// Moves every entry and field from source into target, leaving source empty.
void liked_set_move(LikedSet *target, LikedSet *source);
void liked_set_free(LikedSet *set);

// The JSON text of the set, to free with free(); NULL when it could not be written.
char *liked_set_write(const LikedSet *set);
// Replaces the set with the saved one. Returns false, leaving the set empty, for an unreadable file.
bool liked_set_read(LikedSet *set, const char *text);

#endif
