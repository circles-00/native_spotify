#include "bridge_internal.h"
#include "app.h"
#include "collection.h"
#include "core.h"
#include "credits.h"
#include "friends.h"
#include "lyrics.h"
#include "qr.h"
#include "yyjson.h"
#include <stdlib.h>
#include <time.h>

static void add_item(yyjson_mut_doc *doc, yyjson_mut_val *array, const CatalogItem *item) {
    yyjson_mut_val *object = yyjson_mut_arr_add_obj(doc, array);
    yyjson_mut_obj_add_int(doc, object, "kind", item->kind);
    yyjson_mut_obj_add_str(doc, object, "id", item->id);
    yyjson_mut_obj_add_str(doc, object, "title", item->title);
    yyjson_mut_obj_add_str(doc, object, "detail", item->detail);
    yyjson_mut_obj_add_str(doc, object, "guests", item->guest_artists);
    yyjson_mut_obj_add_str(doc, object, "artwork", item->artwork);
    yyjson_mut_obj_add_bool(doc, object, "playable", item_can_play(item));
    yyjson_mut_obj_add_uint(doc, object, "durationMs", item->duration_known ? item->duration_ms : 0);
    yyjson_mut_obj_add_bool(doc, object, "explicit", item->explicit_content);
    yyjson_mut_obj_add_bool(doc, object, "liked", item->liked);
    yyjson_mut_obj_add_bool(doc, object, "likeUnknown", item->like_unknown);
    yyjson_mut_obj_add_uint(doc, object, "trackNumber", item->track_number);
    yyjson_mut_obj_add_uint(doc, object, "discNumber", item->disc_number);
    yyjson_mut_obj_add_str(doc, object, "artistId", item->artist_id);
    yyjson_mut_obj_add_str(doc, object, "albumId", item->album_id);
    yyjson_mut_obj_add_str(doc, object, "albumTitle", item->album_title);
    yyjson_mut_obj_add_str(doc, object, "releaseDate", item->release_date);
    yyjson_mut_obj_add_str(doc, object, "albumType", item->album_type);
    yyjson_mut_obj_add_str(doc, object, "ownerId", item->owner_id);
}

static void add_items(yyjson_mut_doc *doc, yyjson_mut_val *object, const char *key, const CatalogItem *items,
                      unsigned count) {
    yyjson_mut_val *array = yyjson_mut_obj_add_arr(doc, object, key);

    for (unsigned i = 0; i < count; ++i) {
        add_item(doc, array, &items[i]);
    }
}

static void add_list(yyjson_mut_doc *doc, yyjson_mut_val *root, const char *key, const ListView *list,
                     const char *owner) {
    yyjson_mut_val *object = yyjson_mut_obj_add_obj(doc, root, key);
    yyjson_mut_obj_add_str(doc, object, "owner", owner ? owner : "");
    yyjson_mut_obj_add_int(doc, object, "kind", list->request.kind);
    yyjson_mut_obj_add_int(doc, object, "searchFilter", list->request.filter);
    yyjson_mut_obj_add_str(doc, object, "query", list->request.query);
    yyjson_mut_obj_add_str(doc, object, "id", list->request.id);
    yyjson_mut_obj_add_str(doc, object, "title", list->request.title);
    yyjson_mut_obj_add_str(doc, object, "artwork", list->request.artwork);
    yyjson_mut_obj_add_uint(doc, object, "first", list->first);
    yyjson_mut_obj_add_uint(doc, object, "count", list->count);
    yyjson_mut_obj_add_uint(doc, object, "total", list->total);
    yyjson_mut_obj_add_uint(doc, object, "durationMs", app_list_duration_ready(list) ? list->duration_ms : 0);
    yyjson_mut_obj_add_int(doc, object, "sort", list->sort);
    yyjson_mut_obj_add_bool(doc, object, "descending", list->sort_descending);
    yyjson_mut_obj_add_str(doc, object, "filter", list->filter);
    yyjson_mut_obj_add_bool(doc, object, "loaded", list->loaded);
    yyjson_mut_obj_add_bool(doc, object, "more", list->more);
    yyjson_mut_obj_add_bool(doc, object, "loading", list->loading);
    yyjson_mut_obj_add_uint(doc, object, "revision", list->revision);
    yyjson_mut_obj_add_bool(doc, object, "arrangeable", app_list_arrangeable(list->request.kind));
    add_items(doc, object, "rows", list->rows, list->rows_count);
}

