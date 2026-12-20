#include "app_messages.h"
#include "app_workers_internal.h"

#include <string.h>

#ifdef HAVE_SPOTIFY_BRIDGE
extern char *spotify_bridge_messages(const char *request);
extern void spotify_bridge_free_string(char *response);
#endif

// Android serializes calls. Only a ticket enters the worker queue, never private text.
static struct {
    unsigned ticket;
    char request[MESSAGE_REQUEST_CAPACITY];
    char *result;
    bool ready;
} mailbox;

void app_messages_free(char *response) {
#ifdef HAVE_SPOTIFY_BRIDGE
    if (response) {
        spotify_bridge_free_string(response);
    }
#else
    (void)response;
#endif
}

void app_messages_clear_locked(void) {
    app_messages_free(mailbox.result);
    mailbox.result = NULL;
    mailbox.ready = false;
    platform_wipe(mailbox.request, sizeof(mailbox.request));

    if (++mailbox.ticket == 0) {
        ++mailbox.ticket;
    }
}

static bool current(unsigned session) {
    return app_state.view.authenticated && app_state.view.friends.connected &&
           session == app_state.view.session_revision && !app_state.shutting_down;
}

unsigned app_messages_submit(unsigned session, const char *request) {
    if (!request || !*request || strlen(request) >= sizeof(mailbox.request)) {
        return 0;
    }

    platform_lock();

    if (!current(session)) {
        platform_unlock();
        return 0;
    }

    app_messages_clear_locked();
    unsigned ticket = mailbox.ticket;
    memcpy(mailbox.request, request, strlen(request) + 1);
    platform_unlock();

    if (!app_submit((Job){.action = ACTION_MESSAGES, .session = session, .value = ticket})) {
        platform_lock();

        if (ticket == mailbox.ticket) {
            app_messages_clear_locked();
        }

        platform_unlock();
        return 0;
    }

    return ticket;
}

void worker_run_messages(const Job *job) {
    char request[MESSAGE_REQUEST_CAPACITY];
    platform_lock();

    if (mailbox.ticket != job->value || !current(job->session)) {
        platform_unlock();
        return;
    }

    memcpy(request, mailbox.request, sizeof(request));
    platform_wipe(mailbox.request, sizeof(mailbox.request));
    platform_unlock();

    char *result = NULL;

#ifdef HAVE_SPOTIFY_BRIDGE
    if (bridge_connect(NULL, 0, NULL)) {
        result = spotify_bridge_messages(request);
    }
#endif

    platform_wipe(request, sizeof(request));
    platform_lock();

    if (mailbox.ticket == job->value && current(job->session)) {
        mailbox.result = result;
        mailbox.ready = true;
        result = NULL;
    }

    platform_unlock();
    app_messages_free(result);
}

bool app_messages_take(unsigned ticket, char **response) {
    *response = NULL;
    platform_lock();

    if (ticket != mailbox.ticket || !app_state.view.friends.connected) {
        platform_unlock();
        return true;
    }

    bool ready = mailbox.ready;

    if (ready) {
        *response = mailbox.result;
        mailbox.result = NULL;
        app_messages_clear_locked();
    }

    platform_unlock();
    return ready;
}
