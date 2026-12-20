#include "app_chat_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HAVE_SPOTIFY_BRIDGE
extern char *spotify_bridge_messages(const char *request);
extern void spotify_bridge_free_string(char *response);
#endif

#define CHAT_OP_BITS 3u
#define CHAT_OP_MASK ((1u << CHAT_OP_BITS) - 1u)

unsigned chat_job_op(const Job *job) {
    return job->value & CHAT_OP_MASK;
}

unsigned chat_job_generation(const Job *job) {
    return job->value >> CHAT_OP_BITS;
}

Chat app_chat;
ChatRuntime app_chat_runtime;

static char *bridge_call(const char *request) {
#ifdef HAVE_SPOTIFY_BRIDGE
    if (bridge_connect(NULL, 0, NULL)) {
        return spotify_bridge_messages(request);
    }
#else
    (void)request;
#endif

    return NULL;
}

static void bridge_release(char *response) {
#ifdef HAVE_SPOTIFY_BRIDGE
    if (response) {
        spotify_bridge_free_string(response);
    }
#else
    (void)response;
#endif
}

void app_chat_set_transport(ChatCall call, ChatRelease release) {
    platform_lock();
    app_chat_runtime.call = call;
    app_chat_runtime.release = release;
    platform_unlock();
}

char *chat_transport(const char *request) {
    platform_lock();
    ChatCall call = app_chat_runtime.call ? app_chat_runtime.call : bridge_call;
    platform_unlock();
    return call(request);
}

void chat_release(char *response) {
    if (!response) {
        return;
    }

    platform_lock();
    ChatRelease free_response = app_chat_runtime.release ? app_chat_runtime.release : bridge_release;
    platform_unlock();

    platform_wipe(response, strlen(response));
    free_response(response);
}

bool chat_available_locked(void) {
    return friends_available() && app_state.view.friends.connected && !app_state.shutting_down;
}

bool app_chat_available(void) {
    platform_lock();
    bool available = chat_available_locked();
    platform_unlock();
    return available;
}

void app_chat_clear_locked(void) {
    unsigned revision = app_chat.revision + 1;
    platform_wipe(&app_chat, sizeof(app_chat));
    app_chat.revision = revision;

    ChatCall call = app_chat_runtime.call;
    ChatRelease free_response = app_chat_runtime.release;
    bool visible = app_chat_runtime.visible;
    unsigned generation = app_chat_runtime.generation + 1;
    platform_wipe(&app_chat_runtime, sizeof(app_chat_runtime));
    app_chat_runtime.call = call;
    app_chat_runtime.release = free_response;
    app_chat_runtime.visible = visible;
    app_chat_runtime.generation = generation;
}

Job chat_job_locked(unsigned op) {
    app_chat_runtime.busy = true;
    return (Job){.action = ACTION_CHAT,
                 .value = (app_chat_runtime.generation << CHAT_OP_BITS) | op,
                 .session = app_state.view.session_revision};
}

static Job view_job_locked(void) {
    if (app_chat.open) {
        app_chat.history_state = app_chat.history_count ? app_chat.history_state : CHAT_LOADING;
        return chat_job_locked(CHAT_OP_HISTORY);
    }

    app_chat.inbox_state = app_chat.count ? app_chat.inbox_state : CHAT_LOADING;
    return chat_job_locked(CHAT_OP_INBOX);
}

static void submit(Job job) {
    if (!app_submit(job)) {
        platform_lock();

        if (chat_job_generation(&job) == app_chat_runtime.generation) {
            app_chat_runtime.busy = false;
            app_chat.starting = false;
            copy_utf8(app_chat.error, sizeof(app_chat.error), "Could not reach Spotify Messages.");
            ++app_chat.revision;
        }

        if (chat_job_op(&job) == CHAT_OP_SHARE) {
            app_chat_runtime.sharing = false;
        }

        platform_unlock();
    }

    app_wake();
}

