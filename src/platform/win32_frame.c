#include "win32_window_internal.h"
#include "dark_palette.h"

#include <windowsx.h>

WindowState *win32_window_state(void) {
    static WindowState state = {.dpi = 96, .scene_scale = 1.0f};
    return &state;
}

int win32_scale(float value) {
    const WindowState *main_window = win32_window_state();

    return (int)(value * main_window->dpi / 96 + .5f);
}

float win32_logical(int value) {
    const WindowState *main_window = win32_window_state();

    return (float)value / main_window->scene_scale;
}

static Rect caption_rect(CaptionButton button) {
    const WindowState *main_window = win32_window_state();

    Rect header = main_window->controller.scene.header;
    return (Rect){header.w - (CAPTION_CLOSE - button + 1) * CAPTION_BUTTON_WIDTH,
                  (header.h - CAPTION_BUTTON_HEIGHT) * 0.5f, CAPTION_BUTTON_WIDTH, CAPTION_BUTTON_HEIGHT};
}

CaptionButton win32_caption_hit(float x, float y) {
    const WindowState *main_window = win32_window_state();

    if (!main_window->lyrics_fullscreen) {
        for (CaptionButton button = CAPTION_MINIMIZE; button <= CAPTION_CLOSE; ++button) {
            if (scene_contains(caption_rect(button), x, y)) {
                return button;
            }
        }
    }

    return CAPTION_NONE;
}

int win32_top_frame(UINT window_dpi) {
    return GetSystemMetricsForDpi(SM_CYSIZEFRAME, window_dpi) +
           GetSystemMetricsForDpi(SM_CXPADDEDBORDER, window_dpi);
}

LRESULT win32_frame_hit(HWND hwnd, LPARAM position) {
    const WindowState *main_window = win32_window_state();

    if (main_window->lyrics_fullscreen) {
        return HTCLIENT;
    }

    POINT point = {GET_X_LPARAM(position), GET_Y_LPARAM(position)};
    ScreenToClient(hwnd, &point);
    RECT client;
    GetClientRect(hwnd, &client);

    if (!IsZoomed(hwnd) && point.y < win32_top_frame(main_window->dpi) && point.y >= 0) {
        int corner = win32_top_frame(main_window->dpi);

        if (point.x < corner) {
            return HTTOPLEFT;
        }

        if (point.x >= client.right - corner) {
            return HTTOPRIGHT;
        }

        return HTTOP;
    }

    if (!PtInRect(&client, point)) {
        return DefWindowProcW(hwnd, WM_NCHITTEST, 0, position);
    }

    const Scene *scene = &main_window->controller.scene;
    float x = win32_logical(point.x), y = win32_logical(point.y);

    if (!scene_contains(scene->header, x, y) || win32_caption_hit(x, y) || scene->menu.open ||
        scene->setup_popup) {
        return HTCLIENT;
    }

    const HitId controls[] = {HIT_MIX_BUILDER, HIT_LIBRARY_COLLAPSE, HIT_REFRESH, HIT_PLAYLISTS, HIT_ALBUMS,
                              HIT_ARTISTS,     HIT_TRACKS,           HIT_BACK,    HIT_FORWARD,   HIT_TOP_HOME,
                              HIT_SEARCH,      HIT_PLAYING_ON,       HIT_FRIENDS, HIT_PROFILE};

    for (unsigned i = 0; i < ARRAYSIZE(controls); ++i) {
        if (scene_contains(scene->hits[controls[i]].rect, x, y)) {
            return HTCLIENT;
        }
    }

    return HTCAPTION;
}

