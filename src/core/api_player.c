#include "api_internal.h"
#include "catalog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool spotify_playback(Spotify *spotify, Playback *playback) {
    if (!api_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!api_request(spotify, "GET", "https://api.spotify.com/v1/me/player", NULL, false, &response)) {
        return false;
    }

    if (response.status == 204) {
        playback_reset(playback);
        snprintf(playback->title, sizeof(playback->title), "No active playback");
        snprintf(playback->device, sizeof(playback->device), "Open Spotify on a device to start playback");

        api_response_free(&response);
        snprintf(spotify->message, sizeof(spotify->message), "Connected; no active playback device.");

        return true;
    }

    bool ok = playback_parse(response.body, playback);
    api_response_free(&response);
    snprintf(spotify->message, sizeof(spotify->message), "%s",
             ok ? "Playback updated." : "Invalid playback response.");

    return ok;
}

bool spotify_command(Spotify *spotify, const Playback *target, const char *command) {
    bool post = !strcmp(command, "next") || !strcmp(command, "previous");

    if (!post && strcmp(command, "play") && strcmp(command, "pause")) {
        return false;
    }

    if (!api_ensure_token(spotify)) {
        return false;
    }

    char url[1024];

    if (!player_command_url(target, command, url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "This action needs an active, unrestricted Spotify device. Choose one in Devices.");
        return false;
    }

    HttpResponse response = {0};

    if (!api_request(spotify, post ? "POST" : "PUT", url, NULL, false, &response)) {
        return false;
    }

    api_response_free(&response);
    snprintf(spotify->message, sizeof(spotify->message),
             "Command accepted. Refresh to update playback state.");

    return true;
}

bool spotify_enqueue(Spotify *spotify, const Playback *target, const CatalogItem *item) {
    if (!item_can_play(item) || !api_ensure_token(spotify)) {
        return false;
    }

    char url[1024];
    const char *kind = item->kind == ITEM_EPISODE ? "episode" : "track";

    if (target && target->has_device && target->device_id[0]) {
        char encoded_device[DEVICE_ID_CAPACITY * 3];

        if (!url_encode(target->device_id, encoded_device, sizeof(encoded_device))) {
            return false;
        }

        snprintf(url, sizeof(url),
                 "https://api.spotify.com/v1/me/player/queue?uri=spotify%%3A%s%%3A%s&device_id=%s", kind,
                 item->id, encoded_device);
    } else {
        snprintf(url, sizeof(url), "https://api.spotify.com/v1/me/player/queue?uri=spotify%%3A%s%%3A%s", kind,
                 item->id);
    }

    HttpResponse response = {0};
    bool ok = api_request(spotify, "POST", url, NULL, false, &response);
    api_response_free(&response);

    if (ok) {
        snprintf(spotify->message, sizeof(spotify->message), "Added to queue.");
    }

    return ok;
}

bool spotify_play_tracks(Spotify *spotify, const Playback *target, const char ids[][23], unsigned count) {
    char body[sizeof("{\"uris\":[]}") + SONG_RADIO_LIMIT * (sizeof("\"spotify:track:") + sizeof(ids[0]))] =
        "{\"uris\":[";

    if (!count || count > SONG_RADIO_LIMIT || !api_ensure_token(spotify)) {
        return false;
    }

    for (unsigned i = 0; i < count; ++i) {
        if (!spotify_id_valid(ids[i])) {
            return false;
        }

        char entry[64];
        snprintf(entry, sizeof(entry), "%s\"spotify:track:%s\"", i ? "," : "", ids[i]);
        strcat(body, entry);
    }

    strcat(body, "]}");
    char url[1024];

    if (!player_command_url(target, "play", url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Choose a Spotify device before starting radio.");
        return false;
    }

    HttpResponse response = {0};
    bool ok = api_request(spotify, "PUT", url, body, false, &response);
    api_response_free(&response);
    return ok;
}

static bool valid_track_or_episode_uri(const char *uri, ItemKind *kind_out) {
    if (!strncmp(uri, "spotify:track:", 14) && spotify_id_valid(uri + 14)) {
        if (kind_out) {
            *kind_out = ITEM_TRACK;
        }
        return true;
    }

    if (!strncmp(uri, "spotify:episode:", 16) && spotify_id_valid(uri + 16)) {
        if (kind_out) {
            *kind_out = ITEM_EPISODE;
        }
        return true;
    }

    return false;
}

static bool valid_offset_context_uri(const char *uri) {
    if (!strncmp(uri, "spotify:playlist:", 17) && spotify_id_valid(uri + 17)) {
        return true;
    }

    if (!strncmp(uri, "spotify:album:", 14) && spotify_id_valid(uri + 14)) {
        return true;
    }

    return false;
}

bool spotify_play_restored(Spotify *spotify, const Playback *target, const Playback *restored,
                           const Queue *queue) {
    if (!restored || !valid_track_or_episode_uri(restored->uri, NULL) || !api_ensure_token(spotify)) {
        return false;
    }

    char url[1024];

    if (!player_command_url(target, "play", url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "This action needs an active, unrestricted Spotify device. Choose one in Devices.");
        return false;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    if (!root) {
        yyjson_mut_doc_free(doc);
        return false;
    }

    if (valid_offset_context_uri(restored->context_uri)) {
        yyjson_mut_val *offset = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_str(doc, root, "context_uri", restored->context_uri);
        if (offset) {
            yyjson_mut_obj_add_str(doc, offset, "uri", restored->uri);
            yyjson_mut_obj_add_val(doc, root, "offset", offset);
        }
    } else {
        yyjson_mut_val *uris = yyjson_mut_arr(doc);
        yyjson_mut_arr_add_str(doc, uris, restored->uri);

        if (queue) {
            for (unsigned i = 0; i < queue->count && i < 20; ++i) {
                const CatalogItem *item = &queue->items[i];

                if (!item_can_play(item)) {
                    continue;
                }

                char quri[64];
                snprintf(quri, sizeof(quri), "spotify:%s:%s",
                         item->kind == ITEM_EPISODE ? "episode" : "track", item->id);
                yyjson_mut_arr_add_strcpy(doc, uris, quri);
            }
        }

        yyjson_mut_obj_add_val(doc, root, "uris", uris);
    }

    if (restored->position_ms > 0) {
        yyjson_mut_obj_add_uint(doc, root, "position_ms", restored->position_ms);
    }

    char *body = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);

    if (!body) {
        return false;
    }

    HttpResponse response = {0};
    bool ok = api_request(spotify, "PUT", url, body, false, &response);
    free(body);
    api_response_free(&response);
    return ok;
}

bool spotify_play_radio(Spotify *spotify, const Playback *target, const CatalogItem *seed, bool play_first) {
    CatalogItem tracks[BROWSE_PAGE_SIZE];
    unsigned count = spotify_radio_tracks(spotify, seed, tracks, BROWSE_PAGE_SIZE);

    if (!count) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Could not find radio tracks for this selection.");
        return false;
    }

    if (play_first) {
        char ids[BROWSE_PAGE_SIZE][23];

        for (unsigned i = 0; i < count; ++i) {
            memcpy(ids[i], tracks[i].id, sizeof(ids[i]));
        }

        return spotify_play_tracks(spotify, target, (const char (*)[23])ids, count);
    }

    unsigned queued = 0;

    for (unsigned i = 0; i < count && queued < 5; ++i) {
        if (spotify_enqueue(spotify, target, &tracks[i])) {
            ++queued;
        }
    }

    return queued > 0;
}

