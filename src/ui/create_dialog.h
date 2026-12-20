#ifndef NATIVE_CREATE_DIALOG_H
#define NATIVE_CREATE_DIALOG_H

#include "scene.h"

void create_layout(Scene *scene, const View *view);
void create_draw(Scene *scene, const View *view, Canvas *canvas);
void create_activate(Scene *scene, const View *view, HitId id);
void create_close(Scene *scene);

#endif
