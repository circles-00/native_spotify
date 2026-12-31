#include "win32_canvas_internal.h"
#include "artwork_cache.h"

#include <math.h>

static bool dib_surface(WindowsCanvas *backend, RasterSurface *surface) {
    if (!backend->pixels) {
        return false;
    }

    RECT clip = {0};
    int box_kind = GetClipBox(backend->paint, &clip);

    if (box_kind == NULLREGION || box_kind == ERROR) {
        clip = (RECT){0, 0, 0, 0};
    }

    GdiFlush();
    unsigned round_count = 0;
    unsigned count = backend->clip_depth < RASTER_CLIP_LIMIT ? backend->clip_depth : RASTER_CLIP_LIMIT;

    for (unsigned i = 0; i < count; ++i) {
        if (backend->clips[i].radius > 0.0f) {
            backend->round_clips[round_count++] = backend->clips[i];
        }
    }

    *surface = (RasterSurface){
        .pixels = backend->pixels,
        .width = backend->width,
        .height = backend->height,
        .clip = {clip.left, clip.top, clip.right, clip.bottom},
        .scale = backend->scale,
        .round_clips = backend->round_clips,
        .round_clip_depth = round_count,
    };

    return true;
}

static bool rounded_clip_active(const WindowsCanvas *backend) {
    unsigned count = backend->clip_depth < RASTER_CLIP_LIMIT ? backend->clip_depth : RASTER_CLIP_LIMIT;

    for (unsigned i = 0; i < count; ++i) {
        if (backend->clips[i].radius > 0.0f) {
            return true;
        }
    }

    return false;
}

static void box(void *context, Rect rect, float radius, Color value) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    WindowsCanvas *backend = context;
    win32_occlude_text(backend, rect, radius);

    if (radius > 0.0f || rounded_clip_active(backend) || value >> 24) {
        RasterSurface surface;

        if (dib_surface(backend, &surface)) {
            canvas_raster_round_rect(&surface, rect, radius, value, value);
            return;
        }
    }

    RECT area = bounds(backend, rect);
    SetDCBrushColor(backend->paint, color(value));
    FillRect(backend->paint, &area, GetStockObject(DC_BRUSH));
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