bool spotify_play_item(Spotify *spotify, const Playback *target, const CatalogItem *item,
                       const BrowseRequest *context) {
    char body[256];

    if (!item_context_body(item, context, body, sizeof(body))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "This row is not a playable Spotify track or episode.");
        return false;
    }

    if (!api_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};
    char url[1024];
    Playback play_target = *target;
    play_target.resuming_disallowed = false;

    if (!player_command_url(&play_target, "play", url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Choose a Spotify device before playing a track.");
        return false;
    }

    if (!api_request(spotify, "PUT", url, body, false, &response)) {
        return false;
    }

    api_response_free(&response);
    snprintf(spotify->message, sizeof(spotify->message),
             "Track sent to your Spotify device. Refresh to update playback.");

    return true;
}

bool spotify_devices(Spotify *spotify, Devices *devices) {
    if (!api_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!api_request(spotify, "GET", "https://api.spotify.com/v1/me/player/devices", NULL, false, &response)) {
        return false;
    }

    bool ok = devices_parse(response.body, devices);
    api_response_free(&response);

    snprintf(spotify->message, sizeof(spotify->message), "%s",
             !ok ? "Invalid device response; previous list kept."
             : devices->truncated
                 ? "Device snapshot updated (first 32 entries only)."
                 : "Device snapshot updated. Select a device and Transfer; Refresh confirms the result.");

    return ok;
}

bool spotify_queue(Spotify *spotify, Queue *queue) {
    if (!api_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!api_request(spotify, "GET", "https://api.spotify.com/v1/me/player/queue", NULL, false, &response)) {
        return false;
    }

    bool ok = queue_parse(response.body, queue);
    api_response_free(&response);

    if (ok) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Queue snapshot: %u supported entries from %u returned%s. Pages are local; Queue reloads.",
                 queue->count, queue->received, queue->truncated ? " (first 50 inspected)" : "");
    }

    if (!ok) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Invalid queue response; previous snapshot kept.");
    }

    return ok;
}

static bool player_put(Spotify *spotify, const char *url, const char *body) {
    if (!api_ensure_token(spotify)) {
        return false;
    }

    HttpResponse response = {0};

    if (!api_request(spotify, "PUT", url, body, false, &response)) {
        return false;
    }

    api_response_free(&response);
    snprintf(spotify->message, sizeof(spotify->message),
             "Command accepted. Refresh confirms playback/device state.");

    return true;
}

bool spotify_options(Spotify *spotify, const Playback *target, bool shuffle, unsigned value) {
    char url[1024];

    if (!player_options_url(target, shuffle, value, url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Playback options are unavailable on this device.");
        return false;
    }

    return player_put(spotify, url, NULL);
}

bool spotify_transfer(Spotify *spotify, const Device *device, bool playing) {
    char body[640];

    if (!device_transfer_body(device, playing, body, sizeof(body))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "This device has no usable ID or is restricted.");
        return false;
    }

    return player_put(spotify, "https://api.spotify.com/v1/me/player", body);
}

bool spotify_seek(Spotify *spotify, const Playback *playback, unsigned position) {
    char url[1024];

    if (!player_seek_url(playback, position, url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Seeking is unavailable or the position is outside this item.");
        return false;
    }

    return player_put(spotify, url, NULL);
}

bool spotify_volume(Spotify *spotify, const Playback *playback, unsigned percent) {
    char url[1024];

    if (!player_volume_url(playback, percent, url, sizeof(url))) {
        snprintf(spotify->message, sizeof(spotify->message),
                 "Volume control is unavailable or outside 0-100%%.");
        return false;
    }

    return player_put(spotify, url, NULL);
}
