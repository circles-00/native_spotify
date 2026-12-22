#include "app_workers_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROFILE_PREVIEW_JOB (1u << 31)

static unsigned preview_seq;
static bool preview_pending;
static unsigned preview_pending_session;
static unsigned preview_pending_seq;
static char preview_pending_user[64];

static bool profile_bridge_connected(void) {
    return friends_available() && app_state.view.friends.connected;
}

static bool cache_fresh(uint64_t fetched_ms, uint64_t now) {
    return fetched_ms && now >= fetched_ms && now - fetched_ms < PROFILE_CACHE_TTL_MS;
}

static bool filter_valid(ProfilePeopleFilter filter) {
    return filter == PROFILE_PEOPLE_FILTER_ALL || filter == PROFILE_PEOPLE_FILTER_ARTISTS ||
           filter == PROFILE_PEOPLE_FILTER_FRIENDS;
}

static bool person_matches_filter(ProfilePersonKind kind, ProfilePeopleFilter filter) {
    if (filter == PROFILE_PEOPLE_FILTER_ARTISTS) {
        return kind == PROFILE_PERSON_ARTIST;
    }

    if (filter == PROFILE_PEOPLE_FILTER_FRIENDS) {
        return kind == PROFILE_PERSON_PROFILE;
    }

    return true;
}

static unsigned count_people_filtered(const ProfilePerson *people, unsigned count,
                                      ProfilePeopleFilter filter) {
    unsigned matched = 0;

    for (unsigned i = 0; people && i < count; ++i) {
        if (person_matches_filter(people[i].kind, filter)) {
            ++matched;
        }
    }

    return matched;
}

static bool people_has_kind(const ProfilePerson *people, unsigned count, ProfilePersonKind kind) {
    for (unsigned i = 0; people && i < count; ++i) {
        if (people[i].kind == kind) {
            return true;
        }
    }

    return false;
}

static const char *friendly_error(const char *error) {
    if (strstr(error, "429")) {
        return "Spotify is rate limiting profile requests. Try again shortly.";
    }

    return error;
}

static uint64_t retry_delay(const char *error) {
    const char *after = error ? strstr(error, "retry after ") : NULL;

    if (after) {
        unsigned long seconds = strtoul(after + sizeof("retry after ") - 1, NULL, 10);
        uint64_t delay = seconds ? (uint64_t)seconds * 1000 : 0;

        if (delay > PROFILE_RETRY_MAX_MS) {
            delay = PROFILE_RETRY_MAX_MS;
        }

        if (delay > PROFILE_RETRY_LIMIT_MS) {
            return delay;
        }
    }

    return strstr(error, "429") ? PROFILE_RETRY_LIMIT_MS : PROFILE_RETRY_MS;
}

typedef struct {
    char user[64];
    uint64_t retry_ms;
} ProfileSocialBackoff;

static ProfileSocialBackoff social_backoffs[PROFILE_CACHE_SLOTS];

static ProfileSocialBackoff *find_social_backoff_locked(const char *user) {
    for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
        if (social_backoffs[i].retry_ms && !strcmp(social_backoffs[i].user, user)) {
            return &social_backoffs[i];
        }
    }

    return NULL;
}

static bool social_backoff_active_locked(const char *user, uint64_t now) {
    ProfileSocialBackoff *entry = find_social_backoff_locked(user);

    if (!entry) {
        return false;
    }

    if (now < entry->retry_ms) {
        return true;
    }

    *entry = (ProfileSocialBackoff){0};
    return false;
}

static void remember_social_backoff_locked(const char *user, uint64_t retry_ms) {
    if (!user || !user[0] || !retry_ms) {
        return;
    }

    ProfileSocialBackoff *entry = find_social_backoff_locked(user);

    if (!entry) {
        entry = &social_backoffs[0];

        for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
            if (!social_backoffs[i].retry_ms) {
                entry = &social_backoffs[i];
                break;
            }

            if (social_backoffs[i].retry_ms < entry->retry_ms) {
                entry = &social_backoffs[i];
            }
        }
    }

    *entry = (ProfileSocialBackoff){.retry_ms = retry_ms};
    copy_utf8(entry->user, sizeof(entry->user), user);
}

static void clear_social_backoff_locked(const char *user) {
    ProfileSocialBackoff *entry = find_social_backoff_locked(user);
    if (entry) {
        *entry = (ProfileSocialBackoff){0};
    }
}

typedef struct {
    ProfilePeopleKind kind;
    char user[64];
    uint64_t retry_ms;
} ProfilePeopleBackoff;

static ProfilePeopleBackoff people_backoffs[PROFILE_CACHE_SLOTS];

static ProfilePeopleBackoff *find_people_backoff_locked(ProfilePeopleKind kind, const char *user) {
    for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
        if (people_backoffs[i].retry_ms && people_backoffs[i].kind == kind &&
            !strcmp(people_backoffs[i].user, user)) {
            return &people_backoffs[i];
        }
    }

    return NULL;
}

static bool people_backoff_active_locked(ProfilePeopleKind kind, const char *user, uint64_t now) {
    ProfilePeopleBackoff *entry = find_people_backoff_locked(kind, user);

    if (!entry) {
        return false;
    }

    if (now < entry->retry_ms) {
        return true;
    }

    *entry = (ProfilePeopleBackoff){0};
    return false;
}

static void remember_people_backoff_locked(ProfilePeopleKind kind, const char *user, uint64_t retry_ms) {
    if (!user || !user[0] || !retry_ms) {
        return;
    }

    ProfilePeopleBackoff *entry = find_people_backoff_locked(kind, user);

    if (!entry) {
        entry = &people_backoffs[0];

        for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
            if (!people_backoffs[i].retry_ms) {
                entry = &people_backoffs[i];
                break;
            }

            if (people_backoffs[i].retry_ms < entry->retry_ms) {
                entry = &people_backoffs[i];
            }
        }
    }

    *entry = (ProfilePeopleBackoff){.kind = kind, .retry_ms = retry_ms};
    copy_utf8(entry->user, sizeof(entry->user), user);
}

static void clear_people_backoff_locked(ProfilePeopleKind kind, const char *user) {
    ProfilePeopleBackoff *entry = find_people_backoff_locked(kind, user);
    if (entry) {
        *entry = (ProfilePeopleBackoff){0};
    }
}

