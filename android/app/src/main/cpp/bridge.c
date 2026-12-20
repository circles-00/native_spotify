#include "bridge_internal.h"
#include "android_host.h"
#include "app.h"
#include "canvas.h"
#include "canvas_raster.h"
#include "core.h"
#include "platform.h"
#include "shazam.h"
#include "yyjson.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

bool bridge_text(JNIEnv *env, jstring source, char *out, size_t capacity) {
    out[0] = 0;

    if (!source) {
        return true;
    }

    const char *chars = (*env)->GetStringUTFChars(env, source, NULL);

    if (!chars) {
        return false;
    }

    const size_t length = strlen(chars);
    const bool fits = length < capacity;

    if (fits) {
        memcpy(out, chars, length + 1);
    }

    (*env)->ReleaseStringUTFChars(env, source, chars);
    return fits;
}

yyjson_doc *bridge_json(JNIEnv *env, jstring source) {
    if (!source) {
        return NULL;
    }

    const char *chars = (*env)->GetStringUTFChars(env, source, NULL);

    if (!chars) {
        return NULL;
    }

    yyjson_doc *doc = yyjson_read(chars, strlen(chars), 0);
    (*env)->ReleaseStringUTFChars(env, source, chars);
    return doc;
}

jbyteArray bridge_bytes(JNIEnv *env, const char *data, jsize length) {
    jbyteArray result = (*env)->NewByteArray(env, length);

    if (result) {
        (*env)->SetByteArrayRegion(env, result, 0, length, (const jbyte *)data);
    }

    return result;
}

static jintArray pixel_array(JNIEnv *env, const uint32_t *pixels, jsize count) {
    jintArray result = (*env)->NewIntArray(env, count);

    if (result) {
        (*env)->SetIntArrayRegion(env, result, 0, count, (const jint *)pixels);
    }

    return result;
}

static void wake(void) {
    android_wake();
}

