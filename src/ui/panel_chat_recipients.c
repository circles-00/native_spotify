#include "panel_chat.h"

#include <ctype.h>
#include <string.h>

// NOTE: Reads one UTF-8 code point and lowercases ASCII, Latin-1, and Cyrillic letters, so
// display names like "Борис" match a lowercase query.
static unsigned folded(const char *text, size_t *used) {
    const unsigned char *bytes = (const unsigned char *)text;

    if (bytes[0] < 0x80) {
        *used = 1;
        return (unsigned)tolower(bytes[0]);
    }

    if ((bytes[0] & 0xE0) != 0xC0 || (bytes[1] & 0xC0) != 0x80) {
        *used = 1;
        return bytes[0];
    }

    *used = 2;
    unsigned point = ((bytes[0] & 0x1Fu) << 6) | (bytes[1] & 0x3Fu);

    if ((point >= 0xC0 && point <= 0xDE && point != 0xD7) || (point >= 0x410 && point <= 0x42F)) {
        return point + 0x20;
    }

    if (point >= 0x400 && point <= 0x40F) {
        return point + 0x50;
    }

    return point;
}

static bool starts_with(const char *text, const char *query) {
    while (*query) {
        if (!*text) {
            return false;
        }

        size_t text_used = 0;
        size_t query_used = 0;

        if (folded(text, &text_used) != folded(query, &query_used)) {
            return false;
        }

        text += text_used;
        query += query_used;
    }

    return true;
}

static bool contains(const char *text, const char *query) {
    if (!query[0]) {
        return true;
    }

    for (const char *start = text; *start; ++start) {
        if (starts_with(start, query)) {
            return true;
        }
    }

    return false;
}

static bool listed(const ChatRecipient *out, unsigned count, const char *user) {
    for (unsigned i = 0; user[0] && i < count; ++i) {
        if (!out[i].group && !out[i].exact && !strcmp(out[i].user, user)) {
            return true;
        }
    }

    return false;
}

static bool add(ChatRecipient *out, unsigned *count, unsigned limit, const ChatRecipient *row,
                const char *query) {
    if (*count >= limit) {
        return false;
    }

    if (!contains(row->name, query) && !contains(row->user, query)) {
        return true;
    }

    out[(*count)++] = *row;
    return true;
}

// NOTE: Recent conversations come first, then friends from Listening Activity, then people the
// user follows. A query that is a valid username and matches nobody becomes an exact-username
// row, so sending to someone new still works.
unsigned chat_recipients(const View *view, const Chat *chat, const char *query, bool groups,
                         ChatRecipient *out, unsigned limit) {
    unsigned count = 0;
    query = query ? query : "";

    if (limit && chat_username_valid(query)) {
        out[count] = (ChatRecipient){.exact = true};
        copy_utf8(out[count].user, sizeof(out[count].user), query);
        copy_utf8(out[count].name, sizeof(out[count].name), query);
        ++count;
    }

    for (unsigned i = 0; i < chat->count; ++i) {
        const ChatConversation *conversation = &chat->chats[i];

        if ((conversation->group && !groups) || conversation->request == 2) {
            continue;
        }

        ChatRecipient row = {.group = conversation->group, .recent = true};
        copy_utf8(row.chat_id, sizeof(row.chat_id), conversation->id);
        copy_utf8(row.user, sizeof(row.user), conversation->group ? "" : conversation->user);
        copy_utf8(row.name, sizeof(row.name), conversation->name);
        copy_utf8(row.image, sizeof(row.image), conversation->image);

        if (!row.group && listed(out, count, row.user)) {
            continue;
        }

        if (!add(out, &count, limit, &row, query)) {
            return count;
        }
    }

    for (unsigned i = 0; i < view->friends.count; ++i) {
        const FriendActivity *friend_entry = &view->friends.items[i];
        ChatRecipient row = {0};

        if (!friends_profile_id(friend_entry, row.user, sizeof(row.user)) || listed(out, count, row.user)) {
            continue;
        }

        copy_utf8(row.name, sizeof(row.name),
                  friend_entry->user_name[0] ? friend_entry->user_name : row.user);
        copy_utf8(row.image, sizeof(row.image), friend_entry->user_image);

        if (!add(out, &count, limit, &row, query)) {
            return count;
        }
    }

    // NOTE: Then everyone the user follows, so friends without a conversation or visible
    // listening activity can still be found by display name.
    for (unsigned i = 0; i < chat->people_count; ++i) {
        const ChatPerson *person = &chat->people[i];

        if (listed(out, count, person->user)) {
            continue;
        }

        ChatRecipient row = {0};
        copy_utf8(row.user, sizeof(row.user), person->user);
        copy_utf8(row.name, sizeof(row.name), person->name);
        copy_utf8(row.image, sizeof(row.image), person->image);

        if (!add(out, &count, limit, &row, query)) {
            return count;
        }
    }

    // NOTE: Drop the exact row once anyone else matches the query.
    if (count > 1 && out[0].exact) {
        memmove(out, out + 1, (count - 1) * sizeof(*out));
        --count;
    }

    return count;
}
