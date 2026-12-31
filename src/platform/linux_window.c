#define _GNU_SOURCE
#include "linux_backend_internal.h"
#include "linux_window_internal.h"
#include "app.h"
#include "app_name.h"
#include "linux_media.h"
#include "platform.h"
#include "ui.h"

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xresource.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/extensions/Xrandr.h>
#include <X11/keysym.h>
#include <cairo/cairo-xlib.h>
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static int notifications[2] = {-1, -1};

static NativeWindow *active_window;

// Matches what GTK and Chromium read on X11: Xft.dpi from the resource
// database, multiplied by an integer GDK_SCALE. Without either the display is
// treated as 96 DPI, and the persisted zoom setting is the user's control.
static float read_display_scale(Display *display) {
    float scale = 1.0f;
    const char *resources = XResourceManagerString(display);

    if (resources) {
        XrmInitialize();
        XrmDatabase database = XrmGetStringDatabase(resources);
        char *type = NULL;
        XrmValue value = {0};

        if (database && XrmGetResource(database, "Xft.dpi", "Xft.Dpi", &type, &value) && value.addr) {
            float dpi = strtof(value.addr, NULL);

            if (dpi >= 48.0f && dpi <= 480.0f) {
                scale = dpi / 96.0f;
            }
        }

        if (database) {
            XrmDestroyDatabase(database);
        }
    }

    const char *gdk_scale = getenv("GDK_SCALE");

    if (gdk_scale && gdk_scale[0]) {
        long factor = strtol(gdk_scale, NULL, 10);

        if (factor >= 1 && factor <= 4) {
            scale *= (float)factor;
        }
    }

    return scale;
}

float linux_view_scale(const NativeWindow *window) {
    return scene_view_scale((float)window->width, (float)window->height, window->display_scale,
                            ui_controller_zoom_percent(&window->controller));
}

static unsigned mode_refresh_hz(const XRRScreenResources *resources, RRMode id) {
    if (!resources) {
        return 60;
    }

    for (int i = 0; i < resources->nmode; ++i) {
        const XRRModeInfo *mode = &resources->modes[i];

        if (mode->id != id || !mode->hTotal || !mode->vTotal) {
            continue;
        }

        double hz = (double)mode->dotClock / ((double)mode->hTotal * (double)mode->vTotal);
        unsigned rounded = (unsigned)(hz + 0.5);

        if (rounded >= 24 && rounded <= 1000) {
            return rounded;
        }
    }

    return 60;
}

static unsigned read_x11_refresh_hz(NativeWindow *window) {
    Window root = RootWindow(window->display, DefaultScreen(window->display));
    XRRScreenResources *resources = XRRGetScreenResourcesCurrent(window->display, root);

    if (!resources) {
        return 60;
    }

    int wx = 0;
    int wy = 0;
    Window child = None;
    XTranslateCoordinates(window->display, window->handle, root, 0, 0, &wx, &wy, &child);
    long cx = (long)wx + window->width / 2;
    long cy = (long)wy + window->height / 2;
    unsigned chosen = 0;
    unsigned fallback = 60;

    for (int i = 0; i < resources->ncrtc; ++i) {
        XRRCrtcInfo *crtc = XRRGetCrtcInfo(window->display, resources, resources->crtcs[i]);

        if (!crtc) {
            continue;
        }

        if (crtc->mode != None) {
            unsigned hz = mode_refresh_hz(resources, crtc->mode);
            fallback = hz;

            if (cx >= crtc->x && cx < crtc->x + (long)crtc->width && cy >= crtc->y &&
                cy < crtc->y + (long)crtc->height) {
                chosen = hz;
            }
        }

        XRRFreeCrtcInfo(crtc);
    }

    XRRFreeScreenResources(resources);
    return chosen ? chosen : fallback;
}

static void update_x11_refresh(NativeWindow *window) {
    unsigned hz = read_x11_refresh_hz(window);

    if (window->refresh_hz != hz || window->controller.refresh_hz != hz) {
        window->refresh_hz = hz;
        ui_controller_set_refresh_rate(&window->controller, hz);
    }
}