typedef struct {
    char user[64];
    uint64_t retry_ms;
} ProfilePreviewBackoff;

static ProfilePreviewBackoff preview_submit_backoffs[PROFILE_CACHE_SLOTS];

static ProfilePreviewBackoff *find_preview_submit_backoff_locked(const char *user) {
    for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
        if (preview_submit_backoffs[i].retry_ms && !strcmp(preview_submit_backoffs[i].user, user)) {
            return &preview_submit_backoffs[i];
        }
    }

    return NULL;
}

static bool preview_submit_backoff_active_locked(const char *user, uint64_t now) {
    ProfilePreviewBackoff *entry = find_preview_submit_backoff_locked(user);

    if (!entry) {
        return false;
    }

    if (now < entry->retry_ms) {
        return true;
    }

    *entry = (ProfilePreviewBackoff){0};
    return false;
}

static void remember_preview_submit_backoff_locked(const char *user, uint64_t retry_ms) {
    if (!user || !user[0] || !retry_ms) {
        return;
    }

    ProfilePreviewBackoff *entry = find_preview_submit_backoff_locked(user);

    if (!entry) {
        entry = &preview_submit_backoffs[0];

        for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
            if (!preview_submit_backoffs[i].retry_ms) {
                entry = &preview_submit_backoffs[i];
                break;
            }

            if (preview_submit_backoffs[i].retry_ms < entry->retry_ms) {
                entry = &preview_submit_backoffs[i];
            }
        }
    }

    *entry = (ProfilePreviewBackoff){.retry_ms = retry_ms};
    copy_utf8(entry->user, sizeof(entry->user), user);
}

static bool preview_backoff_active_locked(ProfilePeopleKind kind, const char *user, uint64_t now) {
    if (people_backoff_active_locked(kind, user, now) || preview_submit_backoff_active_locked(user, now)) {
        return true;
    }

    const ProfilePeopleView *state = &app_state.view.profile_people;
    return state->kind == kind && !strcmp(state->user, user) && state->retry_ms > now;
}

static ProfileSocialCacheEntry *find_social_cache_locked(const char *user) {
    for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
        ProfileSocialCacheEntry *entry = &app_state.profile_social_cache[i];

        if (entry->used && !strcmp(entry->user, user)) {
            return entry;
        }
    }

    return NULL;
}

static ProfileSocialCacheEntry *store_social_cache_locked(const char *user, const ProfileCounts *counts,
                                                          uint64_t now) {
    ProfileSocialCacheEntry *entry = find_social_cache_locked(user);

    if (!entry) {
        entry = &app_state.profile_social_cache[0];

        for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
            ProfileSocialCacheEntry *candidate = &app_state.profile_social_cache[i];

            if (!candidate->used) {
                entry = candidate;
                break;
            }

            if (candidate->last_used < entry->last_used) {
                entry = candidate;
            }
        }
    }

    unsigned id_capacity = sizeof(entry->id);
    unsigned name_capacity = sizeof(entry->name);
    unsigned artwork_capacity = sizeof(entry->artwork);
    *entry = (ProfileSocialCacheEntry){.used = true,
                                       .fetched_ms = now,
                                       .last_used = ++app_state.profile_cache_clock,
                                       .followers_known = counts->followers_known,
                                       .following_known = counts->following_known,
                                       .followers = counts->followers,
                                       .following = counts->following};
    copy_utf8(entry->user, sizeof(entry->user), user);
    copy_utf8(entry->id, id_capacity, counts->id[0] ? counts->id : user);
    copy_utf8(entry->name, name_capacity, counts->name);
    copy_utf8(entry->artwork, artwork_capacity, counts->image);
    clear_social_backoff_locked(user);
    return entry;
}

static bool cached_profile_locked(const char *user, uint64_t now, ProfileInfo *profile) {
    ProfileSocialCacheEntry *entry = find_social_cache_locked(user);

    if (!entry || !cache_fresh(entry->fetched_ms, now)) {
        return false;
    }

    entry->last_used = ++app_state.profile_cache_clock;

    if (!profile) {
        return true;
    }

    *profile = (ProfileInfo){.loaded = true};
    copy_utf8(profile->id, sizeof(profile->id), entry->id[0] ? entry->id : user);
    copy_utf8(profile->name, sizeof(profile->name),
              entry->name[0] ? entry->name
              : entry->id[0] ? entry->id
                             : user);
    copy_utf8(profile->artwork, sizeof(profile->artwork), entry->artwork);
    return true;
}

bool app_profile_social_profile_locked(const char *user, ProfileInfo *profile) {
    if (!user || !user[0] || !browse_user_id_valid(user) || !profile) {
        return false;
    }

    return cached_profile_locked(user, platform_milliseconds(), profile);
}

bool app_profile_social_profile(const char *user, ProfileInfo *profile) {
    platform_lock();
    bool ok = app_profile_social_profile_locked(user, profile);
    platform_unlock();
    return ok;
}

static bool person_profile(const ProfilePerson *person, const char *user, ProfileInfo *out) {
    if (!person || strcmp(person->user, user) || !person->name[0]) {
        return false;
    }

    *out = (ProfileInfo){.loaded = true};
    copy_utf8(out->id, sizeof(out->id), user);
    copy_utf8(out->name, sizeof(out->name), person->name);

    if (artwork_image_url_valid(person->image)) {
        copy_utf8(out->artwork, sizeof(out->artwork), person->image);
    }

    return true;
}

bool app_profile_person_profile_locked(const char *user, ProfileInfo *profile) {
    if (!user || !user[0] || !browse_user_id_valid(user) || !profile) {
        return false;
    }

    for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
        const ProfilePeopleCacheEntry *entry = &app_state.profile_people_cache[i];

        for (unsigned j = 0; entry->used && entry->people && j < entry->count; ++j) {
            if (person_profile(&entry->people[j], user, profile)) {
                return true;
            }
        }
    }

    const ProfilePeopleView *open = &app_state.view.profile_people;

    for (unsigned i = 0; i < open->rows_count; ++i) {
        if (person_profile(&open->rows[i], user, profile)) {
            return true;
        }
    }

    return false;
}

