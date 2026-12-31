#include "win32_window_internal.h"
#include "app.h"
#include "platform.h"
#include "ui.h"

#include <windowsx.h>

static bool tracking;
static wchar_t pending_surrogate;
static LONG_PTR windowed_style;
static WINDOWPLACEMENT windowed_placement;

void win32_animate(void) {
    WindowState *main_window = win32_window_state();

    main_window->force_full_paint = true;
    win32_sync_mini_window();

    if (main_window->lyrics_fullscreen != main_window->controller.scene.lyrics_fullscreen) {
        main_window->lyrics_fullscreen = main_window->controller.scene.lyrics_fullscreen;
        main_window->caption_hover = CAPTION_NONE;

        if (main_window->lyrics_fullscreen) {
            MONITORINFO monitor = {.cbSize = sizeof(monitor)};
            windowed_placement.length = sizeof(windowed_placement);

            if (GetWindowPlacement(main_window->window, &windowed_placement) &&
                GetMonitorInfoW(MonitorFromWindow(main_window->window, MONITOR_DEFAULTTONEAREST), &monitor)) {
                windowed_style = GetWindowLongPtrW(main_window->window, GWL_STYLE);
                SetWindowLongPtrW(main_window->window, GWL_STYLE,
                                  windowed_style & ~(LONG_PTR)WS_OVERLAPPEDWINDOW);
                RECT bounds = monitor.rcMonitor;
                SetWindowPos(main_window->window, HWND_TOP, bounds.left, bounds.top,
                             bounds.right - bounds.left, bounds.bottom - bounds.top,
                             SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
            } else {
                windowed_style = 0;
            }
        } else if (windowed_style) {
            SetWindowLongPtrW(main_window->window, GWL_STYLE, windowed_style);
            SetWindowPlacement(main_window->window, &windowed_placement);
            SetWindowPos(main_window->window, NULL, 0, 0, 0, 0,
                         SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE | SWP_NOOWNERZORDER);
        }
    }

    if (!main_window->controller.scene.animating || IsIconic(main_window->window)) {
        InvalidateRect(main_window->window, NULL, FALSE);
    }
}

static void refresh_layout(void) {
    win32_layout();
    win32_animate();
}

static UiCursor applied_cursor = UI_CURSOR_ARROW;

static void apply_cursor(void) {
    WindowState *main_window = win32_window_state();

    const UiCursor cursor = ui_controller_cursor(&main_window->controller);
    applied_cursor = cursor;

    if (cursor == UI_CURSOR_NONE) {
        SetCursor(NULL);
        return;
    }

    LPCWSTR resource = cursor == UI_CURSOR_IBEAM         ? IDC_IBEAM
                       : cursor == UI_CURSOR_HAND        ? IDC_HAND
                       : cursor == UI_CURSOR_RESIZE      ? IDC_SIZEWE
                       : cursor == UI_CURSOR_NOT_ALLOWED ? IDC_NO
                                                         : IDC_ARROW;
    SetCursor(LoadCursorW(NULL, resource));
}

void win32_refresh_cursor(void) {
    WindowState *main_window = win32_window_state();

    if (!main_window->controller.pointer_inside || main_window->caption_hover) {
        return;
    }

    if (ui_controller_cursor(&main_window->controller) != applied_cursor) {
        apply_cursor();
    }
}

static void copy_search(HWND hwnd, const char *utf8) {
    int wide_len = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);

    if (wide_len <= 0 || !OpenClipboard(hwnd)) {
        return;
    }

    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (size_t)wide_len * sizeof(wchar_t));
    wchar_t *target = memory ? GlobalLock(memory) : NULL;

    if (target) {
        MultiByteToWideChar(CP_UTF8, 0, utf8, -1, target, wide_len);
        GlobalUnlock(memory);
        EmptyClipboard();

        if (!SetClipboardData(CF_UNICODETEXT, memory)) {
            GlobalFree(memory);
        }
    } else if (memory) {
        GlobalFree(memory);
    }

    CloseClipboard();
}

static void copy_pending(HWND hwnd) {
    WindowState *main_window = win32_window_state();
    char pending[SEARCH_CAPACITY];

    if (ui_controller_take_clipboard(&main_window->controller, pending, sizeof(pending))) {
        copy_search(hwnd, pending);
    }
}

static void paste_search(HWND hwnd) {
    WindowState *main_window = win32_window_state();

    if (!OpenClipboard(hwnd)) {
        return;
    }

    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *text = data ? GlobalLock(data) : NULL;

    if (text) {
        char utf8[SEARCH_CAPACITY * 4];
        int written = WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, sizeof(utf8), NULL, NULL);

        if (written > 1) {
            size_t len = (size_t)(written - 1);

            while (len > 0 && (utf8[len - 1] == '\n' || utf8[len - 1] == '\r')) {
                --len;
            }

            if (len > 0) {
                ui_controller_text(&main_window->controller, utf8, len);
            }
        }

        GlobalUnlock(data);
    }

    CloseClipboard();
}

