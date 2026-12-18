#define _POSIX_C_SOURCE 200809L
#include "linux_window_internal.h"
#include "app.h"
#include "app_name.h"
#include "canvas.h"
#include "controller.h"
#include "dark_palette.h"
#include "linux_canvas.h"
#include "linux_media.h"
#include "mini_player.h"
#include "ui.h"

#include <X11/XF86keysym.h>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#include <cairo/cairo-xlib.h>
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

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
    }

    if (!active) {
        XUnsetICFocus(window->input);
    }

    window->input_active = active;
}

void linux_apply_cursor(NativeWindow *window) {
    UiCursor cursor = ui_controller_cursor(&window->controller);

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

void linux_respond_selection(NativeWindow *window, XSelectionRequestEvent *request) {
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

    if (ctrl && ui_controller_is_editing(&window->controller)) {
        return;
    }

    if (!ctrl && size > 0 && ui_controller_is_editing(&window->controller)) {
        ui_controller_text(&window->controller, text, (size_t)size);
    }
}

static void paste_key(NativeWindow *window) {
    Atom type;
    int format;
    unsigned long count, remaining;
    unsigned char *data = NULL;

    if (XGetWindowProperty(window->display, window->handle, window->key_paste, 0, 1024, True, window->utf8,
                           &type, &format, &count, &remaining, &data) == Success &&
        type == window->utf8 && format == 8 && !remaining && data) {
        app_engine_key((const char *)data, count);
    }

    if (data) {
        memset(data, 0, count);
        XFree(data);
    }

    XDeleteProperty(window->display, window->handle, window->key_paste);
}

void linux_paste(NativeWindow *window, XSelectionEvent *event) {
    if (event->property == window->key_paste) {
        paste_key(window);
        return;
    }

    if (event->property != window->paste || !ui_controller_is_editing(&window->controller)) {
        return;
    }

    Atom type;
    int format;
    unsigned long count, remaining;
    unsigned char *data = NULL;

    if (XGetWindowProperty(window->display, window->handle, window->paste, 0, SEARCH_CAPACITY, True,
                           window->utf8, &type, &format, &count, &remaining, &data) == Success) {
        if (type == window->utf8 && format == 8 && !remaining && data) {
            size_t len = count;

            while (len > 0 && (data[len - 1] == '\n' || data[len - 1] == '\r')) {
                --len;
            }

            if (len > 0) {
                ui_controller_text(&window->controller, (const char *)data, len);
            }
        }

        if (data) {
            XFree(data);
        }
    }

    XDeleteProperty(window->display, window->handle, window->paste);
}