static void draw(NativeWindow *window) {
    if (!window->buffer || cairo_image_surface_get_width(window->buffer) != window->width ||
        cairo_image_surface_get_height(window->buffer) != window->height) {
        if (window->buffer) {
            cairo_surface_destroy(window->buffer);
        }

        window->buffer = cairo_image_surface_create(CAIRO_FORMAT_RGB24, window->width, window->height);
    }

    cairo_t *paint = cairo_create(window->buffer);
    float scale = linux_view_scale(window);
    cairo_scale(paint, scale, scale);
    Canvas canvas;
    linux_canvas_begin(&window->backend, paint, &canvas);
    ui_controller_draw(&window->controller, window->width / scale, window->height / scale, &canvas);
    linux_media_update(window->controller.snapshot);
    linux_canvas_end(&window->backend);
    linux_input_focus(window);

    cairo_t *output = cairo_create(window->surface);
    cairo_set_source_surface(output, window->buffer, 0, 0);
    cairo_paint(output);
    cairo_destroy(output);
    cairo_destroy(paint);
    cairo_surface_flush(window->surface);
    XFlush(window->display);
}

void linux_x11_wake(void) {
    if (notifications[1] >= 0) {
        ssize_t count = write(notifications[1], "!", 1);
        (void)count;
    }
}

void linux_x11_paste_engine_key(void) {
    if (!active_window) {
        return;
    }

    XConvertSelection(active_window->display, active_window->clipboard, active_window->utf8,
                      active_window->key_paste, active_window->handle, CurrentTime);
    XFlush(active_window->display);
}

