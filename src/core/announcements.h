#ifndef NATIVE_ANNOUNCEMENTS_H
#define NATIVE_ANNOUNCEMENTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ANNOUNCEMENT_LIMIT 32
#define ANNOUNCEMENT_BYTES 65536
#define ANNOUNCEMENT_KEY 80

typedef enum { NOTICE_INFO, NOTICE_WARNING, NOTICE_CRITICAL } NoticeSeverity;

typedef struct {
    char key[ANNOUNCEMENT_KEY];
    char title[81];
    char message[201];
    NoticeSeverity severity;
    bool dismissible;
    int64_t start;
    int64_t end;
} Announcement;

typedef struct {
    Announcement entries[ANNOUNCEMENT_LIMIT];
    size_t count;
} AnnouncementFeed;

typedef struct {
    const char *platform;
    const char *architecture;
    const char *version;
} AnnouncementTarget;

typedef struct {
    AnnouncementFeed feed;
    char dismissed[64][ANNOUNCEMENT_KEY];
    size_t count;
    int64_t next_change;
    uint64_t refresh_ms;
    bool loaded;
} Announcements;

bool announcements_parse(const char *data, size_t size, AnnouncementTarget target, AnnouncementFeed *out);
Announcement announcements_select(Announcements *state, int64_t now);
void announcements_remember(Announcements *state, const char *key);

#endif
