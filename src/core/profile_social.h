#ifndef NATIVE_PROFILE_SOCIAL_H
#define NATIVE_PROFILE_SOCIAL_H

#include "artwork.h"
#include "browse.h"
#include "collection.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// spclient returns at most this many profiles for one followers/following request.
#define PROFILE_PEOPLE_LIMIT 1000
#define PROFILE_PEOPLE_WINDOW 64
#define PROFILE_CACHE_SLOTS 4
#define PROFILE_CACHE_TTL_MS (5u * 60u * 1000u)
#define PROFILE_RETRY_MS (2u * 1000u)
#define PROFILE_RETRY_LIMIT_MS (10u * 1000u)
#define PROFILE_RETRY_MAX_MS (5u * 60u * 1000u)

typedef enum { PROFILE_PEOPLE_FOLLOWERS, PROFILE_PEOPLE_FOLLOWING } ProfilePeopleKind;
typedef enum { PROFILE_PERSON_PROFILE, PROFILE_PERSON_ARTIST, PROFILE_PERSON_PLAYLIST } ProfilePersonKind;
typedef enum {
    PROFILE_PEOPLE_FILTER_ALL,
    PROFILE_PEOPLE_FILTER_ARTISTS,
    PROFILE_PEOPLE_FILTER_FRIENDS
} ProfilePeopleFilter;

typedef struct {
    bool followers_known;
    bool following_known;
    uint64_t followers;
    uint64_t following;
    char id[128];
    char name[256];
    char image[ARTWORK_IMAGE_URL_CAPACITY];
} ProfileCounts;

typedef struct {
    ProfilePersonKind kind;
    char user[64];
    char name[128];
    char image[ARTWORK_IMAGE_URL_CAPACITY];
} ProfilePerson;

typedef struct {
    bool used;
    ProfilePeopleKind kind;
    char user[64];
    uint64_t fetched_ms;
    uint64_t last_used;
    unsigned count;
    ProfilePeopleFilter filter;
    ProfilePerson *people;
} ProfilePeopleCacheEntry;

typedef struct {
    bool used;
    char user[64];
    char id[128];
    char name[256];
    char artwork[ARTWORK_IMAGE_URL_CAPACITY];
    uint64_t fetched_ms;
    uint64_t last_used;
    bool followers_known;
    bool following_known;
    uint64_t followers;
    uint64_t following;
} ProfileSocialCacheEntry;

typedef struct {
    bool loaded;
    bool loading;
    bool followers_known;
    bool following_known;
    unsigned revision;
    uint64_t followers;
    uint64_t following;
    uint64_t fetched_ms;
    uint64_t retry_ms;
    char user[64];
    char error[160];
} ProfileSocialState;

typedef struct {
    ProfilePeopleKind kind;
    ProfilePeopleFilter filter;
    bool loading;
    bool loaded;
    bool has_artists;
    bool has_friends;
    unsigned revision;
    unsigned total;
    unsigned filtered_total;
    unsigned first;
    unsigned rows_count;
    uint64_t fetched_ms;
    uint64_t retry_ms;
    char user[64];
    char error[160];
    ProfilePerson rows[PROFILE_PEOPLE_WINDOW];
} ProfilePeopleView;

static inline const ProfilePerson *profile_person_row(const ProfilePeopleView *view, unsigned index) {
    if (!view || index < view->first || index - view->first >= view->rows_count) {
        return NULL;
    }

    return &view->rows[index - view->first];
}

// NOTE: Both requests need a signed-in spclient bridge. When it is not connected the profile
// hides the follower/following feature and these functions refuse to start a request.
bool app_profile_social_request(const char *user);
bool app_profile_social_backed_off(const char *user);
void app_profile_social_failure(const char *user, const char *error);
bool app_profile_social_profile(const char *user, ProfileInfo *profile);
bool app_profile_social_profile_locked(const char *user, ProfileInfo *profile);
bool app_profile_person_profile_locked(const char *user, ProfileInfo *profile);
void app_profile_social_seed(const char *user, const ProfileInfo *profile, const ProfileCounts *counts);
bool app_profile_people_open(ProfilePeopleKind kind, const char *user);
bool app_profile_people_set_filter(ProfilePeopleFilter filter);
unsigned app_profile_people_rows(ProfilePerson *out, unsigned first, unsigned limit);
unsigned app_profile_people_visible_rows_locked(ProfilePerson *out, unsigned first, unsigned limit);
bool app_profile_previews_request(const char *user);
unsigned app_profile_previews_people(ProfilePeopleKind kind, const char *user, ProfilePerson *out,
                                     unsigned limit);
bool app_profile_preview_loading(ProfilePeopleKind kind, const char *user);
bool app_profile_previews_backed_off(ProfilePeopleKind kind, const char *user);
void app_profile_social_clear_locked(void);

#endif
