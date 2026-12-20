#include "app_content_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define FEED_FILE "announcements.json"
#define DISMISSALS_FILE "announcement-dismissals.txt"
#define REFRESH_MS 1800000

static AnnouncementTarget build_target(void) {
#if defined(__ANDROID__)
    const char *platform = "android";
#elif defined(_WIN32)
    const char *platform = "windows";
#else
    const char *platform = "linux";
#endif

#if defined(__aarch64__) || defined(_M_ARM64)
    const char *architecture = "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    const char *architecture = "x86_64";
#else
    const char *architecture = "other";
#endif

    return (AnnouncementTarget){platform, architecture, NATIVE_VERSION_CORE};
}

static void select_locked(void) {
    app_state.view.announcement = announcements_select(&app_state.announcements, time(NULL));
}

static void restore(void) {
    char path[PLATFORM_PATH_CAPACITY];
    char history[sizeof(app_state.announcements.dismissed) + 1];
    char *data = malloc(ANNOUNCEMENT_BYTES + 2);
    AnnouncementFeed feed = {0};

    if (data && content_cache_path(path, FEED_FILE) &&
        platform_read_file(path, data, ANNOUNCEMENT_BYTES + 2)) {
        announcements_parse(data, strlen(data), build_target(), &feed);
    }

    free(data);

    if (!content_cache_path(path, DISMISSALS_FILE) || !platform_read_file(path, history, sizeof(history))) {
        history[0] = 0;
    }

    platform_lock();
    Announcements *state = &app_state.announcements;
    state->feed = feed;
    state->loaded = true;

    char *line = history;
    char *end;

    while ((end = strchr(line, '\n'))) {
        *end = 0;
        announcements_remember(state, line);
        line = end + 1;
    }

    select_locked();
    platform_unlock();
    app_wake();
}

static void save_dismissals(void) {
    char path[PLATFORM_PATH_CAPACITY];
    char history[sizeof(app_state.announcements.dismissed) + 1] = {0};
    size_t used = 0;

    platform_lock();
    const Announcements *state = &app_state.announcements;

    for (size_t i = 0; i < state->count; ++i) {
        size_t length = strlen(state->dismissed[i]);
        memcpy(history + used, state->dismissed[i], length);
        used += length;
        history[used++] = '\n';
    }

    platform_unlock();

    if (content_cache_path(path, DISMISSALS_FILE)) {
        platform_write_file(path, history);
    }
}

void app_run_announcements(Action action) {
    if (action == ACTION_SAVE_DISMISSALS) {
        save_dismissals();
        return;
    }

    if (!app_state.announcements.loaded) {
        restore();
    }

    HttpResponse response = {0};
    AnnouncementFeed feed;
    char path[PLATFORM_PATH_CAPACITY];

    if (platform_http_timed("GET", ANNOUNCEMENT_URL, NULL, NULL, false, 8000, &response) &&
        response.status == 200 && announcements_parse(response.body, response.size, build_target(), &feed)) {
        platform_lock();
        app_state.announcements.feed = feed;
        select_locked();
        platform_unlock();

        if (content_cache_path(path, FEED_FILE)) {
            platform_write_file(path, response.body);
        }
    }

    free(response.body);
}

void app_dismiss_announcement(const char *key) {
    platform_lock();
    const Announcement *shown = &app_state.view.announcement;

    if (!shown->dismissible || strcmp(shown->key, key)) {
        platform_unlock();
        return;
    }

    announcements_remember(&app_state.announcements, key);
    select_locked();
    platform_unlock();

    app_wake();
    app_submit((Job){.action = ACTION_SAVE_DISMISSALS});
}

bool app_poll_announcements_locked(uint64_t now, uint64_t *deadline, bool *paint) {
    Announcements *state = &app_state.announcements;
    bool refresh = now >= state->refresh_ms;

    if (refresh) {
        state->refresh_ms = now + REFRESH_MS;
    }

    if (state->refresh_ms < *deadline) {
        *deadline = state->refresh_ms;
    }

    if (state->loaded && state->next_change != INT64_MAX) {
        int64_t seconds = time(NULL);

        if (seconds >= state->next_change) {
            select_locked();
            *paint = true;
        }

        if (state->next_change < seconds + REFRESH_MS / 1000 && state->next_change > seconds) {
            uint64_t change = now + (uint64_t)(state->next_change - seconds) * 1000;

            if (change < *deadline) {
                *deadline = change;
            }
        }
    }

    return refresh;
}
