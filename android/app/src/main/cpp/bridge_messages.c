#include "app_messages.h"
#include "bridge_internal.h"
#include "platform.h"

#include <string.h>

// Use standard UTF-8 for emoji and supplementary characters instead of JNI modified UTF-8.
JNIEXPORT jint JNICALL Java_app_nativespotify_NativeCore_messagesSubmit(JNIEnv *env, jobject self,
                                                                        jint session, jbyteArray bytes) {
    (void)self;
    jsize length = (*env)->GetArrayLength(env, bytes);

    if (length <= 0 || length >= MESSAGE_REQUEST_CAPACITY) {
        return 0;
    }

    char request[MESSAGE_REQUEST_CAPACITY];
    (*env)->GetByteArrayRegion(env, bytes, 0, length, (jbyte *)request);
    request[length] = 0;
    unsigned ticket = app_messages_submit((unsigned)session, request);
    platform_wipe(request, sizeof(request));
    return (jint)ticket;
}

JNIEXPORT jbyteArray JNICALL Java_app_nativespotify_NativeCore_messagesTake(JNIEnv *env, jobject self,
                                                                            jint ticket) {
    (void)self;
    char *result = NULL;

    if (!app_messages_take((unsigned)ticket, &result)) {
        return NULL;
    }

    if (!result) {
        return (*env)->NewByteArray(env, 0);
    }

    jbyteArray bytes = bridge_bytes(env, result, (jsize)strlen(result));
    app_messages_free(result);
    return bytes;
}