JNIEXPORT jboolean JNICALL Java_app_nativespotify_NativeCore_start(JNIEnv *env, jobject self,
                                                                   jstring directory) {
    (void)self;
    char path[PLATFORM_PATH_CAPACITY];

    if (!bridge_text(env, directory, path, sizeof(path))) {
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

    if (!bridge_text(env, client_id, value, sizeof(value))) {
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

    jbyteArray result = bridge_bytes(env, token, (jsize)strlen(token));
    platform_wipe(token, sizeof(token));
    return result;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_dismissAnnouncement(JNIEnv *env, jobject self,
                                                                           jstring key) {
    (void)self;
    char value[ANNOUNCEMENT_KEY];

    if (bridge_text(env, key, value, sizeof(value))) {
        app_dismiss_announcement(value);
    }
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

void bridge_copy_field(yyjson_val *object, const char *key, char *out, size_t capacity) {
    const char *value = yyjson_get_str(yyjson_obj_get(object, key));
    copy_utf8(out, capacity, value ? value : "");
}

bool bridge_item_from_json(JNIEnv *env, jstring source, CatalogItem *item) {
    *item = (CatalogItem){0};

    yyjson_doc *doc = bridge_json(env, source);

    if (!doc) {
        return false;
    }

    yyjson_val *root = yyjson_doc_get_root(doc);
    int64_t kind = yyjson_get_sint(yyjson_obj_get(root, "kind"));
    bool ok = yyjson_is_obj(root) && kind >= ITEM_TRACK && kind <= ITEM_ARTIST;

    if (ok) {
        item->kind = (ItemKind)kind;
        bridge_copy_field(root, "id", item->id, sizeof(item->id));
        bridge_copy_field(root, "title", item->title, sizeof(item->title));
        bridge_copy_field(root, "detail", item->detail, sizeof(item->detail));
        bridge_copy_field(root, "artwork", item->artwork, sizeof(item->artwork));
        bridge_copy_field(root, "artistId", item->artist_id, sizeof(item->artist_id));
        bridge_copy_field(root, "albumId", item->album_id, sizeof(item->album_id));
        bridge_copy_field(root, "albumTitle", item->album_title, sizeof(item->album_title));
        bridge_copy_field(root, "ownerId", item->owner_id, sizeof(item->owner_id));
        bridge_copy_field(root, "albumType", item->album_type, sizeof(item->album_type));
        item->playable = yyjson_get_bool(yyjson_obj_get(root, "playable"));
        item->liked = yyjson_get_bool(yyjson_obj_get(root, "liked"));
        item->duration_ms = (unsigned)yyjson_get_uint(yyjson_obj_get(root, "durationMs"));
        item->duration_known = item->duration_ms > 0;
        ok = spotify_id_valid(item->id);
    }

    yyjson_doc_free(doc);
    return ok;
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
    jintArray result = pixel_array(jni, pixels, (jsize)count);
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
    // Rasterize an alpha mask. Compose supplies the icon tint.
    const uint32_t mask = UINT32_MAX >> 8;
    canvas_icon(&canvas, (Icon)icon, (Rect){0.0f, 0.0f, size, size}, mask);

    for (size_t i = 0; i < count; ++i) {
        uint32_t coverage = (pixels[i] >> 16) & UINT8_MAX;
        pixels[i] = (coverage << 24) | mask;
    }

    jintArray result = pixel_array(jni, pixels, (jsize)count);
    free(pixels);
    return result;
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

JNIEXPORT jlong JNICALL Java_app_nativespotify_NativeCore_shazamSessionCreate(JNIEnv *env, jobject self,
                                                                              jint sample_rate,
                                                                              jfloat input_gain) {
    (void)env;
    (void)self;

    if (sample_rate <= 0) {
        return 0;
    }

    ShazamSession *session = shazam_session_create((unsigned)sample_rate, (float)input_gain);
    return (jlong)(uintptr_t)session;
}

JNIEXPORT jfloat JNICALL Java_app_nativespotify_NativeCore_shazamSessionFeed(JNIEnv *env, jobject self,
                                                                             jlong handle, jshortArray pcm,
                                                                             jint count) {
    (void)self;

    if (handle == 0 || !pcm || count <= 0) {
        return 0.0f;
    }

    jsize length = (*env)->GetArrayLength(env, pcm);

    if (count > length) {
        count = length;
    }

    jshort *samples = (*env)->GetShortArrayElements(env, pcm, NULL);

    if (!samples) {
        return 0.0f;
    }

    ShazamSession *session = (ShazamSession *)(uintptr_t)handle;
    float rms = shazam_session_feed(session, (const int16_t *)samples, (size_t)count);
    (*env)->ReleaseShortArrayElements(env, pcm, samples, JNI_ABORT);
    return (jfloat)rms;
}

JNIEXPORT jint JNICALL Java_app_nativespotify_NativeCore_shazamSessionSampleMs(JNIEnv *env, jobject self,
                                                                               jlong handle) {
    (void)env;
    (void)self;

    if (handle == 0) {
        return 0;
    }

    const ShazamSession *session = (const ShazamSession *)(uintptr_t)handle;
    size_t samples = shazam_session_sample_count(session);
    return (jint)((samples * 1000u) / SHAZAM_SAMPLE_RATE);
}

JNIEXPORT jint JNICALL Java_app_nativespotify_NativeCore_shazamSessionPeakCount(JNIEnv *env, jobject self,
                                                                                jlong handle) {
    (void)env;
    (void)self;

    if (handle == 0) {
        return 0;
    }

    const ShazamSession *session = (const ShazamSession *)(uintptr_t)handle;
    return (jint)shazam_session_peak_count(session);
}

JNIEXPORT jstring JNICALL Java_app_nativespotify_NativeCore_shazamSessionSignature(JNIEnv *env, jobject self,
                                                                                   jlong handle,
                                                                                   jint max_window_ms) {
    (void)self;

    if (handle == 0) {
        return NULL;
    }

    const ShazamSession *session = (const ShazamSession *)(uintptr_t)handle;
    unsigned sample_ms = 0;
    unsigned window = max_window_ms > 0 ? (unsigned)max_window_ms : 0u;
    char *uri = shazam_session_signature_uri(session, window, &sample_ms);

    if (!uri) {
        return NULL;
    }

    size_t uri_len = strlen(uri);
    char *packed = malloc(uri_len + 24u);

    if (!packed) {
        free(uri);
        return NULL;
    }

    snprintf(packed, uri_len + 24u, "%u|%s", sample_ms, uri);
    free(uri);

    jstring result = (*env)->NewStringUTF(env, packed);
    free(packed);
    return result;
}

JNIEXPORT void JNICALL Java_app_nativespotify_NativeCore_shazamSessionDestroy(JNIEnv *env, jobject self,
                                                                              jlong handle) {
    (void)env;
    (void)self;

    if (handle == 0) {
        return;
    }

    shazam_session_destroy((ShazamSession *)(uintptr_t)handle);
}
