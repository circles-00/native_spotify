#ifndef NATIVE_LINUX_MEDIA_H
#define NATIVE_LINUX_MEDIA_H

#include "app.h"

#include <stdbool.h>

bool linux_media_start(void);
bool linux_media_active(void);
void linux_media_update(const View *view);
bool linux_media_take_raise(void);
void linux_media_stop(void);

#endif
