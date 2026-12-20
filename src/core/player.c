#include "player.h"
#include "catalog.h"
#include "yyjson.h"

#include <stdio.h>
#include <string.h>

static bool device_id_valid(const char *id) {
    if (!id[0] || strlen(id) >= DEVICE_ID_CAPACITY) {
        return false;
    }

    for (const unsigned char *p = (const unsigned char *)id; *p; ++p) {
        if (*p < 32 || *p == 127) {
            return false;
        }
    }

    return true;
}

void devices_reset(Devices *devices) {
    memset(devices, 0, sizeof(*devices));
    devices->selected = -1;
}

bool devices_select(Devices *devices, int index) {
    if (index < -1 || (index >= 0 && (unsigned)index >= devices->count)) {
        return false;
    }

    devices->selected = index;

    return true;
}

const Device *devices_selected(const Devices *devices) {
    if (devices->selected < 0 || (unsigned)devices->selected >= devices->count) {
        return NULL;
    }

    return &devices->items[devices->selected];
}

bool device_can_transfer(const Device *device) {
    return device && !device->restricted && device_id_valid(device->id);
}

bool devices_parse(const char *json, Devices *devices) {
    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);

    if (!doc) {
        return false;
    }

    yyjson_val *items = yyjson_obj_get(yyjson_doc_get_root(doc), "devices");
    bool valid = yyjson_is_arr(items);

    if (valid) {
        Devices parsed;
        devices_reset(&parsed);
        parsed.truncated = yyjson_arr_size(items) > DEVICE_LIMIT;

        const Device *previous = devices_selected(devices);
        int active = -1;

        for (size_t i = 0; i < yyjson_arr_size(items) && i < DEVICE_LIMIT; ++i) {
            yyjson_val *value = yyjson_arr_get(items, i);
            const char *name = yyjson_get_str(yyjson_obj_get(value, "name"));

            if (!yyjson_is_obj(value) || !name) {
                continue;
            }

            Device device = {.volume_percent = -1};
            yyjson_val *id = yyjson_obj_get(value, "id");
            yyjson_val *volume = yyjson_obj_get(value, "volume_percent");

            if (yyjson_is_str(id) && yyjson_get_len(id) < sizeof(device.id) &&
                strlen(yyjson_get_str(id)) == yyjson_get_len(id)) {
                snprintf(device.id, sizeof(device.id), "%s", yyjson_get_str(id));
            }

            copy_utf8(device.name, sizeof(device.name), name);
            const char *type = yyjson_get_str(yyjson_obj_get(value, "type"));
            copy_utf8(device.type, sizeof(device.type), type ? type : "");
            device.active = yyjson_is_true(yyjson_obj_get(value, "is_active"));
            device.restricted = !yyjson_is_false(yyjson_obj_get(value, "is_restricted"));
            device.supports_volume = yyjson_is_true(yyjson_obj_get(value, "supports_volume"));

            if (yyjson_is_uint(volume) && yyjson_get_uint(volume) <= 100) {
                device.volume_percent = (int)yyjson_get_uint(volume);
            }

            if (previous && device.id[0] && !strcmp(previous->id, device.id)) {
                parsed.selected = (int)parsed.count;
            }

            if (device.active) {
                active = (int)parsed.count;
            }

            parsed.items[parsed.count++] = device;
        }

        if (parsed.selected < 0 && parsed.count) {
            parsed.selected = active >= 0 ? active : 0;
        }

        *devices = parsed;
    }

    yyjson_doc_free(doc);

    return valid;
}

bool device_transfer_body(const Device *device, bool playing, char *out, size_t capacity) {
    if (!device_can_transfer(device)) {
        return false;
    }

    char escaped[sizeof(device->id) * 2];
    size_t length = 0;

    for (const char *p = device->id; *p; ++p) {
        if (*p == '"' || *p == '\\') {
            escaped[length++] = '\\';
        }
        escaped[length++] = *p;
    }

    escaped[length] = 0;
    int size =
        snprintf(out, capacity, "{\"device_ids\":[\"%s\"],\"play\":%s}", escaped, playing ? "true" : "false");

    return size > 0 && (size_t)size < capacity;
}

