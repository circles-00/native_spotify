#include "app_chat.h"
#include "app_workers_internal.h"
#include "chat.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            fprintf(stderr, "Line %d failed: %s\n", __LINE__, #condition);                                   \
            exit(EXIT_FAILURE);                                                                              \
        }                                                                                                    \
    } while (0)

#define TRACK_ID "4uLU6hMCjMI75M1A2tKUQC"

static const char inbox_json[] =
    "{\"chats\":["
    "{\"id\":\"chat-a\",\"name\":\"Ana\",\"image\":\"https://i.scdn.co/image/ana\",\"users\":[\"ana\"],"
    "\"unread\":true,\"request\":0,\"last\":{\"id\":\"m1\",\"mine\":true,\"time\":1000,\"text\":\"hi\"}},"
    "{\"id\":\"chat-b\",\"users\":[\"bo\",\"cy\"],\"group\":true,\"request\":0},"
    "{\"id\":\"chat-c\",\"name\":\"Dee\",\"users\":[\"dee\"],\"request\":2,"
    "\"last\":{\"id\":\"m2\",\"text\":\"hello\"}},"
    "{\"users\":[\"nobody\"]}"
    "]}";

static struct {
    unsigned inbox;
    unsigned history;
    unsigned seen;
    unsigned previews;
    unsigned sends;
    unsigned directs;
    bool shared;
    char direct_user[128];
    bool fail_send;
    bool delivered;
    char sent[CHAT_DRAFT_CAPACITY];
} fake;

static char *fake_call(const char *request) {
    yyjson_doc *doc = yyjson_read(request, strlen(request), 0);
    yyjson_val *root = yyjson_doc_get_root(doc);
    const char *op = yyjson_get_str(yyjson_obj_get(root, "op"));
    const char *reply = "{\"ok\":true}";
    char built[1024];

    if (!strcmp(op, "inbox")) {
        ++fake.inbox;
        reply = inbox_json;
    } else if (!strcmp(op, "history")) {
        ++fake.history;
        snprintf(built, sizeof(built),
                 "{\"messages\":["
                 "{\"id\":\"h1\",\"author\":\"ana\",\"time\":1,\"text\":\"\",\"uri\":\"spotify:track:%s\"},"
                 "{\"id\":\"h2\",\"author\":\"ana\",\"time\":2,\"text\":\"listen\"}%s]}",
                 TRACK_ID,
                 fake.delivered
                     ? ",{\"id\":\"h3\",\"author\":\"me\",\"mine\":true,\"time\":3,\"text\":\"hello\"}"
                     : "");
        reply = built;
    } else if (!strcmp(op, "seen")) {
        ++fake.seen;
    } else if (!strcmp(op, "previews")) {
        ++fake.previews;
        snprintf(built, sizeof(built),
                 "{\"items\":[{\"uri\":\"spotify:track:%s\",\"title\":\"Song\",\"artist\":\"Band\","
                 "\"artwork\":\"https://i.scdn.co/image/song\"}]}",
                 TRACK_ID);
        reply = built;
    } else if (!strcmp(op, "direct")) {
        ++fake.directs;
        snprintf(fake.direct_user, sizeof(fake.direct_user), "%s", yyjson_get_str(yyjson_obj_get(root, "text")));
        reply = "{\"id\":\"chat-new\"}";
    } else if (!strcmp(op, "send")) {
        ++fake.sends;
        snprintf(fake.sent, sizeof(fake.sent), "%s", yyjson_get_str(yyjson_obj_get(root, "text")));
        fake.shared = yyjson_get_bool(yyjson_obj_get(root, "share"));
        reply = fake.fail_send ? "{\"error\":\"Too many requests. Try again later.\"}" : reply;
    }

    yyjson_doc_free(doc);

    char *copy = malloc(strlen(reply) + 1);
    CHECK(copy != NULL);
    memcpy(copy, reply, strlen(reply) + 1);
    return copy;
}

static void fake_release(char *response) {
    free(response);
}

static void run_queued(void) {
    Worker *worker = &app_state.workers[LANE_FRIENDS];

    while (worker->count) {
        Job job = worker->jobs[worker->head];
        worker->head = (worker->head + 1) % worker->capacity;
        --worker->count;
        worker_run_chat(&job);
    }
}

static Chat *snapshot(void) {
    static Chat copy;
    static unsigned revision = (unsigned)-1;
    app_chat_copy(&copy, &revision);
    return &copy;
}

