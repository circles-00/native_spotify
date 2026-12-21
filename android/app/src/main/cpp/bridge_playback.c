#include "bridge_internal.h"
#include "android_host.h"
#include "app.h"
#include "core.h"
#include "friends.h"
#include "lyrics.h"
#include <stdlib.h>
#include <string.h>

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_play(JNIEnv *env, jobject self, jstring json) {
    (void)self;
    CatalogItem item;
    return bridge_item_from_json(env, json, &item) && app_open_item(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playHistory(JNIEnv *env, jobject self,
                                                                         jstring json) {
    (void)self;
    CatalogItem item;
    return bridge_item_from_json(env, json, &item) && app_play_search_history(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playUpcoming(JNIEnv *env, jobject self,
                                                                          jstring json) {
    (void)self;
    CatalogItem item;
    return bridge_item_from_json(env, json, &item) && app_play_upcoming(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_startRadio(JNIEnv *env, jobject self,
                                                                        jstring json) {
    (void)self;
    CatalogItem item;
    return bridge_item_from_json(env, json, &item) && app_start_radio(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_enqueue(JNIEnv *env, jobject self,
                                                                     jstring json) {
    (void)self;
    CatalogItem item;
    return bridge_item_from_json(env, json, &item) && app_enqueue_item(&item) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_dequeue(JNIEnv *env, jobject self, jstring id) {
    (void)self;
    char value[23];
    return bridge_text(env, id, value, sizeof(value)) && app_dequeue(value) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_playQueued(JNIEnv *env, jobject self,
                                                                        jstring id) {
    (void)self;
    char value[23];
    return bridge_text(env, id, value, sizeof(value)) && app_play_queued(value) ? JNI_TRUE : JNI_FALSE;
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
                   action == ACTION_TOGGLE_PLAYBACK || action == ACTION_QUEUE_PANEL;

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
    return position >= 0 && bridge_text(env, uri, value, sizeof(value)) &&
                   app_seek_lyric(value, (unsigned)position)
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

    if (!view || !bridge_text(env, id, value, sizeof(value)) || !value[0]) {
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

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_jam(JNIEnv *env, jobject self, jint action) {
    (void)env;
    (void)self;

    if (action >= JAM_START && action <= JAM_REMOVE_ALL) {
        app_jam((JamAction)action);
    }
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_jamRemove(JNIEnv *env, jobject self, jint member,
                                                                   jint revision) {
    (void)env;
    (void)self;

    if (member >= 0 && revision >= 0) {
        app_jam_remove((unsigned)member, (unsigned)revision);
    }
}