static bool zoom_key(WPARAM key, int *direction) {
    switch (key) {
    case VK_OEM_PLUS:
    case VK_ADD:
        *direction = 1;
        return true;
    case VK_OEM_MINUS:
    case VK_SUBTRACT:
        *direction = -1;
        return true;
    case '0':
    case VK_NUMPAD0:
        *direction = 0;
        return true;
    default:
        return false;
    }
}

static void handle_char(WPARAM code) {
    WindowState *main_window = win32_window_state();

    if (code >= 0xD800 && code <= 0xDBFF) {
        pending_surrogate = (wchar_t)code;
        return;
    }

    wchar_t utf16[2];
    int count = 0;

    if (code >= 0xDC00 && code <= 0xDFFF) {
        if (!pending_surrogate) {
            return;
        }

        utf16[0] = pending_surrogate;
        utf16[1] = (wchar_t)code;
        pending_surrogate = 0;
        count = 2;
    } else {
        pending_surrogate = 0;

        if (code < 0x20 || code == 0x7f) {
            return;
        }

        utf16[0] = (wchar_t)code;
        count = 1;
    }

    if (!ui_controller_is_editing(&main_window->controller)) {
        return;
    }

    char utf8[8];
    int bytes =
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, utf16, count, utf8, sizeof(utf8), NULL, NULL);

    if (bytes > 0 && ui_controller_text(&main_window->controller, utf8, (size_t)bytes)) {
        win32_animate();
    }
}

void ui_paste_engine_key(void) {
    WindowState *main_window = win32_window_state();

    if (!OpenClipboard(main_window->window)) {
        return;
    }

    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *text = data ? GlobalLock(data) : NULL;
    char key[2048] = {0};
    int size = text ? WideCharToMultiByte(CP_UTF8, 0, text, -1, key, sizeof(key), NULL, NULL) : 0;

    if (text) {
        GlobalUnlock(data);
    }

    CloseClipboard();
    app_engine_key(key, size > 0 ? (size_t)size - 1 : 0);
    SecureZeroMemory(key, sizeof(key));
}