static void add_page(yyjson_mut_doc *doc, yyjson_mut_val *array, const BrowsePage *page, bool loaded) {
    yyjson_mut_val *object = yyjson_mut_arr_add_obj(doc, array);
    yyjson_mut_obj_add_uint(doc, object, "total", page->total);
    yyjson_mut_obj_add_bool(doc, object, "loaded", loaded);
    add_items(doc, object, "items", page->items, page->count);
}

static void add_details(yyjson_mut_doc *doc, yyjson_mut_val *root, const CollectionInfo *details) {
    yyjson_mut_val *object = yyjson_mut_obj_add_obj(doc, root, "details");
    yyjson_mut_val *item = yyjson_mut_obj_add_arr(doc, object, "item");
    add_item(doc, item, &details->item);
    yyjson_mut_val *artist = yyjson_mut_obj_add_arr(doc, object, "artist");
    add_item(doc, artist, &details->artist);
    add_items(doc, object, "popular", details->popular, details->popular_count);

    char release[128] = {0};
    char duration[64] = {0};
    collection_release_label(details, release, sizeof(release));
    collection_duration_label(details->duration_ms, duration, sizeof(duration));
    yyjson_mut_obj_add_strcpy(doc, object, "release", release);
    yyjson_mut_obj_add_strcpy(doc, object, "duration", details->duration_ms ? duration : "");
    yyjson_mut_obj_add_str(doc, object, "label", details->label);
    yyjson_mut_obj_add_str(doc, object, "copyrights", details->copyrights);
    yyjson_mut_obj_add_uint(doc, object, "totalTracks", details->total_tracks);
    yyjson_mut_obj_add_uint(doc, object, "followers", details->followers_known ? details->followers : 0);
    yyjson_mut_obj_add_bool(doc, object, "followersKnown", details->followers_known);
    yyjson_mut_obj_add_bool(doc, object, "popularLoaded", details->popular_loaded);
    yyjson_mut_obj_add_bool(doc, object, "loaded", details->loaded);
    yyjson_mut_obj_add_bool(doc, object, "saved", details->saved);
    yyjson_mut_obj_add_bool(doc, object, "savedKnown", details->saved_known);
    yyjson_mut_obj_add_bool(doc, object, "saving", details->saving);
    yyjson_mut_obj_add_bool(doc, object, "permissionRequired", details->permission_required);
}

static void add_profile(yyjson_mut_doc *doc, yyjson_mut_val *root, const ProfileInfo *profile) {
    yyjson_mut_val *object = yyjson_mut_obj_add_obj(doc, root, "profile");
    yyjson_mut_obj_add_str(doc, object, "id", profile->id);
    yyjson_mut_obj_add_str(doc, object, "name", profile->name);
    yyjson_mut_obj_add_str(doc, object, "artwork", profile->artwork);
    yyjson_mut_obj_add_bool(doc, object, "loaded", profile->loaded);
}

