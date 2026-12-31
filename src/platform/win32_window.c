#define COBJMACROS

#include "win32_window_internal.h"
#include "app.h"
#include "app_name.h"
#include "canvas.h"
#include "platform.h"
#include "ui.h"
#include "win32_media.h"

#include <windowsx.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <shobjidl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static LONG wake_pending;

enum { THUMB_PREVIOUS = 1, THUMB_PLAYBACK, THUMB_NEXT, THUMB_PAUSE_ICON };
enum { WM_MEDIA_ACTION = WM_APP + 1 };

static const struct {
    Icon icon;
    const wchar_t *tip;
    const char *command;
    Action action;
} thumb_controls[] = {
    {ICON_PREVIOUS, L"Previous track", "previous", ACTION_PREVIOUS},
    {ICON_PLAY, L"Play", "play", ACTION_TOGGLE_PLAYBACK},
    {ICON_NEXT, L"Next track", "next", ACTION_NEXT},
    {ICON_PAUSE, L"Pause", "pause", ACTION_TOGGLE_PLAYBACK},
};

static UINT taskbar_created;
static bool taskbar_com_initialized;
static ITaskbarList3 *taskbar;
static HICON thumb_icons[THUMB_PAUSE_ICON];
static bool thumb_added;
static unsigned thumb_state;

static HICON make_thumb_icon(Icon icon) {
    int width = GetSystemMetrics(SM_CXSMICON);
    int height = GetSystemMetrics(SM_CYSMICON);
    WindowsBuffer buffer = {0};
    HICON result = NULL;

    if (windows_buffer_resize(&buffer, NULL, width, height)) {
        size_t count = (size_t)width * height;
        uint32_t *pixels = buffer.pixels;
        memset(pixels, 0, count * sizeof(*pixels));
        WindowsCanvas renderer = {0};
        Canvas canvas;
        windows_canvas_begin(&renderer, &buffer, 1.0f, &canvas);
        canvas_icon(&canvas, icon, (Rect){0, 0, (float)width, (float)height}, UINT32_MAX);

        for (size_t i = 0; i < count; ++i) {
            uint32_t alpha = pixels[i] & 0xff;
            pixels[i] = (alpha << 24) | (alpha * 0x010101u);
        }

        size_t mask_stride = ((size_t)width + 15) / 16 * 2;
        BYTE *bits = calloc((size_t)height, mask_stride);

        if (bits) {
            for (int y = 0; y < height; ++y) {
                for (int x = 0; x < width; ++x) {
                    if (!pixels[(size_t)y * width + x]) {
                        bits[(size_t)y * mask_stride + x / 8] |= (BYTE)(0x80 >> (x % 8));
                    }
                }
            }

            HBITMAP mask = CreateBitmap(width, height, 1, 1, bits);
            free(bits);

            if (mask) {
                ICONINFO info = {.fIcon = TRUE, .hbmMask = mask, .hbmColor = buffer.bitmap};
                SelectObject(buffer.dc, buffer.previous);
                result = CreateIconIndirect(&info);
                DeleteObject(mask);
            }
        }

        windows_canvas_destroy(&renderer);
    }

    windows_buffer_destroy(&buffer);
    return result;
}

static void update_thumb_buttons(void) {
    WindowState *main_window = win32_window_state();

    if (!taskbar) {
        return;
    }

    const View *view = main_window->controller.snapshot;
    bool playing = view && view->authenticated && view->playback.playing;
    unsigned state = playing ? 1u << THUMB_PAUSE_ICON : 0;
    THUMBBUTTON buttons[THUMB_NEXT] = {0};

    for (unsigned id = THUMB_PREVIOUS; id <= THUMB_NEXT; ++id) {
        unsigned index = (id == THUMB_PLAYBACK && playing ? THUMB_PAUSE_ICON : id) - 1;
        bool enabled = view && view->authenticated &&
                       playback_can_command(&view->playback, thumb_controls[index].command);
        THUMBBUTTON *button = &buttons[id - 1];
        button->dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
        button->iId = id;
        button->hIcon = thumb_icons[index];
        button->dwFlags = enabled ? THBF_ENABLED : THBF_DISABLED;
        lstrcpynW(button->szTip, thumb_controls[index].tip, ARRAYSIZE(button->szTip));

        if (enabled) {
            state |= 1u << id;
        }
    }

    if (!thumb_added) {
        thumb_added =
            SUCCEEDED(ITaskbarList3_ThumbBarAddButtons(taskbar, main_window->window, THUMB_NEXT, buttons));

        if (thumb_added) {
            thumb_state = state;
        }
    } else if (state != thumb_state && SUCCEEDED(ITaskbarList3_ThumbBarUpdateButtons(
                                           taskbar, main_window->window, THUMB_NEXT, buttons))) {
        thumb_state = state;
    }
}

