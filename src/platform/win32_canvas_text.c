#include "win32_canvas_internal.h"
#include "core.h"
#include "embedded_fonts.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define TEXT_BATCH_LIMIT 512

typedef struct {
    char value[1024];
    Rect rect;
    float size;
    unsigned style;
    Color color;
    HRGN clip;
} WindowsText;

struct WindowsTextBatch {
    WindowsText entries[TEXT_BATCH_LIMIT];
    unsigned count;
};

#define GLYPH_CACHE_SIZE 512

typedef struct {
    HFONT font;
    wchar_t ch;
    GLYPHMETRICS metrics;
    bool valid;
} GlyphCacheEntry;

static GlyphCacheEntry glyph_cache[GLYPH_CACHE_SIZE];

static bool cached_glyph(HDC paint, HFONT font, wchar_t ch, GLYPHMETRICS *metrics) {
    unsigned slot = (unsigned)((((uintptr_t)font >> 6) ^ ((unsigned)ch * 2654435761u)) %
                               GLYPH_CACHE_SIZE);

    for (unsigned probe = 0; probe < GLYPH_CACHE_SIZE; ++probe) {
        GlyphCacheEntry *entry = &glyph_cache[(slot + probe) % GLYPH_CACHE_SIZE];

        if (!entry->valid) {
            MAT2 transform = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};

            if (GetGlyphOutlineW(paint, ch, GGO_METRICS, metrics, 0, NULL, &transform) == GDI_ERROR) {
                return false;
            }

            entry->font = font;
            entry->ch = ch;
            entry->metrics = *metrics;
            entry->valid = true;
            return true;
        }

        if (entry->font == font && entry->ch == ch) {
            *metrics = entry->metrics;
            return true;
        }
    }

    MAT2 transform = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
    return GetGlyphOutlineW(paint, ch, GGO_METRICS, metrics, 0, NULL, &transform) != GDI_ERROR;
}

static HRGN create_round_clip_region(Rect rect, float radius, float scale) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return CreateRectRgn(0, 0, 0, 0);
    }

    float rx = rect.x * scale;
    float ry = rect.y * scale;
    float rw = rect.w * scale;
    float rh = rect.h * scale;
    int left = floor_int(rx);
    int top = floor_int(ry);
    int right = ceil_int(rx + rw);
    int bottom = ceil_int(ry + rh);

    if (radius <= 0.0f) {
        return CreateRectRgn(left, top, right, bottom);
    }

    float r = radius * scale;

    if (r > rw * 0.5f) {
        r = rw * 0.5f;
    }

    if (r > rh * 0.5f) {
        r = rh * 0.5f;
    }

    int corner = (int)(r * 2.0f + 0.5f);

    if (corner <= 0) {
        return CreateRectRgn(left, top, right, bottom);
    }

    return CreateRoundRectRgn(left, top, right + 1, bottom + 1, corner, corner);
}

static void intersect_active_clips(const WindowsCanvas *backend, HRGN target, float target_scale) {
    unsigned count = backend->clip_depth < 16 ? backend->clip_depth : 16;

    for (unsigned i = 0; i < count; ++i) {
        if (backend->clips[i].radius <= 0.0f && backend->clips[i].rect.w > 0.0f &&
            backend->clips[i].rect.h > 0.0f) {
            continue;
        }

        HRGN clip_rgn =
            create_round_clip_region(backend->clips[i].rect, backend->clips[i].radius, target_scale);
        CombineRgn(target, target, clip_rgn, RGN_AND);
        DeleteObject(clip_rgn);
    }
}

static HRGN scaled_clip_region(RECT clip, float ratio) {
    return CreateRectRgn(floor_int((float)clip.left * ratio), floor_int((float)clip.top * ratio),
                         ceil_int((float)clip.right * ratio), ceil_int((float)clip.bottom * ratio));
}

