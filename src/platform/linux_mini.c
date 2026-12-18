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

void linux_draw_mini(NativeWindow *window) {
    cairo_t *paint = cairo_create(window->mini_surface);
    cairo_push_group(paint);

    Canvas canvas;
    linux_canvas_begin(&window->mini_backend, paint, &canvas);
    mini_player_draw(&window->mini, &canvas, window->mini_width, window->mini_height);
    linux_canvas_end(&window->mini_backend);

    cairo_pop_group_to_source(paint);
    cairo_paint(paint);
    cairo_destroy(paint);
    cairo_surface_flush(window->mini_surface);
    XFlush(window->display);
}

static void round_mini(NativeWindow *window) {
    if (!window->mini_shape) {
        return;
    }

    Display *display = window->display;
    Window handle = window->mini_handle;
    unsigned width = window->mini_width;
    unsigned height = window->mini_height;
    unsigned diameter = 2 * MINI_CORNER_RADIUS;

    if (width < diameter || height < diameter) {
        XShapeCombineMask(display, handle, ShapeBounding, 0, 0, None, ShapeSet);
        return;
    }

    Pixmap mask = XCreatePixmap(display, handle, width, height, 1);
    GC gc = XCreateGC(display, mask, 0, NULL);
    XSetForeground(display, gc, 0);
    XFillRectangle(display, mask, gc, 0, 0, width, height);
    XSetForeground(display, gc, 1);
    XFillRectangle(display, mask, gc, MINI_CORNER_RADIUS, 0, width - diameter, height);
    XFillRectangle(display, mask, gc, 0, MINI_CORNER_RADIUS, width, height - diameter);

    XFillArc(display, mask, gc, 0, 0, diameter, diameter, 0, 360 * 64);
    XFillArc(display, mask, gc, width - diameter, 0, diameter, diameter, 0, 360 * 64);
    XFillArc(display, mask, gc, 0, height - diameter, diameter, diameter, 0, 360 * 64);
    XFillArc(display, mask, gc, width - diameter, height - diameter, diameter, diameter, 0, 360 * 64);

    XShapeCombineMask(display, handle, ShapeBounding, 0, 0, mask, ShapeSet);
    XFreeGC(display, gc);
    XFreePixmap(display, mask);
}

static void mini_resize_cursor(NativeWindow *window, MiniFrameHit hit) {
    if (window->mini_cursor == hit) {
        return;
    }

    static const unsigned shapes[] = {
        [MINI_FRAME_LEFT] = XC_left_side,
        [MINI_FRAME_RIGHT] = XC_right_side,
        [MINI_FRAME_TOP] = XC_top_side,
        [MINI_FRAME_BOTTOM] = XC_bottom_side,
        [MINI_FRAME_TOP | MINI_FRAME_LEFT] = XC_top_left_corner,
        [MINI_FRAME_TOP | MINI_FRAME_RIGHT] = XC_top_right_corner,
        [MINI_FRAME_BOTTOM | MINI_FRAME_LEFT] = XC_bottom_left_corner,
        [MINI_FRAME_BOTTOM | MINI_FRAME_RIGHT] = XC_bottom_right_corner,
        [MINI_FRAME_MOVE] = XC_fleur,
    };
    window->mini_cursor = hit;

    if (hit == MINI_FRAME_NONE) {
        XUndefineCursor(window->display, window->mini_handle);
        return;
    }

    Cursor cursor = XCreateFontCursor(window->display, shapes[hit]);
    XDefineCursor(window->display, window->mini_handle, cursor);
    XFreeCursor(window->display, cursor);
}

static void mini_start_drag(NativeWindow *window, MiniFrameHit hit, const XButtonEvent *event) {
    Display *display = window->display;
    Window handle = window->mini_handle;

    if (XGrabPointer(display, handle, False, PointerMotionMask | ButtonReleaseMask, GrabModeAsync,
                     GrabModeAsync, None, None, event->time) != GrabSuccess) {
        return;
    }

    window->mini_origin_x = event->x_root - event->x;
    window->mini_origin_y = event->y_root - event->y;
    window->mini_start_x = event->x_root;
    window->mini_start_y = event->y_root;
    window->mini_start_width = window->mini_width;
    window->mini_start_height = window->mini_height;
    window->mini_drag = hit;
    window->mini.frame_dragging = true;
    window->mini.scene.hot = HIT_NONE;
}