void app_profile_social_seed_for_session(const char *user, const ProfileInfo *profile,
                                         const ProfileCounts *counts, unsigned session) {
    if (!user || !browse_user_id_valid(user) || !counts) {
        return;
    }

    ProfileCounts seeded = *counts;

    if (profile) {
        if (!seeded.id[0]) {
            copy_utf8(seeded.id, sizeof(seeded.id), profile->id);
        }

        if (!seeded.name[0]) {
            copy_utf8(seeded.name, sizeof(seeded.name), profile->name);
        }

        if (!seeded.image[0]) {
            copy_utf8(seeded.image, sizeof(seeded.image), profile->artwork);
        }
    }

    platform_lock();

    if (session != app_state.view.session_revision) {
        platform_unlock();
        return;
    }

    store_social_cache_locked(user, &seeded, platform_milliseconds());
    platform_unlock();
    app_profile_previews_request_for_session(user, session);
}

void app_profile_social_seed(const char *user, const ProfileInfo *profile, const ProfileCounts *counts) {
    platform_lock();
    unsigned session = app_state.view.session_revision;
    platform_unlock();
    app_profile_social_seed_for_session(user, profile, counts, session);
}

bool app_profile_social_backed_off(const char *user) {
    if (!user || !user[0]) {
        return false;
    }

    uint64_t now = platform_milliseconds();
    platform_lock();
    const ProfileSocialState *state = &app_state.view.profile_social;
    bool blocked = (!strcmp(state->user, user) && state->retry_ms && now < state->retry_ms) ||
                   social_backoff_active_locked(user, now);
    platform_unlock();
    return blocked;
}

static void activate_social_cache_locked(const ProfileSocialCacheEntry *entry, bool loading);

void app_profile_social_failure_for_session(const char *user, const char *error, unsigned session) {
    if (!user || !user[0] || !browse_user_id_valid(user)) {
        return;
    }

    const char *reason = friendly_error(error && error[0] ? error : "Could not load profile info.");
    uint64_t now = platform_milliseconds();
    platform_lock();
    ProfileSocialState *state = &app_state.view.profile_social;

    if (session != app_state.view.session_revision || (!strcmp(state->user, user) && state->loading)) {
        platform_unlock();
        return;
    }

    ProfileSocialCacheEntry *cached = find_social_cache_locked(user);
    bool same = !strcmp(state->user, user);
    bool activated = false;

    if (cached && (!same || !state->loaded)) {
        cached->last_used = ++app_state.profile_cache_clock;
        activate_social_cache_locked(cached, false);
        activated = true;
    } else if (!same) {
        unsigned revision = state->revision + 1;
        *state = (ProfileSocialState){.revision = revision};
        copy_utf8(state->user, sizeof(state->user), user);
    }

    state->loading = false;
    state->retry_ms = now + retry_delay(error ? error : "");
    remember_social_backoff_locked(user, state->retry_ms);

    if (activated || !state->loaded) {
        copy_utf8(state->error, sizeof(state->error), reason);
    }

    ++state->revision;
    platform_unlock();
    app_wake();
}

void app_profile_social_failure(const char *user, const char *error) {
    platform_lock();
    unsigned session = app_state.view.session_revision;
    platform_unlock();
    app_profile_social_failure_for_session(user, error, session);
}

static void activate_social_cache_locked(const ProfileSocialCacheEntry *entry, bool loading) {
    ProfileSocialState *state = &app_state.view.profile_social;
    unsigned revision = state->revision + 1;
    *state = (ProfileSocialState){.loaded = true,
                                  .loading = loading,
                                  .followers_known = entry->followers_known,
                                  .following_known = entry->following_known,
                                  .revision = revision,
                                  .followers = entry->followers,
                                  .following = entry->following,
                                  .fetched_ms = entry->fetched_ms};
    copy_utf8(state->user, sizeof(state->user), entry->user);
}

static ProfilePeopleCacheEntry *find_people_cache_locked(ProfilePeopleKind kind, const char *user) {
    for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
        ProfilePeopleCacheEntry *entry = &app_state.profile_people_cache[i];

        if (entry->used && entry->kind == kind && !strcmp(entry->user, user)) {
            return entry;
        }
    }

    return NULL;
}

static ProfilePeopleCacheEntry *allocate_people_cache_locked(void) {
    ProfilePeopleCacheEntry *oldest = NULL;

    for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
        ProfilePeopleCacheEntry *entry = &app_state.profile_people_cache[i];

        if (!entry->used) {
            return entry;
        }

        if (entry->people == app_state.profile_people_items) {
            continue;
        }

        if (!oldest || entry->last_used < oldest->last_used) {
            oldest = entry;
        }
    }

    return oldest;
}

// A later response can describe a person with only their id; keep the name and picture already
// shown instead of blanking the card.
static void keep_known_people(const ProfilePeopleCacheEntry *old, ProfilePerson *people, unsigned count) {
    for (unsigned i = 0; old && old->people && i < count; ++i) {
        for (unsigned j = 0; j < old->count; ++j) {
            if (strcmp(people[i].user, old->people[j].user)) {
                continue;
            }

            if (!people[i].name[0]) {
                copy_utf8(people[i].name, sizeof(people[i].name), old->people[j].name);
            }

            if (!people[i].image[0]) {
                copy_utf8(people[i].image, sizeof(people[i].image), old->people[j].image);
            }

            break;
        }
    }
}

static ProfilePeopleCacheEntry *store_people_cache_locked(ProfilePeopleKind kind, const char *user,
                                                          ProfilePerson *people, unsigned count,
                                                          uint64_t now) {
    ProfilePeopleCacheEntry *entry = find_people_cache_locked(kind, user);

    if (!entry) {
        entry = allocate_people_cache_locked();
    }

    if (!entry) {
        return NULL;
    }

    if (entry->used && entry->kind == kind && !strcmp(entry->user, user)) {
        keep_known_people(entry, people, count);
    }

    bool has_artists = people_has_kind(people, count, PROFILE_PERSON_ARTIST);
    bool has_friends = people_has_kind(people, count, PROFILE_PERSON_PROFILE);
    const ProfilePeopleView *view = &app_state.view.profile_people;
    ProfilePeopleFilter filter = PROFILE_PEOPLE_FILTER_ALL;

    if (has_artists && has_friends) {
        if (view->kind == kind && !strcmp(view->user, user) && filter_valid(view->filter)) {
            filter = view->filter;
        } else if (entry->used && entry->kind == kind && !strcmp(entry->user, user) &&
                   filter_valid(entry->filter)) {
            filter = entry->filter;
        }
    }

    ProfilePerson *old = entry->people;
    *entry = (ProfilePeopleCacheEntry){.used = true,
                                       .kind = kind,
                                       .filter = filter,
                                       .fetched_ms = now,
                                       .last_used = ++app_state.profile_cache_clock,
                                       .count = count,
                                       .people = people};
    copy_utf8(entry->user, sizeof(entry->user), user);

    if (old && app_state.profile_people_items == old) {
        app_state.profile_people_items = people;
    }

    clear_people_backoff_locked(kind, user);
    free(old);
    return entry;
}

