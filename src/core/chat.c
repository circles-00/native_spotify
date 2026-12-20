#include "chat.h"
#include "browse.h"
#include "core.h"
#include "platform.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *json_str(yyjson_val *object, const char *key) {
    const char *value = yyjson_get_str(yyjson_obj_get(object, key));
    return value ? value : "";
}

static bool response_error(yyjson_val *root, char *error, size_t error_capacity) {
    const char *message = json_str(root, "error");

    if (!message[0]) {
        return false;
    }

    if (error && error_capacity) {
        copy_utf8(error, error_capacity, message);
    }

    return true;
}

static yyjson_doc *read_root(const char *json, size_t size, yyjson_val **root, char *error,
                             size_t error_capacity) {
    if (error && error_capacity) {
        error[0] = 0;
    }

    yyjson_doc *doc = json && size ? yyjson_read(json, size, 0) : NULL;
    *root = yyjson_doc_get_root(doc);

    if (!yyjson_is_obj(*root)) {
        if (error && error_capacity) {
            copy_utf8(error, error_capacity, "Unexpected response from Spotify Messages.");
        }

        yyjson_doc_free(doc);
        return NULL;
    }

    if (response_error(*root, error, error_capacity)) {
        yyjson_doc_free(doc);
        return NULL;
    }

    return doc;
}

bool chat_parse_status(const char *json, size_t size, char *error, size_t error_capacity) {
    yyjson_val *root;
    yyjson_doc *doc = read_root(json, size, &root, error, error_capacity);

    if (!doc) {
        return false;
    }

    yyjson_doc_free(doc);
    return true;
}

static void parse_message(yyjson_val *node, ChatMessage *out) {
    *out = (ChatMessage){0};
    copy_utf8(out->id, sizeof(out->id), json_str(node, "id"));
    copy_utf8(out->author, sizeof(out->author), json_str(node, "author"));
    copy_utf8(out->text, sizeof(out->text), json_str(node, "text"));
    out->mine = yyjson_get_bool(yyjson_obj_get(node, "mine"));
    out->event = yyjson_get_bool(yyjson_obj_get(node, "event"));
    out->time_ms = yyjson_get_uint(yyjson_obj_get(node, "time"));

    const char *uri = json_str(node, "uri");

    if (strlen(uri) < sizeof(out->uri)) {
        copy_utf8(out->uri, sizeof(out->uri), uri);
    }
}

ChatShareKind chat_share_kind(const char *uri) {
    static const struct {
        const char *prefix;
        ChatShareKind kind;
    } kinds[] = {
        {"spotify:track:", CHAT_SHARE_TRACK},       {"spotify:album:", CHAT_SHARE_ALBUM},
        {"spotify:playlist:", CHAT_SHARE_PLAYLIST}, {"spotify:artist:", CHAT_SHARE_ARTIST},
        {"spotify:episode:", CHAT_SHARE_EPISODE},   {"spotify:show:", CHAT_SHARE_SHOW},
    };

    if (!uri) {
        return CHAT_SHARE_NONE;
    }

    for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); ++i) {
        size_t length = strlen(kinds[i].prefix);

        if (!strncmp(uri, kinds[i].prefix, length) && spotify_id_valid(uri + length)) {
            return kinds[i].kind;
        }
    }

    return CHAT_SHARE_NONE;
}

void chat_message_label(const ChatMessage *message, char *out, size_t capacity) {
    static const char *const shared[] = {
        "Shared Spotify content", "Shared a song",     "Shared an album",  "Shared a playlist",
        "Shared an artist",       "Shared an episode", "Shared a podcast",
    };

    if (!out || !capacity) {
        return;
    }

    if (message->text[0]) {
        copy_utf8(out, capacity, message->text);
        return;
    }

    if (message->event) {
        copy_utf8(out, capacity, "Group update");
        return;
    }

    if (message->uri[0]) {
        copy_utf8(out, capacity, shared[chat_share_kind(message->uri)]);
        return;
    }

    copy_utf8(out, capacity, "View attachment in Spotify");
}

static void conversation_name(yyjson_val *row, ChatConversation *out) {
    copy_utf8(out->name, sizeof(out->name), json_str(row, "name"));

    if (out->name[0]) {
        return;
    }

    yyjson_val *users = yyjson_obj_get(row, "users");
    size_t index, count;
    yyjson_val *user;
    size_t used = 0;

    yyjson_arr_foreach(users, index, count, user) {
        const char *name = yyjson_get_str(user);

        if (!name || !name[0]) {
            continue;
        }

        int written = snprintf(out->name + used, sizeof(out->name) - used, "%s%s", used ? ", " : "", name);

        if (written < 0 || (size_t)written >= sizeof(out->name) - used) {
            break;
        }

        used += (size_t)written;
    }

    if (!out->name[0]) {
        copy_utf8(out->name, sizeof(out->name), "Conversation");
    }
}

