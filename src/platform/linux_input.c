#define _POSIX_C_SOURCE 200809L
#include "linux_window_internal.h"
#include "app.h"

#include <X11/XF86keysym.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <string.h>
#include <time.h>

uint64_t linux_milliseconds(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
}

void linux_input_focus(NativeWindow *window) {
    bool active = window->focused && ui_controller_is_editing(&window->controller);

    if (!window->input || active == window->input_active) {
        return;
    }

    if (active) {
        XSetICFocus(window->input);
    } else {
        XUnsetICFocus(window->input);
    }

    window->input_active = active;
}

void linux_apply_cursor(NativeWindow *window) {
    UiCursor cursor = ui_controller_cursor(&window->controller);
    window->applied_cursor = cursor;

    if (cursor == UI_CURSOR_NONE) {
        XDefineCursor(window->display, window->handle, window->blank);
        return;
    }

    if (cursor == UI_CURSOR_IBEAM) {
        XDefineCursor(window->display, window->handle, window->caret);
        return;
    }

    if (cursor == UI_CURSOR_HAND) {
        XDefineCursor(window->display, window->handle, window->hand);
        return;
    }

    if (cursor == UI_CURSOR_RESIZE) {
        XDefineCursor(window->display, window->handle, window->resize);
        return;
    }

    XUndefineCursor(window->display, window->handle);
}

bool linux_mapped_key(KeySym symbol, SceneKey *mapped) {
    switch (symbol) {
    case XK_Tab:
    case XK_ISO_Left_Tab:
        *mapped = KEY_TAB;
        return true;
    case XK_Return:
    case XK_KP_Enter:
        *mapped = KEY_ENTER;
        return true;
    case XK_BackSpace:
        *mapped = KEY_BACKSPACE;
        return true;
    case XK_Delete:
    case XK_KP_Delete:
        *mapped = KEY_DELETE;
        return true;
    case XK_Left:
    case XK_KP_Left:
        *mapped = KEY_LEFT;
        return true;
    case XK_Right:
    case XK_KP_Right:
        *mapped = KEY_RIGHT;
        return true;
    case XK_Up:
    case XK_KP_Up:
        *mapped = KEY_UP;
        return true;
    case XK_Down:
    case XK_KP_Down:
        *mapped = KEY_DOWN;
        return true;
    case XK_Home:
    case XK_KP_Home:
        *mapped = KEY_HOME;
        return true;
    case XK_End:
    case XK_KP_End:
        *mapped = KEY_END;
        return true;
    case XK_Escape:
        *mapped = KEY_ESCAPE;
        return true;
    case XK_space:
        *mapped = KEY_SPACE;
        return true;
    default:
        return false;
    }
}

static void copy_text(NativeWindow *window, Time when, const char *utf8) {
    size_t length = strlen(utf8);

    if (length >= sizeof(window->clipboard_text)) {
        length = sizeof(window->clipboard_text) - 1;
    }

    memcpy(window->clipboard_text, utf8, length);
    window->clipboard_text[length] = 0;
    window->clipboard_size = length;
    XSetSelectionOwner(window->display, window->clipboard, window->handle, when);
    XFlush(window->display);
}

void linux_respond_selection(NativeWindow *window, const XSelectionRequestEvent *request) {
    XEvent reply = {0};
    reply.xselection.type = SelectionNotify;
    reply.xselection.requestor = request->requestor;
    reply.xselection.selection = request->selection;
    reply.xselection.target = request->target;
    reply.xselection.time = request->time;
    reply.xselection.property = None;

    if (request->selection == window->clipboard && window->clipboard_size > 0 && request->property != None) {
        if (request->target == window->targets) {
            Atom supported[] = {window->targets, window->utf8, XA_STRING};
            XChangeProperty(window->display, request->requestor, request->property, XA_ATOM, 32,
                            PropModeReplace, (unsigned char *)supported, 3);
            reply.xselection.property = request->property;
        } else if (request->target == window->utf8 || request->target == XA_STRING) {
            XChangeProperty(window->display, request->requestor, request->property, request->target, 8,
                            PropModeReplace, (const unsigned char *)window->clipboard_text,
                            (int)window->clipboard_size);
            reply.xselection.property = request->property;
        }
    }

    XSendEvent(window->display, request->requestor, False, 0, &reply);
    XFlush(window->display);
}

static bool zoom_key(KeySym symbol, int *direction) {
    switch (symbol) {
    case XK_equal:
    case XK_plus:
    case XK_KP_Add:
        *direction = 1;
        return true;
    case XK_minus:
    case XK_underscore:
    case XK_KP_Subtract:
        *direction = -1;
        return true;
    case XK_0:
    case XK_KP_0:
    case XK_KP_Insert:
        *direction = 0;
        return true;
    default:
        return false;
    }
}

