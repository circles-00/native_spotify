#ifndef NATIVE_SCENE_DRAW_INTERNAL_H
#define NATIVE_SCENE_DRAW_INTERNAL_H

#include "scene.h"

#define BLACK 0x000000u
#define PANEL DARK_BODY
#define WHITE DARK_TEXT
#define MUTED DARK_MUTED

void scene_draw_text(Canvas *canvas, const char *value, Rect rect, float size, bool bold, Color color);
void scene_draw_line(Canvas *canvas, float x, float y, float width, Color color);
void scene_draw_equalizer(Canvas *canvas, float x, float y);
void scene_draw_pill(Scene *scene, Canvas *canvas, HitId id, const char *label, bool selected);
void scene_draw_button(Scene *scene, Canvas *canvas, HitId id, const char *label, Icon icon, bool filled,
                   Color base_bg, float icon_size, bool muted_rest);
void scene_draw_song_heart(Scene *scene, Canvas *canvas, HitId id, bool liked);
void scene_draw_resize_edge(Scene *scene, Canvas *canvas, HitId id, float x);
void scene_draw_sidebar(Scene *scene, const View *view, Canvas *canvas);
void scene_draw_content(Scene *scene, const View *view, Canvas *canvas);
void scene_draw_list_hearts(Scene *scene, const View *view, Canvas *canvas, HitId first, HitId last);
void scene_draw_header(Scene *scene, const View *view, Canvas *canvas);
void scene_draw_player(Scene *scene, const View *view, Canvas *canvas);
void scene_draw_intro(Scene *scene, const View *view, Canvas *canvas);
void scene_draw_login(Scene *scene, const View *view, Canvas *canvas);
void scene_draw_setup(Scene *scene, const View *view, Canvas *canvas);
void scene_draw_search_history(Scene *scene, const View *view, Canvas *canvas);
void scene_draw_dialogs(Scene *scene, const View *view, Canvas *canvas);

#endif
