#ifndef NATIVE_APP_MESSAGES_H
#define NATIVE_APP_MESSAGES_H

#include <stdbool.h>

#define MESSAGE_REQUEST_CAPACITY 16384

unsigned app_messages_submit(unsigned session, const char *request);
bool app_messages_take(unsigned ticket, char **response);
void app_messages_free(char *response);
void app_messages_clear_locked(void);

#endif
