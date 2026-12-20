#ifndef NATIVE_APP_CHAT_H
#define NATIVE_APP_CHAT_H

#include "chat.h"

#include <stdbool.h>

typedef char *(*ChatCall)(const char *request);
typedef void (*ChatRelease)(char *response);

// NOTE: Desktop Messages use the same Spotify (librespot) connection as Listening Activity.
bool app_chat_available(void);
void app_chat_visible(bool visible);
void app_chat_open(unsigned index);
void app_chat_back(void);
void app_chat_refresh(void);
bool app_chat_send(const char *text);
bool app_chat_start(const char *user, const char *name, const char *image);
bool app_chat_share(const char *chat_id, const char *user, const char *name, const char *uri);
void app_chat_prefetch(void);
bool app_chat_copy(Chat *out, unsigned *known_revision);
void app_chat_set_transport(ChatCall call, ChatRelease release);

#endif
