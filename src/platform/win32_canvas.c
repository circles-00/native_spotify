#include "win32_canvas_internal.h"
#include "artwork_cache.h"
#include "core.h"
#include "embedded_fonts.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static bool dib_surface(const WindowsCanvas *backend, RasterSurface *surface) {
    if (!backend->pixels) {
        return false;
    }

    RECT clip = {0};
    int box_kind = GetClipBox(backend->paint, &clip);

    if (box_kind == NULLREGION || box_kind == ERROR) {
        clip = (RECT){0, 0, 0, 0};
    }

    GdiFlush();

    *surface = (RasterSurface){
        .pixels = backend->pixels,
        .width = backend->width,
        .height = backend->height,
        .clip = {clip.left, clip.top, clip.right, clip.bottom},
        .scale = backend->scale,
        .round_clips = backend->clips,
        .round_clip_depth = backend->clip_depth < RASTER_CLIP_LIMIT ? backend->clip_depth : RASTER_CLIP_LIMIT,
    };

    return true;
}

static void box(void *context, Rect rect, float radius, Color value) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    WindowsCanvas *backend = context;
    win32_occlude_text(backend, rect, radius);

    if (radius > 0.0f || backend->clip_depth > 0 || value >> 24) {
        RasterSurface surface;

        if (dib_surface(backend, &surface)) {
            canvas_raster_round_rect(&surface, rect, radius, value, value);
            return;
        }
    }

    RECT area = bounds(backend, rect);
    HBRUSH brush = CreateSolidBrush(color(value));

    if (!brush) {
        return;
    }

    if (radius <= 0.0f && !backend->clip_depth) {
        FillRect(backend->paint, &area, brush);
    }

    DeleteObject(brush);
}

static void gradient(void *context, Rect rect, float radius, Color top, Color bottom) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    WindowsCanvas *backend = context;
    win32_occlude_text(backend, rect, radius);
    RasterSurface surface;

    if (dib_surface(backend, &surface)) {
        canvas_raster_round_rect(&surface, rect, radius, top, bottom);
    }
}

static HPEN pen(WindowsCanvas *backend, float width, Color value) {
    LOGBRUSH brush = {BS_SOLID, color(value), 0};
    unsigned thickness = (unsigned)pixel(backend, width);
    return ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, thickness ? thickness : 1,
                        &brush, 0, NULL);
}

static void path(void *context, const Point *source, unsigned count, bool closed, bool fill, float width,
                 Color value) {
    if (!source || !count || count > 24) {
        return;
    }

    WindowsCanvas *backend = context;
    RasterSurface surface;

    if (dib_surface(backend, &surface)) {
        canvas_raster_path(&surface, source, count, closed, fill, width, value);
        return;
    }

    POINT points[25];

    for (unsigned i = 0; i < count; ++i) {
        points[i] = (POINT){pixel(backend, source[i].x), pixel(backend, source[i].y)};
    }

    if (closed) {
        points[count] = points[0];
    }

    HPEN stroke = pen(backend, width, value);
    HBRUSH brush = CreateSolidBrush(color(value));
    HGDIOBJ previous_pen = SelectObject(backend->paint, fill ? GetStockObject(NULL_PEN) : stroke);
    HGDIOBJ previous_brush = SelectObject(backend->paint, brush);

    if (fill) {
        Polygon(backend->paint, points, (int)count);
    }

    if (!fill) {
        Polyline(backend->paint, points, (int)(count + (closed ? 1 : 0)));
    }

    SelectObject(backend->paint, previous_brush);
    SelectObject(backend->paint, previous_pen);
    DeleteObject(stroke);
    DeleteObject(brush);
}

static void ellipse(void *context, Rect rect, bool fill, float width, Color value) {
    WindowsCanvas *backend = context;
    RasterSurface surface;

    if (dib_surface(backend, &surface)) {
        canvas_raster_ellipse(&surface, rect, fill, width, value);
    }
}

typedef struct {
    WindowsCanvas *backend;
    Rect rect;
    float radius;
    bool painted;
} ImagePaint;

bool windows_canvas_paint_image(WindowsCanvas *backend, const Image *image, Rect rect, float radius) {
    if (!image || !image->pixels || !image->width || !image->height || rect.w <= 0.0f || rect.h <= 0.0f) {
        return false;
    }

    RasterSurface surface;

    if (!dib_surface(backend, &surface)) {
        return false;
    }

    win32_occlude_text(backend, rect, radius);
    canvas_raster_image(&surface, image, rect, radius);
    return true;
}

static void paint_image(void *context, const Image *image) {
    ImagePaint *target = context;
    target->painted = windows_canvas_paint_image(target->backend, image, target->rect, target->radius);
}

static bool image(void *context, const char *url, Rect rect, float radius) {
    ImagePaint target = {.backend = context, .rect = rect, .radius = radius};
    return artwork_visit(url, paint_image, &target) && target.painted;
}

static void clip(void *context, Rect rect, float radius) {
    WindowsCanvas *backend = context;
    SaveDC(backend->paint);

    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        HRGN empty = CreateRectRgn(0, 0, 0, 0);
        ExtSelectClipRgn(backend->paint, empty, RGN_AND);
        DeleteObject(empty);
    } else {
        float rx = rect.x * backend->scale;
        float ry = rect.y * backend->scale;
        float rw = rect.w * backend->scale;
        float rh = rect.h * backend->scale;
        HRGN region = CreateRectRgn(floor_int(rx), floor_int(ry), ceil_int(rx + rw), ceil_int(ry + rh));
        ExtSelectClipRgn(backend->paint, region, RGN_AND);
        DeleteObject(region);
    }

    if (backend->clip_depth < RASTER_CLIP_LIMIT) {
        backend->clips[backend->clip_depth].rect = rect;
        backend->clips[backend->clip_depth].radius = radius;
    }

    ++backend->clip_depth;
}

static void unclip(void *context) {
    WindowsCanvas *backend = context;
    RestoreDC(backend->paint, -1);

    if (backend->clip_depth > 0) {
        --backend->clip_depth;
    }
}

void windows_canvas_begin(WindowsCanvas *backend, const WindowsBuffer *buffer, float scale, Canvas *canvas) {
    if (backend->scale != scale) {
        for (unsigned size = 0; size < 80; ++size) {
            for (unsigned weight = 0; weight < 2; ++weight) {
                if (backend->fonts[size][weight]) {
                    DeleteObject(backend->fonts[size][weight]);
                    backend->fonts[size][weight] = NULL;
                }
            }
        }
    }

    backend->paint = buffer->dc;
    backend->pixels = buffer->pixels;
    backend->width = buffer->width;
    backend->height = buffer->height;
    backend->scale = scale;
    backend->clip_depth = 0;
    *canvas = (Canvas){backend, box,  gradient, win32_text,   path,   ellipse, win32_measure,
                       image,   clip, unclip,   win32_retain, win32_replay, win32_release};
}
