#include "bridge_internal.h"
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
