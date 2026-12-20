#ifndef NATIVE_CREDITS_DIALOG_H
#define NATIVE_CREDITS_DIALOG_H

#include "scene.h"

void credits_dialog_open(Scene *scene, const CatalogItem *track);
void credits_dialog_close(Scene *scene);
void credits_dialog_layout(Scene *scene, const View *view, float width, float height);
void credits_dialog_draw(Scene *scene, const View *view, Canvas *canvas);
void credits_dialog_activate(Scene *scene, const View *view, HitId id);
HitId credits_dialog_hit(const Scene *scene, float x, float y);
void credits_dialog_wheel(Scene *scene, float notches, unsigned lines, bool page);
Rect credits_dialog_scroll_track(const Scene *scene);
const CreditArtist *credits_dialog_artist_at(const TrackCredits *credits, unsigned flat_index);

#endif