static void release_taskbar(void) {
    if (taskbar) {
        ITaskbarList3_Release(taskbar);
        taskbar = NULL;
    }
}

static void sync_timer(void) {
    WindowState *main_window = win32_window_state();

    int delay = app_tick(!IsIconic(main_window->window) || thumb_added || main_window->mini_window);

    if (delay < 0) {
        KillTimer(main_window->window, 2);
        return;
    }

    SetTimer(main_window->window, 2, (UINT)delay, NULL);
}

static FILE *render_log_file(const wchar_t *mode) {
    wchar_t module[PLATFORM_PATH_CAPACITY];
    DWORD length = GetModuleFileNameW(NULL, module, PLATFORM_PATH_CAPACITY);

    if (!length || length >= PLATFORM_PATH_CAPACITY) {
        return NULL;
    }

    wchar_t *slash = wcsrchr(module, L'\\');

    if (!slash) {
        return NULL;
    }

    slash[1] = 0;
    wchar_t wide_path[PLATFORM_PATH_CAPACITY];
    int written = swprintf(wide_path, PLATFORM_PATH_CAPACITY, L"%lsrender-timing.log", module);

    if (written <= 0 || written >= PLATFORM_PATH_CAPACITY) {
        return NULL;
    }

    return _wfopen(wide_path, mode);
}

static void log_render_timing(const char *line, bool reset) {
    FILE *file = render_log_file(reset ? L"w" : L"a");

    if (file) {
        fputs(line, file);
        fclose(file);
    }

    OutputDebugStringA(line);
}

static unsigned monitor_refresh_rate(HMONITOR monitor) {
    MONITORINFOEXW info = {.cbSize = sizeof(info)};

    if (!monitor || !GetMonitorInfoW(monitor, (MONITORINFO *)&info)) {
        return 60;
    }

    DEVMODEW mode = {.dmSize = sizeof(mode)};

    if (!EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
        return 60;
    }

    return mode.dmDisplayFrequency >= 24 && mode.dmDisplayFrequency <= 1000 ? mode.dmDisplayFrequency : 60;
}