static void add_playback(yyjson_mut_doc *doc, yyjson_mut_val *root, const View *view) {
    const Playback *playback = &view->playback;
    yyjson_mut_val *object = yyjson_mut_obj_add_obj(doc, root, "playback");
    yyjson_mut_obj_add_bool(doc, object, "playing", playback->playing);
    yyjson_mut_obj_add_bool(doc, object, "shuffle", playback->shuffle);
    yyjson_mut_obj_add_int(doc, object, "repeat", playback->repeat);
    yyjson_mut_obj_add_str(doc, object, "uri", playback->uri);
    yyjson_mut_obj_add_str(doc, object, "contextUri", playback->context_uri);
    yyjson_mut_obj_add_str(doc, object, "title", playback->title);
    yyjson_mut_obj_add_str(doc, object, "artist", playback->artist);
    yyjson_mut_obj_add_str(doc, object, "artistId", playback->artist_id);
    yyjson_mut_obj_add_str(doc, object, "album", playback->album);
    yyjson_mut_obj_add_str(doc, object, "albumId", playback->album_id);
    yyjson_mut_obj_add_str(doc, object, "artwork", playback->artwork);
    yyjson_mut_obj_add_str(doc, object, "device", playback->device);
    yyjson_mut_obj_add_uint(doc, object, "positionMs", playback->position_ms);
    yyjson_mut_obj_add_uint(doc, object, "durationMs", playback->duration_ms);
    yyjson_mut_obj_add_bool(doc, object, "hasDevice", playback->has_device);
    yyjson_mut_obj_add_bool(doc, object, "canSeek", !view->changing_track && playback_can_seek(playback));
    yyjson_mut_obj_add_bool(doc, object, "changingTrack", view->changing_track);
    yyjson_mut_obj_add_bool(doc, object, "seeking", view->seeking);
    yyjson_mut_obj_add_bool(doc, object, "canPrevious", !playback->skipping_previous_disallowed);
    yyjson_mut_obj_add_bool(doc, object, "canNext", !playback->skipping_next_disallowed);
    yyjson_mut_obj_add_bool(doc, object, "liked", view->playback_liked);
    yyjson_mut_obj_add_bool(doc, object, "likeUnknown", view->playback_like_unknown);
    yyjson_mut_obj_add_str(doc, object, "deviceId", playback->device_id);
    yyjson_mut_obj_add_int(doc, object, "volume", playback->volume_percent);
    yyjson_mut_obj_add_bool(doc, object, "canVolume", playback_can_volume(playback));
    yyjson_mut_obj_add_uint(doc, object, "revision", view->playback_revision);
}

static void add_devices(yyjson_mut_doc *doc, yyjson_mut_val *root, const View *view) {
    yyjson_mut_val *object = yyjson_mut_obj_add_obj(doc, root, "devices");
    yyjson_mut_obj_add_str(doc, object, "engineId", view->engine_device_id);
    yyjson_mut_obj_add_bool(doc, object, "remoteSelected", view->remote_selected);
    yyjson_mut_val *items = yyjson_mut_obj_add_arr(doc, object, "items");

    for (unsigned i = 0; i < view->devices.count; ++i) {
        const Device *device = &view->devices.items[i];
        yyjson_mut_val *item = yyjson_mut_arr_add_obj(doc, items);
        yyjson_mut_obj_add_str(doc, item, "id", device->id);
        yyjson_mut_obj_add_str(doc, item, "name", device->name);
        yyjson_mut_obj_add_str(doc, item, "type", device->type);
        yyjson_mut_obj_add_bool(doc, item, "active", device->active);
        yyjson_mut_obj_add_bool(doc, item, "restricted", device->restricted);
        yyjson_mut_obj_add_bool(doc, item, "canTransfer", device_can_transfer(device));
    }
}

// Snapshots are built on one thread, so the QR pattern is kept between them
// and only encoded again when the Jam changes.
static QrCode jam_qr;
static unsigned jam_qr_revision;

static void add_jam_qr(yyjson_mut_doc *doc, yyjson_mut_val *jam, const char *link, unsigned revision) {
    if (jam_qr_revision != revision) {
        jam_qr_revision = revision;
        qr_encode(link, &jam_qr);
    }

    if (!link[0] || !jam_qr.size) {
        return;
    }

    char bits[QR_SIZE_MAX * QR_SIZE_MAX + 1];
    unsigned count = jam_qr.size * jam_qr.size;

    for (unsigned i = 0; i < count; ++i) {
        bits[i] = jam_qr.dark[i] ? '1' : '0';
    }

    bits[count] = 0;
    yyjson_mut_obj_add_uint(doc, jam, "qrSize", jam_qr.size);
    yyjson_mut_obj_add_strcpy(doc, jam, "qr", bits);
}

