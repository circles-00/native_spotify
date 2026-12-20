#ifndef NATIVE_LINUX_WINDOW_INTERNAL_H
#define NATIVE_LINUX_WINDOW_INTERNAL_H

#include "controller.h"
#include "linux_canvas.h"
#include "mini_player.h"

#include <X11/Xlib.h>

typedef struct {
    Display *display;
    Window handle;
    cairo_surface_t *surface;
    cairo_surface_t *buffer;
    XIC input;
    Atom clipboard, utf8, targets, paste, key_paste, close;
    Cursor hand, caret, resize, blank;
    UiCursor applied_cursor;
    bool focused, input_active, visible;
    bool lyrics_fullscreen;
    bool space_down;
    int width, height;
    float display_scale;
    char clipboard_text[SEARCH_CAPACITY];
    size_t clipboard_size;
    UiController controller;
    LinuxCanvas backend;
    Window mini_handle;
    cairo_surface_t *mini_surface;
    LinuxCanvas mini_backend;
    MiniPlayer mini;
    int mini_width, mini_height;
    unsigned mini_activation_key;
    bool mini_shape;
    MiniFrameHit mini_drag, mini_cursor;
    int mini_start_x, mini_start_y;
    int mini_origin_x, mini_origin_y;
    int mini_start_width, mini_start_height;
} NativeWindow;

uint64_t linux_milliseconds(void);
float linux_view_scale(const NativeWindow *window);
void linux_input_focus(NativeWindow *window);
void linux_apply_cursor(NativeWindow *window);
bool linux_mapped_key(KeySym symbol, SceneKey *mapped);
void linux_respond_selection(NativeWindow *window, const XSelectionRequestEvent *request);
void linux_key(NativeWindow *window, XKeyEvent *event);
void linux_paste(NativeWindow *window, const XSelectionEvent *event);
void linux_draw_mini(NativeWindow *window);
void linux_open_mini(NativeWindow *window);
void linux_close_mini(NativeWindow *window);
bool linux_mini_event(NativeWindow *window, XEvent *event, bool *dirty);

#endif