static bool queue_item(yyjson_val *value, CatalogItem *item) {
    const char *type = yyjson_get_str(yyjson_obj_get(value, "type"));

    if (!type || (strcmp(type, "track") && strcmp(type, "episode"))) {
        return false;
    }

    return catalog_item_parse(value, !strcmp(type, "track") ? ITEM_TRACK : ITEM_EPISODE, item);
}

bool queue_parse(const char *json, Queue *queue) {
    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);

    if (!doc) {
        return false;
    }

    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *items = yyjson_obj_get(root, "queue");
    bool valid = yyjson_is_arr(items) && yyjson_arr_size(items) <= UINT32_MAX;

    if (valid) {
        Queue parsed = {0};
        parsed.received = (unsigned)yyjson_arr_size(items);
        parsed.truncated = parsed.received > QUEUE_LIMIT;
        parsed.has_current = queue_item(yyjson_obj_get(root, "currently_playing"), &parsed.current);

        for (unsigned i = 0; i < parsed.received && i < QUEUE_LIMIT; ++i) {
            CatalogItem item;

            if (queue_item(yyjson_arr_get(items, i), &item)) {
                parsed.items[parsed.count++] = item;
            }
        }

        *queue = parsed;
    }

    yyjson_doc_free(doc);

    return valid;
}

const CatalogItem *queue_row(const Queue *queue, unsigned index) {
    if (index < queue->first || index - queue->first >= queue->count) {
        return NULL;
    }

    return &queue->items[index - queue->first];
}

bool queue_page(const Queue *queue, unsigned offset, BrowsePage *page) {
    if ((queue->count && offset >= queue->count) || (!queue->count && offset) || offset % BROWSE_PAGE_SIZE) {
        return false;
    }

    BrowsePage parsed = {.offset = offset, .limit = BROWSE_PAGE_SIZE, .total = queue->count};

    for (unsigned i = offset; i < queue->count && parsed.count < BROWSE_PAGE_SIZE; ++i) {
        parsed.items[parsed.count++] = queue->items[i];
    }

    parsed.has_next = offset + parsed.count < queue->count;
    *page = parsed;

    return true;
}

bool playback_can_seek(const Playback *playback) {
    return playback->has_device && device_id_valid(playback->device_id) && !playback->restricted &&
           !playback->seeking_disallowed && playback->position_known && playback->duration_ms > 0;
}

bool playback_can_volume(const Playback *playback) {
    return playback->has_device && device_id_valid(playback->device_id) && !playback->restricted &&
           playback->supports_volume;
}

bool playback_can_command(const Playback *playback, const char *command) {
    if (!playback->has_device || !device_id_valid(playback->device_id) || playback->restricted) {
        return false;
    }

    if (!strcmp(command, "play")) {
        return !playback->resuming_disallowed;
    }
    if (!strcmp(command, "pause")) {
        return !playback->pausing_disallowed;
    }
    if (!strcmp(command, "next")) {
        return !playback->skipping_next_disallowed;
    }
    if (!strcmp(command, "previous")) {
        return !playback->skipping_previous_disallowed;
    }

    return false;
}

bool player_command_url(const Playback *playback, const char *command, char *out, size_t capacity) {
    if (!playback_can_command(playback, command)) {
        return false;
    }

    char id[DEVICE_ID_CAPACITY * 3];

    if (!url_encode(playback->device_id, id, sizeof(id))) {
        return false;
    }

    int size = snprintf(out, capacity, "https://api.spotify.com/v1/me/player/%s?device_id=%s", command, id);
    return size > 0 && (size_t)size < capacity;
}

bool player_options_url(const Playback *playback, bool shuffle, unsigned value, char *out, size_t capacity) {
    if (!playback->has_device || playback->restricted || !device_id_valid(playback->device_id) ||
        value > (shuffle ? 1u : (unsigned)REPEAT_TRACK)) {
        return false;
    }

    char id[DEVICE_ID_CAPACITY * 3];

    if (!url_encode(playback->device_id, id, sizeof(id))) {
        return false;
    }

    const char *state = shuffle                   ? (value ? "true" : "false")
                        : value == REPEAT_TRACK   ? "track"
                        : value == REPEAT_CONTEXT ? "context"
                                                  : "off";
    int size = snprintf(out, capacity, "https://api.spotify.com/v1/me/player/%s?state=%s&device_id=%s",
                        shuffle ? "shuffle" : "repeat", state, id);
    return size > 0 && (size_t)size < capacity;
}

