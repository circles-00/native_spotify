#ifndef NATIVE_HOME_SCENE_H
#define NATIVE_HOME_SCENE_H

#include "scene.h"

void category_view_layout(Scene *scene, float center_y);
void category_view_draw(const Scene *scene, Canvas *canvas);
void category_row_draw(Canvas *canvas, Rect rect, const CatalogItem *item, Icon fallback, float hover);
void home_scene_layout(Scene *scene, const View *view);
void home_scene_draw(Scene *scene, const View *view, Canvas *canvas);

#endif