static void add_jam(yyjson_mut_doc *doc, yyjson_mut_val *root, const View *view) {
    yyjson_mut_val *jam = yyjson_mut_obj_add_obj(doc, root, "jam");
    yyjson_mut_obj_add_bool(doc, jam, "active", view->jam.active);
    yyjson_mut_obj_add_bool(doc, jam, "owner", view->jam.owner);
    yyjson_mut_obj_add_bool(doc, jam, "busy", view->jam.busy);
    yyjson_mut_obj_add_bool(doc, jam, "updating", view->jam.updating);
    yyjson_mut_obj_add_uint(doc, jam, "revision", view->jam.revision);
    yyjson_mut_obj_add_bool(doc, jam, "queueOnly", view->jam.queue_only);
    yyjson_mut_obj_add_bool(doc, jam, "volumeAvailable", view->jam.volume_available);
    yyjson_mut_obj_add_bool(doc, jam, "volumeAllowed", view->jam.volume_allowed);
    yyjson_mut_obj_add_str(doc, jam, "error", view->jam.error);

    char invite[SEARCH_CAPACITY] = {0};

    if (view->jam.has_link && app_jam_invite(view->jam.revision, invite, sizeof(invite))) {
        yyjson_mut_obj_add_strcpy(doc, jam, "link", invite);
    }

    add_jam_qr(doc, jam, invite, view->jam.active ? view->jam.revision : 0);

    if (!view->jam.active) {
        return;
    }

    static JamPeople people;
    app_jam_people(view, &people);
    yyjson_mut_val *members = yyjson_mut_obj_add_arr(doc, jam, "members");

    for (unsigned i = 0; i < people.count; ++i) {
        yyjson_mut_val *member = yyjson_mut_arr_add_obj(doc, members);
        yyjson_mut_obj_add_strcpy(doc, member, "name", people.members[i].name);
        yyjson_mut_obj_add_strcpy(doc, member, "image", people.members[i].image);
        yyjson_mut_obj_add_bool(doc, member, "host", people.members[i].host);
    }

    // One entry per queue row: the one-based member who queued it, or zero.
    yyjson_mut_val *queued_by = yyjson_mut_obj_add_arr(doc, jam, "queuedBy");

    for (unsigned i = 0; i < view->queue.count && i < QUEUE_LIMIT; ++i) {
        yyjson_mut_arr_add_uint(doc, queued_by, people.added_by[i]);
    }
}

static void add_queue(yyjson_mut_doc *doc, yyjson_mut_val *root, const Queue *queue) {
    yyjson_mut_val *object = yyjson_mut_obj_add_obj(doc, root, "queue");
    yyjson_mut_obj_add_uint(doc, object, "first", queue->first);
    yyjson_mut_obj_add_uint(doc, object, "total", queue->total);
    yyjson_mut_obj_add_uint(doc, object, "queued", queue->queued);
    yyjson_mut_obj_add_uint(doc, object, "added", queue->added);
    yyjson_mut_obj_add_bool(doc, object, "hasCurrent", queue->has_current);

    if (queue->has_current) {
        add_item(doc, yyjson_mut_obj_add_arr(doc, object, "current"), &queue->current);
    }

    add_items(doc, object, "items", queue->items, queue->count);
}

static void add_lyrics(yyjson_mut_doc *doc, yyjson_mut_val *root, const View *view) {
    const Lyrics *lyrics = &view->lyrics;
    yyjson_mut_val *object = yyjson_mut_obj_add_obj(doc, root, "lyrics");
    bool current = lyrics_match(lyrics, &view->playback);
    yyjson_mut_obj_add_int(doc, object, "state", current ? lyrics->state : LYRICS_LOADING);
    yyjson_mut_obj_add_str(doc, object, "uri", lyrics->uri);
    yyjson_mut_obj_add_bool(doc, object, "wordSynced", current && lyrics->word_synced);

    int active = current && lyrics->state == LYRICS_SYNCED
                     ? lyrics_active_line(lyrics, view->playback.position_ms)
                     : -1;
    yyjson_mut_obj_add_int(doc, object, "active", active);

    if (current && lyrics->state == LYRICS_PLAIN) {
        yyjson_mut_obj_add_str(doc, object, "text", lyrics->text);
    }

    yyjson_mut_val *lines = yyjson_mut_obj_add_arr(doc, object, "lines");

    for (unsigned i = 0; current && lyrics->state == LYRICS_SYNCED && i < lyrics->count; ++i) {
        const LyricLine *entry = &lyrics->lines[i];
        const char *line_text = lyrics->text + entry->text;
        yyjson_mut_val *line = yyjson_mut_arr_add_obj(doc, lines);
        yyjson_mut_obj_add_uint(doc, line, "timeMs", entry->time_ms);
        yyjson_mut_obj_add_uint(doc, line, "endMs", lyrics_line_end(lyrics, i, view->playback.duration_ms));
        yyjson_mut_obj_add_str(doc, line, "text", line_text);
        yyjson_mut_obj_add_bool(doc, line, "background", (entry->flags & LYRIC_LINE_BACKGROUND) != 0);
        yyjson_mut_obj_add_bool(doc, line, "opposite", (entry->flags & LYRIC_LINE_OPPOSITE) != 0);

        if (entry->word_count > 0) {
            yyjson_mut_val *words = yyjson_mut_obj_add_arr(doc, line, "words");

            for (unsigned w = 0; w < entry->word_count; ++w) {
                const LyricWord *word = &lyrics->words[entry->word_start + w];
                yyjson_mut_val *item = yyjson_mut_arr_add_obj(doc, words);
                yyjson_mut_obj_add_uint(doc, item, "startMs", word->start_ms);
                yyjson_mut_obj_add_uint(doc, item, "endMs", word->end_ms);
                yyjson_mut_obj_add_strncpy(doc, item, "text", line_text + word->offset, word->length);
            }
        }
    }
}

