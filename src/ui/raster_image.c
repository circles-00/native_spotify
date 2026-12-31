#include "canvas_raster_internal.h"

static float sample_row_box(const uint32_t *row, unsigned width, float u0, float u1, float *out_r,
                            float *out_g, float *out_b) {
    float sum_r = 0.0f;
    float sum_g = 0.0f;
    float sum_b = 0.0f;
    float sum_w = 0.0f;

    if (u0 < 0.0f) {
        float end = u1 < 0.0f ? u1 : 0.0f;
        float w = end - u0;
        uint32_t p = row[0];
        sum_r += (float)((p >> 16) & 255) * w;
        sum_g += (float)((p >> 8) & 255) * w;
        sum_b += (float)(p & 255) * w;
        sum_w += w;
        u0 = end;
    }

    if (u1 > (float)width) {
        float start = u0 > (float)width ? u0 : (float)width;
        float w = u1 - start;
        uint32_t p = row[width - 1];
        sum_r += (float)((p >> 16) & 255) * w;
        sum_g += (float)((p >> 8) & 255) * w;
        sum_b += (float)(p & 255) * w;
        sum_w += w;
        u1 = start;
    }

    if (u1 > u0) {
        int sx0 = raster_floor_int(u0);
        int sx1 = raster_floor_int(u1 - 1e-5f);

        if (sx0 < 0) {
            sx0 = 0;
        }

        if (sx1 >= (int)width) {
            sx1 = (int)width - 1;
        }

        if (sx1 < sx0) {
            sx1 = sx0;
        }

        if (sx0 == sx1) {
            float w = u1 - u0;
            uint32_t p = row[sx0];
            sum_r += (float)((p >> 16) & 255) * w;
            sum_g += (float)((p >> 8) & 255) * w;
            sum_b += (float)(p & 255) * w;
            sum_w += w;
        } else {
            float w_left = (float)(sx0 + 1) - u0;
            uint32_t p_left = row[sx0];
            sum_r += (float)((p_left >> 16) & 255) * w_left;
            sum_g += (float)((p_left >> 8) & 255) * w_left;
            sum_b += (float)(p_left & 255) * w_left;

            uint32_t mid_r = 0;
            uint32_t mid_g = 0;
            uint32_t mid_b = 0;

            for (int sx = sx0 + 1; sx < sx1; ++sx) {
                uint32_t p = row[sx];
                mid_r += (p >> 16) & 255;
                mid_g += (p >> 8) & 255;
                mid_b += p & 255;
            }

            sum_r += (float)mid_r;
            sum_g += (float)mid_g;
            sum_b += (float)mid_b;

            float w_right = u1 - (float)sx1;
            uint32_t p_right = row[sx1];
            sum_r += (float)((p_right >> 16) & 255) * w_right;
            sum_g += (float)((p_right >> 8) & 255) * w_right;
            sum_b += (float)(p_right & 255) * w_right;

            sum_w += u1 - u0;
        }
    }

    *out_r = sum_r;
    *out_g = sum_g;
    *out_b = sum_b;
    return sum_w;
}

typedef struct {
    int first, second;
    float fraction;
} LinearSample;

static LinearSample linear_sample(float position, unsigned extent) {
    int first = raster_floor_int(position);
    float fraction = position - (float)first;

    if (first < 0) {
        first = 0;
        fraction = 0.0f;
    }

    if ((unsigned)first >= extent) {
        first = (int)extent - 1;
        fraction = 0.0f;
    }

    int second = (unsigned)(first + 1) < extent ? first + 1 : first;

    return (LinearSample){first, second, fraction};
}

static float sample_row_linear(const uint32_t *row, unsigned width, float u_center, float *out_r,
                               float *out_g, float *out_b) {
    float u = u_center - 0.5f;
    const LinearSample x_sample = linear_sample(u, width);
    const int sx0 = x_sample.first;
    const int sx1 = x_sample.second;
    const float fx = x_sample.fraction;

    uint32_t p0 = row[sx0];
    uint32_t p1 = row[sx1];
    float w0 = 1.0f - fx;

    *out_r = (float)((p0 >> 16) & 255) * w0 + (float)((p1 >> 16) & 255) * fx;
    *out_g = (float)((p0 >> 8) & 255) * w0 + (float)((p1 >> 8) & 255) * fx;
    *out_b = (float)(p0 & 255) * w0 + (float)(p1 & 255) * fx;
    return 1.0f;
}

static uint32_t clamp_byte(double value) {
    if (value <= 0.0) {
        return 0;
    }

    if (value >= 255.0) {
        return 255;
    }

    return (uint32_t)(value + 0.5);
}