void linux_key(NativeWindow *window, XKeyEvent *event) {
    char text[SEARCH_CAPACITY];
    KeySym symbol = NoSymbol;
    Status status = 0;
    int size = window->input && window->input_active
                   ? Xutf8LookupString(window->input, event, text, sizeof(text), &symbol, &status)
                   : XLookupString(event, text, sizeof(text), &symbol, NULL);

    if (status == XBufferOverflow) {
        return;
    }

    bool ctrl = (event->state & ControlMask) != 0;
    bool shift = (event->state & ShiftMask) != 0;
    int zoom = 0;

    if (ctrl && zoom_key(symbol, &zoom)) {
        ui_controller_zoom(&window->controller, zoom);
        return;
    }

    if (ctrl && ((symbol >= XK_a && symbol <= XK_z) || (symbol >= XK_A && symbol <= XK_Z))) {
        UiShortcutResult shortcut = ui_controller_shortcut(&window->controller, (char)symbol, true);

        if (shortcut == UI_SHORTCUT_PASTE_SEARCH) {
            if (XGetSelectionOwner(window->display, window->clipboard) == window->handle &&
                window->clipboard_size > 0) {
                ui_controller_text(&window->controller, window->clipboard_text, window->clipboard_size);
                return;
            }

            XConvertSelection(window->display, window->clipboard, window->utf8, window->paste, window->handle,
                              event->time);
            return;
        }

        if (shortcut == UI_SHORTCUT_COPY_SEARCH || shortcut == UI_SHORTCUT_CUT_SEARCH) {
            char selected[SEARCH_CAPACITY];

            if (ui_controller_copy(&window->controller, selected, sizeof(selected),
                                   shortcut == UI_SHORTCUT_CUT_SEARCH)) {
                copy_text(window, event->time, selected);
            }

            return;
        }

        if (shortcut == UI_SHORTCUT_HANDLED) {
            return;
        }
    }

    if (symbol == XF86XK_AudioPlay) {
        app_action(ACTION_TOGGLE_PLAYBACK);
        return;
    }

    if (symbol == XF86XK_AudioPause || symbol == XF86XK_AudioStop) {
        app_action(ACTION_PAUSE);
        return;
    }

    if (symbol == XF86XK_AudioNext) {
        app_action(ACTION_NEXT);
        return;
    }

    if (symbol == XF86XK_AudioPrev) {
        app_action(ACTION_PREVIOUS);
        return;
    }

    if (symbol == XK_space && !ui_controller_is_editing(&window->controller)) {
        if (window->space_down) {
            return;
        }

        window->space_down = true;
    }

    SceneKey mapped;

    if (linux_mapped_key(symbol, &mapped) &&
        (symbol != XK_space || !ui_controller_is_editing(&window->controller))) {
        ui_controller_key_mods(&window->controller, mapped, shift, ctrl, linux_milliseconds());
        return;
    }

    if (!ctrl && (symbol == XK_f || symbol == XK_F) && !ui_controller_is_editing(&window->controller)) {
        if (ui_controller_shortcut(&window->controller, 'f', false) == UI_SHORTCUT_HANDLED) {
            return;
        }
    }

    if (!ctrl && size > 0 && ui_controller_is_editing(&window->controller)) {
        ui_controller_text(&window->controller, text, (size_t)size);
    }
}

void linux_paste(NativeWindow *window, const XSelectionEvent *event) {
    const bool engine_key = event->property == window->key_paste;

    if (!engine_key && (event->property != window->paste || !ui_controller_is_editing(&window->controller))) {
        return;
    }

    Atom type;
    int format;
    unsigned long count, remaining;
    unsigned char *data = NULL;
    const long limit = engine_key ? 1024 : SEARCH_CAPACITY;
    const Atom property = event->property;

    int status = XGetWindowProperty(window->display, window->handle, property, 0, limit, True, window->utf8,
                                    &type, &format, &count, &remaining, &data);

    if (status == Success && type == window->utf8 && format == 8 && !remaining && data) {
        if (engine_key) {
            app_engine_key((const char *)data, count);
        } else {
            size_t len = count;

            while (len > 0 && (data[len - 1] == '\n' || data[len - 1] == '\r')) {
                --len;
            }

            if (len > 0) {
                ui_controller_text(&window->controller, (const char *)data, len);
            }
        }
    }

    if (data && (engine_key || status == Success)) {
        if (engine_key) {
            memset(data, 0, count);
        }

        XFree(data);
    }

    XDeleteProperty(window->display, window->handle, property);
}
