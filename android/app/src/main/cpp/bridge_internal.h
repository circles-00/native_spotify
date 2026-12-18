#ifndef NATIVE_ANDROID_BRIDGE_INTERNAL_H
#define NATIVE_ANDROID_BRIDGE_INTERNAL_H

#include "browse.h"
#include "yyjson.h"

#include <jni.h>

bool text(JNIEnv *env, jstring source, char *out, size_t capacity);
void copy_field(yyjson_val *object, const char *key, char *out, size_t capacity);
bool item_from_json(JNIEnv *env, jstring source, CatalogItem *item);

#endif