static void activate_people_cache_locked(const ProfilePeopleCacheEntry *entry, bool loading) {
    ProfilePeopleView *state = &app_state.view.profile_people;
    ProfilePeopleKind kind = entry->kind;
    char user[sizeof(state->user)];
    uint64_t fetched_ms = entry->fetched_ms;
    unsigned total = entry->count;
    ProfilePerson *people = entry->people;
    unsigned revision = state->revision + 1;
    bool has_artists = people_has_kind(people, total, PROFILE_PERSON_ARTIST);
    bool has_friends = people_has_kind(people, total, PROFILE_PERSON_PROFILE);
    bool same = state->kind == kind && !strcmp(state->user, entry->user);
    ProfilePeopleFilter filter = PROFILE_PEOPLE_FILTER_ALL;

    if (has_artists && has_friends) {
        if (same && filter_valid(state->filter)) {
            filter = state->filter;
        } else if (filter_valid(entry->filter)) {
            filter = entry->filter;
        }
    }

    *state = (ProfilePeopleView){.kind = kind,
                                 .filter = filter,
                                 .loading = loading,
                                 .loaded = true,
                                 .has_artists = has_artists,
                                 .has_friends = has_friends,
                                 .revision = revision,
                                 .total = total,
                                 .filtered_total = count_people_filtered(people, total, filter),
                                 .fetched_ms = fetched_ms};
    copy_utf8(user, sizeof(user), entry->user);
    copy_utf8(state->user, sizeof(state->user), user);
    app_state.profile_people_items = people;
}

static void restore_people_list_locked(ProfilePeopleView *state) {
    BrowseKind kind =
        state->kind == PROFILE_PEOPLE_FOLLOWING ? BROWSE_PROFILE_FOLLOWING : BROWSE_PROFILE_FOLLOWERS;
    // NOTE: People rows live in profile_people, not the collection list; keep the list window
    // empty so snapshots never copy missing collection rows.
    ListView list = {.request = {.kind = kind},
                     .selected = -1,
                     .revision = app_state.view.list.revision + 1,
                     .loading = state->loading,
                     .loaded = state->loaded};
    copy_utf8(list.request.query, sizeof(list.request.query), state->user);
    app_state.view.list = list;
    ++app_state.browse_seq;
}

void app_profile_social_clear_locked(void) {
    memset(&app_state.view.profile_social, 0, sizeof(app_state.view.profile_social));
    memset(&app_state.view.profile_people, 0, sizeof(app_state.view.profile_people));

    for (unsigned i = 0; i < PROFILE_CACHE_SLOTS; ++i) {
        free(app_state.profile_people_cache[i].people);
        app_state.profile_people_cache[i] = (ProfilePeopleCacheEntry){0};
        app_state.profile_social_cache[i] = (ProfileSocialCacheEntry){0};
    }

    app_state.profile_people_items = NULL;
    app_state.profile_cache_clock = 0;
    memset(social_backoffs, 0, sizeof(social_backoffs));
    memset(people_backoffs, 0, sizeof(people_backoffs));
    memset(preview_submit_backoffs, 0, sizeof(preview_submit_backoffs));
    memset(preview_pending_user, 0, sizeof(preview_pending_user));
    preview_pending = false;
    preview_pending_session = 0;
    preview_pending_seq = 0;
    ++preview_seq;
    ++app_state.profile_social_seq;
    ++app_state.profile_people_seq;
}

static bool submit_profile_job(Job job, unsigned seq, bool social) {
    if (app_submit(job)) {
        return true;
    }

    if (job.value & PROFILE_PREVIEW_JOB) {
        app_wake();
        return false;
    }

    platform_lock();

    if (job.session == app_state.view.session_revision) {
        if (social && seq == app_state.profile_social_seq) {
            ProfileSocialState *state = &app_state.view.profile_social;
            state->loading = false;
            copy_utf8(state->error, sizeof(state->error), "Could not load profile info.");
            ++state->revision;
        } else if (!social && seq == app_state.profile_people_seq) {
            ProfilePeopleView *state = &app_state.view.profile_people;
            state->loading = false;
            copy_utf8(state->error, sizeof(state->error), "Could not load profile list.");
            ++state->revision;
        }
    }

    platform_unlock();
    app_wake();
    return false;
}

static bool finish_social_request(const char *user, bool result, unsigned session, bool check_session) {
    if (check_session) {
        app_profile_previews_request_for_session(user, session);
    } else {
        app_profile_previews_request(user);
    }

    return result;
}

static bool profile_social_request(const char *user, unsigned session, bool check_session) {
    if (!user || !user[0] || !browse_user_id_valid(user)) {
        return false;
    }

    Job job = {.action = ACTION_PROFILE_SOCIAL};
    copy_utf8(job.browse.query, sizeof(job.browse.query), user);

    platform_lock();

    if ((check_session && session != app_state.view.session_revision) || !profile_bridge_connected()) {
        platform_unlock();
        return false;
    }

    uint64_t now = platform_milliseconds();
    ProfileSocialState *state = &app_state.view.profile_social;
    ProfileSocialCacheEntry *cached = find_social_cache_locked(user);

    if (cached && cache_fresh(cached->fetched_ms, now)) {
        cached->last_used = ++app_state.profile_cache_clock;
        bool same = !strcmp(state->user, user);

        if (!same || !state->loaded || state->loading) {
            activate_social_cache_locked(cached, false);
        }

        platform_unlock();
        return finish_social_request(user, true, session, check_session);
    }

    bool same = !strcmp(state->user, user);

    if (same) {
        if (state->loading) {
            platform_unlock();
            return false;
        }

        if (state->loaded && cache_fresh(state->fetched_ms, now)) {
            platform_unlock();
            return finish_social_request(user, true, session, check_session);
        }
    }

    if (social_backoff_active_locked(user, now) ||
        (same && state->retry_ms && now < state->retry_ms)) {
        if (cached && (!same || !state->loaded || state->loading)) {
            cached->last_used = ++app_state.profile_cache_clock;
            activate_social_cache_locked(cached, false);
        }

        platform_unlock();
        return false;
    }

    if (cached) {
        cached->last_used = ++app_state.profile_cache_clock;
        activate_social_cache_locked(cached, true);
    } else if (!same) {
        unsigned revision = state->revision + 1;
        *state = (ProfileSocialState){.revision = revision};
        copy_utf8(state->user, sizeof(state->user), user);
    }

    state->loading = true;
    state->error[0] = 0;
    state->retry_ms = 0;
    ++state->revision;
    job.session = app_state.view.session_revision;
    job.value = ++app_state.profile_social_seq;
    unsigned seq = job.value;
    platform_unlock();
    app_wake();
    return finish_social_request(user, submit_profile_job(job, seq, true), session, check_session);
}

