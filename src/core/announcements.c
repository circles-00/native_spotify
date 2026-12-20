#include "announcements.h"
#include "yyjson.h"

#include <stdio.h>
#include <string.h>

static bool fields(yyjson_val *object, const char *allowed) {
    if (!yyjson_is_obj(object)) {
        return false;
    }

    size_t i, count;
    yyjson_val *key, *value;

    yyjson_obj_foreach(object, i, count, key, value) {
        const char *name = yyjson_get_str(key);
        size_t length = yyjson_get_len(key);
        char pattern[48];

        if (!length || length + 3 > sizeof(pattern) || strlen(name) != length || strchr(name, ' ')) {
            return false;
        }

        snprintf(pattern, sizeof(pattern), " %s ", name);

        if (!strstr(allowed, pattern) || yyjson_obj_get(object, name) != value) {
            return false;
        }
    }

    return true;
}

static const char *plain(yyjson_val *value, size_t limit) {
    const char *s = yyjson_get_str(value);

    if (!s || !*s || yyjson_get_len(value) > limit || strlen(s) != yyjson_get_len(value)) {
        return NULL;
    }

    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        if (*p < 32 || *p == 127) {
            return NULL;
        }
    }

    return s;
}

static int64_t version(const char *s) {
    if (!s) {
        return -1;
    }

    int64_t result = 0;

    for (int i = 0; i < 3; ++i) {
        if (*s < '0' || *s > '9') {
            return -1;
        }

        int part = 0;

        while (*s >= '0' && *s <= '9') {
            part = part * 10 + (*s++ - '0');

            if (part > 99999) {
                return -1;
            }
        }

        result = result * 100000 + part;

        if (i < 2 && *s++ != '.') {
            return -1;
        }
    }

    return *s ? -1 : result;
}

static bool includes(yyjson_val *list, const char *actual) {
    if (!list) {
        return true;
    }

    size_t i, count;
    yyjson_val *item;
    bool found = false;

    yyjson_arr_foreach(list, i, count, item) {
        const char *name = plain(item, 32);

        if (!name) {
            return false;
        }

        found |= strcmp(name, actual) == 0;
    }

    return found;
}

static bool matches(yyjson_val *rule, AnnouncementTarget target) {
    if (!rule) {
        return true;
    }

    if (!fields(rule, " platforms architectures min_version max_version_exclusive ")) {
        return false;
    }

    yyjson_val *minimum = yyjson_obj_get(rule, "min_version");
    yyjson_val *maximum = yyjson_obj_get(rule, "max_version_exclusive");
    int64_t current = version(target.version);
    int64_t low = minimum ? version(plain(minimum, 17)) : 0;
    int64_t high = maximum ? version(plain(maximum, 17)) : INT64_MAX;

    return low >= 0 && current >= low && current < high &&
           includes(yyjson_obj_get(rule, "platforms"), target.platform) &&
           includes(yyjson_obj_get(rule, "architectures"), target.architecture);
}

// UTC calendar dates, independent of the device time zone and daylight saving.
static int64_t timestamp(yyjson_val *value) {
    const char *s = plain(value, 20);
    const char *format = "0000-00-00T00:00:00Z";

    if (!s || strlen(s) != 20) {
        return -1;
    }

    for (int i = 0; i < 20; ++i) {
        if (format[i] == '0' ? s[i] < '0' || s[i] > '9' : s[i] != format[i]) {
            return -1;
        }
    }

    int year, month, day, hour, minute, second;

    if (sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2dZ", &year, &month, &day, &hour, &minute, &second) != 6 ||
        year < 1970 || month < 1 || month > 12 || hour > 23 || minute > 59 || second > 59) {
        return -1;
    }

    int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    if (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) {
        days[1]++;
    }

    if (day < 1 || day > days[month - 1]) {
        return -1;
    }

    int y = year - 1;
    int64_t total = (year - 1970) * 365 + y / 4 - y / 100 + y / 400 - 477 + day - 1;

    for (int i = 1; i < month; ++i) {
        total += days[i - 1];
    }

    return total * 86400 + hour * 3600 + minute * 60 + second;
}

