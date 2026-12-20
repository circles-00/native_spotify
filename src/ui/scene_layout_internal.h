#ifndef NATIVE_SCENE_LAYOUT_INTERNAL_H
#define NATIVE_SCENE_LAYOUT_INTERNAL_H

#include "scene_internal.h"

void scene_set_hit(Scene *scene, HitId id, Rect rect, bool enabled);
void scene_layout_main_list(Scene *scene, const View *view);
void scene_layout_song_hearts(Scene *scene, const View *view);
void scene_layout_search_history(Scene *scene, const View *view);
void scene_layout_lyrics_controls(Scene *scene, const View *view, float width);
void scene_layout_popups(Scene *scene, const View *view, float width, float height);

#endif