static void add_friends(yyjson_mut_doc *doc, yyjson_mut_val *root, const View *view) {
    const Friends *friends = &view->friends;
    yyjson_mut_val *object = yyjson_mut_obj_add_obj(doc, root, "friends");
    yyjson_mut_obj_add_bool(doc, object, "available", friends_available());
    yyjson_mut_obj_add_int(doc, object, "state", friends->state);
    yyjson_mut_obj_add_bool(doc, object, "connected", friends->connected);
    yyjson_mut_obj_add_uint(doc, object, "revision", friends->revision);
    yyjson_mut_obj_add_str(doc, object, "error", friends->error);

    uint64_t now_ms = (uint64_t)time(NULL) * 1000ULL;
    yyjson_mut_val *items = yyjson_mut_obj_add_arr(doc, object, "items");

    for (unsigned i = 0; i < friends->count; ++i) {
        const FriendActivity *entry = &friends->items[i];
        yyjson_mut_val *item = yyjson_mut_arr_add_obj(doc, items);

        char age[24] = {0};
        friends_format_age(entry->timestamp_ms, now_ms, age, sizeof(age));

        char user_id[128] = {0};
        friends_profile_id(entry, user_id, sizeof(user_id));

        yyjson_mut_obj_add_uint(doc, item, "timestampMs", entry->timestamp_ms);
        yyjson_mut_obj_add_bool(doc, item, "isPlaying", entry->is_playing);
        yyjson_mut_obj_add_strcpy(doc, item, "age", age);
        yyjson_mut_obj_add_str(doc, item, "userName", entry->user_name);
        yyjson_mut_obj_add_str(doc, item, "userUri", entry->user_uri);
        yyjson_mut_obj_add_strcpy(doc, item, "userId", user_id);
        yyjson_mut_obj_add_str(doc, item, "userImage", entry->user_image);
        yyjson_mut_obj_add_str(doc, item, "trackId", entry->track_id);
        yyjson_mut_obj_add_str(doc, item, "trackName", entry->track_name);
        yyjson_mut_obj_add_str(doc, item, "artistId", entry->artist_id);
        yyjson_mut_obj_add_str(doc, item, "artistName", entry->artist_name);
        yyjson_mut_obj_add_str(doc, item, "albumId", entry->album_id);
        yyjson_mut_obj_add_str(doc, item, "albumName", entry->album_name);
        yyjson_mut_obj_add_int(doc, item, "contextKind", entry->context_kind);
        yyjson_mut_obj_add_str(doc, item, "contextId", entry->context_id);
        yyjson_mut_obj_add_str(doc, item, "contextName", entry->context_name);
        yyjson_mut_obj_add_str(doc, item, "trackImage", entry->track_image);
    }
}