unsigned player_position(const Playback *playback, uint64_t elapsed_ms) {
    if (!playback->playing || !playback->has_device || !playback->position_known || !playback->duration_ms) {
        return playback->position_ms;
    }

    uint64_t remaining =
        playback->duration_ms > playback->position_ms ? playback->duration_ms - playback->position_ms : 0;

    if (playback->repeat == REPEAT_TRACK && elapsed_ms >= remaining) {
        return (unsigned)((elapsed_ms - remaining) % playback->duration_ms);
    }

    return elapsed_ms >= remaining ? playback->duration_ms : playback->position_ms + (unsigned)elapsed_ms;
}

void player_seek_requested(PlayerSeek *seek, unsigned sequence, uint64_t now_ms) {
    *seek = (PlayerSeek){.pending = true, .sequence = sequence, .deadline_ms = now_ms + 30000};
}

void player_seek_completed(PlayerSeek *seek, unsigned sequence, uint64_t now_ms, bool accepted) {
    if (!seek->pending || seek->sequence != sequence) {
        return;
    }

    seek->pending = accepted;
    seek->deadline_ms = now_ms + (seek->local ? 2500 : 5000);
}

uint64_t player_local_seek_due(uint64_t last_dispatch_ms, bool queued, uint64_t now_ms) {
    const uint64_t spacing = 240;
    const uint64_t quiet = 90;

    if (!queued && (!last_dispatch_ms || now_ms >= last_dispatch_ms + spacing)) {
        return now_ms;
    }

    uint64_t earliest = last_dispatch_ms + spacing;
    return earliest > now_ms + quiet ? earliest : now_ms + quiet;
}

bool player_seek_reconcile(PlayerSeek *seek, const Playback *expected, uint64_t received_ms,
                           Playback *incoming, uint64_t now_ms) {
    if (!seek->pending) {
        return true;
    }

    bool same = incoming->has_device && !strcmp(expected->device_id, incoming->device_id) &&
                !strcmp(expected->uri, incoming->uri);
    unsigned position = player_position(expected, now_ms >= received_ms ? now_ms - received_ms : 0);
    unsigned difference = incoming->position_ms > position ? incoming->position_ms - position
                                                           : position - incoming->position_ms;

    if (same && incoming->position_known && difference <= 500) {
        incoming->position_ms = position;
        seek->pending = false;
        return true;
    }

    if (now_ms >= seek->deadline_ms ||
        (incoming->has_device && !same)) {
        seek->pending = false;
        return true;
    }

    if (!same || !incoming->position_known) {
        return false;
    }

    incoming->position_ms = position;
    return true;
}

SeekResult player_seek_reconcile_local(PlayerSeek *seek, const Playback *expected, const Playback *incoming,
                                       uint64_t now_ms) {
    if (!seek->pending) {
        return SEEK_READY;
    }

    if (strcmp(expected->uri, incoming->uri) || strcmp(expected->device_id, incoming->device_id)) {
        seek->pending = false;
        return SEEK_READY;
    }

    unsigned position = incoming->anchor_position_ms;
    unsigned offset = position > seek->target_ms ? position - seek->target_ms : seek->target_ms - position;

    bool reached = offset <= 750 && (!incoming->playing || incoming->position_ms >= seek->target_ms);

    // The first fresh sample after a seek near the end can already be in the next loop.
    if (!reached && seek->dispatched_ms && now_ms >= seek->dispatched_ms && expected->playing &&
        expected->repeat == REPEAT_TRACK && incoming->repeat == REPEAT_TRACK &&
        expected->duration_ms > seek->target_ms && incoming->duration_ms == expected->duration_ms) {
        uint64_t elapsed = now_ms - seek->dispatched_ms;
        unsigned remaining = expected->duration_ms - seek->target_ms;

        reached = elapsed >= remaining && incoming->position_ms <= elapsed - remaining + 750;
    }

    if (seek->dispatched_ms && incoming->position_known &&
        incoming->anchor_timestamp_ms > seek->previous_anchor_ms && !incoming->buffering &&
        incoming->playing == expected->playing && reached) {
        seek->pending = false;
        return SEEK_READY;
    }

    if (now_ms >= seek->deadline_ms) {
        seek->pending = false;
        return SEEK_TIMED_OUT;
    }

    return SEEK_WAITING;
}