void win32_occlude_text(WindowsCanvas *backend, Rect rect, float radius) {
    if (!backend->text_target || !backend->text_batch->count) {
        return;
    }

    float scale = backend->text_target->scale;
    HRGN region = create_round_clip_region(rect, radius, scale);
    RECT clip = {0};
    int box_kind = GetClipBox(backend->paint, &clip);

    if (box_kind == NULLREGION || box_kind == ERROR) {
        DeleteObject(region);
        return;
    }

    const float ratio = scale / backend->scale;
    HRGN visible = scaled_clip_region(clip, ratio);
    CombineRgn(region, region, visible, RGN_AND);
    intersect_active_clips(backend, region, scale);

    for (unsigned i = 0; i < backend->text_batch->count; ++i) {
        CombineRgn(backend->text_batch->entries[i].clip, backend->text_batch->entries[i].clip, region,
                   RGN_DIFF);
    }

    DeleteObject(visible);
    DeleteObject(region);
}

void win32_clear_fonts(WindowsCanvas *backend) {
    memset(glyph_cache, 0, sizeof(glyph_cache));

    for (unsigned i = 0; i < ARRAYSIZE(backend->fonts); ++i) {
        for (unsigned weight = 0; weight < ARRAYSIZE(backend->fonts[i]); ++weight) {
            if (backend->fonts[i][weight]) {
                DeleteObject(backend->fonts[i][weight]);
            }

            backend->fonts[i][weight] = NULL;
        }
    }
}