void app_chat_visible(bool visible) {
    platform_lock();
    bool shown = visible && !app_chat_runtime.visible && chat_available_locked();
    app_chat_runtime.visible = visible;
    Job job = {0};

    if (shown) {
        app_chat.error[0] = 0;
        job = view_job_locked();
        ++app_chat.revision;
    }

    platform_unlock();

    if (shown) {
        submit(job);
    }
}

void app_chat_open(unsigned index) {
    platform_lock();

    if (index >= app_chat.count || !chat_available_locked()) {
        platform_unlock();
        return;
    }

    app_chat.active = app_chat.chats[index];
    app_chat.open = true;
    platform_wipe(app_chat.history, sizeof(app_chat.history));
    app_chat.history_count = 0;
    app_chat.history_state = CHAT_LOADING;
    app_chat.error[0] = 0;
    app_chat.sending = false;
    platform_wipe(app_chat.pending, sizeof(app_chat.pending));
    app_chat_runtime.seen_id[0] = 0;
    ++app_chat_runtime.generation;
    Job job = chat_job_locked(CHAT_OP_HISTORY);
    ++app_chat.revision;
    platform_unlock();

    submit(job);
}

void app_chat_back(void) {
    platform_lock();

    if (!app_chat.open) {
        platform_unlock();
        return;
    }

    app_chat.open = false;
    platform_wipe(app_chat.history, sizeof(app_chat.history));
    platform_wipe(app_chat.pending, sizeof(app_chat.pending));
    app_chat.history_count = 0;
    app_chat.history_state = CHAT_IDLE;
    app_chat.sending = false;
    app_chat.error[0] = 0;
    ++app_chat_runtime.generation;
    bool online = chat_available_locked();
    Job job = online ? view_job_locked() : (Job){0};
    ++app_chat.revision;
    platform_unlock();

    if (online) {
        submit(job);
    }
}

void app_chat_refresh(void) {
    platform_lock();

    if (!chat_available_locked()) {
        platform_unlock();
        return;
    }

    app_chat.error[0] = 0;
    ++app_chat_runtime.generation;
    Job job = view_job_locked();
    ++app_chat.revision;
    platform_unlock();

    submit(job);
}

unsigned chat_mine_matching_locked(const char *text) {
    unsigned matches = 0;

    for (unsigned i = 0; i < app_chat.history_count; ++i) {
        if (app_chat.history[i].mine && !strcmp(app_chat.history[i].text, text)) {
            ++matches;
        }
    }

    return matches;
}

bool app_chat_send(const char *text) {
    while (text && (*text == ' ' || *text == '\n' || *text == '\t')) {
        ++text;
    }

    size_t length = text ? strlen(text) : 0;

    while (length && (text[length - 1] == ' ' || text[length - 1] == '\n' || text[length - 1] == '\t')) {
        --length;
    }

    if (!length || length >= CHAT_DRAFT_CAPACITY) {
        return false;
    }

    platform_lock();

    if (!chat_available_locked() || !app_chat.open || app_chat.sending || app_chat.pending[0] ||
        app_chat.active.request == 2) {
        platform_unlock();
        return false;
    }

    memcpy(app_chat.pending, text, length);
    app_chat.pending[length] = 0;
    memcpy(app_chat_runtime.outgoing, app_chat.pending, length + 1);
    app_chat.sending = true;
    app_chat.error[0] = 0;
    app_chat_runtime.pending_before = chat_mine_matching_locked(app_chat.pending);
    app_chat_runtime.send_checks = 0;
    Job job = chat_job_locked(CHAT_OP_SEND);
    ++app_chat.revision;
    platform_unlock();

    submit(job);
    return true;
}

