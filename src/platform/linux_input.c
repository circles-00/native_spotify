#define _POSIX_C_SOURCE 200809L
#include "linux_backend_internal.h"
#include "linux_keys.h"
#include "linux_window_internal.h"
#include "app.h"

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <string.h>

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

    if (cursor == UI_CURSOR_NOT_ALLOWED) {
        XDefineCursor(window->display, window->handle, window->not_allowed);
        return;
    }

    XUndefineCursor(window->display, window->handle);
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

void linux_copy_pending(NativeWindow *window, Time when) {
    char pending[SEARCH_CAPACITY];

    if (ui_controller_take_clipboard(&window->controller, pending, sizeof(pending))) {
        copy_text(window, when, pending);
    }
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

typedef struct {
    NativeWindow *window;
    Time time;
} X11KeyContext;

static void x11_paste_cb(void *ctx) {
    X11KeyContext *key = ctx;
    NativeWindow *window = key->window;

    if (XGetSelectionOwner(window->display, window->clipboard) == window->handle &&
        window->clipboard_size > 0) {
        ui_controller_text(&window->controller, window->clipboard_text, window->clipboard_size);
        return;
    }

    XConvertSelection(window->display, window->clipboard, window->utf8, window->paste, window->handle,
                      key->time);
}

static void x11_copy_cb(void *ctx, const char *utf8) {
    X11KeyContext *key = ctx;
    copy_text(key->window, key->time, utf8);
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
    bool alt = (event->state & Mod1Mask) != 0;
    X11KeyContext ctx = {.window = window, .time = event->time};
    LinuxKeyCallbacks callbacks = {.paste = x11_paste_cb, .copy = x11_copy_cb};

    linux_dispatch_main_key(&window->controller, (uint32_t)symbol, ctrl, shift, alt, false,
                            &window->space_down, text, size > 0 ? (size_t)size : 0, linux_milliseconds(),
                            &callbacks, &ctx);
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
