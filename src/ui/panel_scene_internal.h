#ifndef NATIVE_PANEL_SCENE_INTERNAL_H
#define NATIVE_PANEL_SCENE_INTERNAL_H

#include "scene.h"

static inline void panel_label(Canvas *canvas, const char *value, Rect rect, float size, bool bold,
                               Color color) {
    canvas->text(canvas->context, value, rect, size, bold ? TEXT_BOLD : 0, color);
}

void panel_devices_layout(Scene *scene, const View *view, Rect rect);
void panel_devices_draw(const Scene *scene, const View *view, Canvas *canvas, Rect rect);
void panel_friends_layout(Scene *scene, const View *view, Rect rect);
void panel_friends_draw(Scene *scene, const View *view, Canvas *canvas, Rect rect);

#endif
