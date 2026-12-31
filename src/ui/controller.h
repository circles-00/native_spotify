#ifndef NATIVE_UI_CONTROLLER_H
#define NATIVE_UI_CONTROLLER_H

#include "scene.h"

// NOTE: Linux desktops expose no portable wheel-lines setting, so use fewer than the usual 3.
#define UI_WHEEL_LINES 2

typedef enum {
    UI_CURSOR_ARROW,
    UI_CURSOR_HAND,
    UI_CURSOR_IBEAM,
    UI_CURSOR_RESIZE,
    UI_CURSOR_NONE,
    UI_CURSOR_NOT_ALLOWED
} UiCursor;

typedef enum {
    UI_SHORTCUT_NONE,
    UI_SHORTCUT_HANDLED,
    UI_SHORTCUT_PASTE_SEARCH,
    UI_SHORTCUT_COPY_SEARCH,
    UI_SHORTCUT_CUT_SEARCH
} UiShortcutResult;

typedef struct {
    Scene scene;
    View *snapshot;
    uint64_t artwork_scope;
    bool pointer_inside;
    float pointer_x;
    float pointer_y;
    int zoom_percent;
    unsigned refresh_hz;
    uint64_t frame_interval_ns;
} UiController;

void ui_controller_init(UiController *controller, uint64_t now);
uint64_t ui_controller_artwork_scope(const Scene *scene, const View *view);
void ui_controller_destroy(UiController *controller);
bool ui_controller_is_editing(const UiController *controller);
UiCursor ui_controller_cursor(const UiController *controller);
void ui_controller_layout(UiController *controller, float width, float height);
void ui_controller_draw(UiController *controller, float width, float height, Canvas *canvas);
bool ui_controller_tick(UiController *controller, uint64_t now);
void ui_controller_scroll(UiController *controller, float x, float y, int direction, uint64_t now);
void ui_controller_wheel(UiController *controller, float x, float y, float notches, unsigned lines, bool page,
                         uint64_t now);
bool ui_controller_motion(UiController *controller, float x, float y, uint64_t now, bool *cursor_changed);
void ui_controller_leave(UiController *controller, uint64_t now);
bool ui_controller_press(UiController *controller, float x, float y, uint64_t now);
void ui_controller_release(UiController *controller, float x, float y, uint64_t now);
void ui_controller_context_press(UiController *controller, float x, float y);
bool ui_controller_zoom(UiController *controller, int direction);
void ui_controller_set_refresh_rate(UiController *controller, unsigned refresh_hz);
uint64_t ui_controller_frame_interval_ns(const UiController *controller);
int ui_controller_zoom_percent(const UiController *controller);
UiShortcutResult ui_controller_shortcut(UiController *controller, char key, bool ctrl);
bool ui_controller_copy(UiController *controller, char *out, size_t capacity, bool cut);
bool ui_controller_take_clipboard(UiController *controller, char *out, size_t capacity);
bool ui_controller_key(UiController *controller, SceneKey key, bool shift, uint64_t now);
bool ui_controller_key_mods(UiController *controller, SceneKey key, bool shift, bool ctrl, uint64_t now);
bool ui_controller_text(UiController *controller, const char *utf8, size_t size);

#endif
