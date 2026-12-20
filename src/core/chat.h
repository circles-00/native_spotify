#ifndef NATIVE_CHAT_H
#define NATIVE_CHAT_H

#include "artwork.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// NOTE: Desktop Messages state. Message text stays in memory and is never written to disk.
#define CHAT_LIMIT 50
#define CHAT_HISTORY_LIMIT 100
#define CHAT_TEXT_CAPACITY 1024
#define CHAT_DRAFT_CAPACITY 1024
#define CHAT_ID_CAPACITY 256
#define CHAT_URI_CAPACITY 64
#define CHAT_PREVIEW_BATCH 8
#define CHAT_PEOPLE_LIMIT 200

typedef enum { CHAT_IDLE, CHAT_LOADING, CHAT_READY, CHAT_FAILED } ChatState;

typedef enum {
    CHAT_SHARE_NONE,
    CHAT_SHARE_TRACK,
    CHAT_SHARE_ALBUM,
    CHAT_SHARE_PLAYLIST,
    CHAT_SHARE_ARTIST,
    CHAT_SHARE_EPISODE,
    CHAT_SHARE_SHOW
} ChatShareKind;

typedef struct {
    char id[128];
    char author[128];
    char text[CHAT_TEXT_CAPACITY];
    char uri[CHAT_URI_CAPACITY];
    uint64_t time_ms;
    bool mine;
    bool event;
    bool share_resolved;
    char share_title[128];
    char share_detail[128];
    char share_artwork[ARTWORK_URL_CAPACITY];
} ChatMessage;

typedef struct {
    char id[CHAT_ID_CAPACITY];
    char name[128];
    char image[ARTWORK_IMAGE_URL_CAPACITY];
    char preview[160];
    char user[128];
    uint64_t time_ms;
    bool group;
    bool unread;
    int request;
} ChatConversation;

// NOTE: Someone the user follows, offered as a Share and New message recipient.
typedef struct {
    char user[128];
    char name[128];
    char image[ARTWORK_IMAGE_URL_CAPACITY];
} ChatPerson;

typedef struct {
    unsigned revision;
    ChatState inbox_state;
    ChatState history_state;
    char error[160];
    unsigned count;
    ChatConversation chats[CHAT_LIMIT];
    bool open;
    ChatConversation active;
    unsigned history_count;
    ChatMessage history[CHAT_HISTORY_LIMIT];
    bool sending;
    bool starting;
    char pending[CHAT_DRAFT_CAPACITY];
    char restore_draft[CHAT_DRAFT_CAPACITY];
    unsigned restore_revision;
    unsigned people_count;
    ChatPerson people[CHAT_PEOPLE_LIMIT];
} Chat;

bool chat_parse_inbox(const char *json, size_t size, ChatConversation *out, unsigned *count, char *error,
                      size_t error_capacity);
unsigned chat_parse_people(const char *json, size_t size, ChatPerson *out, unsigned limit);
bool chat_parse_history(const char *json, size_t size, ChatMessage *out, unsigned *count, char *error,
                        size_t error_capacity);
bool chat_parse_status(const char *json, size_t size, char *error, size_t error_capacity);
bool chat_parse_previews(const char *json, size_t size, ChatMessage *history, unsigned count);
bool chat_request(const char *op, const char *id, const char *text, bool share, char *out, size_t capacity);
bool chat_parse_id(const char *json, size_t size, char *out, size_t capacity, char *error,
                   size_t error_capacity);
bool chat_username_valid(const char *name);
bool chat_preview_request(const char *const *uris, unsigned count, char *out, size_t capacity);
ChatShareKind chat_share_kind(const char *uri);
void chat_message_label(const ChatMessage *message, char *out, size_t capacity);

#endif