static void mini_drag_window(NativeWindow *window, const XMotionEvent *event) {
    MiniFrameHit hit = window->mini_drag;
    int dx = event->x_root - window->mini_start_x;
    int dy = event->y_root - window->mini_start_y;
    int x = window->mini_origin_x;
    int y = window->mini_origin_y;

    if (hit == MINI_FRAME_MOVE) {
        XMoveWindow(window->display, window->mini_handle, x + dx, y + dy);
        return;
    }

    int width = window->mini_start_width;
    int height = window->mini_start_height;

    if (hit & (MINI_FRAME_LEFT | MINI_FRAME_RIGHT)) {
        width += (hit & MINI_FRAME_LEFT) ? -dx : dx;
        width = width < MINI_MIN_WIDTH ? MINI_MIN_WIDTH : width;
    }

    if (hit & (MINI_FRAME_TOP | MINI_FRAME_BOTTOM)) {
        height += (hit & MINI_FRAME_TOP) ? -dy : dy;
        height = height < MINI_MIN_HEIGHT ? MINI_MIN_HEIGHT : height;
    }

    if (hit & MINI_FRAME_LEFT) {
        x += window->mini_start_width - width;
    }

    if (hit & MINI_FRAME_TOP) {
        y += window->mini_start_height - height;
    }

    XMoveResizeWindow(window->display, window->mini_handle, x, y, width, height);
}

void linux_open_mini(NativeWindow *window) {
    if (!mini_player_init(&window->mini)) {
        window->controller.scene.mini_player_open = false;
        return;
    }

    Display *display = window->display;
    int screen = DefaultScreen(display);
    Window root = RootWindow(display, screen);
    int x = DisplayWidth(display, screen) - MINI_WIDTH - 40;
    int y = DisplayHeight(display, screen) - MINI_HEIGHT - 100;
    window->mini_width = MINI_WIDTH;
    window->mini_height = MINI_HEIGHT;
    window->mini.width = MINI_WIDTH;
    window->mini.height = MINI_HEIGHT;
    window->mini_handle = XCreateSimpleWindow(display, root, x > 0 ? x : 0, y > 0 ? y : 0, MINI_WIDTH,
                                              MINI_HEIGHT, 0, 0, DARK_CHROME);

    Window handle = window->mini_handle;
    XStoreName(display, handle, NATIVE_APP_NAME);

    Atom motif = XInternAtom(display, "_MOTIF_WM_HINTS", False);
    unsigned long decorations[] = {2, 0, 0, 0, 0};
    XChangeProperty(display, handle, motif, motif, 32, PropModeReplace, (unsigned char *)decorations, 5);
    int shape_event, shape_error;
    window->mini_shape = XShapeQueryExtension(display, &shape_event, &shape_error);
    round_mini(window);

    XSetWMProtocols(display, handle, &window->close, 1);
    XSizeHints hints = {.flags = PMinSize, .min_width = MINI_MIN_WIDTH, .min_height = MINI_MIN_HEIGHT};
    XSetWMNormalHints(display, handle, &hints);

    Atom states[] = {XInternAtom(display, "_NET_WM_STATE_ABOVE", False),
                     XInternAtom(display, "_NET_WM_STATE_SKIP_TASKBAR", False)};
    Atom state = XInternAtom(display, "_NET_WM_STATE", False);
    XChangeProperty(display, handle, state, XA_ATOM, 32, PropModeReplace, (unsigned char *)states, 2);
    XSelectInput(display, handle,
                 ExposureMask | StructureNotifyMask | ButtonPressMask | ButtonReleaseMask | KeyPressMask |
                     KeyReleaseMask | FocusChangeMask | PointerMotionMask | LeaveWindowMask);
    window->mini_surface =
        cairo_xlib_surface_create(display, handle, DefaultVisual(display, screen), MINI_WIDTH, MINI_HEIGHT);
    XMapRaised(display, handle);
}