static void update_display_refresh(WindowState *main_window, bool force) {
    if (!main_window->window) {
        return;
    }

    HMONITOR monitor = MonitorFromWindow(main_window->window, MONITOR_DEFAULTTONEAREST);

    if (!monitor || (!force && monitor == main_window->monitor && main_window->refresh_hz)) {
        return;
    }

    main_window->monitor = monitor;
    main_window->refresh_hz = monitor_refresh_rate(monitor);
    ui_controller_set_refresh_rate(&main_window->controller, main_window->refresh_hz);
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    WindowState *main_window = win32_window_state();

    if (main_window->window == hwnd &&
        (message == WM_DISPLAYCHANGE || message == WM_WINDOWPOSCHANGED || message == WM_DPICHANGED)) {
        update_display_refresh(main_window, message == WM_DISPLAYCHANGE);
    }

    if (taskbar_created && message == taskbar_created) {
        thumb_added = false;

        release_taskbar();

        if (SUCCEEDED(CoCreateInstance(&CLSID_TaskbarList, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskbarList3,
                                       (void **)&taskbar))) {
            if (SUCCEEDED(ITaskbarList3_HrInit(taskbar))) {
                update_thumb_buttons();
            } else {
                release_taskbar();
            }
        }

        sync_timer();
        return 0;
    }

    switch (message) {
    case WM_NCCALCSIZE: {
        RECT *client = wparam ? &((NCCALCSIZE_PARAMS *)lparam)->rgrc[0] : (RECT *)lparam;
        LONG top = client->top;
        DefWindowProcW(hwnd, message, wparam, lparam);

        if (!main_window->lyrics_fullscreen && !IsIconic(hwnd)) {
            client->top = top + (IsZoomed(hwnd) ? win32_top_frame(GetDpiForWindow(hwnd)) : 0);
        }

        return 0;
    }

    case WM_NCHITTEST:
        return win32_frame_hit(hwnd, lparam);

    case WM_CREATE:
        main_window->window = hwnd;
        main_window->dpi = GetDpiForWindow(hwnd);
        taskbar_com_initialized = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));

        if (taskbar_com_initialized) {
            taskbar_created = RegisterWindowMessageW(L"TaskbarButtonCreated");

            for (unsigned i = 0; i < THUMB_PAUSE_ICON; ++i) {
                thumb_icons[i] = make_thumb_icon(thumb_controls[i].icon);

                if (!thumb_icons[i]) {
                    taskbar_created = 0;
                    break;
                }
            }

            win32_media_start(hwnd, WM_MEDIA_ACTION);
        }

        ui_controller_init(&main_window->controller, platform_milliseconds());
        main_window->controller.scene.caption_width = CAPTION_CLOSE * CAPTION_BUTTON_WIDTH;
        win32_layout();
        update_display_refresh(main_window, true);
        return 0;

    case WM_APP:
        InterlockedExchange(&wake_pending, 0);
        update_thumb_buttons();
        win32_media_update(main_window->controller.snapshot);

        if (main_window->mini_window) {
            InvalidateRect(main_window->mini_window, NULL, FALSE);
        }

        sync_timer();
        win32_animate();
        return 0;

    case WM_MEDIA_ACTION:
        app_action((Action)wparam);
        return 0;

    case WM_APPCOMMAND: {
        // NOTE: Skip media keys when SMTC is active to avoid handling each press twice.
        if (win32_media_active()) {
            break;
        }

        short command = GET_APPCOMMAND_LPARAM(lparam);
        Action action = command == APPCOMMAND_MEDIA_NEXTTRACK       ? ACTION_NEXT
                        : command == APPCOMMAND_MEDIA_PREVIOUSTRACK ? ACTION_PREVIOUS
                        : command == APPCOMMAND_MEDIA_PLAY          ? ACTION_PLAY
                        : command == APPCOMMAND_MEDIA_PAUSE || command == APPCOMMAND_MEDIA_STOP
                            ? ACTION_PAUSE
                            : ACTION_TOGGLE_PLAYBACK;

        if (command != APPCOMMAND_MEDIA_PLAY_PAUSE && action == ACTION_TOGGLE_PLAYBACK) {
            break;
        }

        app_action(action);
        return TRUE;
    }

    case WM_COMMAND:
        if (HIWORD(wparam) == THBN_CLICKED && !lparam) {
            unsigned id = LOWORD(wparam);

            if (thumb_added && id >= THUMB_PREVIOUS && id <= THUMB_NEXT && (thumb_state & (1u << id))) {
                app_action(thumb_controls[id - 1].action);
            }

            return 0;
        }
        break;

    case WM_ERASEBKGND:
        win32_erase_background(hwnd, (HDC)wparam);
        return 1;

    case WM_PAINT:
        win32_paint(hwnd);
        return 0;

    case WM_SIZE:
        if (wparam != SIZE_MINIMIZED) {
            win32_layout();
        }

        InvalidateRect(hwnd, NULL, FALSE);
        sync_timer();
        return 0;

    case WM_KILLFOCUS:
    case WM_SETCURSOR:
    case WM_MOUSEMOVE:
    case WM_MOUSELEAVE:
    case WM_RBUTTONDOWN:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
    case WM_MOUSEWHEEL:
    case WM_KEYDOWN:
    case WM_CHAR:
        return win32_input(hwnd, message, wparam, lparam);

    case WM_TIMER:
        if (wparam == 2) {
            sync_timer();
        }

        return 0;

    case WM_GETMINMAXINFO: {
        RECT minimum = {0, 0, win32_scale(960), win32_scale(640)};
        AdjustWindowRectExForDpi(&minimum, WS_OVERLAPPEDWINDOW, FALSE, 0, main_window->dpi);
        ((MINMAXINFO *)lparam)->ptMinTrackSize = (POINT){minimum.right - minimum.left, minimum.bottom};
        return 0;
    }

    case WM_DPICHANGED: {
        main_window->dpi = HIWORD(wparam);
        RECT *suggested = (RECT *)lparam;
        windows_canvas_destroy(&main_window->backend);
        SetWindowPos(hwnd, NULL, suggested->left, suggested->top, suggested->right - suggested->left,
                     suggested->bottom - suggested->top, SWP_NOZORDER);
        win32_layout();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_DESTROY:
        if (main_window->mini_window) {
            win32_close_mini();
        }

        win32_media_stop();

        release_taskbar();

        for (unsigned i = 0; i < THUMB_PAUSE_ICON; ++i) {
            if (thumb_icons[i]) {
                DestroyIcon(thumb_icons[i]);
            }
        }

        if (taskbar_com_initialized) {
            CoUninitialize();
        }

        app_shutdown();
        ui_controller_destroy(&main_window->controller);
        main_window->window = NULL;

        windows_canvas_destroy(&main_window->backend);
        windows_buffer_destroy(&main_window->paint_buffer);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, message, wparam, lparam);
}

