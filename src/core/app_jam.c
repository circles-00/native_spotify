#include "app_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HAVE_SPOTIFY_BRIDGE
extern int spotify_bridge_jam(const char *operation, const char *id, char *output, size_t capacity);
extern int spotify_bridge_jam_dirty(void);
extern int spotify_bridge_jam_pushed(char *output, size_t capacity);
#endif

#define JAM_HANDOVER_BATCH 8

// Keep identities and invitation details out of general snapshots and saved playback.
typedef struct {
    char id[256];
    char link[SEARCH_CAPACITY];
    bool invite_checked;
    JamPeople people;
    char member_ids[JAM_MEMBER_LIMIT][128];
    char usernames[JAM_MEMBER_LIMIT][128];
    char playing[64];
    char tracks[QUEUE_LIMIT][64];
    char queued_by[QUEUE_LIMIT][128];
} JamSession;

static JamSession current;
static uint64_t next_check;
static uint64_t last_check;
static bool checking;
static bool observed;
static char checked_device[DEVICE_ID_CAPACITY];
static Jam before_change;
// A status read right after a guest-control change may still carry the old value.
static uint64_t permission_until;

void app_jam_clear_locked(void) {
    current = (JamSession){0};
    next_check = 0;
    last_check = 0;
    observed = false;
    checked_device[0] = 0;
    checking = false;
    app_state.view.jam = (Jam){.revision = app_state.view.jam.revision + 1};
}

bool jam_can_control(const Jam *jam, Action action) {
    if (!jam->active || jam->owner || action == ACTION_ENQUEUE) {
        return true;
    }

    // Unknown volume policy means Spotify did not restrict it.
    if (action == ACTION_VOLUME) {
        return !jam->volume_available || jam->volume_allowed;
    }

    return !jam->queue_only;
}

bool app_jam_invite(unsigned revision, char *out, size_t capacity) {
    platform_lock();
    const Jam *jam = &app_state.view.jam;
    bool valid = jam->revision == revision && jam->has_link && !jam->busy &&
                 app_state.view.friends.connected && strlen(current.link) < capacity;

    if (valid) {
        copy_utf8(out, capacity, current.link);
    }

    platform_unlock();
    return valid;
}

void app_jam_people(const View *view, JamPeople *out) {
    out->count = 0;
    memset(out->added_by, 0, sizeof(out->added_by));

    if (!view->jam.active || !view->friends.connected) {
        return;
    }

    platform_lock();

    if (view->jam.revision == app_state.view.jam.revision && app_state.view.jam.active) {
        *out = current.people;
        memset(out->added_by, 0, sizeof(out->added_by));

        // An attribution belongs to a position in Spotify's queue. Rows this app
        // holds locally have no Spotify position, and a song ID alone is not
        // enough because repeats are common.
        const Queue *spotify = &app_state.view.queue;
        bool same_track = !strcmp(current.playing, view->playback.uri);

        for (unsigned row = 0; same_track && row < view->queue.count; ++row) {
            const CatalogItem *shown = &view->queue.items[row];
            const CatalogItem *source = app_queue_at_locked(spotify, view->queue.first + row);

            if (!source || source < spotify->items || source >= spotify->items + spotify->count) {
                continue;
            }

            unsigned position = spotify->first + (unsigned)(source - spotify->items);

            if (position >= QUEUE_LIMIT || strcmp(source->id, shown->id)) {
                continue;
            }

            const char *uri = current.tracks[position];
            const char *colon = strrchr(uri, ':');

            if (colon && !strcmp(colon + 1, shown->id)) {
                out->added_by[row] = current.people.added_by[position];
            }
        }
    }

    platform_unlock();
}

bool app_jam_due_locked(uint64_t now, uint64_t *deadline, bool *paint) {
    const View *view = &app_state.view;
    (void)paint;

    // A request of our own is still out; its answer and any newer push are applied after it.
    if (!friends_available() || !view->friends.connected || view->jam.busy) {
        return false;
    }

#ifdef HAVE_SPOTIFY_BRIDGE
    if (spotify_bridge_jam_dirty()) {
        static char pushed[16384];

        // Spotify pushed the whole session after a change on any device: show it at once,
        // including membership and guest permissions.
        if (spotify_bridge_jam_pushed(pushed, sizeof(pushed)) == 1) {
            permission_until = 0;
            bool was_active = view->jam.active;

            if (app_jam_apply_locked(pushed, JAM_POLL)) {
                *paint = true;

                if (!was_active && view->jam.active) {
                    app_queue_expect_push_locked();
                }
            } else {
                next_check = now;
            }
        } else {
            next_check = last_check + 300;
        }
    }
#endif

    if (checking || (!view->playback.device_id[0] && !view->engine_device_id[0])) {
        return false;
    }

    bool live = app_queue_live_locked();
    const char *device = view->playback.device_id[0] ? view->playback.device_id : view->engine_device_id;

    if (live != observed || strcmp(device, checked_device)) {
        observed = live;
        copy_utf8(checked_device, sizeof(checked_device), device);
        next_check = now;
    }

    if (next_check == UINT64_MAX && view->jam.active && view->playback.has_device &&
        app_state.up_next_count && !app_state.handoff_inflight) {
        next_check = now;
    }

    if (now >= next_check) {
        return true;
    }

    if (next_check < *deadline) {
        *deadline = next_check;
    }

    return false;
}