static void test_parse_inbox(void) {
    ChatConversation rows[CHAT_LIMIT];
    unsigned count = 0;
    char error[160];

    CHECK(chat_parse_inbox(inbox_json, strlen(inbox_json), rows, &count, error, sizeof(error)));
    CHECK(count == 3);
    CHECK(!strcmp(rows[0].name, "Ana") && !strcmp(rows[0].preview, "You: hi") && rows[0].unread);
    CHECK(rows[0].time_ms == 1000 && !strcmp(rows[0].user, "ana"));
    CHECK(!strcmp(rows[1].name, "bo, cy") && rows[1].group && !strcmp(rows[1].preview, "Conversation"));
    CHECK(!strcmp(rows[2].preview, "Message request") && rows[2].request == 2);

    const char failure[] = "{\"error\":\"Spotify denied access to Messages for this session.\"}";
    CHECK(!chat_parse_inbox(failure, strlen(failure), rows, &count, error, sizeof(error)));
    CHECK(count == 0 && !strcmp(error, "Spotify denied access to Messages for this session."));
    CHECK(!chat_parse_inbox("nope", 4, rows, &count, error, sizeof(error)));
}

static void test_parse_people(void) {
    static ChatPerson people[CHAT_PEOPLE_LIMIT];
    const char json[] = "{\"chats\":[],\"following\":["
                        "{\"user\":\"ana\",\"name\":\"Ana Lopez\",\"image\":\"https://i.scdn.co/a\"},"
                        "{\"user\":\"bad/user\",\"name\":\"Nope\"},"
                        "{\"user\":\"bo\",\"name\":\"\"}]}";

    CHECK(chat_parse_people(json, strlen(json), people, CHAT_PEOPLE_LIMIT) == 2);
    CHECK(!strcmp(people[0].user, "ana") && !strcmp(people[0].name, "Ana Lopez"));
    CHECK(!strcmp(people[0].image, "https://i.scdn.co/a"));
    CHECK(!strcmp(people[1].user, "bo") && !strcmp(people[1].name, "bo"));
    CHECK(chat_parse_people(json, strlen(json), people, 1) == 1);

    const char older[] = "{\"chats\":[]}";
    CHECK(chat_parse_people(older, strlen(older), people, CHAT_PEOPLE_LIMIT) == 0);
}

static void test_parse_history_keeps_newest(void) {
    size_t capacity = 64 + (CHAT_HISTORY_LIMIT + 5) * 64;
    char *json = malloc(capacity);
    ChatMessage *messages = calloc(CHAT_HISTORY_LIMIT, sizeof(*messages));
    CHECK(json && messages);

    size_t used = (size_t)snprintf(json, capacity, "{\"messages\":[");

    for (unsigned i = 0; i < CHAT_HISTORY_LIMIT + 5; ++i) {
        used += (size_t)snprintf(json + used, capacity - used, "%s{\"id\":\"m%u\",\"text\":\"t%u\"}",
                                 i ? "," : "", i, i);
    }

    snprintf(json + used, capacity - used, "]}");

    unsigned count = 0;
    char error[160];
    CHECK(chat_parse_history(json, strlen(json), messages, &count, error, sizeof(error)));
    CHECK(count == CHAT_HISTORY_LIMIT);
    CHECK(!strcmp(messages[0].id, "m5") && !strcmp(messages[count - 1].text, "t104"));

    free(messages);
    free(json);
}

static void test_labels_and_requests(void) {
    ChatMessage message = {0};
    char label[64];

    snprintf(message.uri, sizeof(message.uri), "spotify:album:%s", TRACK_ID);
    chat_message_label(&message, label, sizeof(label));
    CHECK(!strcmp(label, "Shared an album"));
    CHECK(chat_share_kind("spotify:track:short") == CHAT_SHARE_NONE);
    CHECK(chat_share_kind("spotify:playlist:" TRACK_ID) == CHAT_SHARE_PLAYLIST);

    char request[256];
    CHECK(chat_request("send", "chat-a", "say \"hi\"\\", false, request, sizeof(request)));

    yyjson_doc *doc = yyjson_read(request, strlen(request), 0);
    yyjson_val *root = yyjson_doc_get_root(doc);
    CHECK(!strcmp(yyjson_get_str(yyjson_obj_get(root, "text")), "say \"hi\"\\"));
    CHECK(!yyjson_get_bool(yyjson_obj_get(root, "share")));
    yyjson_doc_free(doc);

    CHECK(!chat_request("send", "chat-a", "far too long for this buffer", false, request, 16));

    CHECK(chat_username_valid("spotify_user.1") && chat_username_valid("31abcxyz"));
    CHECK(!chat_username_valid("") && !chat_username_valid("two words") && !chat_username_valid(".."));
    CHECK(!chat_username_valid("a/b") && !chat_username_valid("a:b") && !chat_username_valid("50%"));

    const char id_json[] = "{\"id\":\"chat-z\"}";
    char id[CHAT_ID_CAPACITY];
    char error[160];
    CHECK(chat_parse_id(id_json, strlen(id_json), id, sizeof(id), error, sizeof(error)) && !strcmp(id, "chat-z"));
    CHECK(!chat_parse_id("{}", 2, id, sizeof(id), error, sizeof(error)) && error[0]);
}

