#ifndef NATIVE_PROFILE_SCENE_H
#define NATIVE_PROFILE_SCENE_H

#include "scene.h"

bool profile_page(BrowseKind kind);
const char *profile_scene_target(const View *view);
void profile_scene_layout(Scene *scene, const View *view);
void profile_scene_draw(Scene *scene, const View *view, Canvas *canvas);
void profile_scene_pin(const Scene *scene, const View *view);

#endif