void linux_close_mini(NativeWindow *window) {
    mini_player_destroy(&window->mini);
    linux_canvas_destroy(&window->mini_backend);
    window->mini_backend = (LinuxCanvas){0};
    cairo_surface_destroy(window->mini_surface);
    XDestroyWindow(window->display, window->mini_handle);
    window->mini_handle = None;
    window->mini_activation_key = 0;
    window->mini_drag = MINI_FRAME_NONE;
    window->mini_cursor = MINI_FRAME_NONE;
    window->controller.scene.mini_player_open = false;
}

bool linux_mini_event(NativeWindow *window, XEvent *event, bool *dirty) {
    MiniPlayer *mini = &window->mini;

    switch (event->type) {
    case ConfigureNotify:
        if (window->mini_width != event->xconfigure.width ||
            window->mini_height != event->xconfigure.height) {
            window->mini_width = event->xconfigure.width;
            window->mini_height = event->xconfigure.height;
            cairo_xlib_surface_set_size(window->mini_surface, window->mini_width, window->mini_height);
            round_mini(window);
            break;
        }
        return false;
    case ClientMessage:
        if ((Atom)event->xclient.data.l[0] == window->close) {
            return true;
        }
        return false;
    case EnterNotify:
        if (!mini->frame_dragging && event->xcrossing.mode == NotifyNormal) {
            *dirty |= mini_player_motion(mini, event->xcrossing.x, event->xcrossing.y);
        }
        return false;
    case MotionNotify:
        if (window->mini_drag) {
            mini_drag_window(window, &event->xmotion);
        } else {
            *dirty |= mini_player_motion(mini, event->xmotion.x, event->xmotion.y);
            mini_resize_cursor(window, mini_player_frame_hit(mini, event->xmotion.x, event->xmotion.y));
        }
        return false;
    case LeaveNotify:
        if (!mini->frame_dragging && event->xcrossing.mode == NotifyNormal) {
            *dirty |= mini_player_motion(mini, -1, -1);
        }
        return false;
    case ButtonPress:
        if (event->xbutton.button == Button1) {
            MiniFrameHit hit = mini_player_frame_hit(mini, event->xbutton.x, event->xbutton.y);

            if (hit) {
                mini_start_drag(window, hit, &event->xbutton);
            } else {
                mini_player_press(mini, event->xbutton.x, event->xbutton.y);
            }
        } else if (event->xbutton.button == Button4 || event->xbutton.button == Button5) {
            mini_player_scroll(mini, event->xbutton.button == Button4 ? -1 : 1);
        }
        break;
    case ButtonRelease:
        if (event->xbutton.button != Button1) {
            return false;
        }

        if (window->mini_drag) {
            window->mini_drag = MINI_FRAME_NONE;
            mini->frame_dragging = false;
            XUngrabPointer(window->display, event->xbutton.time);

            Window root, child;
            int root_x, root_y, x, y;
            unsigned mask;

            if (XQueryPointer(window->display, window->mini_handle, &root, &child, &root_x, &root_y,
                              &x, &y, &mask)) {
                mini_player_motion(mini, x, y);
                mini_resize_cursor(window, mini_player_frame_hit(mini, x, y));
            } else {
                mini_player_motion(mini, -1, -1);
            }
        } else if (mini_player_release(mini, event->xbutton.x, event->xbutton.y)) {
            return true;
        }

        break;
    case KeyPress: {
        SceneKey mapped;

        if (!linux_mapped_key(XLookupKeysym(&event->xkey, 0), &mapped)) {
            return false;
        }

        if (mapped == KEY_ENTER || mapped == KEY_SPACE) {
            if (window->mini_activation_key == event->xkey.keycode) {
                return false;
            }

            window->mini_activation_key = event->xkey.keycode;
        }

        if (mini_player_key(mini, mapped, (event->xkey.state & ShiftMask) != 0)) {
            return true;
        }

        break;
    }
    case KeyRelease:
        if (window->mini_activation_key == event->xkey.keycode) {
            window->mini_activation_key = 0;
        }
        return false;
    case FocusOut:
        window->mini_activation_key = 0;
        mini_player_blur(mini);
        break;
    case Expose:
        break;
    default:
        return false;
    }

    *dirty = true;
    return false;
}