static HFONT canvas_font(WindowsCanvas *backend, float size, bool bold) {
    unsigned slot = (unsigned)(size + 0.5f);

    if (slot >= 80) {
        slot = 79;
    }

    unsigned weight = bold ? 1 : 0;

    if (!backend->fonts[slot][weight]) {
        backend->fonts[slot][weight] = CreateFontW(
            -pixel(backend, size), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Inter");
    }

    return backend->fonts[slot][weight];
}

static void center_text(HDC paint, HFONT font, const wchar_t *text, RECT *area, bool horizontal) {
    TEXTMETRICW metrics;
    GetTextMetricsW(paint, &metrics);
    int top = INT_MAX;
    int bottom = INT_MIN;
    int left = INT_MAX;
    int right = INT_MIN;
    int advance = 0;

    for (const wchar_t *p = text; *p; ++p) {
        GLYPHMETRICS glyph;

        if (!cached_glyph(paint, font, *p, &glyph)) {
            area->top += (area->bottom - area->top - metrics.tmHeight) / 2;
            return;
        }

        if (!glyph.gmBlackBoxY) {
            advance += glyph.gmCellIncX;
            continue;
        }

        int start = metrics.tmAscent - glyph.gmptGlyphOrigin.y;

        if (start < top) {
            top = start;
        }

        if (start + (int)glyph.gmBlackBoxY > bottom) {
            bottom = start + (int)glyph.gmBlackBoxY;
        }

        int x = advance + glyph.gmptGlyphOrigin.x;

        if (x < left) {
            left = x;
        }

        if (x + (int)glyph.gmBlackBoxX > right) {
            right = x + (int)glyph.gmBlackBoxX;
        }

        advance += glyph.gmCellIncX;
    }

    if (top != INT_MAX) {
        area->top += (area->bottom - area->top - (bottom - top)) / 2 - top;
    }

    SIZE logical;

    if (horizontal && left != INT_MAX && GetTextExtentPoint32W(paint, text, (int)wcslen(text), &logical) &&
        logical.cx == advance && logical.cx <= area->right - area->left) {
        int shift = (logical.cx - left - right) / 2;
        area->left += shift;
        area->right += shift;
    }
}

static void draw_multiline_text(HDC paint, const wchar_t *utf16, RECT area, unsigned style) {
    UINT align = (style & TEXT_CENTER) ? DT_CENTER : DT_LEFT;
    RECT calc = area;
    DrawTextW(paint, utf16, -1, &calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);

    if (calc.bottom <= area.bottom) {
        DrawTextW(paint, utf16, -1, &area, align | DT_NOPREFIX | DT_NOCLIP | DT_WORDBREAK);
        return;
    }

    int avail_w = area.right - area.left;

    if (avail_w <= 0) {
        return;
    }

    TEXTMETRICW metrics = {0};
    GetTextMetricsW(paint, &metrics);
    int line_h = metrics.tmHeight > 0 ? metrics.tmHeight : 1;
    int max_lines = (area.bottom - area.top) / line_h;

    if (max_lines < 1) {
        max_lines = 1;
    }

    const wchar_t *cursor = utf16;

    for (int line = 0; line < max_lines - 1 && *cursor; ++line) {
        int seg_len = 0;

        while (cursor[seg_len] && cursor[seg_len] != L'\n' && cursor[seg_len] != L'\r') {
            ++seg_len;
        }

        int fit = 0;
        SIZE extent = {0};

        if (seg_len > 0) {
            GetTextExtentExPointW(paint, cursor, seg_len, avail_w, &fit, NULL, &extent);
        }

        if (fit == 0 && seg_len > 0) {
            fit = 1;
        }

        int draw_len = fit;
        const wchar_t *next = cursor + fit;

        if (fit < seg_len) {
            int split = fit;

            while (split > 0 && cursor[split] != L' ') {
                --split;
            }

            if (split > 0) {
                draw_len = split;
                next = cursor + split + 1;

                while (*next == L' ') {
                    ++next;
                }
            }
        } else {
            if (*next == L'\r') {
                ++next;
            }

            if (*next == L'\n') {
                ++next;
            }
        }

        if (draw_len > 0) {
            RECT line_rect = {area.left, area.top + line * line_h, area.right,
                              area.top + (line + 1) * line_h};
            DrawTextW(paint, cursor, draw_len, &line_rect, align | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
        }

        cursor = next;
    }

    if (*cursor) {
        wchar_t tail[1024];
        size_t out = 0;
        bool truncated_nl = false;

        for (const wchar_t *p = cursor; *p && out + 4 < 1024; ++p) {
            if (*p == L'\r') {
                continue;
            }

            if (*p == L'\n') {
                truncated_nl = p[1] != 0;
                break;
            }

            tail[out++] = *p;
        }

        if (truncated_nl) {
            tail[out++] = L'.';
            tail[out++] = L'.';
            tail[out++] = L'.';
        }

        tail[out] = 0;
        RECT last_rect = {area.left, area.top + (max_lines - 1) * line_h, area.right,
                          area.top + max_lines * line_h};
        DrawTextW(paint, tail, -1, &last_rect,
                  align | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX | DT_NOCLIP);
    }
}

static void win32_text_impl(void *context, const char *value, Rect rect, float size, unsigned style,
                            Color value_color) {
    if (!value || !value[0] || rect.w <= 0.0f || size <= 0.0f) {
        return;
    }

    WindowsCanvas *backend = context;

    if (backend->text_target) {
        if (backend->text_batch->count == TEXT_BATCH_LIMIT) {
            return;
        }

        RECT clip = {0};
        int box_kind = GetClipBox(backend->paint, &clip);

        if (box_kind == NULLREGION || box_kind == ERROR) {
            return;
        }

        WindowsText *command = &backend->text_batch->entries[backend->text_batch->count++];
        copy_utf8(command->value, sizeof(command->value), value);
        command->rect = rect;
        command->size = size;
        command->style = style;
        command->color = value_color;

        const float ratio = backend->text_target->scale / backend->scale;
        command->clip = scaled_clip_region(clip, ratio);
        intersect_active_clips(backend, command->clip, backend->text_target->scale);
        return;
    }

    bool bold = (style & TEXT_BOLD) != 0;
    wchar_t utf16[1024];

    if (!MultiByteToWideChar(CP_UTF8, 0, value, -1, utf16, 1024)) {
        return;
    }

    RECT area = bounds(backend, rect);
    RECT clip = {0};
    int clip_kind = GetClipBox(backend->paint, &clip);

    if (clip_kind == NULLREGION || clip_kind == ERROR || area.right <= clip.left ||
        area.left >= clip.right || area.bottom <= clip.top || area.top >= clip.bottom) {
        return;
    }

    HFONT font = canvas_font(backend, size, bold);

    if (backend->selected_font != font) {
        SelectObject(backend->paint, font);
        backend->selected_font = font;
    }

    COLORREF ink = color(value_color);

    if (!backend->text_color_valid || backend->text_color != ink) {
        SetTextColor(backend->paint, ink);
        backend->text_color = ink;
        backend->text_color_valid = true;
    }

    if (!backend->transparent_ink) {
        SetBkMode(backend->paint, TRANSPARENT);
        backend->transparent_ink = true;
    }

    bool center_ink =
        (style & (TEXT_CENTER | TEXT_VCENTER)) == (TEXT_CENTER | TEXT_VCENTER) && (style & TEXT_BOLD);

    if (center_ink) {
        center_text(backend->paint, font, utf16, &area, true);
    }

    if (style & TEXT_INPUT) {
        SIZE extent = {0};

        if (GetTextExtentPoint32W(backend->paint, utf16, (int)wcslen(utf16), &extent) &&
            extent.cx > area.right - area.left) {
            int saved = SaveDC(backend->paint);
            IntersectClipRect(backend->paint, area.left, area.top - 2, area.right, area.bottom + 2);
            DrawTextW(backend->paint, utf16, -1, &area,
                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
            RestoreDC(backend->paint, saved);
            return;
        }
    }

    bool single_line = (style & TEXT_VCENTER) || rect.h <= size * 2.0f;

    if (!single_line) {
        draw_multiline_text(backend->paint, utf16, area, style);
        return;
    }

    DrawTextW(backend->paint, utf16, -1, &area,
              (style & TEXT_CENTER ? DT_CENTER : DT_LEFT) |
                  ((style & TEXT_VCENTER) && !center_ink ? DT_VCENTER : 0) | DT_NOPREFIX | DT_END_ELLIPSIS |
                  DT_NOCLIP | DT_SINGLELINE);
}

void win32_text(void *context, const char *value, Rect rect, float size, unsigned style, Color value_color) {
    if (!value || !value[0] || rect.w <= 0.0f || size <= 0.0f) {
        return;
    }

    win32_text_impl(context, value, rect, size, style, value_color);
}

static float measure_font(void *context, const char *value, float size, bool bold) {
    WindowsCanvas *backend = context;

    if (!value || !value[0] || size <= 0.0f || backend->scale <= 0.0f) {
        return 0.0f;
    }

    wchar_t utf16[1024];

    if (!MultiByteToWideChar(CP_UTF8, 0, value, -1, utf16, 1024)) {
        return 0.0f;
    }

    HGDIOBJ previous = SelectObject(backend->paint, canvas_font(backend, size, bold));
    SIZE extent = {0};
    BOOL ok = GetTextExtentPoint32W(backend->paint, utf16, (int)wcslen(utf16), &extent);
    SelectObject(backend->paint, previous);

    if (!ok) {
        return 0.0f;
    }

    return (float)extent.cx / backend->scale;
}

float win32_measure(void *context, const char *value, float size) {
    return measure_font(context, value, size, false);
}

float win32_measure_bold(void *context, const char *value, float size) {
    return measure_font(context, value, size, true);
}

void win32_discard_text(WindowsCanvas *backend) {
    if (backend->text_batch) {
        for (unsigned i = 0; i < backend->text_batch->count; ++i) {
            DeleteObject(backend->text_batch->entries[i].clip);
        }

        backend->text_batch->count = 0;
    }

    backend->text_target = NULL;
}

void windows_canvas_defer_text(WindowsCanvas *backend, WindowsCanvas *target) {
    if (!backend->text_batch) {
        backend->text_batch = calloc(1, sizeof(*backend->text_batch));
    }

    if (backend->text_batch) {
        backend->text_target = target;
        target->native_text = true;
    }
}

void windows_canvas_flush_text(WindowsCanvas *backend) {
    if (!backend->text_target) {
        return;
    }

    WindowsCanvas *target = backend->text_target;
    int saved = SaveDC(target->paint);

    for (unsigned i = 0; i < backend->text_batch->count; ++i) {
        WindowsText *command = &backend->text_batch->entries[i];
        SelectClipRgn(target->paint, command->clip);
        win32_text(target, command->value, command->rect, command->size, command->style, command->color);
    }

    RestoreDC(target->paint, saved);
    win32_discard_text(backend);
}

void windows_load_font(void) {
    DWORD count = 0;
    AddFontMemResourceEx((void *)inter_regular_ttf, (DWORD)inter_regular_ttf_size, NULL, &count);
    AddFontMemResourceEx((void *)inter_bold_ttf, (DWORD)inter_bold_ttf_size, NULL, &count);
}
