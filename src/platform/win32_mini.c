#define COBJMACROS

#include "win32_window_internal.h"
#include "app.h"
#include "app_name.h"
#include "canvas.h"
#include "controller.h"
#include "dark_palette.h"
#include "mini_player.h"
#include "platform.h"
#include "ui.h"
#include "win32_canvas.h"
#include "win32_media.h"

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static MiniPlayer mini;
static WindowsCanvas mini_backend;
static WindowsBuffer mini_buffer;
static bool mini_tracking;
static SIZE mini_region;
static int mini_region_diameter;

void win32_close_mini(void) {
    WindowState *main_window = win32_window_state();

    DestroyWindow(main_window->mini_window);
    main_window->controller.scene.mini_player_open = false;
    InvalidateRect(main_window->window, NULL, FALSE);
}

static void round_mini(HWND hwnd, float factor) {
    RECT rect;
    GetWindowRect(hwnd, &rect);
    int diameter = (int)(2 * MINI_CORNER_RADIUS * factor + .5f);
    SIZE size = {rect.right - rect.left, rect.bottom - rect.top};

    if (size.cx == mini_region.cx && size.cy == mini_region.cy && diameter == mini_region_diameter) {
        return;
    }

    mini_region = size;
    mini_region_diameter = diameter;
    HRGN shape = CreateRoundRectRgn(0, 0, size.cx + 1, size.cy + 1, diameter, diameter);

    if (shape && !SetWindowRgn(hwnd, shape, TRUE)) {
        DeleteObject(shape);
    }
}

