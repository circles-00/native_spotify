#include "app_chat_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void reconcile_pending_locked(void) {
    if (!app_chat.pending[0] || app_chat.sending) {
        return;
    }

    if (chat_mine_matching_locked(app_chat.pending) > app_chat_runtime.pending_before) {
        platform_wipe(app_chat.pending, sizeof(app_chat.pending));
        return;
    }

    if (++app_chat_runtime.send_checks < 3) {
        return;
    }

    copy_utf8(app_chat.error, sizeof(app_chat.error),
              "Delivery unconfirmed. Refresh the conversation before sending again.");
    memcpy(app_chat.restore_draft, app_chat.pending, sizeof(app_chat.restore_draft));
    ++app_chat.restore_revision;
    platform_wipe(app_chat.pending, sizeof(app_chat.pending));
}

static void apply_cache_locked(ChatMessage *history, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        for (unsigned j = 0; history[i].uri[0] && j < CHAT_PREVIEW_CACHE; ++j) {
            const ChatPreview *preview = &app_chat_runtime.previews[j];

            if (strcmp(preview->uri, history[i].uri) != 0) {
                continue;
            }

            copy_utf8(history[i].share_title, sizeof(history[i].share_title), preview->title);
            copy_utf8(history[i].share_detail, sizeof(history[i].share_detail), preview->detail);
            copy_utf8(history[i].share_artwork, sizeof(history[i].share_artwork), preview->artwork);
            history[i].share_resolved = true;
            break;
        }
    }
}

static void remember_preview_locked(const ChatMessage *message) {
    for (unsigned j = 0; j < CHAT_PREVIEW_CACHE; ++j) {
        if (!strcmp(app_chat_runtime.previews[j].uri, message->uri)) {
            return;
        }
    }

    ChatPreview *slot = &app_chat_runtime.previews[app_chat_runtime.preview_next++ % CHAT_PREVIEW_CACHE];
    copy_utf8(slot->uri, sizeof(slot->uri), message->uri);
    copy_utf8(slot->title, sizeof(slot->title), message->share_title);
    copy_utf8(slot->detail, sizeof(slot->detail), message->share_detail);
    copy_utf8(slot->artwork, sizeof(slot->artwork), message->share_artwork);
}

static void run_inbox(const Job *job) {
    char request[64];
    char error[160] = "Spotify Messages is unavailable.";
    unsigned count = 0;
    unsigned people_count = 0;
    ChatConversation *rows = calloc(CHAT_LIMIT, sizeof(*rows));
    ChatPerson *people = calloc(CHAT_PEOPLE_LIMIT, sizeof(*people));
    char *response = rows && people && chat_request("inbox", NULL, NULL, false, request, sizeof(request))
                         ? chat_transport(request)
                         : NULL;
    bool ok = response && chat_parse_inbox(response, strlen(response), rows, &count, error, sizeof(error));

    if (ok) {
        people_count = chat_parse_people(response, strlen(response), people, CHAT_PEOPLE_LIMIT);
    }

    chat_release(response);

    platform_lock();
    bool current = chat_current_locked(job) && !app_chat.open;

    if (current && ok) {
        memcpy(app_chat.chats, rows, count * sizeof(*rows));
        app_chat.count = count;

        // NOTE: Keep the last known list when this refresh could not load it.
        if (people_count) {
            memcpy(app_chat.people, people, people_count * sizeof(*people));
            app_chat.people_count = people_count;
        }

        app_chat.inbox_state = CHAT_READY;
        app_chat.error[0] = 0;
    } else if (current) {
        app_chat.inbox_state = app_chat.count ? CHAT_READY : CHAT_FAILED;
    }

    chat_finish_locked(job, current && !ok ? error : NULL);
    platform_unlock();

    if (rows) {
        platform_wipe(rows, CHAT_LIMIT * sizeof(*rows));
        free(rows);
    }

    free(people);
    app_wake();
}

static void mark_seen(const Job *job, const char *id) {
    char request[CHAT_ID_CAPACITY + 64];

    if (!chat_request("seen", id, NULL, false, request, sizeof(request))) {
        return;
    }

    char *response = chat_transport(request);
    bool ok = response && chat_parse_status(response, strlen(response), NULL, 0);
    chat_release(response);

    if (!ok) {
        return;
    }

    platform_lock();

    for (unsigned i = 0; i < app_chat.count; ++i) {
        if (!strcmp(app_chat.chats[i].id, id)) {
            app_chat.chats[i].unread = false;
        }
    }

    if (chat_job_generation(job) == app_chat_runtime.generation && !strcmp(app_chat.active.id, id)) {
        app_chat.active.unread = false;
    }

    ++app_chat.revision;
    platform_unlock();
    app_wake();
}