// Both operations read device status. Only "status" also resolves the invite.
// Discover it on startup, then allow one follow-up for a Jam that still lacks a link.
const char *app_jam_poll_operation_locked(void) {
    if (current.link[0] || current.invite_checked) {
        return "poll";
    }

    current.invite_checked = app_state.view.jam.active;
    return "status";
}

static void finish_locked(bool success, JamAction action, const char *error) {
    Jam *jam = &app_state.view.jam;
    checking = false;

    if (!success && action != JAM_POLL) {
        *jam = before_change;
        copy_utf8(jam->error, sizeof(jam->error), error);
    }

    jam->busy = false;
    jam->updating = false;
    last_check = platform_milliseconds();
    bool pending = jam->active && ((!jam->has_link && !current.invite_checked) ||
                                   (app_state.up_next_count && app_state.view.playback.has_device));

    if (success && pending) {
        next_check = last_check + 5000;
    } else if (success && observed) {
        next_check = UINT64_MAX;
    } else {
        next_check = last_check + (jam->active ? 30000 : 90000);
    }
}

static bool submit(JamAction action, unsigned member) {
    // The worker queue rewrites sequence numbers, so the guest travels in the value.
    Job job = {.action = ACTION_JAM, .value = (unsigned)action | member << 8};
    platform_lock();
    View *view = &app_state.view;
    Jam *jam = &view->jam;
    bool permission = action >= JAM_QUEUE_ONLY && action <= JAM_REMOVE_ALL;

    if (!view->authenticated || !friends_available() || !view->friends.connected || jam->busy ||
        (action == JAM_EXIT && !jam->active) || (action == JAM_START && jam->active) ||
        (permission && (!jam->active || !jam->owner)) ||
        ((action == JAM_ALLOW_VOLUME || action == JAM_BLOCK_VOLUME) && !jam->volume_available) ||
        (action == JAM_POLL && checking) || (unsigned)action > JAM_POLL) {
        platform_unlock();
        return false;
    }

    job.session = view->session_revision;

    if (action == JAM_POLL) {
        checking = true;
    } else {
        before_change = *jam;
        jam->busy = true;
        jam->error[0] = 0;

        jam->updating = action >= JAM_QUEUE_ONLY && action <= JAM_BLOCK_VOLUME;

        if (action == JAM_QUEUE_ONLY || action == JAM_ALLOW_PLAYBACK) {
            jam->queue_only = action == JAM_QUEUE_ONLY;
        }

        if (action == JAM_ALLOW_VOLUME || action == JAM_BLOCK_VOLUME) {
            jam->volume_allowed = action == JAM_ALLOW_VOLUME;
        }
    }

    platform_unlock();
    bool submitted = app_submit(job);

    if (!submitted) {
        platform_lock();

        if (view->session_revision == job.session) {
            finish_locked(false, action, "Busy. Please try again.");
        }

        platform_unlock();
    }

    app_wake();
    return submitted;
}

bool app_jam(JamAction action) {
    // Removing one guest needs to name them, through app_jam_remove.
    if (action == JAM_REMOVE_GUEST) {
        return false;
    }

    return submit(action, 0);
}

bool app_jam_remove(unsigned member, unsigned revision) {
    platform_lock();
    bool known = app_state.view.jam.revision == revision && member < current.people.count &&
                 !current.people.members[member].host && current.member_ids[member][0];
    platform_unlock();

    return known && submit(JAM_REMOVE_GUEST, member);
}

static const char *field(yyjson_val *object, const char *key) {
    const char *value = yyjson_get_str(yyjson_obj_get(object, key));
    return value ? value : "";
}

static void match_members(void) {
    JamPeople *people = &current.people;

    // A membership push can reorder the people without sending a new queue.
    // Recompute the avatar indices from the usernames in the last queue.
    memset(people->added_by, 0, sizeof(people->added_by));

    for (unsigned i = 0; i < QUEUE_LIMIT; ++i) {
        const char *user = current.queued_by[i];

        if (!user[0]) {
            continue;
        }

        for (unsigned j = 0; j < people->count; ++j) {
            if (!strcmp(user, current.usernames[j])) {
                people->added_by[i] = (unsigned char)(j + 1);
                break;
            }
        }
    }
}