bool app_profile_social_request(const char *user) {
    return profile_social_request(user, 0, false);
}

bool app_profile_social_request_for_session(const char *user, unsigned session) {
    return profile_social_request(user, session, true);
}

static bool retry_due(uint64_t now, uint64_t wait, uint64_t *deadline) {
    if (wait <= now) {
        return true;
    }

    if (deadline && wait < *deadline) {
        *deadline = wait;
    }

    return false;
}

static uint64_t later_retry(uint64_t now, uint64_t wait, uint64_t candidate) {
    return candidate > now && candidate > wait ? candidate : wait;
}

bool app_profile_social_retry_locked(uint64_t now, uint64_t *deadline, char user[64]) {
    const BrowseRequest *open = &app_state.view.list.request;

    if (open->kind != BROWSE_PROFILE_PLAYLISTS || !user || !app_state.view.friends.connected) {
        return false;
    }

    const char *target = open->query[0] ? open->query : app_state.view.profile.id;

    if (!target[0] || !browse_user_id_valid(target)) {
        return false;
    }

    ProfileSocialState *state = &app_state.view.profile_social;
    bool same = !strcmp(state->user, target);

    if (same && (state->loading || state->loaded)) {
        return false;
    }

    uint64_t wait = app_state.next_profile_social_ms;

    if (same) {
        wait = later_retry(now, wait, state->retry_ms);
    }

    ProfileSocialBackoff *backoff = find_social_backoff_locked(target);

    if (backoff) {
        wait = later_retry(now, wait, backoff->retry_ms);
    }

    if (!retry_due(now, wait, deadline)) {
        return false;
    }

    app_state.next_profile_social_ms = now + 3000;
    copy_utf8(user, 64, target);
    return true;
}

bool app_profile_people_retry_locked(uint64_t now, uint64_t *deadline, int *kind, char user[64]) {
    const BrowseRequest *open = &app_state.view.list.request;
    ProfilePeopleKind people_kind;

    if (open->kind == BROWSE_PROFILE_FOLLOWERS) {
        people_kind = PROFILE_PEOPLE_FOLLOWERS;
    } else if (open->kind == BROWSE_PROFILE_FOLLOWING) {
        people_kind = PROFILE_PEOPLE_FOLLOWING;
    } else {
        return false;
    }

    const char *target = open->query[0] ? open->query : app_state.view.profile.id;

    if (!kind || !user || !target[0] || !browse_user_id_valid(target) ||
        !app_state.view.friends.connected) {
        return false;
    }

    ProfilePeopleView *state = &app_state.view.profile_people;
    bool same = state->kind == people_kind && !strcmp(state->user, target);

    if (same && (state->loading || state->loaded)) {
        return false;
    }

    uint64_t wait = app_state.next_profile_people_ms;

    if (same) {
        wait = later_retry(now, wait, state->retry_ms);
    }

    ProfilePeopleBackoff *backoff = find_people_backoff_locked(people_kind, target);

    if (backoff) {
        wait = later_retry(now, wait, backoff->retry_ms);
    }

    if (!retry_due(now, wait, deadline)) {
        return false;
    }

    app_state.next_profile_people_ms = now + 3000;
    *kind = people_kind;
    copy_utf8(user, 64, target);
    return true;
}

static bool full_people_job_queued_locked(void) {
    const Worker *worker = &app_state.workers[LANE_FRIENDS];

    for (unsigned i = 0; i < worker->count; ++i) {
        const Job *queued = &worker->jobs[(worker->head + i) % worker->capacity];

        if (queued->action == ACTION_PROFILE_PEOPLE && !(queued->value & PROFILE_PREVIEW_JOB)) {
            return true;
        }
    }

    return false;
}

static bool preview_job_queued_locked(const char *user, unsigned session, unsigned seq) {
    const Worker *worker = &app_state.workers[LANE_FRIENDS];

    for (unsigned i = 0; i < worker->count; ++i) {
        const Job *queued = &worker->jobs[(worker->head + i) % worker->capacity];

        if (queued->action == ACTION_PROFILE_PEOPLE && (queued->value & PROFILE_PREVIEW_JOB) &&
            queued->session == session && (queued->value & ~PROFILE_PREVIEW_JOB) == seq &&
            !strcmp(queued->browse.query, user)) {
            return true;
        }
    }

    return false;
}

static bool preview_pending_current_locked(const char *user, unsigned session) {
    if (!preview_pending) {
        return false;
    }

    if (preview_pending_session != session) {
        preview_pending = false;
        return false;
    }

    if (strcmp(preview_pending_user, user)) {
        return false;
    }

    const Worker *worker = &app_state.workers[LANE_FRIENDS];

    if (preview_job_queued_locked(user, session, preview_pending_seq) ||
        (worker->active && worker->action == ACTION_PROFILE_PEOPLE)) {
        return true;
    }

    preview_pending = false;
    return false;
}

static bool preview_request_current_locked(const Job *job, const char *user) {
    unsigned seq = job->value & ~PROFILE_PREVIEW_JOB;

    if (job->session != app_state.view.session_revision || seq != preview_seq) {
        return false;
    }

    if (!preview_pending) {
        return true;
    }

    return preview_pending_session == job->session && preview_pending_seq == seq &&
           !strcmp(preview_pending_user, user);
}

