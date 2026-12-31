#ifndef NATIVE_CANVAS_RASTER_INTERNAL_H
#define NATIVE_CANVAS_RASTER_INTERNAL_H

#include "canvas_raster.h"

typedef struct {
    float cx, cy, hx, hy, radius;
    float aspect;
} RoundShape;

int raster_floor_int(float value);
int raster_ceil_int(float value);
float raster_fast_sqrt(float squared, float hint);
void raster_blend_pixel(uint32_t *pixel, uint32_t red, uint32_t green, uint32_t blue, float coverage);
RoundShape raster_round_shape(Rect rect, float radius, float scale);
bool raster_shape_full(const RoundShape *shape, float px, float py);
float raster_masked_coverage(const RasterSurface *surface, const RoundShape *shape, float px, float py);
float raster_clip_coverage(const RasterSurface *surface, float px, float py);
void raster_clamp_bounds(const RasterSurface *surface, int *left, int *top, int *right, int *bottom);

#endif