static void read_attribution(const char *playing, yyjson_val *tracks, bool connect) {
    copy_utf8(current.playing, sizeof(current.playing), playing);
    memset(current.tracks, 0, sizeof(current.tracks));
    memset(current.queued_by, 0, sizeof(current.queued_by));

    for (unsigned i = 0; i < QUEUE_LIMIT && i < yyjson_arr_size(tracks); ++i) {
        yyjson_val *entry = yyjson_arr_get(tracks, i);
        const char *uri = connect ? field(entry, "uri") : yyjson_get_str(yyjson_arr_get(entry, 0));
        const char *user = connect ? field(entry, "by") : yyjson_get_str(yyjson_arr_get(entry, 1));

        if (!uri || !user) {
            continue;
        }

        if (!strncmp(user, "spotify:user:", 13)) {
            user += 13;
        }

        if (user[0] && strlen(user) < sizeof(current.queued_by[i])) {
            copy_utf8(current.tracks[i], sizeof(current.tracks[i]), uri);
            copy_utf8(current.queued_by[i], sizeof(current.queued_by[i]), user);
        }
    }
}

void app_jam_connect_locked(const char *playing, yyjson_val *next) {
    read_attribution(playing, next, true);
    match_members();
}

static void read_people(yyjson_val *root) {
    yyjson_val *members = yyjson_obj_get(root, "members");
    yyjson_val *queue = yyjson_obj_get(root, "queue");
    yyjson_val *tracks = yyjson_obj_get(queue, "tracks");
    JamPeople *people = &current.people;
    people->count = 0;

    for (unsigned i = 0; i < JAM_MEMBER_LIMIT && i < yyjson_arr_size(members); ++i) {
        yyjson_val *entry = yyjson_arr_get(members, i);
        copy_utf8(current.member_ids[people->count], sizeof(current.member_ids[0]), field(entry, "id"));
        copy_utf8(current.usernames[i], sizeof(current.usernames[i]), field(entry, "username"));
        JamMember *member = &people->members[people->count++];
        const char *name = field(entry, "name");
        const char *image = field(entry, "image");
        member->host = yyjson_get_bool(yyjson_obj_get(entry, "host"));
        copy_utf8(member->name, sizeof(member->name), name[0] ? name : field(entry, "username"));
        copy_utf8(member->image, sizeof(member->image), !strncmp(image, "https://", 8) ? image : "");
    }

    if (yyjson_is_obj(queue)) {
        read_attribution(field(queue, "playing"), tracks, false);
    }

    match_members();
}

bool app_jam_apply_locked(const char *json, JamAction action) {
    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    yyjson_val *root = yyjson_doc_get_root(doc);
    const char *id = field(root, "id");
    Jam *jam = &app_state.view.jam;

    if (!yyjson_is_obj(root) || (!id[0] && (action == JAM_START || yyjson_obj_size(root)))) {
        yyjson_doc_free(doc);
        return false;
    }

    if (!id[0]) {
        if (jam->active) {
            app_jam_clear_locked();
        }

        yyjson_doc_free(doc);
        return true;
    }

    yyjson_val *stamp = yyjson_obj_get(root, "timestamp");
    uint64_t time = yyjson_is_str(stamp) ? strtoull(yyjson_get_str(stamp), NULL, 10) : yyjson_get_uint(stamp);
    bool same = !strcmp(current.id, id);

    if (same && time && time < jam->timestamp) {
        yyjson_doc_free(doc);
        return true;
    }

    if (!same) {
        current = (JamSession){0};
        copy_utf8(current.id, sizeof(current.id), id);

        // A pushed session can arrive during the long idle polling interval.
        next_check = 0;
    }

    const char *link = field(root, "link");

    if (link[0]) {
        copy_utf8(current.link, sizeof(current.link), link);
    }

    const char *volume = field(root, "volume");
    bool settling = action == JAM_POLL && same && platform_milliseconds() < permission_until;
    Jam shown = *jam;
    *jam = (Jam){
        .active = true,
        .revision = jam->revision + 1,
        .timestamp = time   ? time
                     : same ? jam->timestamp
                            : 0,
        .owner = yyjson_get_bool(yyjson_obj_get(root, "owner")),
        .queue_only = yyjson_get_bool(yyjson_obj_get(root, "queue_only")),
        .volume_allowed = !strcmp(volume, "ENABLED"),
        .volume_available = !strcmp(volume, "ENABLED") || !strcmp(volume, "DISABLED"),
        .has_link = current.link[0] != 0,
    };

    if (settling) {
        jam->queue_only = shown.queue_only;
        jam->volume_allowed = shown.volume_allowed;
    }

    if (action != JAM_POLL && !jam->has_link) {
        copy_utf8(jam->error, sizeof(jam->error), "Jam active. Refresh to retry the invite.");
    }

    read_people(root);
    yyjson_doc_free(doc);
    return true;
}

