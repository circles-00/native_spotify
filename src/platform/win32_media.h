#ifndef NATIVE_WIN32_MEDIA_H
#define NATIVE_WIN32_MEDIA_H

#include "app.h"

#include <windows.h>

bool win32_media_start(HWND window, UINT button_message);
bool win32_media_active(void);
void win32_media_update(const View *view);
void win32_media_stop(void);

#endif
