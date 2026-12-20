#ifndef NATIVE_CREDITS_H
#define NATIVE_CREDITS_H

#include "browse.h"
#include "core.h"

#include <stdbool.h>
#include <stddef.h>

#define CREDITS_ROLE_LIMIT 8
#define CREDITS_ARTIST_LIMIT 16
#define CREDITS_SOURCE_LIMIT 6

typedef enum {
    CREDITS_IDLE,
    CREDITS_LOADING,
    CREDITS_NEEDS_LOGIN,
    CREDITS_READY,
    CREDITS_ERROR
} CreditsState;

typedef struct {
    char name[128];
    char artist_id[23];
    char subroles[128];
} CreditArtist;

typedef struct {
    char title[64];
    unsigned artist_count;
    CreditArtist artists[CREDITS_ARTIST_LIMIT];
} CreditRole;

typedef struct {
    CreditsState state;
    unsigned revision;
    bool available;
    bool signing_in;
    char track_id[23];
    char track_title[256];
    char track_artist[256];
    char track_artwork[ARTWORK_URL_CAPACITY];
    unsigned role_count;
    CreditRole roles[CREDITS_ROLE_LIMIT];
    unsigned source_count;
    char sources[CREDITS_SOURCE_LIMIT][128];
    char error[160];
} TrackCredits;

bool credits_available(void);
bool credits_fetch(const char *track_id, TrackCredits *out, bool *needs_login);
bool credits_parse(const char *json, size_t size, TrackCredits *out);
void credits_format_role_title(const char *raw, char *out, size_t capacity);
bool credits_artist_item(const CreditArtist *artist, CatalogItem *out);

#endif