static void resolve_previews(const Job *job, char uris[][CHAT_URI_CAPACITY], unsigned count) {
    ChatMessage *found = calloc(CHAT_PREVIEW_BATCH, sizeof(*found));

    for (unsigned first = 0; found && first < count; first += CHAT_PREVIEW_BATCH) {
        unsigned batch = count - first < CHAT_PREVIEW_BATCH ? count - first : CHAT_PREVIEW_BATCH;
        const char *list[CHAT_PREVIEW_BATCH];
        char request[CHAT_PREVIEW_BATCH * (CHAT_URI_CAPACITY + 8) + 64];

        for (unsigned i = 0; i < batch; ++i) {
            list[i] = uris[first + i];
            found[i] = (ChatMessage){0};
            copy_utf8(found[i].uri, sizeof(found[i].uri), uris[first + i]);
        }

        char *response =
            chat_preview_request(list, batch, request, sizeof(request)) ? chat_transport(request) : NULL;
        bool ok = response && chat_parse_previews(response, strlen(response), found, batch);
        chat_release(response);

        if (!ok) {
            break;
        }

        platform_lock();

        for (unsigned i = 0; i < batch; ++i) {
            if (found[i].share_resolved) {
                remember_preview_locked(&found[i]);
            }
        }

        if (chat_job_generation(job) == app_chat_runtime.generation && app_chat.open) {
            apply_cache_locked(app_chat.history, app_chat.history_count);
            ++app_chat.revision;
        }

        platform_unlock();
        app_wake();
    }

    free(found);
}

static void run_history(const Job *job, const char *id) {
    char request[CHAT_ID_CAPACITY + 64];
    char error[160] = "Spotify Messages is unavailable.";
    char missing[CHAT_PREVIEW_BATCH * 2][CHAT_URI_CAPACITY];
    unsigned missing_count = 0;
    unsigned count = 0;
    ChatMessage *messages = calloc(CHAT_HISTORY_LIMIT, sizeof(*messages));
    char *response = messages && chat_request("history", id, NULL, false, request, sizeof(request))
                         ? chat_transport(request)
                         : NULL;
    bool ok =
        response && chat_parse_history(response, strlen(response), messages, &count, error, sizeof(error));
    chat_release(response);

    platform_lock();
    bool current = chat_current_locked(job) && app_chat.open && !strcmp(app_chat.active.id, id);
    bool seen = false;

    if (current && ok) {
        apply_cache_locked(messages, count);
        memcpy(app_chat.history, messages, count * sizeof(*messages));
        app_chat.history_count = count;
        app_chat.history_state = CHAT_READY;
        reconcile_pending_locked();

        const ChatMessage *last = count ? &messages[count - 1] : NULL;
        seen = last && !last->mine && strcmp(last->id, app_chat_runtime.seen_id) != 0 &&
               app_chat.active.request != 2;

        if (seen) {
            copy_utf8(app_chat_runtime.seen_id, sizeof(app_chat_runtime.seen_id), last->id);
        }

        for (unsigned i = count; i-- > 0 && missing_count < CHAT_PREVIEW_BATCH * 2;) {
            const ChatMessage *message = &messages[i];
            bool duplicate = false;

            for (unsigned j = 0; j < missing_count; ++j) {
                duplicate = duplicate || !strcmp(missing[j], message->uri);
            }

            if (!message->share_resolved && chat_share_kind(message->uri) != CHAT_SHARE_NONE && !duplicate) {
                copy_utf8(missing[missing_count++], CHAT_URI_CAPACITY, message->uri);
            }
        }
    } else if (current) {
        app_chat.history_state = app_chat.history_count ? CHAT_READY : CHAT_FAILED;
    }

    chat_finish_locked(job, current && !ok ? error : NULL);
    platform_unlock();

    platform_wipe(messages, CHAT_HISTORY_LIMIT * sizeof(*messages));
    free(messages);
    app_wake();

    if (seen) {
        mark_seen(job, id);
    }

    if (missing_count) {
        resolve_previews(job, missing, missing_count);
    }
}

static bool run_send(const Job *job, const char *id, const char *text) {
    char error[160] = "Could not send this message.";
    char *request = malloc(CHAT_REQUEST_CAPACITY);
    char *response = request && chat_request("send", id, text, false, request, CHAT_REQUEST_CAPACITY)
                         ? chat_transport(request)
                         : NULL;
    bool ok = response && chat_parse_status(response, strlen(response), error, sizeof(error));
    chat_release(response);

    if (request) {
        platform_wipe(request, CHAT_REQUEST_CAPACITY);
        free(request);
    }

    platform_lock();
    bool shown = app_chat.open && !strcmp(app_chat.active.id, id);

    if (shown) {
        app_chat.sending = false;
    }

    if (shown && !ok) {
        memcpy(app_chat.restore_draft, app_chat.pending, sizeof(app_chat.restore_draft));
        ++app_chat.restore_revision;
        platform_wipe(app_chat.pending, sizeof(app_chat.pending));
        copy_utf8(app_chat.error, sizeof(app_chat.error), error);
    }

    if (!ok) {
        chat_finish_locked(job, NULL);
        ++app_chat.revision;
    }

    platform_unlock();
    app_wake();
    return ok;
}