int linux_x11_run(bool smoke_test) {
    setlocale(LC_CTYPE, "");
    XSetLocaleModifiers("");
    linux_load_font();

    NativeWindow *window = calloc(1, sizeof(*window));

    if (!window) {
        return 1;
    }

    window->visible = true;
    ui_controller_init(&window->controller, linux_milliseconds());
    window->display = XOpenDisplay(NULL);

    if (!window->display) {
        fprintf(stderr, "No X11/XWayland display.\n");
        ui_controller_destroy(&window->controller);
        free(window);
        return 1;
    }

    window->display_scale = read_display_scale(window->display);
    window->width = (int)(1280 * window->display_scale + 0.5f);
    window->height = (int)(800 * window->display_scale + 0.5f);

    if (pipe(notifications)) {
        XCloseDisplay(window->display);
        ui_controller_destroy(&window->controller);
        free(window);
        return 1;
    }

    fcntl(notifications[0], F_SETFL, O_NONBLOCK);
    fcntl(notifications[1], F_SETFL, O_NONBLOCK);

    const int screen = DefaultScreen(window->display);
    window->handle = XCreateSimpleWindow(window->display, RootWindow(window->display, screen), 0, 0,
                                         (unsigned)window->width, (unsigned)window->height, 0, 0, 0);

    window->close = XInternAtom(window->display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(window->display, window->handle, &window->close, 1);
    XStoreName(window->display, window->handle, NATIVE_APP_NAME);
    XClassHint class_hint = {.res_name = "native_spotify", .res_class = NATIVE_APP_NAME};
    XSetClassHint(window->display, window->handle, &class_hint);
    XSizeHints hints = {.flags = PMinSize,
                        .min_width = (int)(960 * window->display_scale + 0.5f),
                        .min_height = (int)(640 * window->display_scale + 0.5f)};
    XSetWMNormalHints(window->display, window->handle, &hints);

    static const unsigned icon_sizes[] = {16, 32, 48, 128};
    size_t icon_words = 0;

    for (unsigned i = 0; i < sizeof(icon_sizes) / sizeof(icon_sizes[0]); ++i) {
        icon_words += 2 + (size_t)icon_sizes[i] * icon_sizes[i];
    }

    unsigned long *icon_prop = malloc(icon_words * sizeof(*icon_prop));

    if (icon_prop) {
        size_t pos = 0;

        for (unsigned i = 0; i < sizeof(icon_sizes) / sizeof(icon_sizes[0]); ++i) {
            unsigned side = icon_sizes[i];
            icon_prop[pos++] = side;
            icon_prop[pos++] = side;
            uint32_t *pixels = malloc((size_t)side * side * sizeof(*pixels));

            if (pixels) {
                canvas_brand_icon_pixels(side, pixels);

                for (size_t p = 0; p < (size_t)side * side; ++p) {
                    icon_prop[pos++] = (unsigned long)pixels[p];
                }

                free(pixels);
            } else {
                pos += (size_t)side * side;
            }
        }

        Atom net_wm_icon = XInternAtom(window->display, "_NET_WM_ICON", False);
        XChangeProperty(window->display, window->handle, net_wm_icon, XA_CARDINAL, 32, PropModeReplace,
                        (unsigned char *)icon_prop, (int)pos);
        free(icon_prop);
    }

    XIM method = XOpenIM(window->display, NULL, NULL, NULL);

    if (method) {
        window->input = XCreateIC(method, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow,
                                  window->handle, XNFocusWindow, window->handle, NULL);
    }

    long filter = 0;

    if (window->input) {
        XGetICValues(window->input, XNFilterEvents, &filter, NULL);
    }

    XSelectInput(window->display, window->handle,
                 ExposureMask | StructureNotifyMask | ButtonPressMask | ButtonReleaseMask |
                     PointerMotionMask | KeyPressMask | KeyReleaseMask | FocusChangeMask | LeaveWindowMask |
                     filter);

    XkbSetDetectableAutoRepeat(window->display, True, NULL);

    int xrandr_error = 0;

    if (XRRQueryExtension(window->display, &window->xrandr_event_base, &xrandr_error)) {
        XRRSelectInput(window->display, RootWindow(window->display, screen),
                       RRScreenChangeNotifyMask | RRCrtcChangeNotifyMask);
    }

    update_x11_refresh(window);

    window->clipboard = XInternAtom(window->display, "CLIPBOARD", False);
    window->utf8 = XInternAtom(window->display, "UTF8_STRING", False);
    window->targets = XInternAtom(window->display, "TARGETS", False);
    window->paste = XInternAtom(window->display, "NATIVE_PASTE", False);
    window->key_paste = XInternAtom(window->display, "NATIVE_KEY_PASTE", False);
    active_window = window;
    window->hand = XCreateFontCursor(window->display, XC_hand2);
    window->caret = XCreateFontCursor(window->display, XC_xterm);
    window->resize = XCreateFontCursor(window->display, XC_sb_h_double_arrow);
    // Cursor themes draw the X11 "circle" cursor as the not-allowed sign.
    window->not_allowed = XCreateFontCursor(window->display, XC_circle);

    static const char blank_bits[1] = {0};
    Pixmap blank = XCreateBitmapFromData(window->display, window->handle, blank_bits, 1, 1);
    XColor black = {0};
    window->blank = XCreatePixmapCursor(window->display, blank, blank, &black, &black, 0, 0);
    XFreePixmap(window->display, blank);
    window->applied_cursor = UI_CURSOR_ARROW;
    window->surface =
        cairo_xlib_surface_create(window->display, window->handle, DefaultVisual(window->display, screen),
                                  window->width, window->height);

    XMapWindow(window->display, window->handle);
    draw(window);
    XSync(window->display, False);
    puts("first paint complete");
    fflush(stdout);

    if (!smoke_test) {
        linux_media_start();
        linux_media_update(window->controller.snapshot);
        app_action(ACTION_RESTORE);
    }

    bool running = !smoke_test;
    uint64_t next_frame_ns = 0;

    while (running) {
        bool dirty = false;
        bool mini_dirty = false;

        while (XPending(window->display)) {
            XEvent event;
            XNextEvent(window->display, &event);

            if (window->xrandr_event_base && event.type == window->xrandr_event_base + RRScreenChangeNotify) {
                XRRUpdateConfiguration(&event);
                update_x11_refresh(window);
                dirty = true;
                continue;
            }

            if (window->xrandr_event_base && event.type == window->xrandr_event_base + RRNotify &&
                ((XRRNotifyEvent *)&event)->subtype == RRNotify_CrtcChange) {
                update_x11_refresh(window);
                dirty = true;
                continue;
            }

            if (window->mini_handle && event.xany.window == window->mini_handle) {
                if (linux_mini_event(window, &event, &mini_dirty)) {
                    linux_close_mini(window);
                    dirty = true;
                }

                continue;
            }

            if (event.xany.window != window->handle || XFilterEvent(&event, None)) {
                continue;
            }

            switch (event.type) {
            case MapNotify:
                window->visible = true;
                break;
            case UnmapNotify:
                window->visible = false;
                break;
            case Expose:
                dirty = true;
                break;
            case ConfigureNotify:
                window->width = event.xconfigure.width;
                window->height = event.xconfigure.height;
                cairo_xlib_surface_set_size(window->surface, window->width, window->height);
                update_x11_refresh(window);
                dirty = true;
                break;
            case ClientMessage:
                if ((Atom)event.xclient.data.l[0] == window->close) {
                    running = false;
                }
                break;
            case FocusIn:
                window->focused = true;
                linux_input_focus(window);
                break;
            case FocusOut:
                window->focused = false;
                window->space_down = false;
                linux_input_focus(window);
                break;
            case KeyRelease:
                if (XLookupKeysym(&event.xkey, 0) == XK_space) {
                    window->space_down = false;
                }
                break;
            case LeaveNotify:
                ui_controller_leave(&window->controller, linux_milliseconds());
                dirty = true;
                break;
            case ButtonPress: {
                float scale = linux_view_scale(window);
                float x = event.xbutton.x / scale;
                float y = event.xbutton.y / scale;
                bool wheel = event.xbutton.button == 4 || event.xbutton.button == 5;

                if (wheel && (event.xbutton.state & ControlMask)) {
                    ui_controller_zoom(&window->controller, event.xbutton.button == 4 ? 1 : -1);
                    dirty = true;
                    break;
                }

                if (wheel) {
                    ui_controller_scroll(&window->controller, x, y, event.xbutton.button == 4 ? -1 : 1,
                                         linux_milliseconds());
                }

                if (event.xbutton.button == 3) {
                    ui_controller_context_press(&window->controller, x, y);
                }

                if (event.xbutton.button == 1 &&
                    ui_controller_press(&window->controller, x, y, linux_milliseconds())) {
                    XGrabPointer(window->display, window->handle, False,
                                 PointerMotionMask | ButtonReleaseMask, GrabModeAsync, GrabModeAsync, None,
                                 None, event.xbutton.time);
                }

                linux_input_focus(window);
                dirty = true;
                break;
            }
            case ButtonRelease:
                if (event.xbutton.button == 1) {
                    float scale = linux_view_scale(window);
                    ui_controller_release(&window->controller, event.xbutton.x / scale,
                                          event.xbutton.y / scale, linux_milliseconds());
                    linux_copy_pending(window, event.xbutton.time);
                    XUngrabPointer(window->display, event.xbutton.time);
                    dirty = true;
                }
                break;
            case MotionNotify: {
                bool cursor_changed = false;
                float scale = linux_view_scale(window);
                bool changed =
                    ui_controller_motion(&window->controller, event.xmotion.x / scale,
                                         event.xmotion.y / scale, linux_milliseconds(), &cursor_changed);

                if (cursor_changed) {
                    linux_apply_cursor(window);
                }

                dirty = dirty || changed;
                break;
            }
            case KeyPress:
                linux_key(window, &event.xkey);
                linux_input_focus(window);
                dirty = true;
                break;
            case SelectionNotify:
                linux_paste(window, &event.xselection);
                dirty = true;
                break;
            case SelectionRequest:
                linux_respond_selection(window, &event.xselectionrequest);
                break;
            }
        }

        if (window->lyrics_fullscreen != window->controller.scene.lyrics_fullscreen) {
            window->lyrics_fullscreen = window->controller.scene.lyrics_fullscreen;
            XEvent request = {0};
            request.xclient.type = ClientMessage;
            request.xclient.window = window->handle;
            request.xclient.message_type = XInternAtom(window->display, "_NET_WM_STATE", False);
            request.xclient.format = 32;
            request.xclient.data.l[0] = window->lyrics_fullscreen ? 1 : 0;
            request.xclient.data.l[1] = (long)XInternAtom(window->display, "_NET_WM_STATE_FULLSCREEN", False);
            request.xclient.data.l[3] = 1;
            XSendEvent(window->display, DefaultRootWindow(window->display), False,
                       SubstructureRedirectMask | SubstructureNotifyMask, &request);
            XFlush(window->display);
            dirty = true;
        }

        if (linux_media_take_raise()) {
            XMapRaised(window->display, window->handle);
            XEvent active = {0};
            active.xclient.type = ClientMessage;
            active.xclient.window = window->handle;
            active.xclient.message_type = XInternAtom(window->display, "_NET_ACTIVE_WINDOW", False);
            active.xclient.format = 32;
            active.xclient.data.l[0] = 1;
            XSendEvent(window->display, DefaultRootWindow(window->display), False,
                       SubstructureRedirectMask | SubstructureNotifyMask, &active);
            XFlush(window->display);
        }

        if (running && window->controller.scene.mini_player_open != (window->mini_handle != None)) {
            if (window->mini_handle) {
                linux_close_mini(window);
            } else {
                linux_open_mini(window);
                mini_dirty = true;
            }

            dirty = true;
        }

        int sync_timeout = app_tick(window->visible || window->mini_handle != None);
        char drain[64];

        if (read(notifications[0], drain, sizeof(drain)) > 0) {
            dirty = true;
            mini_dirty = true;
        }

        uint64_t now_ns = platform_nanoseconds();
        bool animating = window->controller.scene.animating;

        if (!animating) {
            next_frame_ns = 0;
        }

        bool ticked = false;

        if (animating) {
            if (next_frame_ns == 0) {
                next_frame_ns = now_ns;
            }

            if (now_ns >= next_frame_ns) {
                ui_controller_tick(&window->controller, linux_milliseconds());
                dirty = true;
                ticked = true;

                if (ui_controller_cursor(&window->controller) != window->applied_cursor) {
                    linux_apply_cursor(window);
                }
            }
        }

        animating = window->controller.scene.animating;

        if (dirty && (!animating || ticked)) {
            uint64_t frame_start = platform_nanoseconds();
            draw(window);

            uint64_t period = ui_controller_frame_interval_ns(&window->controller);

            if (period == 0) {
                period = 16666667;
            }

            if (window->controller.scene.animating) {
                uint64_t base = next_frame_ns ? next_frame_ns : frame_start;
                next_frame_ns = base + period;

                if (next_frame_ns <= frame_start) {
                    next_frame_ns = frame_start + period;
                }
            } else {
                next_frame_ns = 0;
            }
        }

        if (mini_dirty && window->mini_handle) {
            linux_draw_mini(window);
        }

        if (!running) {
            break;
        }

        // NOTE: Cairo can pump X events into Xlib's queue while painting.
        if (XPending(window->display)) {
            continue;
        }

        struct pollfd descriptors[] = {{ConnectionNumber(window->display), POLLIN, 0},
                                       {notifications[0], POLLIN, 0}};
        struct timespec timeout = {0};
        const struct timespec *timeout_ptr = NULL;

        if (window->controller.scene.animating) {
            uint64_t wait_now = platform_nanoseconds();
            uint64_t wait_ns = next_frame_ns > wait_now ? next_frame_ns - wait_now : 0;

            if (sync_timeout >= 0 && wait_ns > (uint64_t)sync_timeout * 1000000ULL) {
                wait_ns = (uint64_t)sync_timeout * 1000000ULL;
            }

            timeout.tv_sec = (time_t)(wait_ns / 1000000000ULL);
            timeout.tv_nsec = (long)(wait_ns % 1000000000ULL);
            timeout_ptr = &timeout;
        } else if (sync_timeout >= 0) {
            timeout.tv_sec = sync_timeout / 1000;
            timeout.tv_nsec = (long)(sync_timeout % 1000) * 1000000L;
            timeout_ptr = &timeout;
        }

        if (ppoll(descriptors, 2, timeout_ptr, NULL) < 0 && errno != EINTR) {
            break;
        }
    }

    if (window->mini_handle) {
        linux_close_mini(window);
    }

    if (!smoke_test) {
        linux_media_stop();
        app_shutdown();
        ui_controller_destroy(&window->controller);
        free(window);
        exit(0);
    }

    if (window->input) {
        XDestroyIC(window->input);
    }

    if (method) {
        XCloseIM(method);
    }

    active_window = NULL;
    linux_canvas_destroy(&window->backend);
    cairo_surface_destroy(window->surface);
    cairo_surface_destroy(window->buffer);
    XDestroyWindow(window->display, window->handle);
    XCloseDisplay(window->display);
    close(notifications[0]);
    close(notifications[1]);
    ui_controller_destroy(&window->controller);
    free(window);

    return 0;
}