static HPEN pen(const WindowsCanvas *backend, float width, Color value) {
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

static bool gdi_image(WindowsCanvas *backend, const Image *image, Rect rect, float radius) {
    if (!backend->paint || !backend->pixels) {
        return false;
    }

    RECT dst = bounds(backend, rect);
    int width = dst.right - dst.left;
    int height = dst.bottom - dst.top;

    if (width <= 0 || height <= 0) {
        return true;
    }

    Rect cover = canvas_cover_rect(rect, image->width, image->height);
    float cover_x = cover.x * backend->scale;
    float cover_y = cover.y * backend->scale;
    float cover_w = cover.w * backend->scale;
    float cover_h = cover.h * backend->scale;

    if (cover_w <= 0.0f || cover_h <= 0.0f) {
        return true;
    }

    float sx = ((float)dst.left - cover_x) * (float)image->width / cover_w;
    float sy = ((float)dst.top - cover_y) * (float)image->height / cover_h;
    float sw = (float)width * (float)image->width / cover_w;
    float sh = (float)height * (float)image->height / cover_h;
    int src_x = (int)floorf(sx);
    int src_y = (int)floorf(sy);
    int src_right = (int)ceilf(sx + sw);
    int src_bottom = (int)ceilf(sy + sh);

    if (src_x < 0) {
        src_x = 0;
    }

    if (src_y < 0) {
        src_y = 0;
    }

    if (src_right > (int)image->width) {
        src_right = (int)image->width;
    }

    if (src_bottom > (int)image->height) {
        src_bottom = (int)image->height;
    }

    if (src_right <= src_x || src_bottom <= src_y) {
        return true;
    }

    int saved = SaveDC(backend->paint);

    if (!saved) {
        return false;
    }

    if (radius > 0.0f) {
        float corner = canvas_corner_radius(rect, radius) * backend->scale;
        int diameter = (int)(corner * 2.0f + 0.5f);
        int limit = width < height ? width : height;

        if (diameter > limit) {
            diameter = limit;
        }

        if (diameter > 1) {
            HRGN region = CreateRoundRectRgn(dst.left, dst.top, dst.right + 1, dst.bottom + 1, diameter,
                                             diameter);

            if (region) {
                ExtSelectClipRgn(backend->paint, region, RGN_AND);
                DeleteObject(region);
            }
        }
    }

    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = image->width;
    info.bmiHeader.biHeight = -(LONG)image->height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(backend->paint, COLORONCOLOR);
    int copied = StretchDIBits(backend->paint, dst.left, dst.top, width, height, src_x, src_y,
                               src_right - src_x, src_bottom - src_y, image->pixels, &info, DIB_RGB_COLORS,
                               SRCCOPY);
    RestoreDC(backend->paint, saved);
    return (DWORD)copied != GDI_ERROR;
}

bool windows_canvas_paint_image(WindowsCanvas *backend, const Image *image, Rect rect, float radius) {
    if (!image || !image->pixels || !image->width || !image->height || rect.w <= 0.0f || rect.h <= 0.0f) {
        return false;
    }

    RECT clip = {0};
    int clip_kind = GetClipBox(backend->paint, &clip);
    RECT area = bounds(backend, rect);

    if (clip_kind == NULLREGION || clip_kind == ERROR || area.right <= clip.left ||
        area.left >= clip.right || area.bottom <= clip.top || area.top >= clip.bottom) {
        return true;
    }

    win32_occlude_text(backend, rect, radius);

    if (gdi_image(backend, image, rect, radius)) {
        return true;
    }

    RasterSurface surface;

    if (!dib_surface(backend, &surface)) {
        return false;
    }

    canvas_raster_image(&surface, image, rect, radius);
    return true;
}

static void paint_image(void *context, const Image *image) {
    ImagePaint *target = context;
    target->painted = windows_canvas_paint_image(target->backend, image, target->rect, target->radius);
}

static bool image(void *context, const char *url, Rect rect, float radius) {
    ImagePaint target = {.backend = context, .rect = rect, .radius = radius};
    WindowsCanvas *backend = context;
    RECT clip = {0};
    int clip_kind = GetClipBox(backend->paint, &clip);
    RECT area = bounds(backend, rect);

    if (clip_kind == NULLREGION || clip_kind == ERROR || area.right <= clip.left ||
        area.left >= clip.right || area.bottom <= clip.top || area.top >= clip.bottom) {
        return true;
    }

    float longest = rect.w > rect.h ? rect.w : rect.h;
    unsigned side = longest > 0.0f ? (unsigned)ceilf(longest * backend->scale) : 0;
    return artwork_visit(url, side, paint_image, &target) && target.painted;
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
    backend->selected_font = NULL;
    backend->text_color_valid = false;
    backend->transparent_ink = false;

    if (backend->clip_depth > 0) {
        --backend->clip_depth;
    }
}

void windows_canvas_begin(WindowsCanvas *backend, const WindowsBuffer *buffer, float scale, Canvas *canvas) {
    if (backend->scale != scale) {
        win32_clear_fonts(backend);
    }

    backend->paint = buffer->dc;
    backend->pixels = buffer->pixels;
    backend->width = buffer->width;
    backend->height = buffer->height;
    backend->scale = scale;
    backend->clip_depth = 0;
    backend->selected_font = NULL;
    backend->text_color_valid = false;
    backend->transparent_ink = false;
    *canvas =
        (Canvas){backend, box,  gradient, win32_text,   path,         ellipse,       win32_measure,
                 image,   clip, unclip,   win32_retain, win32_replay, win32_release, win32_measure_bold};
}