static void conversation_preview(yyjson_val *row, ChatConversation *out) {
    if (out->request == 2) {
        copy_utf8(out->preview, sizeof(out->preview), "Message request");
        return;
    }

    if (out->request == 3) {
        copy_utf8(out->preview, sizeof(out->preview), "Request sent");
        return;
    }

    yyjson_val *last = yyjson_obj_get(row, "last");

    if (!yyjson_is_obj(last)) {
        copy_utf8(out->preview, sizeof(out->preview), "Conversation");
        return;
    }

    ChatMessage message;
    parse_message(last, &message);
    out->time_ms = message.time_ms;

    char label[160];
    chat_message_label(&message, label, sizeof(label));
    // NOTE: Long previews are cut on a UTF-8 boundary.
    size_t prefix = message.mine ? strlen("You: ") : 0;
    memcpy(out->preview, "You: ", prefix);
    copy_utf8(out->preview + prefix, sizeof(out->preview) - prefix, label);
}

bool chat_parse_inbox(const char *json, size_t size, ChatConversation *out, unsigned *count, char *error,
                      size_t error_capacity) {
    *count = 0;
    yyjson_val *root;
    yyjson_doc *doc = read_root(json, size, &root, error, error_capacity);

    if (!doc) {
        return false;
    }

    yyjson_val *rows = yyjson_obj_get(root, "chats");
    size_t index, total;
    yyjson_val *row;

    yyjson_arr_foreach(rows, index, total, row) {
        const char *id = json_str(row, "id");

        if (*count >= CHAT_LIMIT) {
            break;
        }

        if (!id[0] || strlen(id) >= CHAT_ID_CAPACITY) {
            continue;
        }

        ChatConversation *chat = &out[*count];
        *chat = (ChatConversation){0};
        copy_utf8(chat->id, sizeof(chat->id), id);
        copy_utf8(chat->image, sizeof(chat->image), json_str(row, "image"));
        const char *user = yyjson_get_str(yyjson_arr_get_first(yyjson_obj_get(row, "users")));
        copy_utf8(chat->user, sizeof(chat->user), user ? user : "");
        chat->group = yyjson_get_bool(yyjson_obj_get(row, "group"));
        chat->unread = yyjson_get_bool(yyjson_obj_get(row, "unread"));
        chat->request = (int)yyjson_get_int(yyjson_obj_get(row, "request"));
        conversation_name(row, chat);
        conversation_preview(row, chat);
        ++*count;
    }

    bool ok = yyjson_is_arr(rows);

    if (!ok && error && error_capacity) {
        copy_utf8(error, error_capacity, "Unexpected response from Spotify Messages.");
    }

    yyjson_doc_free(doc);
    return ok;
}

// NOTE: The inbox response also lists the people the user follows. A missing or malformed list
// yields zero people without failing the inbox.
unsigned chat_parse_people(const char *json, size_t size, ChatPerson *out, unsigned limit) {
    yyjson_val *root;
    yyjson_doc *doc = read_root(json, size, &root, NULL, 0);

    if (!doc) {
        return 0;
    }

    yyjson_val *rows = yyjson_obj_get(root, "following");
    size_t index, total;
    yyjson_val *row;
    unsigned count = 0;

    yyjson_arr_foreach(rows, index, total, row) {
        if (count >= limit) {
            break;
        }

        const char *user = json_str(row, "user");

        if (!browse_user_id_valid(user)) {
            continue;
        }

        ChatPerson *person = &out[count];
        *person = (ChatPerson){0};
        copy_utf8(person->user, sizeof(person->user), user);

        const char *name = json_str(row, "name");
        copy_utf8(person->name, sizeof(person->name), name[0] ? name : user);
        copy_utf8(person->image, sizeof(person->image), json_str(row, "image"));
        ++count;
    }

    yyjson_doc_free(doc);
    return count;
}

