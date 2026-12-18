#include "android_host.h"
#include "app.h"
#include "canvas.h"
#include "canvas_raster.h"
#include "collection.h"
#include "core.h"
#include "friends.h"
#include "lyrics.h"
#include "platform.h"
#include "shazam.h"
#include "yyjson.h"

#include <jni.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static pthread_mutex_t start_lock = PTHREAD_MUTEX_INITIALIZER;
static bool started;

JNIEXPORT jint JNI_OnLoad(JavaVM *vm, void *reserved) {
    (void)reserved;
    JNIEnv *env = NULL;

    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK || !android_host_load(vm, env)) {
        return JNI_ERR;
    }

    return JNI_VERSION_1_6;
}

static bool text(JNIEnv *env, jstring source, char *out, size_t capacity) {
    out[0] = 0;

    if (!source) {
        return true;
    }

    const char *chars = (*env)->GetStringUTFChars(env, source, NULL);

    if (!chars) {
        return false;
    }

    size_t length = strlen(chars);
    bool fits = length < capacity;

    if (fits) {
        memcpy(out, chars, length + 1);
    }

    (*env)->ReleaseStringUTFChars(env, source, chars);
    return fits;
}

static void wake(void) {
    android_wake();
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_start(JNIEnv *env, jobject self,
                                                                   jstring directory) {
    (void)self;
    char path[PLATFORM_PATH_CAPACITY];

    if (!text(env, directory, path, sizeof(path))) {
        return JNI_FALSE;
    }

    pthread_mutex_lock(&start_lock);
    bool first = !started;

    if (first && android_set_data_dir(path) && platform_init()) {
        engine_set_options((EngineOptions){.device_name = "Native Spotify Phone",
                                           .hosted = true,
                                           .no_key = true,
                                           .command = android_engine_command,
                                           .playback = android_engine_playback});
        app_initialize();
        app_set_wake(wake);
        app_action(ACTION_RESTORE);
        started = true;
    }

    bool ok = started;
    pthread_mutex_unlock(&start_lock);
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_connect(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_action(ACTION_CONNECT);
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_setClientId(JNIEnv *env, jobject self,
                                                                         jstring client_id) {
    (void)self;
    char value[64];

    if (!text(env, client_id, value, sizeof(value))) {
        return JNI_FALSE;
    }

    return app_set_client_id(value) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jbyteArray JNICALL Java_app_nativespotify_NativeCore_accessToken(JNIEnv *env, jobject self) {
    (void)self;
    char token[4096];

    if (!app_access_token(token, sizeof(token))) {
        return NULL;
    }

    jsize length = (jsize)strlen(token);
    jbyteArray result = (*env)->NewByteArray(env, length);

    if (result) {
        (*env)->SetByteArrayRegion(env, result, 0, length, (const jbyte *)token);
    }

    platform_wipe(token, sizeof(token));
    return result;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_disconnect(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_action(ACTION_DISCONNECT);
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_refresh(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_action(ACTION_REFRESH);
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_search(JNIEnv *env, jobject self, jstring query,
                                                                    jint filter) {
    (void)self;
    char value[SEARCH_CAPACITY];

    if (filter < SEARCH_ALL || filter > SEARCH_PLAYLISTS || !text(env, query, value, sizeof(value))) {
        return JNI_FALSE;
    }

    return app_search(value, (SearchFilter)filter) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_browse(JNIEnv *env, jobject self, jint kind) {
    (void)env;
    (void)self;
    bool allowed = kind == BROWSE_SAVED_TRACKS || kind == BROWSE_SAVED_ALBUMS || kind == BROWSE_PLAYLISTS ||
                   kind == BROWSE_FOLLOWED_ARTISTS || kind == BROWSE_PROFILE_PLAYLISTS;

    return allowed && app_browse((BrowseKind)kind, NULL) ? JNI_TRUE : JNI_FALSE;
}

static void copy_field(yyjson_val *object, const char *key, char *out, size_t capacity) {
    const char *value = yyjson_get_str(yyjson_obj_get(object, key));
    copy_utf8(out, capacity, value ? value : "");
}

static bool item_from_json(JNIEnv *env, jstring source, CatalogItem *item) {
    *item = (CatalogItem){0};

    if (!source) {
        return false;
    }

    const char *chars = (*env)->GetStringUTFChars(env, source, NULL);

    if (!chars) {
        return false;
    }

    yyjson_doc *doc = yyjson_read(chars, strlen(chars), 0);
    (*env)->ReleaseStringUTFChars(env, source, chars);
    yyjson_val *root = yyjson_doc_get_root(doc);
    int64_t kind = yyjson_get_sint(yyjson_obj_get(root, "kind"));
    bool ok = yyjson_is_obj(root) && kind >= ITEM_TRACK && kind <= ITEM_ARTIST;

    if (ok) {
        item->kind = (ItemKind)kind;
        copy_field(root, "id", item->id, sizeof(item->id));
        copy_field(root, "title", item->title, sizeof(item->title));
        copy_field(root, "detail", item->detail, sizeof(item->detail));
        copy_field(root, "artwork", item->artwork, sizeof(item->artwork));
        copy_field(root, "artistId", item->artist_id, sizeof(item->artist_id));
        copy_field(root, "albumId", item->album_id, sizeof(item->album_id));
        copy_field(root, "albumTitle", item->album_title, sizeof(item->album_title));
        copy_field(root, "ownerId", item->owner_id, sizeof(item->owner_id));
        copy_field(root, "albumType", item->album_type, sizeof(item->album_type));
        item->playable = yyjson_get_bool(yyjson_obj_get(root, "playable"));
        item->liked = yyjson_get_bool(yyjson_obj_get(root, "liked"));
        item->duration_ms = (unsigned)yyjson_get_uint(yyjson_obj_get(root, "durationMs"));
        item->duration_known = item->duration_ms > 0;
        ok = spotify_id_valid(item->id);
    }

    yyjson_doc_free(doc);
    return ok;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_open(JNIEnv *env, jobject self, jstring json) {
    (void)self;
    CatalogItem item;
    BrowseRequest request;

    if (!item_from_json(env, json, &item) || !item_browse_request(&item, &request)) {
        return JNI_FALSE;
    }

    return app_open_item(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_play(JNIEnv *env, jobject self, jstring json) {
    (void)self;
    CatalogItem item;
    return item_from_json(env, json, &item) && app_open_item(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playHistory(JNIEnv *env, jobject self,
                                                                         jstring json) {
    (void)self;
    CatalogItem item;
    return item_from_json(env, json, &item) && app_play_search_history(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playUpcoming(JNIEnv *env, jobject self,
                                                                          jstring json) {
    (void)self;
    CatalogItem item;
    return item_from_json(env, json, &item) && app_play_upcoming(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_startRadio(JNIEnv *env, jobject self,
                                                                        jstring json) {
    (void)self;
    CatalogItem item;
    return item_from_json(env, json, &item) && app_start_radio(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_enqueue(JNIEnv *env, jobject self,
                                                                     jstring json) {
    (void)self;
    CatalogItem item;
    return item_from_json(env, json, &item) && app_enqueue_item(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_dequeue(JNIEnv *env, jobject self, jstring id) {
    (void)self;
    char value[23];
    return text(env, id, value, sizeof(value)) && app_dequeue(value) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playQueued(JNIEnv *env, jobject self,
                                                                        jstring id) {
    (void)self;
    char value[23];
    return text(env, id, value, sizeof(value)) && app_play_queued(value) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_clearQueue(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    return app_clear_queue() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_queueViewport(JNIEnv *env, jobject self,
                                                                       jint first) {
    (void)env;
    (void)self;
    app_queue_viewport(first > 0 ? (unsigned)first : 0);
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_queueVisible(JNIEnv *env, jobject self,
                                                                      jboolean visible) {
    (void)env;
    (void)self;
    app_queue_visible(visible);
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_lyricsVisible(JNIEnv *env, jobject self,
                                                                       jboolean visible) {
    (void)env;
    (void)self;
    app_lyrics_visible(visible);
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_friendsVisible(JNIEnv *env, jobject self,
                                                                        jboolean visible) {
    (void)env;
    (void)self;
    app_friends_visible(visible == JNI_TRUE);
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_friendsLogin(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_friends_login();
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_friendsCancelLogin(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_friends_cancel_login();
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_friendsRefresh(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_friends_refresh();
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_friendsLogout(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_friends_logout();
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_friendsPlay(JNIEnv *env, jobject self,
                                                                         jint index) {
    (void)env;
    (void)self;
    return index >= 0 && app_friends_play((unsigned)index) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playCollection(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    return app_play_collection() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playList(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    return app_play_list() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playPopular(JNIEnv *env, jobject self,
                                                                         jint index) {
    (void)env;
    (void)self;
    return index >= 0 && app_play_popular((unsigned)index) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_action(JNIEnv *env, jobject self, jint action) {
    (void)env;
    (void)self;
    bool allowed = action == ACTION_PREVIOUS || action == ACTION_PLAY || action == ACTION_PAUSE ||
                   action == ACTION_NEXT || action == ACTION_SHUFFLE || action == ACTION_REPEAT ||
                   action == ACTION_TOGGLE_PLAYBACK;

    if (allowed) {
        app_action((Action)action);
    }
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_seek(JNIEnv *env, jobject self, jint fraction) {
    (void)env;
    (void)self;
    return fraction >= 0 && fraction <= 1000 && app_seek((unsigned)fraction) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_seekLyric(JNIEnv *env, jobject self, jstring uri,
                                                                       jint position) {
    (void)self;
    char value[128];
    return position >= 0 && text(env, uri, value, sizeof(value)) && app_seek_lyric(value, (unsigned)position)
               ? JNI_TRUE
               : JNI_FALSE;
}

JNIEXPORT jint JNICALL Java_app_nativespotify_NativeCore_tick(JNIEnv *env, jobject self, jboolean visible) {
    (void)env;
    (void)self;
    return app_tick_with_progress(visible, false);
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_enginePlaybackChanged(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_engine_playback_changed();
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_devicesVisible(JNIEnv *env, jobject self,
                                                                        jboolean visible) {
    (void)env;
    (void)self;
    app_devices_visible(visible);
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_transferTo(JNIEnv *env, jobject self,
                                                                        jstring id) {
    (void)self;
    char value[DEVICE_ID_CAPACITY];
    View *view = malloc(sizeof(*view));
    int index = -1;

    if (!view || !text(env, id, value, sizeof(value)) || !value[0]) {
        free(view);
        return JNI_FALSE;
    }

    app_snapshot_into(view);

    for (unsigned i = 0; i < view->devices.count; ++i) {
        if (!strcmp(view->devices.items[i].id, value)) {
            index = (int)i;
        }
    }

    free(view);
    return index >= 0 && app_transfer_to(index) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_transferHere(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    return app_transfer_here() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_volume(JNIEnv *env, jobject self, jint percent) {
    (void)env;
    (void)self;
    return percent >= 0 && percent <= 100 && app_volume((unsigned)percent) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_engineStop(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_engine_stop();
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_engineRestart(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    app_engine_restart();
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_engineExited(JNIEnv *env, jobject self, jint id,
                                                                      jint code) {
    (void)env;
    (void)self;
    android_engine_exited(id, code);
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_toggleLike(JNIEnv *env, jobject self,
                                                                        jstring json) {
    (void)self;
    CatalogItem item;
    return item_from_json(env, json, &item) && app_toggle_song_like(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_artistLikes(JNIEnv *env, jobject self,
                                                                         jstring json) {
    (void)self;
    CatalogItem item;
    return item_from_json(env, json, &item) && app_browse_artist_likes(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_songRadio(JNIEnv *env, jobject self,
                                                                       jstring json) {
    (void)self;
    CatalogItem item;
    return item_from_json(env, json, &item) && app_browse_song_radio(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_historyAdd(JNIEnv *env, jobject self, jstring json) {
    (void)self;
    CatalogItem item;

    if (item_from_json(env, json, &item)) {
        app_search_history_add(&item);
    }
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_historyRemove(JNIEnv *env, jobject self,
                                                                       jstring id) {
    (void)self;
    char value[23];

    if (text(env, id, value, sizeof(value)) && spotify_id_valid(value)) {
        app_search_history_remove(value);
    }
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_toggleSaved(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    return app_toggle_collection_saved() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_discography(JNIEnv *env, jobject self,
                                                                         jstring group) {
    (void)self;
    char value[16];
    return text(env, group, value, sizeof(value)) && app_filter_discography(value[0] ? value : NULL)
               ? JNI_TRUE
               : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_sort(JNIEnv *env, jobject self, jint sort,
                                                                  jboolean descending) {
    (void)env;
    (void)self;

    if (sort < LIST_SORT_NONE || sort > LIST_SORT_DURATION) {
        return JNI_FALSE;
    }

    return app_list_sort((ListSort)sort, descending) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_filter(JNIEnv *env, jobject self,
                                                                    jstring query) {
    (void)self;
    char value[SEARCH_CAPACITY];
    return text(env, query, value, sizeof(value)) && app_list_filter(value) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_loadMore(JNIEnv *env, jobject self) {
    (void)env;
    (void)self;
    return app_load_more() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_viewport(JNIEnv *env, jobject self, jint first) {
    (void)env;
    (void)self;
    app_viewport(first > 0 ? (unsigned)first : 0);
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_libraryViewport(JNIEnv *env, jobject self,
                                                                         jint first) {
    (void)env;
    (void)self;
    app_library_viewport(first > 0 ? (unsigned)first : 0);
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_libraryFilter(JNIEnv *env, jobject self,
                                                                       jstring query) {
    (void)self;
    char value[128];

    if (text(env, query, value, sizeof(value))) {
        app_library_filter(value);
    }
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_librarySort(JNIEnv *env, jobject self,
                                                                     jint sort) {
    (void)env;
    (void)self;

    if (sort >= LIBRARY_SORT_RECENT && sort <= LIBRARY_SORT_CREATOR) {
        app_library_sort((LibrarySort)sort);
    }
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_libraryByYou(JNIEnv *env, jobject self,
                                                                      jboolean enabled) {
    (void)env;
    (void)self;
    app_library_by_you(enabled == JNI_TRUE);
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_regenerateHome(JNIEnv *env, jobject self,
                                                                            jint mask) {
    (void)env;
    (void)self;
    return app_regenerate_home_suggestions((unsigned)mask) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_openCustomMix(JNIEnv *env, jobject self,
                                                                           jint index) {
    (void)env;
    (void)self;
    return index >= 0 && app_open_custom_mix((unsigned)index) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_removeCustomMix(JNIEnv *env, jobject self,
                                                                             jstring id, jstring title) {
    (void)self;
    char mix_id[64];
    char mix_title[128];

    if (!text(env, id, mix_id, sizeof(mix_id)) || !text(env, title, mix_title, sizeof(mix_title))) {
        return JNI_FALSE;
    }

    return app_remove_custom_mix_by_id(mix_id, mix_title) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_customMixRemoveTrack(JNIEnv *env, jobject self,
                                                                                  jstring mix_id,
                                                                                  jstring mix_title,
                                                                                  jstring track_id) {
    (void)self;
    char id_buf[64];
    char title_buf[128];
    char track_buf[23];

    if (!text(env, mix_id, id_buf, sizeof(id_buf)) || !text(env, mix_title, title_buf, sizeof(title_buf)) ||
        !text(env, track_id, track_buf, sizeof(track_buf))) {
        return JNI_FALSE;
    }

    return app_custom_mix_remove_track(id_buf, title_buf, track_buf) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playlistUpdate(JNIEnv *env, jobject self,
                                                                            jstring id, jstring name,
                                                                            jint make_public) {
    (void)self;
    char pid[23];
    char pname[128];

    if (!text(env, id, pid, sizeof(pid)) || !text(env, name, pname, sizeof(pname))) {
        return JNI_FALSE;
    }

    return app_playlist_update(pid, pname, make_public) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playlistRemove(JNIEnv *env, jobject self,
                                                                            jstring id) {
    (void)self;
    char pid[23];
    return text(env, id, pid, sizeof(pid)) && app_playlist_remove(pid) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playlistAddTrack(JNIEnv *env, jobject self,
                                                                              jstring playlist_id,
                                                                              jstring track_id) {
    (void)self;
    char pid[23];
    char tid[23];

    if (!text(env, playlist_id, pid, sizeof(pid)) || !text(env, track_id, tid, sizeof(tid))) {
        return JNI_FALSE;
    }

    return app_playlist_add_track(pid, tid) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playlistRemoveTrack(JNIEnv *env, jobject self,
                                                                                 jstring playlist_id,
                                                                                 jstring track_id) {
    (void)self;
    char pid[23];
    char tid[23];

    if (!text(env, playlist_id, pid, sizeof(pid)) || !text(env, track_id, tid, sizeof(tid))) {
        return JNI_FALSE;
    }

    return app_playlist_remove_track(pid, tid) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_recSeedSearch(JNIEnv *env, jobject self,
                                                                           jstring query, jint filter) {
    (void)self;
    char value[SEARCH_CAPACITY];

    if (filter < SEARCH_ALL || filter > SEARCH_PLAYLISTS || !text(env, query, value, sizeof(value))) {
        return JNI_FALSE;
    }

    return app_rec_seed_search(value, (SearchFilter)filter) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_recSeedOpen(JNIEnv *env, jobject self,
                                                                         jstring json) {
    (void)self;

    if (!json) {
        return JNI_FALSE;
    }

    const char *chars = (*env)->GetStringUTFChars(env, json, NULL);

    if (!chars) {
        return JNI_FALSE;
    }

    yyjson_doc *doc = yyjson_read(chars, strlen(chars), 0);
    (*env)->ReleaseStringUTFChars(env, json, chars);
    yyjson_val *root = yyjson_doc_get_root(doc);
    RecSeedItem item = {0};
    int64_t kind = yyjson_get_sint(yyjson_obj_get(root, "kind"));
    bool ok = yyjson_is_obj(root) && kind >= ITEM_TRACK && kind <= ITEM_ARTIST;

    if (ok) {
        item.kind = (ItemKind)kind;
        copy_field(root, "id", item.id, sizeof(item.id));
        copy_field(root, "title", item.title, sizeof(item.title));
        copy_field(root, "detail", item.detail, sizeof(item.detail));
        copy_field(root, "artwork", item.artwork, sizeof(item.artwork));
        copy_field(root, "releaseDate", item.release_date, sizeof(item.release_date));
        item.duration_ms = (unsigned)yyjson_get_uint(yyjson_obj_get(root, "durationMs"));
        item.playable = yyjson_get_bool(yyjson_obj_get(root, "playable"));
        ok = spotify_id_valid(item.id);
    }

    yyjson_doc_free(doc);
    return ok && app_rec_seed_open(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_recGenerate(JNIEnv *env, jobject self,
                                                                         jstring json) {
    (void)self;

    if (!json) {
        return JNI_FALSE;
    }

    const char *chars = (*env)->GetStringUTFChars(env, json, NULL);

    if (!chars) {
        return JNI_FALSE;
    }

    yyjson_doc *doc = yyjson_read(chars, strlen(chars), 0);
    (*env)->ReleaseStringUTFChars(env, json, chars);
    yyjson_val *root = yyjson_doc_get_root(doc);

    if (!yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        return JNI_FALSE;
    }

    RecEngine engine;
    int64_t preset = yyjson_get_sint(yyjson_obj_get(root, "preset"));

    if (preset >= 0 && preset < REC_PRESET_COUNT) {
        rec_engine_preset(&engine, (unsigned)preset);
    } else {
        rec_engine_default(&engine);
    }

    if (yyjson_obj_get(root, "discovery")) {
        engine.discovery = (unsigned)yyjson_get_uint(yyjson_obj_get(root, "discovery"));
    }

    if (yyjson_obj_get(root, "diversity")) {
        engine.diversity = (unsigned)yyjson_get_uint(yyjson_obj_get(root, "diversity"));
    }

    if (yyjson_obj_get(root, "trackLimit")) {
        engine.track_limit = (unsigned)yyjson_get_uint(yyjson_obj_get(root, "trackLimit"));
    }

    if (yyjson_obj_get(root, "popularity")) {
        engine.popularity = (unsigned)yyjson_get_uint(yyjson_obj_get(root, "popularity"));
    }

    if (yyjson_obj_get(root, "eraWeight")) {
        engine.era_weight = (unsigned)yyjson_get_uint(yyjson_obj_get(root, "eraWeight"));
    }

    if (yyjson_obj_get(root, "sources")) {
        engine.sources = (unsigned)yyjson_get_uint(yyjson_obj_get(root, "sources"));
    }

    if (yyjson_obj_get(root, "allowExplicit")) {
        engine.allow_explicit = yyjson_get_bool(yyjson_obj_get(root, "allowExplicit"));
    }

    if (yyjson_obj_get(root, "skipRecent")) {
        engine.skip_recent = yyjson_get_bool(yyjson_obj_get(root, "skipRecent"));
    }

    if (yyjson_obj_get(root, "preferUnheard")) {
        engine.prefer_unheard = yyjson_get_bool(yyjson_obj_get(root, "preferUnheard"));
    }

    yyjson_val *seeds = yyjson_obj_get(root, "seeds");
    size_t seed_count = yyjson_arr_size(seeds);
    engine.seed_count = 0;

    for (size_t i = 0; i < seed_count && engine.seed_count < REC_SEED_LIMIT; ++i) {
        yyjson_val *seed_obj = yyjson_arr_get(seeds, i);
        int64_t kind = yyjson_get_sint(yyjson_obj_get(seed_obj, "kind"));
        const char *sid = yyjson_get_str(yyjson_obj_get(seed_obj, "id"));

        if (!yyjson_is_obj(seed_obj) || !sid || !spotify_id_valid(sid) || kind < ITEM_TRACK ||
            kind > ITEM_ARTIST) {
            continue;
        }

        RecSeed *seed = &engine.seeds[engine.seed_count++];
        *seed = (RecSeed){.kind = (ItemKind)kind};
        copy_utf8(seed->id, sizeof(seed->id), sid);
        copy_field(seed_obj, "title", seed->title, sizeof(seed->title));
        copy_field(seed_obj, "detail", seed->detail, sizeof(seed->detail));
        seed->year = (unsigned)yyjson_get_uint(yyjson_obj_get(seed_obj, "year"));
    }

    rec_engine_normalize(&engine);
    yyjson_doc_free(doc);
    return app_rec_generate(&engine) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_recPlayPreview(JNIEnv *env, jobject self,
                                                                            jint start_index) {
    (void)env;
    (void)self;
    return start_index >= 0 && app_rec_play_preview((unsigned)start_index) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_recRemovePreviewTrack(JNIEnv *env, jobject self,
                                                                                   jint index) {
    (void)env;
    (void)self;
    return index >= 0 && app_rec_remove_preview_track((unsigned)index) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_recPinHome(JNIEnv *env, jobject self,
                                                                        jstring title) {
    (void)self;
    char value[128];
    return text(env, title, value, sizeof(value)) && app_rec_pin_home(value) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_recSavePlaylist(JNIEnv *env, jobject self,
                                                                             jstring name) {
    (void)self;
    char value[128];
    return text(env, name, value, sizeof(value)) && app_rec_save_playlist(value) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jstring JNICALL Java_app_nativespotify_NativeCore_shazamSignature(JNIEnv *env, jobject self,
                                                                            jshortArray pcm) {
    (void)self;

    if (!pcm) {
        return NULL;
    }

    jsize count = (*env)->GetArrayLength(env, pcm);

    if (count <= 0) {
        return NULL;
    }

    jshort *samples = (*env)->GetShortArrayElements(env, pcm, NULL);

    if (!samples) {
        return NULL;
    }

    unsigned sample_ms = 0;
    char *uri = shazam_signature_uri((const int16_t *)samples, (size_t)count, &sample_ms);
    (*env)->ReleaseShortArrayElements(env, pcm, samples, JNI_ABORT);

    if (!uri) {
        return NULL;
    }

    jstring result = (*env)->NewStringUTF(env, uri);
    free(uri);
    return result;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_setSearchRadio(JNIEnv *env, jobject self,
                                                                            jboolean enabled) {
    (void)env;
    (void)self;
    return app_set_search_radio(enabled) ? JNI_TRUE : JNI_FALSE;
}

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

static void add_list(yyjson_mut_doc *doc, yyjson_mut_val *root, const char *key, const ListView *list) {
    yyjson_mut_val *object = yyjson_mut_obj_add_obj(doc, root, key);
    yyjson_mut_obj_add_int(doc, object, "kind", list->request.kind);
    yyjson_mut_obj_add_int(doc, object, "searchFilter", list->request.filter);
    yyjson_mut_obj_add_str(doc, object, "query", list->request.query);
    yyjson_mut_obj_add_str(doc, object, "id", list->request.id);
    yyjson_mut_obj_add_str(doc, object, "title", list->request.title);
    yyjson_mut_obj_add_str(doc, object, "artwork", list->request.artwork);
    yyjson_mut_obj_add_uint(doc, object, "first", list->first);
    yyjson_mut_obj_add_uint(doc, object, "count", list->count);
    yyjson_mut_obj_add_uint(doc, object, "total", list->total);
    yyjson_mut_obj_add_uint(doc, object, "durationMs", list->duration_known ? list->duration_ms : 0);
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

static void add_queue(yyjson_mut_doc *doc, yyjson_mut_val *root, const Queue *queue) {
    yyjson_mut_val *object = yyjson_mut_obj_add_obj(doc, root, "queue");
    yyjson_mut_obj_add_uint(doc, object, "first", queue->first);
    yyjson_mut_obj_add_uint(doc, object, "total", queue->total);
    yyjson_mut_obj_add_uint(doc, object, "queued", queue->queued);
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

    int active = current && lyrics->state == LYRICS_SYNCED
                     ? lyrics_active_line(lyrics, view->playback.position_ms)
                     : -1;
    yyjson_mut_obj_add_int(doc, object, "active", active);

    if (current && lyrics->state == LYRICS_PLAIN) {
        yyjson_mut_obj_add_str(doc, object, "text", lyrics->text);
    }

    yyjson_mut_val *lines = yyjson_mut_obj_add_arr(doc, object, "lines");

    for (unsigned i = 0; current && lyrics->state == LYRICS_SYNCED && i < lyrics->count; ++i) {
        yyjson_mut_val *line = yyjson_mut_arr_add_obj(doc, lines);
        yyjson_mut_obj_add_uint(doc, line, "timeMs", lyrics->lines[i].time_ms);
        yyjson_mut_obj_add_str(doc, line, "text", lyrics->text + lyrics->lines[i].text);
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
    yyjson_mut_obj_add_str(doc, root, "clientId", view->settings.client_id);
    yyjson_mut_obj_add_uint(doc, root, "session", view->session_revision);
    yyjson_mut_obj_add_bool(doc, root, "searchRadio", view->settings.search_radio);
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
    add_list(doc, root, "list", &view->list);
    add_list(doc, root, "playlists", &view->playlists);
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
    jbyteArray result = json ? (*env)->NewByteArray(env, (jsize)length) : NULL;

    if (result) {
        (*env)->SetByteArrayRegion(env, result, 0, (jsize)length, (const jbyte *)json);
    }

    free(json);
    yyjson_mut_doc_free(doc);
    free(view);
    return result;
}

JNIEXPORT jintArray JNICALL Java_app_nativespotify_NativeBrand_pixels(JNIEnv *jni, jobject self, jint size) {
    (void)self;

    if (size <= 0 || size > 1024) {
        return NULL;
    }

    size_t count = (size_t)size * (size_t)size;
    uint32_t *pixels = malloc(count * sizeof(*pixels));

    if (!pixels) {
        return NULL;
    }

    canvas_brand_icon_pixels((unsigned)size, pixels);
    jintArray result = (*jni)->NewIntArray(jni, (jsize)count);

    if (result) {
        (*jni)->SetIntArrayRegion(jni, result, 0, (jsize)count, (const jint *)pixels);
    }

    free(pixels);
    return result;
}

static void icon_box(void *context, Rect rect, float radius, Color value) {
    canvas_raster_round_rect(context, rect, radius, value, value);
}

static void icon_path(void *context, const Point *points, unsigned count, bool closed, bool fill, float width,
                      Color value) {
    canvas_raster_path(context, points, count, closed, fill, width, value);
}

static void icon_ellipse(void *context, Rect rect, bool fill, float width, Color value) {
    canvas_raster_ellipse(context, rect, fill, width, value);
}

JNIEXPORT jintArray JNICALL Java_app_nativespotify_NativeIcons_render(JNIEnv *jni, jobject self, jint icon,
                                                                      jfloat size, jfloat scale) {
    (void)self;

    if (icon < 0 || icon > (jint)ICON_SONG || size <= 0.0f || scale <= 0.0f) {
        return NULL;
    }

    int side = (int)(size * scale + 0.5f);

    if (side <= 0 || side > 1024) {
        return NULL;
    }

    size_t count = (size_t)side * (size_t)side;
    uint32_t *pixels = calloc(count, sizeof(*pixels));

    if (!pixels) {
        return NULL;
    }

    RasterSurface surface = {
        .pixels = pixels, .width = side, .height = side, .clip = {0, 0, side, side}, .scale = scale};
    Canvas canvas = {.context = &surface, .box = icon_box, .path = icon_path, .ellipse = icon_ellipse};
    canvas_icon(&canvas, (Icon)icon, (Rect){0.0f, 0.0f, size, size}, 0xffffff);

    for (size_t i = 0; i < count; ++i) {
        uint32_t coverage = (pixels[i] >> 16) & 0xffu;
        pixels[i] = (coverage << 24) | 0xffffffu;
    }

    jintArray result = (*jni)->NewIntArray(jni, (jsize)count);

    if (result) {
        (*jni)->SetIntArrayRegion(jni, result, 0, (jsize)count, (const jint *)pixels);
    }

    free(pixels);
    return result;
}