static void add_credits(yyjson_mut_doc *doc, yyjson_mut_val *root, const View *view) {
    const TrackCredits *credits = &view->credits;
    yyjson_mut_val *object = yyjson_mut_obj_add_obj(doc, root, "credits");
    yyjson_mut_obj_add_int(doc, object, "state", credits->state);
    yyjson_mut_obj_add_uint(doc, object, "revision", credits->revision);
    yyjson_mut_obj_add_bool(doc, object, "available", credits->available);
    yyjson_mut_obj_add_bool(doc, object, "signingIn", credits->signing_in);
    yyjson_mut_obj_add_str(doc, object, "trackId", credits->track_id);
    yyjson_mut_obj_add_str(doc, object, "trackTitle", credits->track_title);
    yyjson_mut_obj_add_str(doc, object, "trackArtist", credits->track_artist);
    yyjson_mut_obj_add_str(doc, object, "trackArtwork", credits->track_artwork);
    yyjson_mut_obj_add_str(doc, object, "error", credits->error);

    yyjson_mut_val *roles = yyjson_mut_obj_add_arr(doc, object, "roles");

    for (unsigned r = 0; r < credits->role_count; ++r) {
        const CreditRole *role = &credits->roles[r];
        yyjson_mut_val *role_obj = yyjson_mut_arr_add_obj(doc, roles);
        yyjson_mut_obj_add_str(doc, role_obj, "title", role->title);

        yyjson_mut_val *artists = yyjson_mut_obj_add_arr(doc, role_obj, "artists");

        for (unsigned a = 0; a < role->artist_count; ++a) {
            const CreditArtist *artist = &role->artists[a];
            yyjson_mut_val *artist_obj = yyjson_mut_arr_add_obj(doc, artists);
            yyjson_mut_obj_add_str(doc, artist_obj, "name", artist->name);
            yyjson_mut_obj_add_str(doc, artist_obj, "artistId", artist->artist_id);
            yyjson_mut_obj_add_str(doc, artist_obj, "subroles", artist->subroles);
        }
    }

    yyjson_mut_val *sources = yyjson_mut_obj_add_arr(doc, object, "sources");

    for (unsigned s = 0; s < credits->source_count; ++s) {
        yyjson_mut_arr_add_str(doc, sources, credits->sources[s]);
    }
}