void ui_wake(void) {
    WindowState *main_window = win32_window_state();

    if (main_window->window && InterlockedCompareExchange(&wake_pending, 1, 0) == 0) {
        PostMessageW(main_window->window, WM_APP, 0, 0);
    }
}

int ui_run(bool smoke_test) {
    WindowState *main_window = win32_window_state();

    timeBeginPeriod(1);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    windows_load_font();
    main_window->dpi = GetDpiForSystem();
    HINSTANCE instance = GetModuleHandleW(NULL);
    HICON big_icon = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                       GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    HICON small_icon =
        (HICON)LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                          GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    WNDCLASSW type = {0};
    type.hInstance = instance;
    type.lpfnWndProc = window_proc;
    type.lpszClassName = L"NativeSpotify";
    type.hCursor = NULL;
    type.hIcon = big_icon;

    if (!RegisterClassW(&type)) {
        return 1;
    }

    WNDCLASSW mini_type = {.lpfnWndProc = win32_mini_proc,
                           .hInstance = instance,
                           .hCursor = LoadCursorW(NULL, IDC_ARROW),
                           .lpszClassName = MINI_CLASS};

    if (!RegisterClassW(&mini_type)) {
        return 1;
    }

    main_window->window =
        CreateWindowExW(0, type.lpszClassName, L"" NATIVE_APP_NAME, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                        CW_USEDEFAULT, win32_scale(1280), win32_scale(840), NULL, NULL, instance, NULL);

    if (!main_window->window) {
        return 1;
    }

    if (big_icon) {
        SendMessageW(main_window->window, WM_SETICON, ICON_BIG, (LPARAM)big_icon);
    }

    if (small_icon) {
        SendMessageW(main_window->window, WM_SETICON, ICON_SMALL, (LPARAM)small_icon);
    }

    BOOL dark = TRUE;
    DwmSetWindowAttribute(main_window->window, 20, &dark, sizeof(dark));
    ShowWindow(main_window->window, SW_SHOW);
    UpdateWindow(main_window->window);
    SetFocus(main_window->window);

    if (smoke_test) {
        DestroyWindow(main_window->window);
        timeEndPeriod(1);
        return main_window->painted ? 0 : 1;
    }

    app_action(ACTION_RESTORE);
    win32_frame_timer_init(main_window);

    MSG message;
    bool running = true;
    bool frame_started = false;
    uint64_t next_frame_ns = 0;
    const bool log_frames = getenv("NATIVE_RENDER_TIMING") != NULL;
    unsigned logged_frames = 0;
    unsigned logged_total = 0;
    uint64_t logged_cost_ns = 0;
    uint64_t logged_interval_ns = 0;
    uint64_t last_logged_frame_ns = 0;

    if (log_frames) {
        RECT client;
        GetClientRect(main_window->window, &client);
        char line[256];
        snprintf(line, sizeof(line),
                 "render-start: refresh=%uHz size=%ldx%ld mode=%d timer=%s\n", main_window->refresh_hz,
                 client.right - client.left, client.bottom - client.top, app_frame_rate_mode(),
                 main_window->frame_timer_high_res ? "high-res" : "fallback");
        log_render_timing(line, true);
    }

    while (running) {
        if (!main_window->controller.scene.animating || IsIconic(main_window->window)) {
            frame_started = false;
            next_frame_ns = 0;

            if (GetMessageW(&message, NULL, 0, 0) <= 0) {
                break;
            }

            TranslateMessage(&message);
            DispatchMessageW(&message);
            continue;
        }

        if (frame_started) {
            bool interrupted = false;

            while (running) {
                uint64_t wait_now = platform_nanoseconds();

                if (wait_now >= next_frame_ns) {
                    break;
                }

                win32_wait_for_frame(main_window, next_frame_ns - wait_now);

                while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
                    if (message.message == WM_QUIT) {
                        running = false;
                        break;
                    }

                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }

                if (!running) {
                    break;
                }

                if (!main_window->controller.scene.animating || IsIconic(main_window->window)) {
                    interrupted = true;
                    break;
                }
            }

            if (!running) {
                break;
            }

            if (interrupted) {
                frame_started = false;
                next_frame_ns = 0;
                continue;
            }

            while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) {
                    running = false;
                    break;
                }

                TranslateMessage(&message);
                DispatchMessageW(&message);
            }

            if (!running) {
                break;
            }

            if (!main_window->controller.scene.animating || IsIconic(main_window->window)) {
                frame_started = false;
                next_frame_ns = 0;
                continue;
            }
        }

        frame_started = true;
        uint64_t start = platform_nanoseconds();
        ui_controller_tick(&main_window->controller, platform_milliseconds());
        Scene *scene = &main_window->controller.scene;

        if (!main_window->force_full_paint && !scene->damage_full && scene->damage.w > 0.0f &&
            scene->damage.h > 0.0f) {
            main_window->partial_paint = true;
            main_window->paint_damage = scene->damage;
        } else {
            main_window->partial_paint = false;
        }

        main_window->force_full_paint = false;
        win32_refresh_cursor();
        InvalidateRect(main_window->window, NULL, FALSE);
        UpdateWindow(main_window->window);
        uint64_t finish = platform_nanoseconds();
        uint64_t cost = finish - start;
        main_window->frame_cost_ns =
            main_window->frame_cost_ns ? (main_window->frame_cost_ns * 3 + cost) / 4 : cost;

        if (log_frames && logged_total < 60) {
            ++logged_frames;
            ++logged_total;
            logged_cost_ns += cost;

            if (last_logged_frame_ns && finish > last_logged_frame_ns) {
                logged_interval_ns += finish - last_logged_frame_ns;
            }

            last_logged_frame_ns = finish;
        }

        uint64_t period_ns = ui_controller_frame_interval_ns(&main_window->controller);
        uint64_t base_vblanks =
            ((period_ns ? period_ns : 16666667) * main_window->refresh_hz + 500000000ULL) / 1000000000ULL;
        unsigned divisor = base_vblanks > 0 ? (unsigned)base_vblanks : 1;
        uint64_t refresh_period_ns =
            main_window->refresh_hz ? (1000000000ULL + main_window->refresh_hz / 2) / main_window->refresh_hz
                                    : 16666667ULL;

        if (main_window->frame_cost_ns) {
            uint64_t budget =
                main_window->frame_cost_ns + main_window->frame_cost_ns / 10 + 400000ULL;
            uint64_t needed = (budget + refresh_period_ns - 1) / refresh_period_ns;

            if (needed > divisor && needed <= 16) {
                divisor = (unsigned)needed;
            }
        }

        uint64_t interval = refresh_period_ns * divisor;

        if (next_frame_ns && next_frame_ns > finish) {
            next_frame_ns += interval;
        } else if (next_frame_ns) {
            uint64_t missed = (finish - next_frame_ns) / interval + 1;
            next_frame_ns += missed * interval;
        } else {
            next_frame_ns = start + interval;
        }

        if (next_frame_ns <= finish) {
            next_frame_ns = finish + interval;
        }

        if (log_frames && logged_frames > 0 && (logged_frames >= 20 || logged_frames >= 40)) {
            RECT client;
            GetClientRect(main_window->window, &client);
            double frames = (double)logged_frames;
            double cost_ms = (double)logged_cost_ns / frames / 1000000.0;
            double fps = logged_interval_ns ? (frames - 1.0) * 1000000000.0 / (double)logged_interval_ns : 0.0;
            char line[256];
            snprintf(line, sizeof(line), "render: refresh=%uHz size=%ldx%ld divisor=%u cost=%.2fms fps=%.1f\n",
                     main_window->refresh_hz, client.right - client.left, client.bottom - client.top,
                     divisor, cost_ms, fps);
            log_render_timing(line, false);
            logged_frames = 0;
            logged_cost_ns = 0;
            logged_interval_ns = 0;
            last_logged_frame_ns = 0;
        }
    }

    win32_frame_timer_destroy(main_window);
    timeEndPeriod(1);
    return 0;
}
