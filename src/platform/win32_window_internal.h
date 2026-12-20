#ifndef NATIVE_WIN32_WINDOW_INTERNAL_H
#define NATIVE_WIN32_WINDOW_INTERNAL_H

#include "controller.h"
#include "win32_canvas.h"

typedef enum { CAPTION_NONE, CAPTION_MINIMIZE, CAPTION_MAXIMIZE, CAPTION_CLOSE } CaptionButton;

enum { CAPTION_BUTTON_WIDTH = 40, CAPTION_BUTTON_HEIGHT = 38 };

typedef struct {
    HWND window;
    UINT dpi;
    float scene_scale;
    UiController controller;
    WindowsCanvas backend;
    WindowsBuffer paint_buffer;
    HWND mini_window;
    CaptionButton caption_hover, caption_pressed;
    bool painted;
    bool timer_active;
    bool lyrics_fullscreen;
} WindowState;

WindowState *win32_window_state(void);
LRESULT win32_input(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
#define MINI_CLASS L"NativeSpotifyMiniPlayer"

int win32_scale(float value);
float win32_logical(int value);
CaptionButton win32_caption_hit(float x, float y);
int win32_top_frame(UINT window_dpi);
LRESULT win32_frame_hit(HWND hwnd, LPARAM position);
void win32_layout(void);
bool win32_mapped_key(WPARAM key, SceneKey *mapped);
void win32_paint(HWND hwnd);
void win32_close_mini(void);
void win32_sync_mini_window(void);
void win32_animate(void);
void win32_refresh_cursor(void);
LRESULT CALLBACK win32_mini_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);

#endif
