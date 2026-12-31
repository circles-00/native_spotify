#include "canvas_raster_internal.h"

void canvas_raster_round_rect(const RasterSurface *surface, Rect rect, float radius, Color top,
                              Color bottom) {
    if (!surface || !surface->pixels || surface->scale <= 0.0f || rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    float rx = rect.x * surface->scale;
    float ry = rect.y * surface->scale;
    float rw = rect.w * surface->scale;
    float rh = rect.h * surface->scale;
    RoundShape shape = raster_round_shape(rect, radius, surface->scale);

    int left = raster_floor_int(rx - 0.5f);
    int right = raster_ceil_int(rx + rw + 0.5f);
    int top_y = raster_floor_int(ry - 0.5f);
    int bottom_y = raster_ceil_int(ry + rh + 0.5f);
    raster_clamp_bounds(surface, &left, &top_y, &right, &bottom_y);

    if (left >= right || top_y >= bottom_y) {
        return;
    }

    float opacity = top == bottom && top >> 24 ? (float)(top >> 24) / 255.0f : 1.0f;
    bool simple = surface->round_clip_depth == 0;
    bool solid_opaque = simple && top == bottom && opacity >= 1.0f;
    int outer_left = raster_ceil_int(shape.cx - shape.hx - shape.radius);
    int outer_right = raster_floor_int(shape.cx + shape.hx + shape.radius);
    int inner_left = raster_ceil_int(shape.cx - shape.hx);
    int inner_right = raster_floor_int(shape.cx + shape.hx);

    for (int y = top_y; y < bottom_y; ++y) {
        float py = (float)y + 0.5f;
        float dy = py > shape.cy ? py - shape.cy : shape.cy - py;
        float t = rh > 1.0f ? (py - ry) / rh : 0.0f;
        Color row_color = top == bottom ? top : color_mix(top, bottom, t);
        uint32_t red = (row_color >> 16) & 255;
        uint32_t green = (row_color >> 8) & 255;
        uint32_t blue = row_color & 255;

        if (solid_opaque) {
            int span_left = 0;
            int span_right = 0;

            if (dy + 0.5f <= shape.hy) {
                span_left = outer_left > left ? outer_left : left;
                span_right = outer_right < right ? outer_right : right;
            } else if (dy + 0.5f <= shape.hy + shape.radius) {
                span_left = inner_left > left ? inner_left : left;
                span_right = inner_right < right ? inner_right : right;
            }

            uint32_t packed = (red << 16) | (green << 8) | blue;
            uint32_t *row = surface->pixels + y * surface->width;

            for (int x = span_left; x < span_right; ++x) {
                row[x] = packed;
            }
        }

        for (int x = left; x < right; ++x) {
            if (solid_opaque) {
                bool covered = false;

                if (dy + 0.5f <= shape.hy) {
                    covered = x >= outer_left && x < outer_right;
                } else if (dy + 0.5f <= shape.hy + shape.radius) {
                    covered = x >= inner_left && x < inner_right;
                }

                if (covered) {
                    continue;
                }
            }

            float px = (float)x + 0.5f;
            bool full = simple && raster_shape_full(&shape, px, py);
            float coverage = full ? 1.0f : raster_masked_coverage(surface, &shape, px, py);

            if (coverage <= 0.0f) {
                continue;
            }

            if (full && opacity >= 1.0f) {
                surface->pixels[y * surface->width + x] = (red << 16) | (green << 8) | blue;
                continue;
            }

            raster_blend_pixel(&surface->pixels[y * surface->width + x], red, green, blue,
                               coverage * opacity);
        }
    }
}

static float segment_dist_sq(float px, float py, float ax, float ay, float bx, float by) {
    float vx = bx - ax;
    float vy = by - ay;
    float len_sq = vx * vx + vy * vy;
    float t = len_sq > 1e-4f ? ((px - ax) * vx + (py - ay) * vy) / len_sq : 0.0f;

    if (t < 0.0f) {
        t = 0.0f;
    }

    if (t > 1.0f) {
        t = 1.0f;
    }

    float dx = px - (ax + t * vx);
    float dy = py - (ay + t * vy);
    return dx * dx + dy * dy;
}

void canvas_raster_path(const RasterSurface *surface, const Point *source, unsigned count, bool closed,
                        bool fill, float width, Color value) {
    if (!surface || !surface->pixels || surface->scale <= 0.0f || !source || !count || count > 24) {
        return;
    }

    Point pts[25];
    float min_x = 1e9f;
    float min_y = 1e9f;
    float max_x = -1e9f;
    float max_y = -1e9f;

    for (unsigned i = 0; i < count; ++i) {
        pts[i] = (Point){source[i].x * surface->scale, source[i].y * surface->scale};

        if (pts[i].x < min_x) {
            min_x = pts[i].x;
        }

        if (pts[i].y < min_y) {
            min_y = pts[i].y;
        }

        if (pts[i].x > max_x) {
            max_x = pts[i].x;
        }

        if (pts[i].y > max_y) {
            max_y = pts[i].y;
        }
    }

    if (closed) {
        pts[count] = pts[0];
    }

    float scaled_width = width * surface->scale;
    float half = fill ? 0.0f : (scaled_width > 1.2f ? scaled_width * 0.5f : 0.6f);
    float edge_limit = half + 0.6f;
    float edge_limit_sq = edge_limit * edge_limit;

    int left = raster_floor_int(min_x - half - 1.5f);
    int right = raster_ceil_int(max_x + half + 1.5f);
    int top = raster_floor_int(min_y - half - 1.5f);
    int bottom = raster_ceil_int(max_y + half + 1.5f);
    raster_clamp_bounds(surface, &left, &top, &right, &bottom);

    if (left >= right || top >= bottom) {
        return;
    }

    uint32_t red = (value >> 16) & 255;
    uint32_t green = (value >> 8) & 255;
    uint32_t blue = value & 255;
    unsigned segments = closed || fill ? count : count - 1;

    for (int y = top; y < bottom; ++y) {
        float py = (float)y + 0.5f;

        for (int x = left; x < right; ++x) {
            float px = (float)x + 0.5f;
            float min_sq = 1e9f;
            bool inside = false;

            for (unsigned i = 0; i < segments; ++i) {
                Point a = pts[i];
                Point b = pts[(i + 1) % count];
                float d_sq = segment_dist_sq(px, py, a.x, a.y, b.x, b.y);

                if (d_sq < min_sq) {
                    min_sq = d_sq;
                }

                if (fill && ((a.y > py) != (b.y > py)) &&
                    (px < (b.x - a.x) * (py - a.y) / (b.y - a.y) + a.x)) {
                    inside = !inside;
                }
            }

            float coverage;

            if (min_sq > edge_limit_sq) {
                if (!fill || !inside) {
                    continue;
                }

                coverage = 1.0f;
            } else {
                float dist = raster_fast_sqrt(min_sq, half + 1.0f);
                coverage = fill ? 0.5f + (inside ? dist : -dist) : half + 0.5f - dist;
            }

            if (coverage <= 0.0f) {
                continue;
            }

            if (surface->round_clip_depth) {
                float c_cov = raster_clip_coverage(surface, px, py);

                if (c_cov < coverage) {
                    coverage = c_cov;
                }
            }

            raster_blend_pixel(&surface->pixels[y * surface->width + x], red, green, blue, coverage);
        }
    }
}

void canvas_raster_ellipse(const RasterSurface *surface, Rect rect, bool fill, float width, Color value) {
    if (!surface || !surface->pixels || surface->scale <= 0.0f || rect.w <= 0.0f || rect.h <= 0.0f ||
        (!fill && width <= 0.0f)) {
        return;
    }

    float cx = (rect.x + rect.w * 0.5f) * surface->scale;
    float cy = (rect.y + rect.h * 0.5f) * surface->scale;
    float half = fill ? 0.0f : width * surface->scale * 0.5f;
    float rx = rect.w * surface->scale * 0.5f;
    float ry = rect.h * surface->scale * 0.5f;
    RoundShape outer = {cx, cy, 0, 0, ry + half, (rx + half) / (ry + half)};
    bool has_inner = !fill && rx > half && ry > half;
    RoundShape inner = {0};

    if (has_inner) {
        inner = (RoundShape){cx, cy, 0, 0, ry - half, (rx - half) / (ry - half)};
    }

    int left = raster_floor_int(cx - rx - half);
    int right = raster_ceil_int(cx + rx + half);
    int top = raster_floor_int(cy - ry - half);
    int bottom = raster_ceil_int(cy + ry + half);
    raster_clamp_bounds(surface, &left, &top, &right, &bottom);

    if (left >= right || top >= bottom) {
        return;
    }

    uint32_t red = (value >> 16) & 255;
    uint32_t green = (value >> 8) & 255;
    uint32_t blue = value & 255;

    for (int y = top; y < bottom; ++y) {
        float py = (float)y + 0.5f;

        for (int x = left; x < right; ++x) {
            float px = (float)x + 0.5f;
            float coverage = raster_masked_coverage(surface, &outer, px, py);

            if (coverage > 0.0f && has_inner) {
                coverage -= raster_masked_coverage(surface, &inner, px, py);
            }

            if (coverage <= 0.0f) {
                continue;
            }

            raster_blend_pixel(&surface->pixels[y * surface->width + x], red, green, blue, coverage);
        }
    }
}
