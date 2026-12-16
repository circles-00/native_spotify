#ifndef NATIVE_BUILDER_SCENE_H
#define NATIVE_BUILDER_SCENE_H

#include "scene.h"

void builder_scene_ensure_draft(Scene *scene, const View *view);
void builder_scene_layout(Scene *scene, const View *view);
void builder_scene_draw(Scene *scene, const View *view, Canvas *canvas);
bool builder_scene_activate(Scene *scene, const View *view, HitId id);
bool builder_scene_drag_slider(Scene *scene, HitId slider, float x);
void builder_scene_search_changed(Scene *scene);
void builder_scene_search_submit(Scene *scene);
void builder_scene_tick(Scene *scene, uint64_t now);

#endif