bool app_chat_start(const char *user, const char *name, const char *image) {
    if (!chat_username_valid(user)) {
        return false;
    }

    platform_lock();

    if (!chat_available_locked() || app_chat.starting) {
        platform_unlock();
        return false;
    }

    // NOTE: An existing one-to-one conversation opens directly without asking Spotify.
    for (unsigned i = 0; i < app_chat.count; ++i) {
        if (!app_chat.chats[i].group && !strcmp(app_chat.chats[i].user, user)) {
            platform_unlock();
            app_chat_open(i);
            return true;
        }
    }

    copy_utf8(app_chat_runtime.target_user, sizeof(app_chat_runtime.target_user), user);
    copy_utf8(app_chat_runtime.target_name, sizeof(app_chat_runtime.target_name),
              name && name[0] ? name : user);
    copy_utf8(app_chat_runtime.target_image, sizeof(app_chat_runtime.target_image), image ? image : "");
    app_chat.starting = true;
    app_chat.error[0] = 0;
    ++app_chat_runtime.generation;
    Job job = chat_job_locked(CHAT_OP_DIRECT);
    ++app_chat.revision;
    platform_unlock();

    submit(job);
    return true;
}

bool app_chat_share(const char *chat_id, const char *user, const char *name, const char *uri) {
    bool has_chat = chat_id && chat_id[0] && strlen(chat_id) < CHAT_ID_CAPACITY;

    if (chat_share_kind(uri) == CHAT_SHARE_NONE || (!has_chat && !chat_username_valid(user))) {
        return false;
    }

    platform_lock();

    if (!chat_available_locked() || app_chat_runtime.sharing) {
        platform_unlock();
        return false;
    }

    copy_utf8(app_chat_runtime.target_chat, sizeof(app_chat_runtime.target_chat), has_chat ? chat_id : "");
    copy_utf8(app_chat_runtime.target_user, sizeof(app_chat_runtime.target_user), has_chat ? "" : user);
    copy_utf8(app_chat_runtime.target_name, sizeof(app_chat_runtime.target_name), name ? name : "");
    copy_utf8(app_chat_runtime.share_uri, sizeof(app_chat_runtime.share_uri), uri);
    app_chat_runtime.sharing = true;
    Job job = chat_job_locked(CHAT_OP_SHARE);
    platform_unlock();

    submit(job);
    return true;
}

void app_chat_prefetch(void) {
    platform_lock();

    bool load = chat_available_locked() && !app_chat.count && !app_chat_runtime.busy && !app_chat.open;
    Job job = load ? chat_job_locked(CHAT_OP_INBOX) : (Job){0};

    if (load) {
        app_chat.inbox_state = CHAT_LOADING;
        ++app_chat.revision;
    }

    platform_unlock();

    if (load) {
        submit(job);
    }
}

bool app_chat_copy(Chat *out, unsigned *known_revision) {
    platform_lock();

    if (app_chat.revision == *known_revision) {
        platform_unlock();
        return false;
    }

    memcpy(out, &app_chat, sizeof(*out));
    *known_revision = app_chat.revision;
    platform_unlock();
    return true;
}

bool app_chat_poll_locked(uint64_t now, uint64_t *deadline, Job *job) {
    if (!app_chat_runtime.visible || app_chat_runtime.busy || !chat_available_locked()) {
        return false;
    }

    if (now >= app_chat_runtime.next_ms) {
        *job = view_job_locked();
        return true;
    }

    if (app_chat_runtime.next_ms < *deadline) {
        *deadline = app_chat_runtime.next_ms;
    }

    return false;
}

bool chat_current_locked(const Job *job) {
    return chat_job_generation(job) == app_chat_runtime.generation &&
           job->session == app_state.view.session_revision && chat_available_locked();
}

void chat_finish_locked(const Job *job, const char *error) {
    if (chat_job_generation(job) != app_chat_runtime.generation) {
        return;
    }

    app_chat_runtime.busy = false;
    app_chat_runtime.next_ms =
        platform_milliseconds() + (app_chat.open ? CHAT_HISTORY_INTERVAL_MS : CHAT_INBOX_INTERVAL_MS);

    if (error && error[0]) {
        copy_utf8(app_chat.error, sizeof(app_chat.error), error);
    }

    ++app_chat.revision;
}
