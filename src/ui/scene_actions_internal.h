#ifndef NATIVE_SCENE_ACTIONS_INTERNAL_H
#define NATIVE_SCENE_ACTIONS_INTERNAL_H

#include "scene_internal.h"

void scene_record_route(Scene *scene, const SceneRoute *route);
void scene_open_section_query(Scene *scene, BrowseKind kind, const char *query);
void scene_open_profile_playlists(Scene *scene, const View *view);
void scene_open_artist_likes(Scene *scene, const CatalogItem *artist);
void scene_open_local_page(Scene *scene, BrowseKind kind);
void scene_search_for(Scene *scene, const char *query, SearchFilter filter);
void scene_open_mix_builder(Scene *scene, const View *view);
void scene_open_song_radio(Scene *scene, const CatalogItem *song);
void scene_open_custom_mix(Scene *scene, unsigned index, const CatalogItem *item);
void scene_activate_controls(Scene *scene, const View *view, HitId id);
void scene_activate_dialogs(Scene *scene, const View *view, HitId id);
void scene_activate_navigation(Scene *scene, const View *view, HitId id);

#endif
