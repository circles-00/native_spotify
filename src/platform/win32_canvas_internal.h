#ifndef NATIVE_WIN32_CANVAS_INTERNAL_H
#define NATIVE_WIN32_CANVAS_INTERNAL_H

#include "win32_canvas.h"

static inline int floor_int(float value) {
    if (value <= -1e6f) {
        return -1000000;
    }

    if (value >= 1e6f) {
        return 1000000;
    }

    int whole = (int)value;

    if ((float)whole > value) {
        --whole;
    }

    return whole;
}

static inline int ceil_int(float value) {
    if (value <= -1e6f) {
        return -1000000;
    }

    if (value >= 1e6f) {
        return 1000000;
    }

    int whole = (int)value;

    if ((float)whole < value) {
        ++whole;
    }

    return whole;
}

static inline COLORREF color(Color value) {
    return RGB((value >> 16) & 255, (value >> 8) & 255, value & 255);
}

static inline int pixel(const WindowsCanvas *backend, float value) {
    return (int)(value * backend->scale + 0.5f);
}

static inline RECT bounds(const WindowsCanvas *backend, Rect rect) {
    return (RECT){pixel(backend, rect.x), pixel(backend, rect.y), pixel(backend, rect.x + rect.w),
                  pixel(backend, rect.y + rect.h)};
}

void win32_occlude_text(WindowsCanvas *backend, Rect rect, float radius);
void win32_text(void *context, const char *value, Rect rect, float size, unsigned style, Color value_color);
float win32_measure(void *context, const char *value, float size);
float win32_measure_bold(void *context, const char *value, float size);
void win32_clear_fonts(WindowsCanvas *backend);
void win32_discard_text(WindowsCanvas *backend);
bool win32_retain(void *context, Rect rect);
void win32_replay(void *context, Rect rect, float opacity);
void win32_release(void *context);

#endif