static bool request_direct(const char *user, char *id, size_t capacity, char *error, size_t error_capacity) {
    char request[256];

    if (!chat_request("direct", NULL, user, false, request, sizeof(request))) {
        return false;
    }

    char *response = chat_transport(request);
    bool ok = response && chat_parse_id(response, strlen(response), id, capacity, error, error_capacity);
    chat_release(response);
    return ok;
}

static void run_direct(const Job *job) {
    char user[128];
    char error[160] = "Couldn’t open this conversation.";
    char id[CHAT_ID_CAPACITY] = {0};

    platform_lock();
    copy_utf8(user, sizeof(user), app_chat_runtime.target_user);
    platform_unlock();

    bool ok = request_direct(user, id, sizeof(id), error, sizeof(error));

    platform_lock();
    bool current = chat_current_locked(job);

    if (current) {
        app_chat.starting = false;
    }

    if (current && ok) {
        app_chat.active = (ChatConversation){0};
        copy_utf8(app_chat.active.id, sizeof(app_chat.active.id), id);
        copy_utf8(app_chat.active.user, sizeof(app_chat.active.user), user);
        copy_utf8(app_chat.active.name, sizeof(app_chat.active.name), app_chat_runtime.target_name);
        copy_utf8(app_chat.active.image, sizeof(app_chat.active.image), app_chat_runtime.target_image);
        app_chat.open = true;
        platform_wipe(app_chat.history, sizeof(app_chat.history));
        app_chat.history_count = 0;
        app_chat.history_state = CHAT_LOADING;
        app_chat_runtime.seen_id[0] = 0;
        ++app_chat.revision;
    } else {
        chat_finish_locked(job, current ? error : NULL);
    }

    platform_unlock();
    app_wake();

    if (current && ok) {
        run_history(job, id);
    }
}

static void run_share(const Job *job) {
    char id[CHAT_ID_CAPACITY];
    char user[128];
    char name[128];
    char uri[CHAT_URI_CAPACITY];
    char error[160] = "Couldn’t share this.";

    platform_lock();
    copy_utf8(id, sizeof(id), app_chat_runtime.target_chat);
    copy_utf8(user, sizeof(user), app_chat_runtime.target_user);
    copy_utf8(name, sizeof(name), app_chat_runtime.target_name);
    copy_utf8(uri, sizeof(uri), app_chat_runtime.share_uri);
    platform_unlock();

    bool ok = id[0] || request_direct(user, id, sizeof(id), error, sizeof(error));
    char request[CHAT_ID_CAPACITY + CHAT_URI_CAPACITY + 64];

    if (ok && chat_request("send", id, uri, true, request, sizeof(request))) {
        char *response = chat_transport(request);
        ok = response && chat_parse_status(response, strlen(response), error, sizeof(error));
        chat_release(response);
    } else {
        ok = false;
    }

    char status[256];

    if (ok) {
        snprintf(status, sizeof(status), "Shared with %s", name[0] ? name : user);
    } else {
        copy_utf8(status, sizeof(status), error);
    }

    platform_lock();
    app_chat_runtime.sharing = false;
    bool shown = ok && app_chat.open && !strcmp(app_chat.active.id, id) &&
                 chat_job_generation(job) == app_chat_runtime.generation;

    // NOTE: Refresh soon so the inbox and an open conversation show the new share.
    app_chat_runtime.next_ms = 0;
    chat_finish_locked(job, NULL);
    platform_unlock();

    app_set_status(job->session, status);
    app_wake();

    if (shown) {
        run_history(job, id);
    }
}

void worker_run_chat(const Job *job) {
    char id[CHAT_ID_CAPACITY];
    char text[CHAT_DRAFT_CAPACITY] = {0};
    bool send = chat_job_op(job) == CHAT_OP_SEND;
    bool share = chat_job_op(job) == CHAT_OP_SHARE;

    platform_lock();

    // NOTE: A message the user already sent is delivered even after they leave the conversation.
    bool runnable = send || share ? job->session == app_state.view.session_revision && chat_available_locked()
                                  : chat_current_locked(job);

    if (!runnable) {
        if (chat_job_generation(job) == app_chat_runtime.generation) {
            app_chat_runtime.busy = false;
            app_chat.starting = false;
        }

        app_chat_runtime.sharing = share ? false : app_chat_runtime.sharing;

        platform_unlock();
        return;
    }

    copy_utf8(id, sizeof(id), app_chat.active.id);

    if (send) {
        memcpy(text, app_chat_runtime.outgoing, sizeof(text));
        platform_wipe(app_chat_runtime.outgoing, sizeof(app_chat_runtime.outgoing));
    }

    platform_unlock();

    if (chat_job_op(job) == CHAT_OP_INBOX) {
        run_inbox(job);
    } else if (chat_job_op(job) == CHAT_OP_DIRECT) {
        run_direct(job);
    } else if (share) {
        run_share(job);
    } else if (!send || run_send(job, id, text)) {
        run_history(job, id);
    }

    platform_wipe(text, sizeof(text));
}
