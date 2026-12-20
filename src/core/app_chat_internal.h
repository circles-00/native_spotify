#ifndef NATIVE_APP_CHAT_INTERNAL_H
#define NATIVE_APP_CHAT_INTERNAL_H

#include "app_chat.h"
#include "app_workers_internal.h"

enum { CHAT_OP_INBOX = 1, CHAT_OP_HISTORY, CHAT_OP_SEND, CHAT_OP_DIRECT, CHAT_OP_SHARE };

#define CHAT_INBOX_INTERVAL_MS 30000
#define CHAT_HISTORY_INTERVAL_MS 5000
#define CHAT_REQUEST_CAPACITY (CHAT_DRAFT_CAPACITY * 6 + CHAT_ID_CAPACITY + 64)
#define CHAT_PREVIEW_CACHE 64

typedef struct {
    char uri[CHAT_URI_CAPACITY];
    char title[128];
    char detail[128];
    char artwork[ARTWORK_URL_CAPACITY];
} ChatPreview;

typedef struct {
    bool visible;
    bool busy;
    unsigned generation;
    uint64_t next_ms;
    char outgoing[CHAT_DRAFT_CAPACITY];
    char target_chat[CHAT_ID_CAPACITY];
    char target_user[128];
    char target_name[128];
    char target_image[ARTWORK_IMAGE_URL_CAPACITY];
    char share_uri[CHAT_URI_CAPACITY];
    bool sharing;
    unsigned pending_before;
    unsigned send_checks;
    char seen_id[128];
    ChatPreview previews[CHAT_PREVIEW_CACHE];
    unsigned preview_next;
    ChatCall call;
    ChatRelease release;
} ChatRuntime;

// NOTE: Both are guarded by platform_lock. Only an operation code enters the worker queue, never text.
extern Chat app_chat;
extern ChatRuntime app_chat_runtime;

unsigned chat_job_op(const Job *job);
unsigned chat_job_generation(const Job *job);
char *chat_transport(const char *request);
void chat_release(char *response);
bool chat_available_locked(void);
bool chat_current_locked(const Job *job);
void chat_finish_locked(const Job *job, const char *error);
unsigned chat_mine_matching_locked(const char *text);
Job chat_job_locked(unsigned op);

#endif
