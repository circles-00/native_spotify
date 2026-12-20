#ifndef NATIVE_SHARE_DIALOG_H
#define NATIVE_SHARE_DIALOG_H

#include "scene.h"

bool share_dialog_available(const View *view, const CatalogItem *item);
void share_dialog_open(Scene *scene, const View *view, const CatalogItem *item);
void share_dialog_close(Scene *scene);
void share_dialog_layout(Scene *scene, const View *view, float width, float height);
void share_dialog_draw(Scene *scene, Canvas *canvas);
bool share_dialog_activate(Scene *scene, HitId id);
HitId share_dialog_hit(const Scene *scene, float x, float y);
void share_dialog_pin(const Scene *scene);
bool share_item_uri(const CatalogItem *item, char *out, size_t capacity);
bool share_item_link(const CatalogItem *item, char *out, size_t capacity);

#endif