LRESULT CALLBACK win32_mini_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    WindowState *main_window = win32_window_state();

    const UINT mini_dpi = GetDpiForWindow(hwnd);
    const float factor = (mini_dpi ? mini_dpi : 96) / 96.0f;

    switch (message) {
    case WM_NCCALCSIZE:
        return 0;
    case WM_NCHITTEST: {
        POINT point = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ScreenToClient(hwnd, &point);
        MiniFrameHit hit = mini_player_frame_hit(&mini, point.x / factor, point.y / factor);

        switch (hit) {
        case MINI_FRAME_LEFT:
            return HTLEFT;
        case MINI_FRAME_RIGHT:
            return HTRIGHT;
        case MINI_FRAME_TOP:
            return HTTOP;
        case MINI_FRAME_BOTTOM:
            return HTBOTTOM;
        default:
            if (hit == (MINI_FRAME_TOP | MINI_FRAME_LEFT)) {
                return HTTOPLEFT;
            }
            if (hit == (MINI_FRAME_TOP | MINI_FRAME_RIGHT)) {
                return HTTOPRIGHT;
            }
            if (hit == (MINI_FRAME_BOTTOM | MINI_FRAME_LEFT)) {
                return HTBOTTOMLEFT;
            }
            if (hit == (MINI_FRAME_BOTTOM | MINI_FRAME_RIGHT)) {
                return HTBOTTOMRIGHT;
            }
            return HTCLIENT;
        }
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT state;
        HDC screen = BeginPaint(hwnd, &state);
        RECT client;
        GetClientRect(hwnd, &client);

        if (client.right > 0 && client.bottom > 0 &&
            windows_buffer_resize(&mini_buffer, screen, client.right, client.bottom)) {
            Canvas canvas;
            mini_backend.native_text = true;
            windows_canvas_begin(&mini_backend, &mini_buffer, factor, &canvas);
            mini_player_draw(&mini, &canvas, client.right / factor, client.bottom / factor);
            BitBlt(screen, 0, 0, client.right, client.bottom, mini_buffer.dc, 0, 0, SRCCOPY);
        }

        EndPaint(hwnd, &state);
        return 0;
    }
    case WM_SIZE:
        mini.width = LOWORD(lparam) / factor;
        mini.height = HIWORD(lparam) / factor;
        round_mini(hwnd, factor);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_GETMINMAXINFO: {
        ((MINMAXINFO *)lparam)->ptMinTrackSize =
            (POINT){(LONG)(MINI_MIN_WIDTH * factor), (LONG)(MINI_MIN_HEIGHT * factor)};
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT *bounds = (RECT *)lparam;
        SetWindowPos(hwnd, NULL, bounds->left, bounds->top, bounds->right - bounds->left,
                     bounds->bottom - bounds->top, SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_ENTERSIZEMOVE:
        mini.frame_dragging = true;
        mini.scene.hot = HIT_NONE;
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_EXITSIZEMOVE: {
        mini.frame_dragging = false;
        POINT point;

        if (GetCursorPos(&point) && WindowFromPoint(point) == hwnd && ScreenToClient(hwnd, &point)) {
            mini_player_motion(&mini, point.x / factor, point.y / factor);
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, hwnd, 0};
            mini_tracking = TrackMouseEvent(&track) != 0;
        } else {
            mini_player_motion(&mini, -1, -1);
        }

        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (mini.frame_dragging) {
            return 0;
        }

        if (!mini_tracking) {
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, hwnd, 0};
            mini_tracking = TrackMouseEvent(&track) != 0;
        }

        if (mini_player_motion(&mini, GET_X_LPARAM(lparam) / factor, GET_Y_LPARAM(lparam) / factor)) {
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_MOUSELEAVE:
        mini_tracking = false;
        if (!mini.frame_dragging) {
            mini_player_motion(&mini, -1, -1);
            InvalidateRect(hwnd, NULL, FALSE);
        }

        return 0;
    case WM_KILLFOCUS:
        mini_player_blur(&mini);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        if (mini_player_frame_hit(&mini, GET_X_LPARAM(lparam) / factor, GET_Y_LPARAM(lparam) / factor) ==
            MINI_FRAME_MOVE) {
            POINT point = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ClientToScreen(hwnd, &point);
            return DefWindowProcW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(point.x, point.y));
        }

        SetCapture(hwnd);
        mini_player_press(&mini, GET_X_LPARAM(lparam) / factor, GET_Y_LPARAM(lparam) / factor);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_LBUTTONUP: {
        bool close =
            mini_player_release(&mini, GET_X_LPARAM(lparam) / factor, GET_Y_LPARAM(lparam) / factor);
        ReleaseCapture();

        if (close) {
            win32_close_mini();
        } else {
            InvalidateRect(hwnd, NULL, FALSE);
        }

        return 0;
    }
    case WM_CAPTURECHANGED:
        mini.scene.pressed = HIT_NONE;
        return 0;
    case WM_MOUSEWHEEL:
        mini_player_scroll(&mini, GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? -1 : 1);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_KEYDOWN: {
        SceneKey key;

        if (win32_mapped_key(wparam, &key) && ((key != KEY_ENTER && key != KEY_SPACE) || !(lparam & (1L << 30)))) {
            if (mini_player_key(&mini, key, GetKeyState(VK_SHIFT) < 0)) {
                win32_close_mini();
            } else {
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }

        return 0;
    }
    case WM_CLOSE:
        win32_close_mini();
        return 0;
    case WM_DESTROY:
        mini_tracking = false;
        mini_region = (SIZE){0};
        mini_region_diameter = 0;
        main_window->mini_window = NULL;
        mini_player_destroy(&mini);
        windows_canvas_destroy(&mini_backend);
        mini_backend = (WindowsCanvas){0};
        windows_buffer_destroy(&mini_buffer);
        return 0;
    }

    return DefWindowProcW(hwnd, message, wparam, lparam);
}

void win32_sync_mini_window(void) {
    WindowState *main_window = win32_window_state();

    if (main_window->controller.scene.mini_player_open == (main_window->mini_window != NULL)) {
        return;
    }

    if (main_window->mini_window) {
        win32_close_mini();
        return;
    }

    if (!mini_player_init(&mini)) {
        main_window->controller.scene.mini_player_open = false;
        return;
    }

    const DWORD style = WS_POPUP | WS_SYSMENU | WS_THICKFRAME;
    const DWORD extended = WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
    MONITORINFO monitor = {.cbSize = sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(main_window->window, MONITOR_DEFAULTTONEAREST), &monitor);
    int width = win32_scale(MINI_WIDTH);
    int height = win32_scale(MINI_HEIGHT);
    main_window->mini_window = CreateWindowExW(
        extended, MINI_CLASS, L"" NATIVE_APP_NAME, style, monitor.rcWork.right - width - win32_scale(20),
        monitor.rcWork.bottom - height - win32_scale(20), width, height, NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (!main_window->mini_window) {
        mini_player_destroy(&mini);
        main_window->controller.scene.mini_player_open = false;
        return;
    }

    ShowWindow(main_window->mini_window, SW_SHOWNORMAL);
}
