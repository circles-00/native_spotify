#ifndef NATIVE_PROFILE_PEOPLE_SCENE_H
#define NATIVE_PROFILE_PEOPLE_SCENE_H

#include "scene.h"

#define PROFILE_PEOPLE_TEXT_HEIGHT 70.0f

bool profile_people_page(BrowseKind kind);
void profile_people_scene_layout(Scene *scene, const View *view);
void profile_people_scene_draw(Scene *scene, const View *view, Canvas *canvas);
void profile_people_scene_pin(const Scene *scene, const View *view);
void profile_people_card_draw(Canvas *canvas, Rect card, const ProfilePerson *person, float hover);
Icon profile_person_fallback(ProfilePersonKind kind);

#endif