bool chat_parse_history(const char *json, size_t size, ChatMessage *out, unsigned *count, char *error,
                        size_t error_capacity) {
    *count = 0;
    yyjson_val *root;
    yyjson_doc *doc = read_root(json, size, &root, error, error_capacity);

    if (!doc) {
        return false;
    }

    yyjson_val *nodes = yyjson_obj_get(root, "messages");
    size_t total = yyjson_arr_size(nodes);
    size_t skip = total > CHAT_HISTORY_LIMIT ? total - CHAT_HISTORY_LIMIT : 0;
    size_t index, length;
    yyjson_val *node;

    // NOTE: The bridge sorts oldest first. Keep the newest messages when trimming.
    yyjson_arr_foreach(nodes, index, length, node) {
        if (index < skip || !json_str(node, "id")[0]) {
            continue;
        }

        parse_message(node, &out[*count]);
        ++*count;
    }

    bool ok = yyjson_is_arr(nodes);

    if (!ok && error && error_capacity) {
        copy_utf8(error, error_capacity, "Unexpected response from Spotify Messages.");
    }

    yyjson_doc_free(doc);
    return ok;
}

bool chat_parse_previews(const char *json, size_t size, ChatMessage *history, unsigned count) {
    yyjson_val *root;
    yyjson_doc *doc = read_root(json, size, &root, NULL, 0);

    if (!doc) {
        return false;
    }

    yyjson_val *items = yyjson_obj_get(root, "items");
    size_t index, total;
    yyjson_val *item;

    yyjson_arr_foreach(items, index, total, item) {
        const char *uri = json_str(item, "uri");

        for (unsigned i = 0; uri[0] && i < count; ++i) {
            ChatMessage *message = &history[i];

            if (strcmp(message->uri, uri) != 0) {
                continue;
            }

            const char *artwork = json_str(item, "artwork");
            copy_utf8(message->share_title, sizeof(message->share_title), json_str(item, "title"));
            copy_utf8(message->share_detail, sizeof(message->share_detail), json_str(item, "artist"));
            message->share_artwork[0] = 0;

            if (artwork_url_valid(artwork)) {
                copy_utf8(message->share_artwork, sizeof(message->share_artwork), artwork);
            }

            message->share_resolved = true;
        }
    }

    yyjson_doc_free(doc);
    return true;
}

static bool write_doc(yyjson_mut_doc *doc, char *out, size_t capacity) {
    size_t length = 0;
    char *body = yyjson_mut_write(doc, 0, &length);
    bool ok = body && length < capacity;

    if (ok) {
        memcpy(out, body, length + 1);
    }

    if (body) {
        platform_wipe(body, length);
        free(body);
    }

    yyjson_mut_doc_free(doc);
    return ok;
}

bool chat_request(const char *op, const char *id, const char *text, bool share, char *out, size_t capacity) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc || !out || !capacity) {
        yyjson_mut_doc_free(doc);
        return false;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_str(doc, root, "op", op);

    if (id && id[0]) {
        yyjson_mut_obj_add_str(doc, root, "id", id);
    }

    if (text && text[0]) {
        yyjson_mut_obj_add_str(doc, root, "text", text);
        yyjson_mut_obj_add_bool(doc, root, "share", share);
    }

    return write_doc(doc, out, capacity);
}

bool chat_preview_request(const char *const *uris, unsigned count, char *out, size_t capacity) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc || !out || !capacity || !count) {
        yyjson_mut_doc_free(doc);
        return false;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_str(doc, root, "op", "previews");

    yyjson_mut_val *list = yyjson_mut_obj_add_arr(doc, root, "uris");

    for (unsigned i = 0; i < count; ++i) {
        yyjson_mut_arr_add_str(doc, list, uris[i]);
    }

    return write_doc(doc, out, capacity);
}

bool chat_parse_id(const char *json, size_t size, char *out, size_t capacity, char *error,
                   size_t error_capacity) {
    yyjson_val *root;
    yyjson_doc *doc = read_root(json, size, &root, error, error_capacity);

    if (!doc) {
        return false;
    }

    const char *id = json_str(root, "id");
    bool ok = id[0] && strlen(id) < capacity;

    if (ok) {
        memcpy(out, id, strlen(id) + 1);
    } else if (error && error_capacity) {
        copy_utf8(error, error_capacity, "Couldn’t open this conversation.");
    }

    yyjson_doc_free(doc);
    return ok;
}

// NOTE: Mirrors the bridge's own check so the UI only offers names the bridge will accept.
bool chat_username_valid(const char *name) {
    size_t length = name ? strlen(name) : 0;

    if (!length || length > 128 || !strcmp(name, ".") || !strcmp(name, "..")) {
        return false;
    }

    for (size_t i = 0; i < length; ++i) {
        unsigned char ch = (unsigned char)name[i];

        if (ch <= ' ' || ch == 127 || strchr("/?#\\:%", ch)) {
            return false;
        }
    }

    return true;
}