static bool parse_entry(yyjson_val *item, Announcement *entry) {
    if (!fields(item, " id revision title message severity dismissible target starts_at expires_at ")) {
        return false;
    }

    const char *id = plain(yyjson_obj_get(item, "id"), 60);
    yyjson_val *revision = yyjson_obj_get(item, "revision");
    const char *title = plain(yyjson_obj_get(item, "title"), sizeof(entry->title) - 1);
    const char *message = plain(yyjson_obj_get(item, "message"), sizeof(entry->message) - 1);
    const char *severity = plain(yyjson_obj_get(item, "severity"), 8);
    yyjson_val *dismiss = yyjson_obj_get(item, "dismissible");
    yyjson_val *start = yyjson_obj_get(item, "starts_at");

    if (!id ||
        strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") != strlen(id) ||
        !yyjson_is_uint(revision) || !yyjson_get_uint(revision) || yyjson_get_uint(revision) > UINT32_MAX ||
        !title || !message || !severity || (dismiss && !yyjson_is_bool(dismiss))) {
        return false;
    }

    if (!strcmp(severity, "critical")) {
        entry->severity = NOTICE_CRITICAL;
    } else if (!strcmp(severity, "warning")) {
        entry->severity = NOTICE_WARNING;
    } else if (strcmp(severity, "info")) {
        return false;
    }

    snprintf(entry->key, sizeof(entry->key), "%s:%u", id, (unsigned)yyjson_get_uint(revision));
    memcpy(entry->title, title, strlen(title) + 1);
    memcpy(entry->message, message, strlen(message) + 1);
    entry->dismissible = !dismiss || yyjson_get_bool(dismiss);
    entry->start = start ? timestamp(start) : 0;
    entry->end = timestamp(yyjson_obj_get(item, "expires_at"));

    return entry->start >= 0 && entry->end > entry->start;
}

bool announcements_parse(const char *data, size_t size, AnnouncementTarget target, AnnouncementFeed *out) {
    if (!data || !size || size > ANNOUNCEMENT_BYTES) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(data, size, 0);
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *schema = yyjson_obj_get(root, "schema_version");
    yyjson_val *items = yyjson_obj_get(root, "announcements");
    bool ok = fields(root, " schema_version announcements ") && yyjson_is_uint(schema) &&
              yyjson_get_uint(schema) == 1 && yyjson_is_arr(items) &&
              yyjson_arr_size(items) <= ANNOUNCEMENT_LIMIT;
    AnnouncementFeed feed = {0};

    if (ok) {
        size_t i, count;
        yyjson_val *item;

        yyjson_arr_foreach(items, i, count, item) {
            Announcement entry = {0};

            if (!parse_entry(item, &entry)) {
                ok = false;
                break;
            }

            if (matches(yyjson_obj_get(item, "target"), target)) {
                feed.entries[feed.count++] = entry;
            }
        }
    }

    yyjson_doc_free(doc);

    if (ok) {
        *out = feed;
    }

    return ok;
}

static bool dismissed(const Announcements *state, const char *key) {
    for (size_t i = 0; i < state->count; ++i) {
        if (!strcmp(key, state->dismissed[i])) {
            return true;
        }
    }

    return false;
}

void announcements_remember(Announcements *state, const char *key) {
    if (dismissed(state, key) || !*key || strlen(key) >= ANNOUNCEMENT_KEY) {
        return;
    }

    if (state->count == sizeof(state->dismissed) / sizeof(state->dismissed[0])) {
        --state->count;
        memmove(state->dismissed, state->dismissed + 1, state->count * sizeof(state->dismissed[0]));
    }

    memcpy(state->dismissed[state->count++], key, strlen(key) + 1);
}

Announcement announcements_select(Announcements *state, int64_t now) {
    Announcement selected = {0};
    state->next_change = INT64_MAX;

    for (size_t i = 0; i < state->feed.count; ++i) {
        const Announcement *entry = &state->feed.entries[i];

        if (now >= entry->end || dismissed(state, entry->key)) {
            continue;
        }

        int64_t change = now < entry->start ? entry->start : entry->end;

        if (change < state->next_change) {
            state->next_change = change;
        }

        if (now >= entry->start && (!selected.key[0] || entry->severity > selected.severity)) {
            selected = *entry;
        }
    }

    return selected;
}