static void raster_image_bilinear(const RasterSurface *surface, const Image *image, const RoundShape *frame,
                                  float rx, float ry, float rw, float rh, int left, int top, int right,
                                  int bottom) {
    float inv_x = (float)image->width / rw;
    float inv_y = (float)image->height / rh;
    bool simple = surface->round_clip_depth == 0;

    for (int y = top; y < bottom; ++y) {
        float py = (float)y + 0.5f;
        float v = (py - ry) * inv_y - 0.5f;
        const LinearSample y_sample = linear_sample(v, image->height);
        const int sy0 = y_sample.first;
        const int sy1 = y_sample.second;
        const float fy = y_sample.fraction;

        const uint32_t *row0 = image->pixels + (unsigned)sy0 * image->width;
        const uint32_t *row1 = image->pixels + (unsigned)sy1 * image->width;

        for (int x = left; x < right; ++x) {
            float px = (float)x + 0.5f;
            bool full = simple && raster_shape_full(frame, px, py);
            float cov = full ? 1.0f : raster_masked_coverage(surface, frame, px, py);

            if (cov <= 0.0f) {
                continue;
            }

            float u = (px - rx) * inv_x - 0.5f;
            const LinearSample x_sample = linear_sample(u, image->width);
            const int sx0 = x_sample.first;
            const int sx1 = x_sample.second;
            const float fx = x_sample.fraction;

            uint32_t p00 = row0[sx0];
            uint32_t p10 = row0[sx1];
            uint32_t p01 = row1[sx0];
            uint32_t p11 = row1[sx1];

            float w00 = (1.0f - fx) * (1.0f - fy);
            float w10 = fx * (1.0f - fy);
            float w01 = (1.0f - fx) * fy;
            float w11 = fx * fy;

            uint32_t r = (uint32_t)(((p00 >> 16) & 255) * w00 + ((p10 >> 16) & 255) * w10 +
                                    ((p01 >> 16) & 255) * w01 + ((p11 >> 16) & 255) * w11 + 0.5f);
            uint32_t g = (uint32_t)(((p00 >> 8) & 255) * w00 + ((p10 >> 8) & 255) * w10 +
                                    ((p01 >> 8) & 255) * w01 + ((p11 >> 8) & 255) * w11 + 0.5f);
            uint32_t b = (uint32_t)((p00 & 255) * w00 + (p10 & 255) * w10 + (p01 & 255) * w01 +
                                    (p11 & 255) * w11 + 0.5f);
            raster_blend_pixel(&surface->pixels[y * surface->width + x], r, g, b, cov);
        }
    }
}

static float sample_row_any(const uint32_t *row, unsigned width, bool area_x, float u0, float u1,
                            float u_center, float *out_r, float *out_g, float *out_b) {
    if (area_x) {
        return sample_row_box(row, width, u0, u1, out_r, out_g, out_b);
    }

    return sample_row_linear(row, width, u_center, out_r, out_g, out_b);
}

typedef struct {
    bool area_x;
    bool area_y;
    float v0;
    float v1;
    float w_top;
    float w_bot;
    int sy0;
    int sy1;
    float fy;
} AreaRowSpan;

static AreaRowSpan compute_area_row(const Image *image, int y, float ry, float inv_y, bool area_x,
                                    bool area_y) {
    AreaRowSpan span = {.area_x = area_x, .area_y = area_y};

    if (!area_y) {
        float py = (float)y + 0.5f;
        float v = (py - ry) * inv_y - 0.5f;
        const LinearSample rows = linear_sample(v, image->height);
        span.sy0 = rows.first;
        span.sy1 = rows.second;
        span.fy = rows.fraction;

        return span;
    }

    float v0 = ((float)y - ry) * inv_y;
    float v1 = ((float)(y + 1) - ry) * inv_y;

    if (v0 < 0.0f) {
        float end = v1 < 0.0f ? v1 : 0.0f;
        span.w_top = end - v0;
        v0 = end;
    }

    if (v1 > (float)image->height) {
        float start = v0 > (float)image->height ? v0 : (float)image->height;
        span.w_bot = v1 - start;
        v1 = start;
    }

    span.v0 = v0;
    span.v1 = v1;

    if (v1 > v0) {
        span.sy0 = raster_floor_int(v0);
        span.sy1 = raster_floor_int(v1 - 1e-5f);

        if (span.sy0 < 0) {
            span.sy0 = 0;
        }

        if (span.sy1 >= (int)image->height) {
            span.sy1 = (int)image->height - 1;
        }

        if (span.sy1 < span.sy0) {
            span.sy1 = span.sy0;
        }
    }

    return span;
}

