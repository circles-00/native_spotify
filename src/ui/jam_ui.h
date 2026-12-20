#ifndef NATIVE_JAM_UI_H
#define NATIVE_JAM_UI_H

#include "scene.h"

// Desktop pieces shared by the Jam dialog, the queue panel and the header.
#define JAM_BAR_HEIGHT 28.0f

bool jam_ui_visible(const View *view);
void jam_ui_draw_bar(const Scene *scene, const View *view, Canvas *canvas);
void jam_ui_refresh(Scene *scene, const View *view);
const char *jam_ui_host_name(const Scene *scene);
float jam_ui_face_pile_width(const Scene *scene, unsigned slots, float size);
void jam_ui_face_pile(const Scene *scene, Canvas *canvas, float x, float y, float size, unsigned slots,
                      Color ring);
const JamMember *jam_ui_queued_by(const Scene *scene, unsigned row);
void jam_ui_avatar(Canvas *canvas, const JamMember *member, Rect rect);
void jam_ui_draw_qr(const Scene *scene, Canvas *canvas, Rect card);
// on: 0 is off, 1 is on, values between draw the knob part way across.
void jam_ui_draw_toggle(const Scene *scene, Canvas *canvas, HitId id, float on);
void jam_ui_set_knobs(Scene *scene, bool volume, bool playback);
bool jam_ui_tick(Scene *scene, uint64_t elapsed);

#endif
