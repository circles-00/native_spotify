#include "bridge_internal.h"
#include "core.h"
#include "spotify_bridge.h"
#include "yyjson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// NOTE: spclient playlist reads and edits for the Shazam history playlist. Every call fails
// soft (null or false) when the bridge is not built or not signed in, so Kotlin falls back
// to the Web API. All of these block on the network and must stay off the UI thread.

#define SPCLIENT_TIMEOUT_MS 15000u
#define SPCLIENT_ROOTLIST_LIMIT 500u

static bool spclient_ready(void) {
    return bridge_built() && bridge_has_login();
}

static jstring mut_json_string(JNIEnv *env, yyjson_mut_doc *doc) {
    char *text = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);

    if (!text) {
        return NULL;
    }

    jstring result = (*env)->NewStringUTF(env, text);
    free(text);
    return result;
}

static bool track_id_from_uri(const char *uri, char id_out[23]) {
    static const char prefix[] = "spotify:track:";

    if (!uri || strncmp(uri, prefix, sizeof(prefix) - 1)) {
        return false;
    }

    const char *id = uri + sizeof(prefix) - 1;

    if (!spotify_id_valid(id)) {
        return false;
    }

    snprintf(id_out, 23, "%s", id);
    return true;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_spclientAvailable(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    return spclient_ready() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jstring JNICALL Java_app_nativespotify_NativeCore_spclientRootlist(JNIEnv *env, jobject self) {
    (void)self;

    if (!spclient_ready()) {
        return NULL;
    }

    CatalogItem *items = calloc(SPCLIENT_ROOTLIST_LIMIT, sizeof(*items));

    if (!items) {
        return NULL;
    }

    char account[64] = {0};
    char error[160] = {0};
    unsigned count = bridge_rootlist_account(items, SPCLIENT_ROOTLIST_LIMIT, account, sizeof(account),
                                             SPCLIENT_TIMEOUT_MS, error, sizeof(error));

    if (!count) {
        free(items);
        return NULL;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc) {
        free(items);
        return NULL;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_strcpy(doc, root, "user", account);

    yyjson_mut_val *playlists = yyjson_mut_arr(doc);

    for (unsigned i = 0; i < count; ++i) {
        yyjson_mut_val *entry = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strcpy(doc, entry, "id", items[i].id);
        yyjson_mut_obj_add_strcpy(doc, entry, "name", items[i].title);
        yyjson_mut_obj_add_strcpy(doc, entry, "ownerId", items[i].owner_id);
        yyjson_mut_obj_add_bool(doc, entry, "public", items[i].public_playlist);
        yyjson_mut_arr_add_val(playlists, entry);
    }

    yyjson_mut_obj_add_val(doc, root, "playlists", playlists);
    free(items);

    return mut_json_string(env, doc);
}

JNIEXPORT jstring JNICALL Java_app_nativespotify_NativeCore_spclientPlaylistPage(JNIEnv *env, jobject self,
                                                                                 jstring playlist_id,
                                                                                 jint from, jint length) {
    (void)self;
    char id[23];

    if (!spclient_ready() || !bridge_text(env, playlist_id, id, sizeof(id)) || !spotify_id_valid(id) ||
        from < 0 || length <= 0) {
        return NULL;
    }

    BridgePlaylistPage *page = calloc(1, sizeof(*page));

    if (!page) {
        return NULL;
    }

    char error[160] = {0};
    bool ok = bridge_playlist_page(id, (unsigned)from, (unsigned)length, true, SPCLIENT_TIMEOUT_MS, page,
                                   error, sizeof(error));

    // NOTE: A window that moved nowhere, or whose songs could not be described, is a failure,
    // so the caller falls back to the Web API instead of showing an empty history.
    bool stalled = ok && !page->scanned && (unsigned)from < page->total;
    bool undescribed = ok && page->track_ids > 0 && !page->count;

    if (!ok || stalled || undescribed) {
        free(page);
        return NULL;
    }

    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);

    if (!doc) {
        free(page);
        return NULL;
    }

    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_strcpy(doc, root, "revision", page->revision);
    yyjson_mut_obj_add_uint(doc, root, "total", page->total);
    yyjson_mut_obj_add_uint(doc, root, "scanned", page->scanned);

    yyjson_mut_val *entries = yyjson_mut_arr(doc);

    for (unsigned i = 0; i < page->item_count; ++i) {
        char track_id[23];

        if (!track_id_from_uri(page->item_uris[i], track_id)) {
            continue;
        }

        const CatalogItem *found = NULL;

        for (unsigned j = 0; j < page->count; ++j) {
            if (!strcmp(page->items[j].id, track_id)) {
                found = &page->items[j];
                break;
            }
        }

        if (!found || !found->title[0]) {
            continue;
        }

        yyjson_mut_val *entry = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strcpy(doc, entry, "id", found->id);
        yyjson_mut_obj_add_strcpy(doc, entry, "title", found->title);
        yyjson_mut_obj_add_strcpy(doc, entry, "artist", found->detail);
        yyjson_mut_obj_add_strcpy(doc, entry, "album", found->album_title);
        yyjson_mut_obj_add_strcpy(doc, entry, "artwork", found->artwork);
        yyjson_mut_obj_add_int(doc, entry, "timestampMs", page->item_timestamps_ms[i]);
        yyjson_mut_obj_add_uint(doc, entry, "position", (unsigned)from + i);
        yyjson_mut_arr_add_val(entries, entry);
    }

    yyjson_mut_obj_add_val(doc, root, "items", entries);
    free(page);

    return mut_json_string(env, doc);
}

JNIEXPORT jstring JNICALL Java_app_nativespotify_NativeCore_spclientCreatePlaylist(JNIEnv *env, jobject self,
                                                                                   jstring name,
                                                                                   jstring description) {
    (void)self;
    char pname[128];
    char pdescription[256] = {0};

    if (!spclient_ready() || !bridge_text(env, name, pname, sizeof(pname)) || !pname[0]) {
        return NULL;
    }

    if (description) {
        bridge_text(env, description, pdescription, sizeof(pdescription));
    }

    char id[23] = {0};
    char error[160] = {0};

    if (!bridge_playlist_create(pname, pdescription, SPCLIENT_TIMEOUT_MS, id, error, sizeof(error))) {
        return NULL;
    }

    return (*env)->NewStringUTF(env, id);
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_spclientRootlistAddFirst(JNIEnv *env,
                                                                                      jobject self,
                                                                                      jstring playlist_uri) {
    (void)self;
    char uri[64];

    if (!spclient_ready() || !bridge_text(env, playlist_uri, uri, sizeof(uri))) {
        return JNI_FALSE;
    }

    char error[160] = {0};
    bool ok = bridge_rootlist_add_first(uri, SPCLIENT_TIMEOUT_MS, error, sizeof(error));

    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_spclientAddFirst(JNIEnv *env, jobject self,
                                                                              jstring playlist_id,
                                                                              jstring track_uri) {
    (void)self;
    char pid[23];
    char uri[64];

    if (!spclient_ready() || !bridge_text(env, playlist_id, pid, sizeof(pid)) ||
        !bridge_text(env, track_uri, uri, sizeof(uri))) {
        return JNI_FALSE;
    }

    char error[160] = {0};
    bool ok = bridge_playlist_add_first(pid, uri, SPCLIENT_TIMEOUT_MS, error, sizeof(error));

    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_spclientRemoveAt(JNIEnv *env, jobject self,
                                                                              jstring playlist_id,
                                                                              jstring track_uri,
                                                                              jint position) {
    (void)self;
    char pid[23];
    char uri[64];

    if (!spclient_ready() || position < 0 || !bridge_text(env, playlist_id, pid, sizeof(pid)) ||
        !bridge_text(env, track_uri, uri, sizeof(uri))) {
        return JNI_FALSE;
    }

    char error[160] = {0};
    bool ok =
        bridge_playlist_remove_at(pid, uri, (unsigned)position, SPCLIENT_TIMEOUT_MS, error, sizeof(error));

    return ok ? JNI_TRUE : JNI_FALSE;
}