JNIEXPORT jbyteArray JNICALL Java_app_nativespotify_NativeCore_snapshot(JNIEnv *env, jobject self) {
    (void)self;
    View *view = malloc(sizeof(*view));
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!view || !doc) {
        free(view);
        yyjson_mut_doc_free(doc);
        return NULL;
    }

    app_snapshot_into(view);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    yyjson_mut_obj_add_bool(doc, root, "authenticated", view->authenticated);
    yyjson_mut_obj_add_bool(doc, root, "connecting", view->connecting);
    yyjson_mut_obj_add_bool(doc, root, "loadingIntro", view->loading_intro);
    yyjson_mut_obj_add_bool(doc, root, "playbackPreparing", view->playback_preparing);
    yyjson_mut_obj_add_str(doc, root, "status", view->status);

    const Announcement *banner = &view->announcement;

    if (banner->key[0]) {
        yyjson_mut_val *notice = yyjson_mut_obj_add_obj(doc, root, "announcement");
        const char *labels[] = {"Info", "Warning", "Critical"};
        yyjson_mut_obj_add_str(doc, notice, "key", banner->key);
        yyjson_mut_obj_add_str(doc, notice, "severity", labels[banner->severity]);
        yyjson_mut_obj_add_str(doc, notice, "title", banner->title);
        yyjson_mut_obj_add_str(doc, notice, "message", banner->message);
        yyjson_mut_obj_add_bool(doc, notice, "dismissible", banner->dismissible);
    }

    yyjson_mut_obj_add_str(doc, root, "clientId", view->settings.client_id);
    yyjson_mut_obj_add_uint(doc, root, "session", view->session_revision);
    yyjson_mut_obj_add_bool(doc, root, "searchRadio", view->settings.search_radio);
    yyjson_mut_obj_add_int(doc, root, "recProvider", view->settings.rec_provider);
    yyjson_mut_obj_add_uint(doc, root, "librarySort", (uint64_t)view->library_sort);
    yyjson_mut_obj_add_bool(doc, root, "libraryByYou", view->library_by_you);
    add_profile(doc, root, &view->profile);

    yyjson_mut_val *library = yyjson_mut_obj_add_arr(doc, root, "library");

    for (unsigned i = 0; i < 3; ++i) {
        add_page(doc, library, &view->library[i], view->library_loaded[i]);
    }

    add_items(doc, root, "recent", view->recent, view->recent_count);
    yyjson_mut_obj_add_bool(doc, root, "recentLoaded", view->recent_loaded);
    yyjson_mut_obj_add_bool(doc, root, "recentPermissionRequired", view->recent_permission_required);
    add_items(doc, root, "dailyMixes", view->daily_mixes, view->daily_mix_count);
    add_items(doc, root, "discoverMixes", view->discover_mixes, view->discover_mix_count);
    add_items(doc, root, "suggestedPlaylists", view->suggested_playlists, view->suggested_playlist_count);
    add_items(doc, root, "recommendedTracks", view->recommended_tracks, view->recommended_track_count);
    yyjson_mut_obj_add_uint(doc, root, "homeRefreshMask", view->home_refresh_mask);
    add_items(doc, root, "customHome", view->custom_home, view->custom_home_count);

    yyjson_mut_val *rec_preview = yyjson_mut_obj_add_obj(doc, root, "recPreview");
    yyjson_mut_obj_add_bool(doc, rec_preview, "loading", view->rec_preview.loading);
    yyjson_mut_obj_add_bool(doc, rec_preview, "ready", view->rec_preview.ready);
    yyjson_mut_obj_add_uint(doc, rec_preview, "count", view->rec_preview.count);
    yyjson_mut_obj_add_uint(doc, rec_preview, "uniqueArtists", view->rec_preview.unique_artists);
    yyjson_mut_obj_add_bool(doc, rec_preview, "savingPlaylist", view->rec_preview.saving_playlist);
    yyjson_mut_obj_add_bool(doc, rec_preview, "pinnedHome", view->rec_preview.pinned_home);
    yyjson_mut_obj_add_str(doc, rec_preview, "savedPlaylistId", view->rec_preview.saved_playlist_id);
    yyjson_mut_obj_add_str(doc, rec_preview, "savedPlaylistName", view->rec_preview.saved_playlist_name);
    yyjson_mut_obj_add_str(doc, rec_preview, "error", view->rec_preview.error);
    yyjson_mut_obj_add_str(doc, rec_preview, "saveNotice", view->rec_preview.save_notice);

    RecPreviewTrack preview_tracks[REC_RESULT_LIMIT];
    unsigned preview_count = app_rec_preview_tracks(preview_tracks, REC_RESULT_LIMIT);
    yyjson_mut_val *preview_arr = yyjson_mut_obj_add_arr(doc, rec_preview, "tracks");

    for (unsigned i = 0; i < preview_count; ++i) {
        yyjson_mut_val *t = yyjson_mut_arr_add_obj(doc, preview_arr);
        yyjson_mut_obj_add_str(doc, t, "id", preview_tracks[i].id);
        yyjson_mut_obj_add_str(doc, t, "title", preview_tracks[i].title);
        yyjson_mut_obj_add_str(doc, t, "detail", preview_tracks[i].detail);
        yyjson_mut_obj_add_str(doc, t, "artwork", preview_tracks[i].artwork);
        yyjson_mut_obj_add_uint(doc, t, "durationMs", preview_tracks[i].duration_ms);
        yyjson_mut_obj_add_bool(doc, t, "playable", preview_tracks[i].playable);
        yyjson_mut_obj_add_bool(doc, t, "explicit", preview_tracks[i].explicit_content);
        yyjson_mut_obj_add_bool(doc, t, "liked", preview_tracks[i].liked);
    }

    yyjson_mut_val *seed_browser = yyjson_mut_obj_add_obj(doc, root, "recSeedBrowser");
    yyjson_mut_obj_add_bool(doc, seed_browser, "loading", view->rec_seed_browser.loading);
    yyjson_mut_obj_add_bool(doc, seed_browser, "drilled", view->rec_seed_browser.drilled);
    yyjson_mut_obj_add_str(doc, seed_browser, "containerTitle", view->rec_seed_browser.container_title);
    yyjson_mut_obj_add_str(doc, seed_browser, "containerId", view->rec_seed_browser.container_id);
    yyjson_mut_obj_add_str(doc, seed_browser, "error", view->rec_seed_browser.error);

    RecSeedItem seed_items[REC_SEED_RESULTS_LIMIT];
    unsigned seed_item_count = app_rec_seed_items(seed_items, REC_SEED_RESULTS_LIMIT);
    yyjson_mut_val *seed_arr = yyjson_mut_obj_add_arr(doc, seed_browser, "items");

    for (unsigned i = 0; i < seed_item_count; ++i) {
        yyjson_mut_val *s = yyjson_mut_arr_add_obj(doc, seed_arr);
        yyjson_mut_obj_add_int(doc, s, "kind", seed_items[i].kind);
        yyjson_mut_obj_add_str(doc, s, "id", seed_items[i].id);
        yyjson_mut_obj_add_str(doc, s, "title", seed_items[i].title);
        yyjson_mut_obj_add_str(doc, s, "detail", seed_items[i].detail);
        yyjson_mut_obj_add_str(doc, s, "artwork", seed_items[i].artwork);
        yyjson_mut_obj_add_str(doc, s, "releaseDate", seed_items[i].release_date);
        yyjson_mut_obj_add_uint(doc, s, "durationMs", seed_items[i].duration_ms);
        yyjson_mut_obj_add_bool(doc, s, "playable", seed_items[i].playable);
    }

    yyjson_mut_val *additions_arr = yyjson_mut_obj_add_arr(doc, root, "additions");

    for (unsigned i = 0; i < PLAYLIST_ADD_HISTORY; ++i) {
        if (view->additions[i].state != SONG_ADD_IDLE && view->additions[i].playlist_id[0] &&
            view->additions[i].track_id[0]) {
            yyjson_mut_val *a = yyjson_mut_arr_add_obj(doc, additions_arr);
            yyjson_mut_obj_add_str(doc, a, "playlistId", view->additions[i].playlist_id);
            yyjson_mut_obj_add_str(doc, a, "trackId", view->additions[i].track_id);
            yyjson_mut_obj_add_int(doc, a, "state", view->additions[i].state);
        }
    }
    add_list(doc, root, "list", &view->list, view->list_owner);
    add_list(doc, root, "playlists", &view->playlists, NULL);
    add_details(doc, root, &view->details);
    add_items(doc, root, "searchArtists", view->search_artists, view->search_artist_count);
    add_items(doc, root, "searchAlbums", view->search_albums, view->search_album_count);
    add_items(doc, root, "searchPlaylists", view->search_playlists, view->search_playlist_count);
    add_items(doc, root, "history", view->search_history, view->search_history_count);
    yyjson_mut_obj_add_uint(doc, root, "artistLikedCount", view->artist_liked_count);
    yyjson_mut_obj_add_bool(doc, root, "artistLikesReady", view->artist_likes_ready);
    yyjson_mut_obj_add_bool(doc, root, "artistLikesFailed", view->artist_likes_failed);
    add_playback(doc, root, view);
    add_queue(doc, root, &view->queue);
    add_devices(doc, root, view);
    add_lyrics(doc, root, view);
    add_friends(doc, root, view);

    add_jam(doc, root, view);

    add_credits(doc, root, view);
    yyjson_mut_obj_add_int(doc, root, "engine", view->engine);
    yyjson_mut_obj_add_str(doc, root, "engineMessage", view->engine_message);
    yyjson_mut_obj_add_uint(doc, root, "setupRevision", view->setup_revision);

    if (view->list.request.kind == BROWSE_SEARCH && view->list.loaded) {
        const CatalogItem *top =
            browse_search_top(view->list.request.query, view->list.rows, view->list.rows_count,
                              view->search_artists, view->search_artist_count, view->search_albums,
                              view->search_album_count, view->search_playlists, view->search_playlist_count);

        if (top) {
            add_item(doc, yyjson_mut_obj_add_arr(doc, root, "searchTop"), top);
        }
    }

    size_t length = 0;
    char *json = yyjson_mut_write(doc, 0, &length);
    jbyteArray result = json ? bridge_bytes(env, json, (jsize)length) : NULL;

    free(json);
    yyjson_mut_doc_free(doc);
    free(view);
    return result;
}
