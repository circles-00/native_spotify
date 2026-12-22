#ifndef NATIVE_PROFILE_TOP_SCENE_H
#define NATIVE_PROFILE_TOP_SCENE_H

#include "scene.h"

#define PROFILE_TOP_TRACK_ROW_HEIGHT 52.0f
#define PROFILE_TOP_ARTIST_TEXT_HEIGHT 54.0f

bool profile_top_page(BrowseKind kind);
void profile_top_scene_layout(Scene *scene, const View *view);
void profile_top_scene_draw(Scene *scene, const View *view, Canvas *canvas);
void profile_top_scene_pin(const Scene *scene, const View *view);
unsigned profile_grid_columns(float width, float gap, float min_card, unsigned max_columns);
void profile_top_artist_card(Canvas *canvas, Rect card, const CatalogItem *item, float hover);
void profile_top_track_row(const Scene *scene, Canvas *canvas, Rect row, HitId row_id, HitId like_id,
                           const CatalogItem *item, unsigned rank);

#endif