static bool profile_previews_request(const char *user, unsigned session, bool check_session) {
    if (!user || !user[0] || !browse_user_id_valid(user)) {
        return false;
    }

    Job job = {.action = ACTION_PROFILE_PEOPLE,
               .browse = {.kind = BROWSE_PROFILE_FOLLOWERS}};
    copy_utf8(job.browse.query, sizeof(job.browse.query), user);

    platform_lock();

    if ((check_session && session != app_state.view.session_revision) || !profile_bridge_connected()) {
        platform_unlock();
        return false;
    }

    uint64_t now = platform_milliseconds();
    bool needed = false;
    bool available = false;
    ProfilePeopleKind kinds[] = {PROFILE_PEOPLE_FOLLOWERS, PROFILE_PEOPLE_FOLLOWING};

    for (unsigned i = 0; i < 2; ++i) {
        ProfilePeopleCacheEntry *cached = find_people_cache_locked(kinds[i], user);

        if (cached && cache_fresh(cached->fetched_ms, now)) {
            cached->last_used = ++app_state.profile_cache_clock;
            available = true;
            continue;
        }

        if (!preview_backoff_active_locked(kinds[i], user, now)) {
            needed = true;
        }
    }

    if (!needed) {
        platform_unlock();
        return available;
    }

    if (full_people_job_queued_locked()) {
        platform_unlock();
        return false;
    }

    unsigned current_session = app_state.view.session_revision;

    if (preview_pending_current_locked(user, current_session)) {
        platform_unlock();
        return false;
    }

    // A newer target supersedes an older pending preview; the worker drops any stale active result.
    ++preview_seq;

    if (!(preview_seq & ~PROFILE_PREVIEW_JOB)) {
        ++preview_seq;
    }

    job.session = current_session;
    job.value = (preview_seq & ~PROFILE_PREVIEW_JOB) | PROFILE_PREVIEW_JOB;
    preview_pending = true;
    preview_pending_session = current_session;
    preview_pending_seq = preview_seq & ~PROFILE_PREVIEW_JOB;
    copy_utf8(preview_pending_user, sizeof(preview_pending_user), user);
    platform_unlock();
    app_wake();

    if (app_submit(job)) {
        return true;
    }

    platform_lock();

    if (job.session == app_state.view.session_revision && preview_pending &&
        preview_pending_seq == (job.value & ~PROFILE_PREVIEW_JOB)) {
        preview_pending = false;
        remember_preview_submit_backoff_locked(user, platform_milliseconds() + PROFILE_RETRY_MS);
    }

    platform_unlock();
    app_wake();
    return false;
}

bool app_profile_previews_request(const char *user) {
    return profile_previews_request(user, 0, false);
}

bool app_profile_previews_request_for_session(const char *user, unsigned session) {
    return profile_previews_request(user, session, true);
}

unsigned app_profile_previews_people(ProfilePeopleKind kind, const char *user, ProfilePerson *out,
                                     unsigned limit) {
    if (!user || !out || !limit) {
        return 0;
    }

    platform_lock();

    ProfilePeopleCacheEntry *entry = find_people_cache_locked(kind, user);
    unsigned count = entry && entry->people ? entry->count : 0;

    if (count > limit) {
        count = limit;
    }

    if (count) {
        memcpy(out, entry->people, count * sizeof(*out));
    }

    platform_unlock();
    return count;
}

bool app_profile_preview_loading(ProfilePeopleKind kind, const char *user) {
    platform_lock();
    bool loading = preview_pending && !strcmp(preview_pending_user, user) &&
                   !find_people_cache_locked(kind, user);
    platform_unlock();
    return loading;
}

bool app_profile_previews_backed_off(ProfilePeopleKind kind, const char *user) {
    if (!user || !user[0]) {
        return false;
    }

    uint64_t now = platform_milliseconds();
    platform_lock();
    bool backed_off = preview_backoff_active_locked(kind, user, now);
    platform_unlock();
    return backed_off;
}

bool app_profile_people_open(ProfilePeopleKind kind, const char *user) {
    if (kind != PROFILE_PEOPLE_FOLLOWERS && kind != PROFILE_PEOPLE_FOLLOWING) {
        return false;
    }

    Job job = {.action = ACTION_PROFILE_PEOPLE,
               .browse = {.kind = kind == PROFILE_PEOPLE_FOLLOWERS ? BROWSE_PROFILE_FOLLOWERS
                                                                   : BROWSE_PROFILE_FOLLOWING}};
    platform_lock();

    if (!profile_bridge_connected()) {
        platform_unlock();
        return false;
    }

    const char *target = user && user[0] ? user : app_state.view.profile.id;

    if (!browse_user_id_valid(target)) {
        platform_unlock();
        return false;
    }

    copy_utf8(job.browse.query, sizeof(job.browse.query), target);
    uint64_t now = platform_milliseconds();
    ProfilePeopleView *state = &app_state.view.profile_people;
    bool same_active = state->kind == kind && !strcmp(state->user, target);
    ProfilePeopleCacheEntry *cached = find_people_cache_locked(kind, target);

    if (cached && cache_fresh(cached->fetched_ms, now)) {
        cached->last_used = ++app_state.profile_cache_clock;

        if (!same_active || !state->loaded || state->loading) {
            activate_people_cache_locked(cached, false);
        }

        restore_people_list_locked(state);
        platform_unlock();
        app_wake();
        return true;
    }

    if (same_active && state->loading) {
        restore_people_list_locked(state);
        platform_unlock();
        app_wake();
        return true;
    }

    ProfilePeopleBackoff *backoff = find_people_backoff_locked(kind, target);
    bool table_backoff = people_backoff_active_locked(kind, target, now);
    uint64_t block_until = table_backoff && backoff ? backoff->retry_ms : 0;

    if (same_active && state->retry_ms > now && state->retry_ms > block_until) {
        block_until = state->retry_ms;
    }

    if (table_backoff || (same_active && state->retry_ms && now < state->retry_ms)) {
        bool shown = cached != NULL || (same_active && state->loaded);

        if (cached && (!same_active || !state->loaded || state->loading)) {
            cached->last_used = ++app_state.profile_cache_clock;
            activate_people_cache_locked(cached, false);
            shown = true;
        }

        if (!shown) {
            char previous[sizeof(state->error)];
            copy_utf8(previous, sizeof(previous), state->error);
            unsigned revision = state->revision + 1;
            *state = (ProfilePeopleView){.kind = kind, .revision = revision};
            copy_utf8(state->user, sizeof(state->user), job.browse.query);
            copy_utf8(state->error, sizeof(state->error),
                      previous[0] ? previous : "This list is temporarily unavailable. Try again shortly.");
            app_state.profile_people_items = NULL;
        }

        state->retry_ms = block_until;
        restore_people_list_locked(state);
        platform_unlock();
        app_wake();
        return true;
    }

    if (cached) {
        cached->last_used = ++app_state.profile_cache_clock;
        activate_people_cache_locked(cached, true);
    } else if (!same_active) {
        unsigned revision = state->revision + 1;
        *state = (ProfilePeopleView){
            .kind = kind, .filter = PROFILE_PEOPLE_FILTER_ALL, .loading = true, .revision = revision};
        copy_utf8(state->user, sizeof(state->user), target);
        app_state.profile_people_items = NULL;
    }

    state->loading = true;
    state->error[0] = 0;
    state->retry_ms = 0;
    ++state->revision;
    restore_people_list_locked(state);
    job.session = app_state.view.session_revision;
    job.value = ++app_state.profile_people_seq;
    unsigned seq = job.value;
    platform_unlock();
    app_wake();
    return submit_profile_job(job, seq, false);
}