static void draw_caption(HWND hwnd, Canvas *canvas) {
    const WindowState *main_window = win32_window_state();

    if (main_window->lyrics_fullscreen) {
        return;
    }

    void *context = canvas->context;

    for (CaptionButton button = CAPTION_MINIMIZE; button <= CAPTION_CLOSE; ++button) {
        Rect rect = caption_rect(button);

        if (main_window->caption_hover == button &&
            (!main_window->caption_pressed || main_window->caption_pressed == button)) {
            Color fill = button == CAPTION_CLOSE ? (main_window->caption_pressed ? 0xb61723 : 0xc42b36)
                                                 : (main_window->caption_pressed ? DARK_CONTROL : DARK_HOVER);
            canvas->box(context, rect, 6, fill);
        }

        float x = rect.x + rect.w * 0.5f, y = rect.y + rect.h * 0.5f;
        Color ink = DARK_TEXT;

        if (button == CAPTION_MINIMIZE) {
            canvas->box(context, (Rect){x - 5, y, 10, 1}, 0, ink);
        } else if (button == CAPTION_MAXIMIZE) {
            if (IsZoomed(hwnd)) {
                Point back[] = {
                    {x - 2, y - 4}, {x - 2, y - 6}, {x + 6, y - 6}, {x + 6, y + 2}, {x + 4, y + 2}};
                Point front[] = {{x - 5, y - 3}, {x + 3, y - 3}, {x + 3, y + 5}, {x - 5, y + 5}};
                canvas->path(context, back, ARRAYSIZE(back), false, false, 1, ink);
                canvas->path(context, front, ARRAYSIZE(front), true, false, 1, ink);
            } else {
                Point square[] = {{x - 5, y - 5}, {x + 5, y - 5}, {x + 5, y + 5}, {x - 5, y + 5}};
                canvas->path(context, square, ARRAYSIZE(square), true, false, 1, ink);
            }
        } else {
            Point down[] = {{x - 5, y - 5}, {x + 5, y + 5}};
            Point up[] = {{x - 5, y + 5}, {x + 5, y - 5}};
            canvas->path(context, down, ARRAYSIZE(down), false, false, 1, ink);
            canvas->path(context, up, ARRAYSIZE(up), false, false, 1, ink);
        }
    }
}

static float client_scale(RECT client, UINT dpi) {
    WindowState *main_window = win32_window_state();

    return scene_view_scale((float)client.right, (float)client.bottom, (float)dpi / 96,
                            ui_controller_zoom_percent(&main_window->controller));
}

void win32_layout(void) {
    WindowState *main_window = win32_window_state();

    RECT client;
    GetClientRect(main_window->window, &client);
    main_window->scene_scale = client_scale(client, main_window->dpi);
    ui_controller_layout(&main_window->controller, win32_logical(client.right), win32_logical(client.bottom));
}

bool win32_mapped_key(WPARAM key, SceneKey *mapped) {
    switch (key) {
    case VK_TAB:
        *mapped = KEY_TAB;
        return true;
    case VK_RETURN:
        *mapped = KEY_ENTER;
        return true;
    case VK_BACK:
        *mapped = KEY_BACKSPACE;
        return true;
    case VK_DELETE:
        *mapped = KEY_DELETE;
        return true;
    case VK_LEFT:
        *mapped = KEY_LEFT;
        return true;
    case VK_RIGHT:
        *mapped = KEY_RIGHT;
        return true;
    case VK_UP:
        *mapped = KEY_UP;
        return true;
    case VK_DOWN:
        *mapped = KEY_DOWN;
        return true;
    case VK_HOME:
        *mapped = KEY_HOME;
        return true;
    case VK_END:
        *mapped = KEY_END;
        return true;
    case VK_ESCAPE:
        *mapped = KEY_ESCAPE;
        return true;
    case VK_SPACE:
        *mapped = KEY_SPACE;
        return true;
    default:
        return false;
    }
}

void win32_paint(HWND hwnd) {
    WindowState *main_window = win32_window_state();

    PAINTSTRUCT state;
    HDC screen = BeginPaint(hwnd, &state);
    RECT client;
    GetClientRect(hwnd, &client);

    if (client.right <= 0 || client.bottom <= 0) {
        EndPaint(hwnd, &state);
        return;
    }

    if (!windows_buffer_resize(&main_window->paint_buffer, screen, client.right, client.bottom)) {
        EndPaint(hwnd, &state);
        return;
    }

    Canvas canvas;
    main_window->backend.native_text = true;
    main_window->scene_scale = client_scale(client, main_window->dpi);
    windows_canvas_begin(&main_window->backend, &main_window->paint_buffer, main_window->scene_scale,
                         &canvas);

    if (main_window->controller.scene.animating &&
        !ui_controller_tick(&main_window->controller, GetTickCount64()) && main_window->timer_active) {
        KillTimer(hwnd, 1);
        main_window->timer_active = false;
    }

    win32_refresh_cursor();

    ui_controller_draw(&main_window->controller, win32_logical(client.right), win32_logical(client.bottom),
                       &canvas);

    if (main_window->controller.scene.animating && !main_window->timer_active) {
        SetTimer(hwnd, 1, 16, NULL);
        main_window->timer_active = true;
    }

    draw_caption(hwnd, &canvas);
    main_window->painted =
        BitBlt(screen, 0, 0, client.right, client.bottom, main_window->paint_buffer.dc, 0, 0, SRCCOPY) != 0;
    EndPaint(hwnd, &state);
}
