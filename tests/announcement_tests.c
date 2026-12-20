#include "announcements.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            fprintf(stderr, "Failed line %d: %s\n", __LINE__, #condition);                                   \
            exit(1);                                                                                         \
        }                                                                                                    \
    } while (0)

static const AnnouncementTarget desktop = {"linux", "x86_64", "0.30.0"};

static bool parse(const char *rule, AnnouncementTarget target, AnnouncementFeed *feed) {
    char json[1024];
    int size = snprintf(json, sizeof(json),
                        "{\"schema_version\":1,\"announcements\":[{\"id\":\"jam\",\"revision\":2,"
                        "\"severity\":\"warning\",\"title\":\"Jam\",\"message\":\"Unavailable\","
                        "\"starts_at\":\"2024-02-29T00:00:00Z\",\"expires_at\":\"2024-03-01T00:00:00Z\","
                        "\"target\":%s}]}",
                        rule);

    CHECK(size > 0 && (size_t)size < sizeof(json));
    return announcements_parse(json, (size_t)size, target, feed);
}

static void targeting(void) {
    const char *rule = "{\"platforms\":[\"windows\",\"linux\"],\"architectures\":[\"x86_64\"],"
                       "\"min_version\":\"0.9.1\",\"max_version_exclusive\":\"0.31.0\"}";
    AnnouncementFeed feed;
    AnnouncementTarget target = desktop;

    CHECK(parse(rule, target, &feed) && feed.count == 1);
    target.version = "0.9.1";
    CHECK(parse(rule, target, &feed) && feed.count == 1);
    target.version = "0.9.0";
    CHECK(parse(rule, target, &feed) && !feed.count);
    target.version = "0.31.0";
    CHECK(parse(rule, target, &feed) && !feed.count);

    target = desktop;
    target.platform = "android";
    CHECK(parse(rule, target, &feed) && !feed.count);
    target = desktop;
    target.architecture = "arm64";
    CHECK(parse(rule, target, &feed) && !feed.count);

    CHECK(parse("{\"platforms\":[]}", desktop, &feed) && !feed.count);
    CHECK(parse("{\"unknown\":true}", desktop, &feed) && !feed.count);
    CHECK(parse("{\"min_version\":\"0.2oops\"}", desktop, &feed) && !feed.count);
    CHECK(parse("{\"platforms\":[\"linux\",null]}", desktop, &feed) && !feed.count);
    CHECK(parse("{\"platforms\":[\"linux\"],\"platforms\":[]}", desktop, &feed) && !feed.count);
}

static void lifecycle(void) {
    Announcements state = {0};
    CHECK(parse("{}", desktop, &state.feed) && state.feed.count == 1);
    const int64_t start = 1709164800;
    const int64_t end = start + 86400;
    CHECK(!announcements_select(&state, start - 1).key[0] && state.next_change == start);
    Announcement first = announcements_select(&state, start);
    CHECK(!strcmp(first.key, "jam:2") && first.dismissible && state.next_change == end);
    CHECK(!announcements_select(&state, end).key[0]);

    state.feed.entries[1] = (Announcement){.key = "outage:1", .severity = NOTICE_CRITICAL, .end = end};
    state.feed.count++;
    CHECK(!strcmp(announcements_select(&state, start).key, "outage:1"));
    announcements_remember(&state, "outage:1");
    CHECK(!strcmp(announcements_select(&state, start).key, "jam:2"));
    announcements_remember(&state, "jam:2");
    CHECK(!announcements_select(&state, start).key[0]);
    memcpy(state.feed.entries[0].key, "jam:3", sizeof("jam:3"));
    CHECK(!strcmp(announcements_select(&state, start).key, "jam:3"));

    CHECK(!announcements_parse("{", 1, desktop, &state.feed));
    CHECK(!announcements_parse("{}", ANNOUNCEMENT_BYTES + 1, desktop, &state.feed));
    CHECK(!parse("{} ,\"expires_at\":\"2024-02-30T00:00:00Z\"", desktop, &state.feed));
    CHECK(state.feed.count == 2);

    const char empty[] = "{\"schema_version\":1,\"announcements\":[]}";
    CHECK(announcements_parse(empty, strlen(empty), desktop, &state.feed));
    CHECK(!state.feed.count);
}

int main(void) {
    targeting();
    lifecycle();
    return 0;
}
