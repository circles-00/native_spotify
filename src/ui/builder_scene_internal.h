#ifndef NATIVE_BUILDER_SCENE_INTERNAL_H
#define NATIVE_BUILDER_SCENE_INTERNAL_H

#include "scene.h"

#define BUILDER_RESULT_SLOTS 8

typedef struct {
    bool two_col;
    float left_x, left_w;
    float right_x, right_w;
    float y_seeds, h_seeds;
    float y_browser, h_browser;
    float y_tune, h_tune;
    float y_preview, h_preview;
    float total_height;
    unsigned browser_rows;
} LabMetrics;

bool builder_rect_visible(const Scene *scene, Rect r);
unsigned builder_collect_browser_items(const Scene *scene, const View *view, RecSeedItem *out,
                                       unsigned limit);
float builder_selected_songs_height(unsigned count);
LabMetrics builder_compute_metrics(const Scene *scene, const View *view, unsigned browser_count);

#endif
