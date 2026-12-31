#include "canvas_raster_internal.h"

int raster_floor_int(float value) {
    if (value <= -1e6f) {
        return -1000000;
    }

    if (value >= 1e6f) {
        return 1000000;
    }

    int whole = (int)value;

    if ((float)whole > value) {
        whole -= 1;
    }

    return whole;
}

int raster_ceil_int(float value) {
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

float raster_fast_sqrt(float squared, float hint) {
    if (!(squared > 0.0f)) {
        return 0.0f;
    }

    if (squared > 1e30f) {
        return 1e15f;
    }

    float guess = hint > 1.0f ? hint : 1.0f;

    for (unsigned step = 0; step < 32 && guess * guess > squared * 4.0f; ++step) {
        guess *= 0.5f;
    }

    for (unsigned step = 0; step < 32 && guess * guess < squared * 0.25f; ++step) {
        guess *= 2.0f;
    }

    for (unsigned step = 0; step < 5; ++step) {
        guess = 0.5f * (guess + squared / guess);
    }

    return guess;
}

void raster_blend_pixel(uint32_t *pixel, uint32_t red, uint32_t green, uint32_t blue, float coverage) {
    if (coverage <= 0.0f) {
        return;
    }

    if (coverage >= 1.0f) {
        *pixel = (red << 16) | (green << 8) | blue;
        return;
    }

    uint32_t current = *pixel;
    uint32_t alpha = (uint32_t)(coverage * 255.0f + 0.5f);
    uint32_t inv = 255 - alpha;
    uint32_t out_r = (((current >> 16) & 255) * inv + red * alpha + 127) / 255;
    uint32_t out_g = (((current >> 8) & 255) * inv + green * alpha + 127) / 255;
    uint32_t out_b = ((current & 255) * inv + blue * alpha + 127) / 255;
    *pixel = (out_r << 16) | (out_g << 8) | out_b;
}

static float interval_overlap(float x, float y, float a, float b) {
    float left = x > a ? x : a;
    float right = y < b ? y : b;
    return right > left ? right - left : 0.0f;
}

static float round_rect_coverage(float px, float py, float cx, float cy, float hx, float hy, float r) {
    float dx = px > cx ? px - cx : cx - px;
    float dy = py > cy ? py - cy : cy - py;

    if (dx - 0.5f >= hx + r || dy - 0.5f >= hy + r) {
        return 0.0f;
    }

    if (r == 0.0f || dx + 0.5f <= hx || dy + 0.5f <= hy) {
        return interval_overlap(px - 0.5f, px + 0.5f, cx - hx - r, cx + hx + r) *
               interval_overlap(py - 0.5f, py + 0.5f, cy - hy - r, cy + hy + r);
    }

    float far_x = dx + 0.5f - hx;
    float far_y = dy + 0.5f - hy;
    float r2 = r * r;

    if (far_x * far_x + far_y * far_y <= r2) {
        return 1.0f;
    }

    float near_x = far_x > 1.0f ? far_x - 1.0f : 0.0f;
    float near_y = far_y > 1.0f ? far_y - 1.0f : 0.0f;

    if (near_x * near_x + near_y * near_y >= r2) {
        return 0.0f;
    }

    float top = py - 0.5f > cy - hy - r ? py - 0.5f : cy - hy - r;
    float bottom = py + 0.5f < cy + hy + r ? py + 0.5f : cy + hy + r;
    float stripe = (bottom - top) / 16.0f;
    float area = 0.0f;

    for (unsigned i = 0; i < 16; ++i) {
        float y = top + ((float)i + 0.5f) * stripe - cy;
        float edge = (y < 0 ? -y : y) - hy;
        float half_width = hx + (edge > 0.0f ? raster_fast_sqrt(r2 - edge * edge, r) : r);
        area += interval_overlap(px - 0.5f, px + 0.5f, cx - half_width, cx + half_width);
    }

    return area * stripe;
}

RoundShape raster_round_shape(Rect rect, float radius, float scale) {
    float r = canvas_corner_radius(rect, radius);
    return (RoundShape){(rect.x + rect.w * 0.5f) * scale,
                        (rect.y + rect.h * 0.5f) * scale,
                        (rect.w * 0.5f - r) * scale,
                        (rect.h * 0.5f - r) * scale,
                        r * scale,
                        1.0f};
}

bool raster_shape_full(const RoundShape *shape, float px, float py) {
    if (!shape) {
        return true;
    }

    float dx = px > shape->cx ? px - shape->cx : shape->cx - px;
    float dy = py > shape->cy ? py - shape->cy : shape->cy - py;

    if (dx + 0.5f > shape->hx + shape->radius || dy + 0.5f > shape->hy + shape->radius) {
        return false;
    }

    if (shape->radius <= 0.0f || dx + 0.5f <= shape->hx || dy + 0.5f <= shape->hy) {
        return true;
    }

    float far_x = dx + 0.5f - shape->hx;
    float far_y = dy + 0.5f - shape->hy;
    return far_x * far_x + far_y * far_y <= shape->radius * shape->radius;
}

static float span_half_width(RoundShape shape, float y) {
    float dy = y - shape.cy;
    float edge = (dy < 0 ? -dy : dy) - shape.hy;
    float radius = shape.radius;
    return shape.hx +
           shape.aspect * (edge > 0.0f ? raster_fast_sqrt(radius * radius - edge * edge, radius) : radius);
}

static float shape_coverage(RoundShape shape, float x, float y) {
    if (shape.aspect == 1.0f) {
        return round_rect_coverage(x, y, shape.cx, shape.cy, shape.hx, shape.hy, shape.radius);
    }

    float top = shape.cy - shape.radius;
    float bottom = shape.cy + shape.radius;
    top = top > y - 0.5f ? top : y - 0.5f;
    bottom = bottom < y + 0.5f ? bottom : y + 0.5f;

    if (top >= bottom) {
        return 0.0f;
    }

    float step = (bottom - top) / 16.0f;
    float area = 0.0f;

    for (unsigned row = 0; row < 16; ++row) {
        float half = span_half_width(shape, top + ((float)row + 0.5f) * step);
        area += interval_overlap(x - 0.5f, x + 0.5f, shape.cx - half, shape.cx + half);
    }

    return area * step;
}

float raster_masked_coverage(const RasterSurface *surface, const RoundShape *shape, float px, float py) {
    float coverage = shape ? shape_coverage(*shape, px, py) : 1.0f;

    if (!surface->round_clip_depth || coverage <= 0.0f) {
        return coverage;
    }

    RoundShape partials[RASTER_CLIP_LIMIT + 1];
    unsigned count = 0;

    if (shape && coverage < 1.0f) {
        partials[count++] = *shape;
    }

    for (unsigned i = 0; i < surface->round_clip_depth && i < RASTER_CLIP_LIMIT; ++i) {
        const RasterRoundClip *clip = &surface->round_clips[i];

        if (clip->rect.w <= 0.0f || clip->rect.h <= 0.0f) {
            return 0.0f;
        }

        RoundShape mask = raster_round_shape(clip->rect, clip->radius, surface->scale);
        float c_cov = shape_coverage(mask, px, py);

        if (c_cov <= 0.0f) {
            return 0.0f;
        }

        if (c_cov < 1.0f) {
            coverage = c_cov;
            partials[count++] = mask;
        }
    }

    if (count < 2) {
        return coverage;
    }

    float top = py - 0.5f;
    float bottom = py + 0.5f;

    for (unsigned i = 0; i < count; ++i) {
        RoundShape m = partials[i];
        float first = m.cy - m.hy - m.radius;
        float last = m.cy + m.hy + m.radius;
        top = top > first ? top : first;
        bottom = bottom < last ? bottom : last;
    }

    if (top >= bottom) {
        return 0.0f;
    }

    float step = (bottom - top) / 16.0f;
    float area = 0.0f;

    for (unsigned row = 0; row < 16; ++row) {
        float y = top + ((float)row + 0.5f) * step;
        float left = px - 0.5f;
        float right = px + 0.5f;

        for (unsigned i = 0; i < count; ++i) {
            RoundShape m = partials[i];
            float half = span_half_width(m, y);
            left = left > m.cx - half ? left : m.cx - half;
            right = right < m.cx + half ? right : m.cx + half;
        }

        if (left < right) {
            area += right - left;
        }
    }

    return area * step;
}

float raster_clip_coverage(const RasterSurface *surface, float px, float py) {
    return raster_masked_coverage(surface, NULL, px, py);
}

void raster_clamp_bounds(const RasterSurface *surface, int *left, int *top, int *right, int *bottom) {
    if (*left < surface->clip.left) {
        *left = surface->clip.left;
    }

    if (*top < surface->clip.top) {
        *top = surface->clip.top;
    }

    if (*right > surface->clip.right) {
        *right = surface->clip.right;
    }

    if (*bottom > surface->clip.bottom) {
        *bottom = surface->clip.bottom;
    }

    if (*left < 0) {
        *left = 0;
    }

    if (*top < 0) {
        *top = 0;
    }

    if (*right > surface->width) {
        *right = surface->width;
    }

    if (*bottom > surface->height) {
        *bottom = surface->height;
    }
}