static void sample_area_pixel(const Image *image, const AreaRowSpan *span, float u0, float u1, float u_center,
                              uint32_t *out_r, uint32_t *out_g, uint32_t *out_b) {
    double sum_r = 0.0;
    double sum_g = 0.0;
    double sum_b = 0.0;
    double sum_w = 0.0;

    if (!span->area_y) {
        const uint32_t *row0 = image->pixels + (unsigned)span->sy0 * image->width;
        const uint32_t *row1 = image->pixels + (unsigned)span->sy1 * image->width;
        float r0 = 0.0f;
        float g0 = 0.0f;
        float b0 = 0.0f;
        float r1 = 0.0f;
        float g1 = 0.0f;
        float b1 = 0.0f;
        float w0 = sample_row_box(row0, image->width, u0, u1, &r0, &g0, &b0);
        float w1 = sample_row_box(row1, image->width, u0, u1, &r1, &g1, &b1);
        float wy0 = 1.0f - span->fy;

        sum_r = (double)r0 * wy0 + (double)r1 * span->fy;
        sum_g = (double)g0 * wy0 + (double)g1 * span->fy;
        sum_b = (double)b0 * wy0 + (double)b1 * span->fy;
        sum_w = (double)w0 * wy0 + (double)w1 * span->fy;
    } else {
        if (span->w_top > 0.0f) {
            float rr = 0.0f;
            float rg = 0.0f;
            float rb = 0.0f;
            float rw_sum =
                sample_row_any(image->pixels, image->width, span->area_x, u0, u1, u_center, &rr, &rg, &rb);
            sum_r += (double)rr * span->w_top;
            sum_g += (double)rg * span->w_top;
            sum_b += (double)rb * span->w_top;
            sum_w += (double)rw_sum * span->w_top;
        }

        if (span->v1 > span->v0) {
            for (int sy = span->sy0; sy <= span->sy1; ++sy) {
                float top_e = span->v0 > (float)sy ? span->v0 : (float)sy;
                float bot_e = span->v1 < (float)(sy + 1) ? span->v1 : (float)(sy + 1);
                float wy = span->sy0 == span->sy1 ? (span->v1 - span->v0) : (bot_e - top_e);
                const uint32_t *row = image->pixels + (unsigned)sy * image->width;
                float rr = 0.0f;
                float rg = 0.0f;
                float rb = 0.0f;
                float rw_sum =
                    sample_row_any(row, image->width, span->area_x, u0, u1, u_center, &rr, &rg, &rb);
                sum_r += (double)rr * wy;
                sum_g += (double)rg * wy;
                sum_b += (double)rb * wy;
                sum_w += (double)rw_sum * wy;
            }
        }

        if (span->w_bot > 0.0f) {
            const uint32_t *row = image->pixels + (image->height - 1) * image->width;
            float rr = 0.0f;
            float rg = 0.0f;
            float rb = 0.0f;
            float rw_sum = sample_row_any(row, image->width, span->area_x, u0, u1, u_center, &rr, &rg, &rb);
            sum_r += (double)rr * span->w_bot;
            sum_g += (double)rg * span->w_bot;
            sum_b += (double)rb * span->w_bot;
            sum_w += (double)rw_sum * span->w_bot;
        }
    }

    if (sum_w <= 0.0) {
        *out_r = 0;
        *out_g = 0;
        *out_b = 0;
        return;
    }

    *out_r = clamp_byte(sum_r / sum_w);
    *out_g = clamp_byte(sum_g / sum_w);
    *out_b = clamp_byte(sum_b / sum_w);
}

void canvas_raster_image(const RasterSurface *surface, const Image *image, Rect rect, float radius) {
    if (!surface || !surface->pixels || surface->scale <= 0.0f || !image || !image->pixels || !image->width ||
        !image->height || rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    RoundShape frame = raster_round_shape(rect, radius, surface->scale);
    Rect cover = canvas_cover_rect(rect, image->width, image->height);
    float rx = cover.x * surface->scale;
    float ry = cover.y * surface->scale;
    float rw = cover.w * surface->scale;
    float rh = cover.h * surface->scale;

    if (rw <= 0.0f || rh <= 0.0f) {
        return;
    }

    int left = raster_floor_int(rect.x * surface->scale);
    int right = raster_ceil_int((rect.x + rect.w) * surface->scale);
    int top = raster_floor_int(rect.y * surface->scale);
    int bottom = raster_ceil_int((rect.y + rect.h) * surface->scale);
    raster_clamp_bounds(surface, &left, &top, &right, &bottom);

    if (left >= right || top >= bottom) {
        return;
    }

    bool area_x = rw * 2.0f < (float)image->width;
    bool area_y = rh * 2.0f < (float)image->height;

    if (!area_x && !area_y) {
        raster_image_bilinear(surface, image, &frame, rx, ry, rw, rh, left, top, right, bottom);
        return;
    }

    float inv_x = (float)image->width / rw;
    float inv_y = (float)image->height / rh;
    bool simple = surface->round_clip_depth == 0;

    for (int y = top; y < bottom; ++y) {
        float py = (float)y + 0.5f;
        AreaRowSpan span = compute_area_row(image, y, ry, inv_y, area_x, area_y);

        for (int x = left; x < right; ++x) {
            float px = (float)x + 0.5f;
            bool full = simple && raster_shape_full(&frame, px, py);
            float cov = full ? 1.0f : raster_masked_coverage(surface, &frame, px, py);

            if (cov <= 0.0f) {
                continue;
            }

            float u0 = ((float)x - rx) * inv_x;
            float u1 = ((float)(x + 1) - rx) * inv_x;
            float u_center = (px - rx) * inv_x;
            uint32_t out_r = 0;
            uint32_t out_g = 0;
            uint32_t out_b = 0;
            sample_area_pixel(image, &span, u0, u1, u_center, &out_r, &out_g, &out_b);
            raster_blend_pixel(&surface->pixels[y * surface->width + x], out_r, out_g, out_b, cov);
        }
    }
}