void player_sync_requested(PlayerSync *sync, uint64_t now_ms) {
    sync->settling = 3;
    sync->next_ms = now_ms;
}

void player_sync_expect_playing(PlayerSync *sync, const char *device_id, bool playing, uint64_t now_ms) {
    copy_utf8(sync->transport_device, sizeof(sync->transport_device), device_id);
    sync->transport_playing = playing;
    sync->transport_until_ms = now_ms + 1000;
}

void player_sync_expect_option(PlayerSync *sync, const char *device, bool shuffle, unsigned value,
                               uint64_t now_ms) {
    if (strcmp(sync->options_device, device)) {
        copy_utf8(sync->options_device, sizeof(sync->options_device), device);
        sync->shuffle_until_ms = 0;
        sync->repeat_until_ms = 0;
    }

    if (shuffle) {
        sync->shuffle = value != 0;
        sync->shuffle_until_ms = now_ms + 2200;
    } else {
        sync->repeat = (RepeatMode)value;
        sync->repeat_until_ms = now_ms + 2200;
    }
}

bool player_sync_reconcile_options(PlayerSync *sync, Playback *incoming, uint64_t now_ms) {
    if (!incoming->has_device || strcmp(incoming->device_id, sync->options_device)) {
        sync->shuffle_until_ms = 0;
        sync->repeat_until_ms = 0;
        return false;
    }

    // Keep fresh track and position data even if just one setting is lagging.
    bool refresh = false;

    if (now_ms < sync->shuffle_until_ms && incoming->shuffle != sync->shuffle) {
        incoming->shuffle = sync->shuffle;
        refresh = true;
    }

    if (now_ms < sync->repeat_until_ms && incoming->repeat != sync->repeat) {
        incoming->repeat = sync->repeat;
        refresh = true;
    }

    return refresh;
}

void player_sync_schedule_end(PlayerSync *sync, const Playback *track, uint64_t now_ms) {
    if (!track->playing || !track->has_device || !track->position_known || track->buffering ||
        track->position_ms >= track->duration_ms) {
        return;
    }

    uint64_t end_ms = now_ms + (track->duration_ms - track->position_ms);

    if (end_ms < sync->next_ms) {
        sync->next_ms = end_ms;
    }
}

void player_sync_expect_volume(PlayerSync *sync, const char *device_id, int volume_percent, uint64_t now_ms) {
    copy_utf8(sync->volume_device, sizeof(sync->volume_device), device_id);
    sync->volume_percent = volume_percent;
    sync->volume_until_ms = now_ms + 8000;
}

void player_sync_reconcile_volume(PlayerSync *sync, Playback *incoming, uint64_t now_ms) {
    if (!sync->volume_until_ms) {
        return;
    }

    if (now_ms >= sync->volume_until_ms || !incoming->has_device ||
        strcmp(incoming->device_id, sync->volume_device)) {
        sync->volume_until_ms = 0;
        return;
    }

    incoming->volume_percent = sync->volume_percent;
}

uint64_t player_volume_due(uint64_t last_dispatch_ms, uint64_t now_ms) {
    const uint64_t spacing = 120;

    if (!last_dispatch_ms || now_ms >= last_dispatch_ms + spacing) {
        return now_ms;
    }

    return last_dispatch_ms + spacing;
}

void player_sync_expect_track(PlayerSync *sync, const Playback *previous, const char *device,
                              const char *expected_uri, bool allow_restart, uint64_t now_ms) {
    copy_utf8(sync->track_device, sizeof(sync->track_device), device);
    copy_utf8(sync->previous_uri, sizeof(sync->previous_uri), previous->uri);
    copy_utf8(sync->expected_uri, sizeof(sync->expected_uri), expected_uri);
    sync->restart_from_ms = allow_restart ? previous->position_ms : 0;
    sync->track_until_ms = now_ms + 2200;
}

