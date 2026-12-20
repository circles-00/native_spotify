#ifndef NATIVE_PANEL_JAM_H
#define NATIVE_PANEL_JAM_H

#include "scene.h"

// The Jam section at the top of the queue panel, and its "In this Jam" view.
// Layout returns how far the queue moves down, or -1 while the people view
// replaces the queue.
float panel_jam_layout(Scene *scene, const View *view, Rect rect);
void panel_jam_draw(Scene *scene, const View *view, Canvas *canvas, Rect rect);
bool panel_jam_activate(Scene *scene, const View *view, HitId id);

#endif
