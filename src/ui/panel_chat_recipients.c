#include "panel_chat.h"

#include <ctype.h>
#include <string.h>

static bool contains(const char *text, const char *query) {
    size_t length = strlen(query);

    if (!length) {
        return true;
    }

    for (const char *start = text; *start; ++start) {
        size_t i = 0;

        while (i < length && start[i] &&
               tolower((unsigned char)start[i]) == tolower((unsigned char)query[i])) {
            ++i;
        }

        if (i == length) {
            return true;
        }
    }

    return false;
}

static bool listed(const ChatRecipient *out, unsigned count, const char *user) {
    for (unsigned i = 0; user[0] && i < count; ++i) {
        if (!out[i].group && !strcmp(out[i].user, user)) {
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

// NOTE: Recent conversations come first, then friends from Listening Activity. A query that is a
// valid username and matches nobody becomes an exact-username row at the top.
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

    // NOTE: Drop the exact row when that person is already listed by name.
    if (count && out[0].exact && listed(out + 1, count - 1, out[0].user)) {
        memmove(out, out + 1, (count - 1) * sizeof(*out));
        --count;
    }

    return count;
}