unsigned app_profile_people_rows(ProfilePerson *out, unsigned first, unsigned limit) {
    if (!out || !limit) {
        return 0;
    }

    platform_lock();
    unsigned total = app_state.view.profile_people.loaded ? app_state.view.profile_people.total : 0;

    if (!app_state.profile_people_items || first >= total) {
        platform_unlock();
        return 0;
    }

    unsigned count = total - first;

    if (count > limit) {
        count = limit;
    }

    memcpy(out, app_state.profile_people_items + first, count * sizeof(*out));
    platform_unlock();
    return count;
}

bool app_profile_people_set_filter(ProfilePeopleFilter filter) {
    if (filter < PROFILE_PEOPLE_FILTER_ALL || filter > PROFILE_PEOPLE_FILTER_FRIENDS) {
        return false;
    }

    platform_lock();
    ProfilePeopleView *state = &app_state.view.profile_people;

    if (filter != PROFILE_PEOPLE_FILTER_ALL && !(state->has_artists && state->has_friends)) {
        platform_unlock();
        return false;
    }

    state->filter = filter;
    state->filtered_total =
        state->loaded ? count_people_filtered(app_state.profile_people_items, state->total, filter) : 0;
    ProfilePeopleCacheEntry *entry = find_people_cache_locked(state->kind, state->user);

    if (entry) {
        entry->filter = filter;
    }

    ++state->revision;
    platform_unlock();
    app_wake();
    return true;
}

unsigned app_profile_people_visible_rows_locked(ProfilePerson *out, unsigned first, unsigned limit) {
    if (!out || !limit) {
        return 0;
    }

    const ProfilePerson *items = app_state.profile_people_items;
    const ProfilePeopleView *state = &app_state.view.profile_people;
    unsigned total = state->loaded ? state->total : 0;
    unsigned seen = 0;
    unsigned copied = 0;

    for (unsigned i = 0; items && i < total && copied < limit; ++i) {
        if (!person_matches_filter(items[i].kind, state->filter)) {
            continue;
        }

        if (seen >= first) {
            out[copied++] = items[i];
        }

        ++seen;
    }

    return copied;
}

static void worker_run_profile_previews(const Job *job) {
    char user[64] = {0};
    copy_utf8(user, sizeof(user), job->browse.query);

    platform_lock();
    bool current = preview_request_current_locked(job, user);
    platform_unlock();

    if (!current) {
        app_wake();
        return;
    }

    unsigned request_seq = job->value & ~PROFILE_PREVIEW_JOB;

    for (unsigned index = 0; index < 2; ++index) {
        ProfilePeopleKind kind = index ? PROFILE_PEOPLE_FOLLOWING : PROFILE_PEOPLE_FOLLOWERS;
        uint64_t checked_ms = platform_milliseconds();

        platform_lock();

        if (!preview_request_current_locked(job, user)) {
            platform_unlock();
            app_wake();
            return;
        }

        ProfilePeopleCacheEntry *cached = find_people_cache_locked(kind, user);
        bool skip = (cached && cache_fresh(cached->fetched_ms, checked_ms)) ||
                    preview_backoff_active_locked(kind, user, checked_ms);

        platform_unlock();

        if (skip) {
            continue;
        }

        ProfilePerson *people = calloc(PROFILE_PEOPLE_LIMIT, sizeof(*people));
        unsigned count = 0;
        char error[160] = {0};
        bool ok = people &&
                  bridge_profile_people(user, kind, people, PROFILE_PEOPLE_LIMIT, &count, error, sizeof(error));

        if (!ok && !error[0]) {
            snprintf(error, sizeof(error), "%s", "Out of memory loading profile list.");
        }

        uint64_t now = platform_milliseconds();
        platform_lock();

        if (preview_request_current_locked(job, user)) {
            if (ok) {
                if (store_people_cache_locked(kind, user, people, count, now)) {
                    people = NULL;
                }
            } else {
                remember_people_backoff_locked(kind, user, now + retry_delay(error));
            }
        }

        platform_unlock();
        free(people);

        if (index == 0 && ok) {
            app_wake();
        }
    }

    platform_lock();

    if (preview_request_current_locked(job, user) && preview_pending &&
        preview_pending_session == job->session && preview_pending_seq == request_seq) {
        preview_pending = false;
    }

    platform_unlock();
    app_wake();
}

// A completed people request may warm the cache after the user has navigated away.
static void update_open_people_list_locked(ProfilePeopleView *state, const Job *job) {
    const BrowseRequest *open = &app_state.view.list.request;

    if (open->kind == job->browse.kind && !strcmp(open->query, state->user)) {
        restore_people_list_locked(state);
    }
}