static void test_flow(void) {
    if (!friends_available()) {
        fprintf(stderr, "Skipping chat flow: built without the Spotify bridge.\n");
        return;
    }

    static Job jobs[16];
    app_state.workers[LANE_FRIENDS] = (Worker){.jobs = jobs, .capacity = 16, .running = true};
    app_state.view.friends.connected = true;
    app_chat_set_transport(fake_call, fake_release);

    CHECK(app_chat_available());
    app_chat_visible(true);
    CHECK(snapshot()->inbox_state == CHAT_LOADING);
    run_queued();
    CHECK(fake.inbox == 1 && snapshot()->count == 3 && snapshot()->inbox_state == CHAT_READY);

    // Opening a chat loads history, marks it read and resolves the shared song.
    app_chat_open(0);
    CHECK(snapshot()->open && snapshot()->history_state == CHAT_LOADING);
    run_queued();

    Chat *chat = snapshot();
    CHECK(chat->history_count == 2 && fake.seen == 1 && fake.previews == 1);
    CHECK(!strcmp(chat->history[0].share_title, "Song") && !chat->chats[0].unread);

    // Sending shows the message at once and clears it when history confirms delivery.
    CHECK(app_chat_send("  hello  "));
    CHECK(!strcmp(snapshot()->pending, "hello") && snapshot()->sending);
    CHECK(!app_chat_send("again"));
    fake.delivered = true;
    run_queued();
    CHECK(!strcmp(fake.sent, "hello") && !snapshot()->pending[0] && !snapshot()->sending);
    CHECK(snapshot()->history_count == 3 && fake.previews == 1);

    // A failed send restores the draft and reports the reason.
    fake.fail_send = true;
    CHECK(app_chat_send("again"));
    run_queued();
    chat = snapshot();
    CHECK(!chat->pending[0] && !strcmp(chat->restore_draft, "again") && chat->restore_revision == 1);
    CHECK(!strcmp(chat->error, "Too many requests. Try again later."));

    // Starting with someone who already has a conversation opens it without asking Spotify.
    fake.fail_send = false;
    app_chat_back();
    run_queued();
    CHECK(app_chat_start("ana", "Ana", ""));
    run_queued();
    CHECK(fake.directs == 0 && snapshot()->open && !strcmp(snapshot()->active.id, "chat-a"));

    // A new person goes through Spotify's direct lookup, then loads that conversation.
    app_chat_back();
    run_queued();
    CHECK(!app_chat_start("bad name", "Bad", ""));
    CHECK(app_chat_start("newfriend", "New Friend", "https://i.scdn.co/image/new"));
    CHECK(snapshot()->starting);
    run_queued();
    chat = snapshot();
    CHECK(fake.directs == 1 && !strcmp(fake.direct_user, "newfriend") && !chat->starting);
    CHECK(chat->open && !strcmp(chat->active.id, "chat-new") && !strcmp(chat->active.name, "New Friend"));
    CHECK(chat->history_state == CHAT_READY);

    // Sharing to a conversation sends the Spotify URI as a share.
    CHECK(!app_chat_share("chat-a", NULL, "Ana", "https://open.spotify.com/track/x"));
    CHECK(app_chat_share("chat-a", NULL, "Ana", "spotify:track:" TRACK_ID));
    CHECK(!app_chat_share("chat-a", NULL, "Ana", "spotify:track:" TRACK_ID));
    run_queued();
    CHECK(fake.shared && !strcmp(fake.sent, "spotify:track:" TRACK_ID) && fake.directs == 1);
    CHECK(!strcmp(app_state.view.status, "Shared with Ana"));

    // Sharing with a friend who has no conversation looks them up first.
    CHECK(app_chat_share(NULL, "pal", "Pal", "spotify:album:" TRACK_ID));
    run_queued();
    CHECK(fake.directs == 2 && !strcmp(fake.direct_user, "pal") && !strcmp(fake.sent, "spotify:album:" TRACK_ID));

    // Leaving before history arrives drops the stale result.
    app_chat_open(1);
    app_chat_back();
    run_queued();
    CHECK(!snapshot()->open && snapshot()->history_count == 0 && snapshot()->count == 3);

    // Disconnecting wipes every conversation.
    platform_lock();
    app_chat_clear_locked();
    platform_unlock();
    CHECK(snapshot()->count == 0 && !snapshot()->open);

    app_state.view.friends.connected = false;
    CHECK(!app_chat_available());
    app_chat_set_transport(NULL, NULL);
}

int main(void) {
    CHECK(app_lane_for(ACTION_CHAT) == LANE_FRIENDS);
    test_parse_inbox();
    test_parse_people();
    test_parse_history_keeps_newest();
    test_labels_and_requests();
    test_flow();
    puts("chat tests passed");
    return 0;
}
