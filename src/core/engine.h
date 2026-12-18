#ifndef NATIVE_ENGINE_H
#define NATIVE_ENGINE_H

#include "platform.h"
#include "player.h"

#include <stdbool.h>
#include <stdint.h>

#define ENGINE_DEVICE_NAME "Native Spotify"
#define ENGINE_KEY_ACCOUNT "native-spotify-soloist-key"
#define ENGINE_KEY_CAPACITY 512
#define ENGINE_DASHBOARD_URL "https://developer.spotify.com/dashboard/soloist"
#define ENGINE_DOWNLOAD_LIMIT (256u * 1024u * 1024u)

#define ENGINE_REFRESH_SECONDS (30 * 24 * 60 * 60)

typedef enum {
    ENGINE_OFF,
    ENGINE_NEEDS_KEY,
    ENGINE_DOWNLOADING,
    ENGINE_STARTING,
    ENGINE_PAIRING,
    ENGINE_READY,
    ENGINE_FAILED
} EngineState;

typedef struct {
    char directory[PLATFORM_PATH_CAPACITY];
    char executable[PLATFORM_PATH_CAPACITY];
    char archive[PLATFORM_PATH_CAPACITY];
    char stamp[PLATFORM_PATH_CAPACITY];
    char data[PLATFORM_PATH_CAPACITY];
    char cache[PLATFORM_PATH_CAPACITY];
} EnginePaths;

bool engine_key_normalize(const char *text, size_t size, char *out, size_t capacity);
bool engine_paths(const char *base, EnginePaths *paths);
const char *engine_archive_url(void);
bool engine_needs_download(bool installed, const char *stamp, int64_t now_seconds);
int engine_find_device(const Devices *devices);

typedef void (*EngineNotify)(EngineState state, const char *message);

typedef enum {
    ENGINE_COMMAND_UNAVAILABLE,
    ENGINE_COMMAND_ACCEPTED,
    ENGINE_COMMAND_UNCONFIRMED,
    ENGINE_COMMAND_REJECTED
} EngineCommand;

typedef struct {
    const char *device_name;
    bool hosted;
    bool no_key;
    bool start_on_play;
    EngineCommand (*command)(const char *command, unsigned value);
    bool (*playback)(const char *device, Playback *out);
} EngineOptions;

EngineCommand engine_command(const char *command, unsigned value);
bool engine_playback(const char *device, Playback *out);
bool engine_has_local_playback(void);
bool engine_uses_web_fallback(void);
void engine_set_options(EngineOptions options);
const char *engine_device_name(void);
bool engine_starts_on_play(void);

void engine_configure(EngineNotify notify);
void engine_start(void);
void engine_restart(void);
bool engine_set_key(const char *text, size_t size);
void engine_device_seen(bool seen);
void engine_stop(void);
void engine_forget(void);

#endif
