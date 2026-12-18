#include "win32_canvas_internal.h"
#include "artwork_cache.h"
#include "core.h"
#include "embedded_fonts.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

void win32_release(void *context) {
    WindowsCanvas *backend = context;

    if (backend->retained) {
        SelectObject(backend->retained, backend->retained_original);
        DeleteDC(backend->retained);
        DeleteObject(backend->retained_image);
        backend->retained = NULL;
        backend->retained_image = NULL;
    }
}

bool win32_retain(void *context, Rect rect) {
    WindowsCanvas *backend = context;
    win32_release(context);
    RECT area = bounds(backend, rect);
    backend->retained_width = area.right - area.left;
    backend->retained_height = area.bottom - area.top;

    if (backend->retained_width <= 0 || backend->retained_height <= 0) {
        return false;
    }

    backend->retained = CreateCompatibleDC(backend->paint);
    backend->retained_image =
        CreateCompatibleBitmap(backend->paint, backend->retained_width, backend->retained_height);

    if (!backend->retained || !backend->retained_image) {
        if (backend->retained) {
            DeleteDC(backend->retained);
        }

        if (backend->retained_image) {
            DeleteObject(backend->retained_image);
        }

        backend->retained = NULL;
        backend->retained_image = NULL;
        return false;
    }

    backend->retained_original = SelectObject(backend->retained, backend->retained_image);

    if (!BitBlt(backend->retained, 0, 0, backend->retained_width, backend->retained_height, backend->paint,
                area.left, area.top, SRCCOPY)) {
        win32_release(context);
        return false;
    }

    return true;
}

void win32_replay(void *context, Rect rect, float opacity) {
    WindowsCanvas *backend = context;

    if (!backend->retained) {
        return;
    }

    RECT area = bounds(backend, rect);
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, (BYTE)(opacity * 255.0f + 0.5f), 0};
    AlphaBlend(backend->paint, area.left, area.top, area.right - area.left, area.bottom - area.top,
               backend->retained, 0, 0, backend->retained_width, backend->retained_height, blend);
}

bool windows_buffer_resize(WindowsBuffer *buffer, HDC compatible, int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }

    if (buffer->bitmap && buffer->width == width && buffer->height == height) {
        return true;
    }

    if (!buffer->dc) {
        buffer->dc = CreateCompatibleDC(compatible);
    }

    if (!buffer->dc) {
        return false;
    }

    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *pixels = NULL;
    HBITMAP bitmap = CreateDIBSection(buffer->dc, &info, DIB_RGB_COLORS, &pixels, NULL, 0);

    if (!bitmap) {
        return false;
    }

    HGDIOBJ previous = SelectObject(buffer->dc, bitmap);

    if (!previous || previous == HGDI_ERROR) {
        DeleteObject(bitmap);
        return false;
    }

    if (buffer->bitmap) {
        DeleteObject(buffer->bitmap);
    } else {
        buffer->previous = previous;
    }

    // NOTE: Capture DIB orientation at creation; GetObject can report positive height.
    buffer->bitmap = bitmap;
    buffer->pixels = pixels;
    buffer->width = width;
    buffer->height = height;
    return true;
}

void windows_buffer_destroy(WindowsBuffer *buffer) {
    if (buffer->bitmap) {
        SelectObject(buffer->dc, buffer->previous);
        DeleteObject(buffer->bitmap);
    }

    if (buffer->dc) {
        DeleteDC(buffer->dc);
    }

    *buffer = (WindowsBuffer){0};
}

void windows_canvas_destroy(WindowsCanvas *backend) {
    win32_discard_text(backend);
    free(backend->text_batch);
    backend->text_batch = NULL;

    if (backend->frame) {
        if (backend->frame_image) {
            SelectObject(backend->frame, backend->frame_original);
            DeleteObject(backend->frame_image);
        }

        DeleteDC(backend->frame);
        backend->frame = NULL;
        backend->frame_image = NULL;
        backend->frame_original = NULL;
        backend->frame_width = 0;
        backend->frame_height = 0;
    }

    win32_release(backend);

    for (unsigned i = 0; i < 80; ++i) {
        for (unsigned weight = 0; weight < 2; ++weight) {
            if (backend->fonts[i][weight]) {
                DeleteObject(backend->fonts[i][weight]);
            }

            backend->fonts[i][weight] = NULL;
        }
    }
}

static bool resize_frame(WindowsCanvas *backend, HDC destination, int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }

    if (!backend->frame) {
        backend->frame = CreateCompatibleDC(destination);
    }

    if (!backend->frame) {
        return false;
    }

    if (backend->frame_image && backend->frame_width == width && backend->frame_height == height) {
        return true;
    }

    HBITMAP image = CreateCompatibleBitmap(destination, width, height);

    if (!image) {
        return false;
    }

    HGDIOBJ previous = SelectObject(backend->frame, image);

    if (!previous || previous == HGDI_ERROR) {
        DeleteObject(image);
        return false;
    }

    if (!backend->frame_image) {
        backend->frame_original = previous;
    }

    if (backend->frame_image) {
        DeleteObject(backend->frame_image);
    }

    backend->frame_image = image;
    backend->frame_width = width;
    backend->frame_height = height;
    return true;
}

bool windows_canvas_present(WindowsCanvas *backend, HDC destination, int width, int height) {
    if (!resize_frame(backend, destination, width, height)) {
        win32_discard_text(backend);
        return false;
    }

    SetStretchBltMode(backend->frame, HALFTONE);
    SetBrushOrgEx(backend->frame, 0, 0, NULL);

    if (!StretchBlt(backend->frame, 0, 0, width, height, backend->paint, 0, 0, width * 2, height * 2,
                    SRCCOPY)) {
        win32_discard_text(backend);
        return false;
    }

    if (backend->text_target) {
        WindowsCanvas *target = backend->text_target;
        HDC previous = target->paint;
        target->paint = backend->frame;
        windows_canvas_flush_text(backend);
        target->paint = previous;
    }

    return BitBlt(destination, 0, 0, width, height, backend->frame, 0, 0, SRCCOPY) != 0;
}