void app_run_jam(const Job *job) {
    JamAction action = (JamAction)(job->value & 0xff);
    bool poll = action == JAM_POLL;
    platform_lock();
    View *view = &app_state.view;

    if (job->session != view->session_revision || !view->friends.connected ||
        (poll ? !checking || view->jam.busy : !view->jam.busy)) {
        platform_unlock();
        return;
    }

    unsigned revision = view->jam.revision;
    bool active = view->jam.active;
    bool success = false;
    char *response = NULL;

#ifdef HAVE_SPOTIFY_BRIDGE
    static const char *const operations[] = {"start",     "status",     "end",  "queue-only", "playback",
                                             "volume-on", "volume-off", "kick", "kick-all",   "poll"};
    const char *operation = action == JAM_EXIT && !view->jam.owner ? "leave" : operations[action];

    if (poll) {
        operation = app_jam_poll_operation_locked();
    }

    char target[512];
    const char *device = view->playback.device_id[0] ? view->playback.device_id : view->engine_device_id;

    if (action == JAM_REMOVE_GUEST) {
        unsigned member = job->value >> 8 < JAM_MEMBER_LIMIT ? job->value >> 8 : 0;
        snprintf(target, sizeof(target), "%s\n%s", current.id, current.member_ids[member]);
    } else {
        copy_utf8(target, sizeof(target),
                  action == JAM_EXIT || action == JAM_REMOVE_ALL ? current.id : device);
    }

    platform_unlock();

    size_t capacity = 65536;
    response = calloc(1, capacity);
    bool received = response && bridge_connect(NULL, 0, NULL) &&
                    !spotify_bridge_jam(operation, target, response, capacity);
    platform_lock();
#endif

    if (job->session == view->session_revision && view->friends.connected && view->jam.revision == revision &&
        (!poll || !view->jam.busy)) {
        bool removal = action == JAM_REMOVE_GUEST || action == JAM_REMOVE_ALL;
        bool permission = action >= JAM_QUEUE_ONLY && action <= JAM_BLOCK_VOLUME;

#ifdef HAVE_SPOTIFY_BRIDGE
        if (removal) {
            success = received && !strncmp(response, "{\"removed\"", 10);
        } else {
            success = received && app_jam_apply_locked(response, action);
        }
#endif
        finish_locked(success, action,
                      !success && response && response[0] && response[0] != '{' ? response
                                                                                : "Jam unavailable.");

        // Ask Spotify right away instead of waiting for the next check.
        if (success && (removal || permission)) {
            next_check = last_check;
        }

        if (success && permission) {
            permission_until = last_check + 3000;
        }
    } else if (poll && job->session == view->session_revision && view->friends.connected) {
        // A push superseded the in-flight poll. Keep its newer state and allow another check.
        checking = false;

#ifdef HAVE_SPOTIFY_BRIDGE
        if (!strcmp(operation, "status")) {
            current.invite_checked = false;
        }
#endif
    }

    bool update_queue = success && (active != view->jam.active ||
                                    (view->jam.active && (!observed || action == JAM_REFRESH)));
    bool full_queue = view->list.request.kind == BROWSE_QUEUE;

    // Songs this app was still holding move into the shared queue so everyone sees them.
    CatalogItem *handover = NULL;
    unsigned handover_count = 0;
    Playback target_device = view->playback;

    // A few at a time, so the player lane keeps room; later checks move the rest.
    if (success && view->jam.active && view->playback.has_device && app_state.up_next_count &&
        !app_state.handoff_inflight) {
        handover = calloc(JAM_HANDOVER_BATCH, sizeof(*handover));
        handover_count = handover ? app_up_next_release_locked(handover, JAM_HANDOVER_BATCH) : 0;
    }

    platform_unlock();
    free(response);

    unsigned sent = 0;

    while (sent < handover_count && app_submit((Job){.action = ACTION_ENQUEUE,
                                                     .item = handover[sent],
                                                     .target = target_device,
                                                     .session = job->session})) {
        ++sent;
    }

    // Whatever the lane could not take goes back to the front of the local queue.
    if (sent < handover_count) {
        platform_lock();

        if (job->session == view->session_revision) {
            app_up_next_restore_front_locked(handover + sent, handover_count - sent);
        }

        platform_unlock();
    }

    free(handover);

    if (update_queue) {
        app_submit((Job){.action = full_queue ? ACTION_QUEUE : ACTION_QUEUE_PANEL, .session = job->session});
    }

    app_wake();
}