void worker_run_profile(const Job *job) {
    if (job->action == ACTION_PROFILE_SOCIAL) {
        char user[64] = {0};
        copy_utf8(user, sizeof(user), job->browse.query);
        uint64_t checked_ms = platform_milliseconds();

        platform_lock();

        if (job->session == app_state.view.session_revision) {
            ProfileSocialCacheEntry *cached = find_social_cache_locked(user);

            if (cached && cache_fresh(cached->fetched_ms, checked_ms)) {
                cached->last_used = ++app_state.profile_cache_clock;
                ProfileSocialState *state = &app_state.view.profile_social;

                if (job->value == app_state.profile_social_seq && !strcmp(state->user, user)) {
                    activate_social_cache_locked(cached, false);
                }

                platform_unlock();
                app_wake();
                return;
            }
        }

        platform_unlock();

        BridgeProfileCounts counts = {0};
        char error[160] = {0};
        bool ok = bridge_profile_counts(user, &counts, error, sizeof(error));
        uint64_t now = platform_milliseconds();

        platform_lock();

        if (job->session == app_state.view.session_revision) {
            ProfileSocialState *state = &app_state.view.profile_social;
            bool current = job->value == app_state.profile_social_seq && !strcmp(state->user, user);

            if (ok) {
                ProfileSocialCacheEntry *existing = find_social_cache_locked(user);

                if (!current && existing && cache_fresh(existing->fetched_ms, now)) {
                    existing->last_used = ++app_state.profile_cache_clock;
                    clear_social_backoff_locked(user);
                } else {
                    store_social_cache_locked(user, &counts, now);
                }

                if (current) {
                    state->loading = false;
                    ++state->revision;
                    state->loaded = true;
                    state->followers_known = counts.followers_known;
                    state->following_known = counts.following_known;
                    state->followers = counts.followers;
                    state->following = counts.following;
                    state->fetched_ms = now;
                    state->retry_ms = 0;
                    state->error[0] = 0;
                    clear_social_backoff_locked(user);

                    if (app_state.view.list.request.kind == BROWSE_PROFILE_PLAYLISTS &&
                        app_state.view.list.request.query[0] &&
                        !strcmp(app_state.view.list.request.query, user)) {
                        copy_utf8(app_state.view.viewed_profile.id,
                                  sizeof(app_state.view.viewed_profile.id), user);

                        if (counts.name[0]) {
                            copy_utf8(app_state.view.viewed_profile.name,
                                      sizeof(app_state.view.viewed_profile.name), counts.name);
                        }

                        if (counts.image[0]) {
                            copy_utf8(app_state.view.viewed_profile.artwork,
                                      sizeof(app_state.view.viewed_profile.artwork), counts.image);
                        }
                    }
                }
            } else if (current) {
                state->loading = false;
                ++state->revision;
                const char *reason = friendly_error(error[0] ? error : "Could not load profile info.");
                state->retry_ms = now + retry_delay(error);
                remember_social_backoff_locked(user, state->retry_ms);

                if (!state->loaded) {
                    copy_utf8(state->error, sizeof(state->error), reason);
                }
            } else {
                remember_social_backoff_locked(user, now + retry_delay(error));
            }
        }

        platform_unlock();
        app_wake();
        return;
    }

    if (job->value & PROFILE_PREVIEW_JOB) {
        worker_run_profile_previews(job);
        return;
    }

    char user[64] = {0};
    copy_utf8(user, sizeof(user), job->browse.query);
    ProfilePeopleKind kind =
        job->browse.kind == BROWSE_PROFILE_FOLLOWING ? PROFILE_PEOPLE_FOLLOWING : PROFILE_PEOPLE_FOLLOWERS;
    uint64_t checked_ms = platform_milliseconds();

    platform_lock();

    if (job->session == app_state.view.session_revision) {
        ProfilePeopleCacheEntry *cached = find_people_cache_locked(kind, user);

        if (cached && cache_fresh(cached->fetched_ms, checked_ms)) {
            cached->last_used = ++app_state.profile_cache_clock;
            ProfilePeopleView *state = &app_state.view.profile_people;

            if (job->value == app_state.profile_people_seq && state->kind == kind &&
                !strcmp(state->user, user)) {
                activate_people_cache_locked(cached, false);
                update_open_people_list_locked(state, job);
            }

            platform_unlock();
            app_wake();
            return;
        }
    }

    platform_unlock();
    ProfilePerson *people = calloc(PROFILE_PEOPLE_LIMIT, sizeof(*people));
    unsigned count = 0;
    char error[160] = {0};
    bool ok = people &&
              bridge_profile_people(user, kind, people, PROFILE_PEOPLE_LIMIT, &count, error, sizeof(error));

    if (!ok && !error[0]) {
        snprintf(error, sizeof(error), "%s", "Out of memory loading profile list.");
    }

    uint64_t now = platform_milliseconds();
    platform_lock();

    if (job->session == app_state.view.session_revision) {
        bool current = job->value == app_state.profile_people_seq &&
                       app_state.view.profile_people.kind == kind &&
                       !strcmp(app_state.view.profile_people.user, user);
        ProfilePeopleCacheEntry *entry = NULL;

        if (ok) {
            entry = store_people_cache_locked(kind, user, people, count, now);

            if (entry) {
                people = NULL;
            }
        }

        if (ok && current) {
            ProfilePeopleView *state = &app_state.view.profile_people;
            state->loading = false;
            state->loaded = true;
            state->total = entry ? entry->count : 0;
            state->has_artists = entry && people_has_kind(entry->people, entry->count, PROFILE_PERSON_ARTIST);
            state->has_friends =
                entry && people_has_kind(entry->people, entry->count, PROFILE_PERSON_PROFILE);

            if (!(state->has_artists && state->has_friends)) {
                state->filter = PROFILE_PEOPLE_FILTER_ALL;
            }

            state->filtered_total =
                entry ? count_people_filtered(entry->people, entry->count, state->filter) : 0;
            state->fetched_ms = now;
            state->retry_ms = 0;
            state->error[0] = 0;
            ++state->revision;

            if (entry) {
                app_state.profile_people_items = entry->people;
            }

            update_open_people_list_locked(state, job);
        } else if (!ok && current) {
            ProfilePeopleView *state = &app_state.view.profile_people;
            state->loading = false;
            state->retry_ms = now + retry_delay(error);
            remember_people_backoff_locked(kind, user, state->retry_ms);
            ++state->revision;

            if (!state->loaded) {
                state->total = 0;
                state->filtered_total = 0;
                state->has_artists = false;
                state->has_friends = false;
                copy_utf8(state->error, sizeof(state->error),
                          friendly_error(error[0] ? error : "Could not load profile list."));
            }

            update_open_people_list_locked(state, job);
        } else if (!ok) {
            remember_people_backoff_locked(kind, user, now + retry_delay(error));
        }
    }

    platform_unlock();
    free(people);
    app_wake();
}
