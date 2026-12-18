#ifndef NATIVE_ANDROID_BRIDGE_INTERNAL_H
#define NATIVE_ANDROID_BRIDGE_INTERNAL_H

#include "browse.h"

#include <jni.h>

typedef struct yyjson_val yyjson_val;
typedef struct yyjson_doc yyjson_doc;

jbyteArray bridge_bytes(JNIEnv *env, const char *data, jsize length);
yyjson_doc *bridge_json(JNIEnv *env, jstring source);
bool bridge_text(JNIEnv *env, jstring source, char *out, size_t capacity);
void bridge_copy_field(yyjson_val *object, const char *key, char *out, size_t capacity);
bool bridge_item_from_json(JNIEnv *env, jstring source, CatalogItem *item);

#endif