bool player_transition_waiting(const Playback *expected, uint64_t received_ms, const Playback *incoming,
                               uint64_t now_ms) {
    // A cached sample can arrive while Spotify is switching tracks or looping.
    const unsigned grace_ms = 2000;
    unsigned duration = expected->duration_ms;

    if (!expected->playing || !expected->position_known || !expected->has_device || !expected->uri[0] ||
        !duration || now_ms < received_ms) {
        return false;
    }

    uint64_t elapsed = now_ms - received_ms;
    unsigned remaining = expected->position_ms < duration ? duration - expected->position_ms : 0;

    // The server may reach the end slightly ahead of the clock based on response receipt.
    if (elapsed + 500 < remaining || elapsed >= (uint64_t)remaining + grace_ms) {
        return false;
    }

    if (!incoming->has_device) {
        return true;
    }

    if (strcmp(expected->device_id, incoming->device_id)) {
        return false;
    }

    if (!incoming->uri[0]) {
        return true;
    }

    if (strcmp(expected->uri, incoming->uri) || duration != incoming->duration_ms) {
        return false;
    }

    if (elapsed < remaining && incoming->position_known && incoming->position_ms < duration) {
        return false;
    }

    unsigned tail = duration < 2 * grace_ms ? duration / 2 : grace_ms;

    if (incoming->playing) {
        return !incoming->position_known || incoming->position_ms >= duration - tail;
    }

    // A short stopped sample at the exact end can precede the next track.
    return expected->repeat != REPEAT_TRACK && incoming->position_known && incoming->position_ms >= duration;
}

bool player_sync_waiting(PlayerSync *sync, const Playback *incoming, uint64_t now_ms) {
    if (!incoming->has_device && (now_ms < sync->transport_until_ms || now_ms < sync->shuffle_until_ms ||
                                  now_ms < sync->repeat_until_ms)) {
        return true;
    }

    if (now_ms < sync->track_until_ms) {
        if (!incoming->has_device) {
            return true;
        }

        if (strcmp(incoming->device_id, sync->track_device)) {
            sync->track_until_ms = 0;
        } else if (sync->expected_uri[0]) {
            if (strcmp(incoming->uri, sync->expected_uri)) {
                return true;
            }
        } else if (!incoming->uri[0]) {
            return true;
        } else if (!strcmp(incoming->uri, sync->previous_uri)) {
            // Keep rejecting pre-restart positions even after seeing the restart.
            if (!incoming->position_known || sync->restart_from_ms <= incoming->position_ms ||
                sync->restart_from_ms - incoming->position_ms < 750) {
                return true;
            }
        } else {
            sync->restart_from_ms = 0;
        }
    }

    if (now_ms < sync->transport_until_ms && incoming->has_device &&
        !strcmp(incoming->device_id, sync->transport_device) &&
        incoming->playing != sync->transport_playing) {
        return true;
    }

    sync->transport_until_ms = 0;
    return false;
}

void player_sync_received(PlayerSync *sync, uint64_t now_ms, bool success, bool playing,
                          uint64_t retry_at_ms) {
    sync->failures = success ? 0 : sync->failures + (sync->failures < 6);
    uint64_t interval = success ? (playing ? 5000 : 15000) : 5000u << sync->failures;

    if (interval > 300000) {
        interval = 300000;
    }

    if (success && sync->settling) {
        --sync->settling;
        if (sync->settling) {
            interval = 1000;
        }
    }

    sync->next_ms = now_ms + interval;
    if (retry_at_ms > sync->next_ms) {
        sync->next_ms = retry_at_ms;
    }
}

bool player_seek_position(const Playback *playback, unsigned fraction, unsigned *position) {
    if (fraction > 1000 || !playback_can_seek(playback)) {
        return false;
    }

    unsigned value = (unsigned)((uint64_t)playback->duration_ms * fraction / 1000);
    *position = value < playback->duration_ms ? value : playback->duration_ms - 1;

    return true;
}

bool player_seek_url(const Playback *playback, unsigned position, char *out, size_t capacity) {
    if (!playback_can_seek(playback) || position >= playback->duration_ms) {
        return false;
    }

    char id[sizeof(playback->device_id) * 3];
    if (!url_encode(playback->device_id, id, sizeof(id))) {
        return false;
    }

    int size = snprintf(
        out, capacity, "https://api.spotify.com/v1/me/player/seek?position_ms=%u&device_id=%s", position, id);

    return size > 0 && (size_t)size < capacity;
}

