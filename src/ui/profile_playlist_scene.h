#ifndef NATIVE_PROFILE_PLAYLIST_SCENE_H
#define NATIVE_PROFILE_PLAYLIST_SCENE_H

#include "scene.h"

#define PROFILE_PLAYLIST_TEXT_HEIGHT 80.0f

void profile_playlist_card_draw(const Scene *scene, Canvas *canvas, HitId id, const CatalogItem *item,
                                Rect card);
void profile_public_playlists_layout(Scene *scene, const View *view);
void profile_public_playlists_draw(Scene *scene, const View *view, Canvas *canvas);
void profile_public_playlists_pin(const Scene *scene, const View *view);

#endif