LRESULT win32_input(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    WindowState *main_window = win32_window_state();

    switch (message) {
    case WM_KILLFOCUS:
        pending_surrogate = 0;
        return 0;

    case WM_SETCURSOR:
        if (LOWORD(lparam) == HTCLIENT) {
            if (main_window->caption_hover || main_window->caption_pressed) {
                SetCursor(LoadCursorW(NULL, IDC_ARROW));
            } else {
                apply_cursor();
            }

            return TRUE;
        }
        break;

    case WM_MOUSEMOVE: {
        float x = win32_logical(GET_X_LPARAM(lparam));
        float y = win32_logical(GET_Y_LPARAM(lparam));
        CaptionButton hover = win32_caption_hit(x, y);

        if (!tracking) {
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&track);
            tracking = true;
        }

        if (hover != main_window->caption_hover) {
            main_window->caption_hover = hover;
            InvalidateRect(hwnd, NULL, FALSE);
        }

        if (main_window->caption_pressed || (hover && GetCapture() != hwnd)) {
            ui_controller_leave(&main_window->controller, platform_milliseconds());
            SetCursor(LoadCursorW(NULL, IDC_ARROW));

            if (main_window->controller.scene.animating) {
                win32_animate();
            }

            return 0;
        }

        bool cursor_changed = false;
        bool changed =
            ui_controller_motion(&main_window->controller, x, y, platform_milliseconds(), &cursor_changed);

        if (cursor_changed) {
            apply_cursor();
        }

        if (changed || (main_window->controller.scene.animating &&
                        platform_milliseconds() >= main_window->controller.scene.last_ms + 14)) {
            win32_animate();
        }

        return 0;
    }

    case WM_MOUSELEAVE:
        tracking = false;
        main_window->caption_hover = CAPTION_NONE;
        ui_controller_leave(&main_window->controller, platform_milliseconds());
        win32_animate();
        return 0;

    case WM_RBUTTONDOWN:
        ui_controller_context_press(&main_window->controller, win32_logical(GET_X_LPARAM(lparam)),
                                    win32_logical(GET_Y_LPARAM(lparam)));
        refresh_layout();
        return 0;

    case WM_LBUTTONDOWN:
        main_window->caption_pressed =
            win32_caption_hit(win32_logical(GET_X_LPARAM(lparam)), win32_logical(GET_Y_LPARAM(lparam)));

        if (main_window->caption_pressed) {
            main_window->caption_hover = main_window->caption_pressed;
            SetCapture(hwnd);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        ui_controller_press(&main_window->controller, win32_logical(GET_X_LPARAM(lparam)),
                            win32_logical(GET_Y_LPARAM(lparam)), platform_milliseconds());
        SetFocus(hwnd);
        SetCapture(hwnd);
        win32_animate();
        return 0;

    case WM_LBUTTONUP:
        if (main_window->caption_pressed) {
            CaptionButton pressed = main_window->caption_pressed;
            main_window->caption_pressed = CAPTION_NONE;
            main_window->caption_hover =
                win32_caption_hit(win32_logical(GET_X_LPARAM(lparam)), win32_logical(GET_Y_LPARAM(lparam)));
            ReleaseCapture();
            InvalidateRect(hwnd, NULL, FALSE);

            if (pressed == main_window->caption_hover) {
                const WPARAM commands[] = {0, SC_MINIMIZE, IsZoomed(hwnd) ? SC_RESTORE : SC_MAXIMIZE,
                                           SC_CLOSE};
                PostMessageW(hwnd, WM_SYSCOMMAND, commands[pressed], 0);
            }

            return 0;
        }

        ui_controller_release(&main_window->controller, win32_logical(GET_X_LPARAM(lparam)),
                              win32_logical(GET_Y_LPARAM(lparam)), platform_milliseconds());
        copy_pending(hwnd);
        ReleaseCapture();
        refresh_layout();
        return 0;

    case WM_CAPTURECHANGED:
        if (main_window->caption_pressed) {
            main_window->caption_pressed = CAPTION_NONE;
            main_window->caption_hover = CAPTION_NONE;
            InvalidateRect(hwnd, NULL, FALSE);
        }

        break;

    case WM_MOUSEWHEEL: {
        if (GET_KEYSTATE_WPARAM(wparam) & MK_CONTROL) {
            int direction = GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? 1 : -1;

            if (ui_controller_zoom(&main_window->controller, direction)) {
                refresh_layout();
            }

            return 0;
        }

        POINT point = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ScreenToClient(hwnd, &point);
        UINT lines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        bool page = lines == WHEEL_PAGESCROLL;
        ui_controller_wheel(&main_window->controller, win32_logical(point.x), win32_logical(point.y),
                            -(float)GET_WHEEL_DELTA_WPARAM(wparam) / WHEEL_DELTA, page ? 0 : lines, page,
                            platform_milliseconds());
        win32_animate();
        return 0;
    }

    case WM_KEYDOWN: {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0 && (GetKeyState(VK_MENU) & 0x8000) == 0;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        int zoom = 0;

        if (ctrl && zoom_key(wparam, &zoom)) {
            if (ui_controller_zoom(&main_window->controller, zoom)) {
                refresh_layout();
            }

            return 0;
        }

        if (ctrl && wparam >= 'A' && wparam <= 'Z') {
            UiShortcutResult shortcut = ui_controller_shortcut(&main_window->controller, (char)wparam, true);

            if (shortcut == UI_SHORTCUT_PASTE_SEARCH) {
                paste_search(hwnd);
                refresh_layout();
                return 0;
            }

            if (shortcut == UI_SHORTCUT_COPY_SEARCH || shortcut == UI_SHORTCUT_CUT_SEARCH) {
                char selected[SEARCH_CAPACITY];

                if (ui_controller_copy(&main_window->controller, selected, sizeof(selected),
                                       shortcut == UI_SHORTCUT_CUT_SEARCH)) {
                    copy_search(hwnd, selected);
                    refresh_layout();
                }

                return 0;
            }

            if (shortcut == UI_SHORTCUT_HANDLED) {
                refresh_layout();
                return 0;
            }
        }

        bool repeated = (lparam & (1 << 30)) != 0;

        if (wparam == VK_SPACE && repeated && !ui_controller_is_editing(&main_window->controller)) {
            return 0;
        }

        if (!ctrl && wparam == 'F' && !repeated && !ui_controller_is_editing(&main_window->controller)) {
            if (ui_controller_shortcut(&main_window->controller, 'f', false) == UI_SHORTCUT_HANDLED) {
                refresh_layout();
                return 0;
            }
        }

        SceneKey mapped;

        if (win32_mapped_key(wparam, &mapped)) {
            ui_controller_key_mods(&main_window->controller, mapped, shift, ctrl, platform_milliseconds());
            copy_pending(hwnd);
            refresh_layout();
        }

        return 0;
    }

    case WM_CHAR:
        handle_char(wparam);
        return 0;
    }

    return DefWindowProcW(hwnd, message, wparam, lparam);
}