bool player_volume_url(const Playback *playback, unsigned percent, char *out, size_t capacity) {
    if (percent > 100 || !playback_can_volume(playback)) {
        return false;
    }

    char id[sizeof(playback->device_id) * 3];
    if (!url_encode(playback->device_id, id, sizeof(id))) {
        return false;
    }

    int size =
        snprintf(out, capacity, "https://api.spotify.com/v1/me/player/volume?volume_percent=%u&device_id=%s",
                 percent, id);

    return size > 0 && (size_t)size < capacity;
}

bool player_draft_sync(PlayerDraft *draft, const Playback *playback, unsigned revision) {
    if (draft->revision == revision) {
        return false;
    }

    draft->revision = revision;
    draft->seek = playback->duration_ms
                      ? (unsigned)((uint64_t)playback->position_ms * 1000 / playback->duration_ms)
                      : 0;
    if (draft->seek > 1000) {
        draft->seek = 1000;
    }

    draft->volume = playback->volume_percent >= 0 ? (unsigned)playback->volume_percent : 0;

    return true;
}

void player_labels(const PlayerDraft *draft, const Playback *playback, char seek[96], char volume[64]) {
    unsigned position = 0;

    bool can_seek = player_seek_position(playback, draft->seek, &position);

    if (can_seek) {
        snprintf(seek, 96, "Seek %u:%02u / %u:%02u", position / 60000, position / 1000 % 60,
                 playback->duration_ms / 60000, playback->duration_ms / 1000 % 60);
    }

    if (!can_seek) {
        snprintf(seek, 96, "Seek unavailable");
    }

    if (!playback_can_volume(playback)) {
        snprintf(volume, 64, "Volume n/a");
        return;
    }

    if (playback->volume_percent < 0) {
        snprintf(volume, 64, "Volume ?");
        return;
    }

    snprintf(volume, 64, "Volume %u%%", draft->volume);
}

static bool same_song(const char *uri, const CatalogItem *item) {
    const char *colon = uri ? strrchr(uri, ':') : NULL;
    return colon && item->id[0] && !strcmp(colon + 1, item->id);
}

bool queue_apply_connect(Queue *queue, const char *json) {
    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *next = yyjson_obj_get(root, "next");
    const char *playing = yyjson_get_str(yyjson_obj_get(root, "playing"));

    // Only trust it for the song this queue was fetched for.
    if (!yyjson_is_arr(next) || !queue->has_current || !same_song(playing, &queue->current)) {
        yyjson_doc_free(doc);
        return false;
    }

    unsigned length = (unsigned)yyjson_arr_size(next);
    unsigned matched = 0;
    unsigned added = 0;
    bool leading = true;

    while (matched < queue->count && matched < length) {
        yyjson_val *entry = yyjson_arr_get(next, matched);

        if (!same_song(yyjson_get_str(yyjson_obj_get(entry, "uri")), &queue->items[matched])) {
            break;
        }

        leading = leading && yyjson_get_bool(yyjson_obj_get(entry, "queued"));
        added += leading;
        ++matched;
    }

    // Everything Connect listed lines up, so the rest is the Web API repeating the context.
    if (matched == length && length < queue->count) {
        queue->count = length;
        queue->received = length;
        queue->truncated = false;
    }

    queue->added = added;
    yyjson_doc_free(doc);
    return true;
}

static bool repeats_from(const Queue *queue, unsigned start, unsigned period) {
    for (unsigned i = start + period; i < queue->count; ++i) {
        if (strcmp(queue->items[i].id, queue->items[i - period].id)) {
            return false;
        }
    }

    return true;
}

void queue_trim_repeats(Queue *queue) {
    // Songs people queued on purpose stay, even if the same song was added twice.
    unsigned from = queue->queued + queue->added;

    if (queue->count < from + 2) {
        return;
    }

    // Spotify lists the context once; the Web API repeats it (often one song over and
    // over) to the end of its answer. One song needs two in a row, longer cycles three.
    for (unsigned start = from; start + 2 <= queue->count; ++start) {
        for (unsigned period = 1; start + (period == 1 ? 2 : 3) * period <= queue->count; ++period) {
            if (repeats_from(queue, start, period)) {
                queue->count = start + period;
                queue->received = queue->count;
                queue->truncated = false;
                return;
            }
        }
    }
}
