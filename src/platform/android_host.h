#ifndef NATIVE_ANDROID_HOST_H
#define NATIVE_ANDROID_HOST_H

#include <jni.h>
#include <stdbool.h>
#include "engine.h"

bool android_host_load(JavaVM *vm, JNIEnv *env);

JNIEnv *android_env(void);

bool android_set_data_dir(const char *path);

void android_wake(void);

void android_engine_exited(int id, int code);
EngineCommand android_engine_command(const char *command, unsigned value);
bool android_engine_playback(const char *device, Playback *out);

#endif
