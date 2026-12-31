#define _GNU_SOURCE
#include "linux_backend_internal.h"
#include "linux_media.h"
#include "linux_wayland_internal.h"
#include "app.h"
#include "app_name.h"
#include "platform.h"

#include <cairo/cairo.h>
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int wl_notifications[2] = {-1, -1};
static WlApp *active_wl_app;

float linux_wl_view_scale(const WlApp *app) {
    const WlScaleState *sc = &app->main.scale;
    float display_scale = linux_wl_display_scale(sc->fractional_scale_120, sc->int_scale);
    int csd_h = linux_wl_csd_height(app);
    float content_h = (float)(sc->logical_h - csd_h) * display_scale;

    if (content_h < 1.0f) {
        content_h = 1.0f;
    }

    return scene_view_scale((float)sc->phys_w, content_h, display_scale,
                            ui_controller_zoom_percent(&app->controller));
}

void linux_wl_surface_to_scene(const WlApp *app, float sx, float sy, float *out_x, float *out_y) {
    const WlScaleState *sc = &app->main.scale;
    float display_scale = linux_wl_display_scale(sc->fractional_scale_120, sc->int_scale);
    float scale = linux_wl_view_scale(app);
    float ratio = scale > 0.0f ? display_scale / scale : 1.0f;
    int csd_h = linux_wl_csd_height(app);

    *out_x = sx * ratio;
    *out_y = (sy - (float)csd_h) * ratio;
}

static void on_main_xdg_surface_configure(void *data, struct xdg_surface *surface, uint32_t serial) {
    WlApp *app = data;
    WlMainWindow *win = &app->main;
    xdg_surface_ack_configure(surface, serial);

    int width = win->pending_width > 0 ? win->pending_width : 1280;
    int height = win->pending_height > 0 ? win->pending_height : 800;

    win->fullscreen = win->pending_fullscreen;
    win->maximized = win->pending_maximized;
    win->focused = win->pending_activated;

    if (!win->fullscreen && win->lyrics_fullscreen && win->configured) {
        win->lyrics_fullscreen = false;
        app->controller.scene.lyrics_fullscreen = false;
    }

    linux_wl_scale_update_metrics(&win->scale, width, height);
    win->configured = true;
    app->dirty = true;
}

static const struct xdg_surface_listener main_xdg_surface_listener = {
    .configure = on_main_xdg_surface_configure,
};

static void on_main_toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width,
                                       int32_t height, struct wl_array *states) {
    (void)toplevel;
    WlApp *app = data;
    WlMainWindow *win = &app->main;
    win->pending_width = width;
    win->pending_height = height;
    win->pending_fullscreen = false;
    win->pending_maximized = false;
    win->pending_activated = false;

    uint32_t *state;
    wl_array_for_each(state, states) {
        if (*state == XDG_TOPLEVEL_STATE_FULLSCREEN) {
            win->pending_fullscreen = true;
        } else if (*state == XDG_TOPLEVEL_STATE_MAXIMIZED) {
            win->pending_maximized = true;
        } else if (*state == XDG_TOPLEVEL_STATE_ACTIVATED) {
            win->pending_activated = true;
        }
    }
}

static void on_main_toplevel_close(void *data, struct xdg_toplevel *toplevel) {
    (void)toplevel;
    WlApp *app = data;
    app->running = false;
}

static void on_main_toplevel_configure_bounds(void *data, struct xdg_toplevel *toplevel, int32_t width,
                                              int32_t height) {
    (void)data;
    (void)toplevel;
    (void)width;
    (void)height;
}

static void on_main_toplevel_wm_capabilities(void *data, struct xdg_toplevel *toplevel,
                                             struct wl_array *capabilities) {
    (void)data;
    (void)toplevel;
    (void)capabilities;
}

static const struct xdg_toplevel_listener main_toplevel_listener = {
    .configure = on_main_toplevel_configure,
    .close = on_main_toplevel_close,
    .configure_bounds = on_main_toplevel_configure_bounds,
    .wm_capabilities = on_main_toplevel_wm_capabilities,
};

static void on_main_decoration_configure(void *data, struct zxdg_toplevel_decoration_v1 *decoration,
                                         uint32_t mode) {
    (void)decoration;
    WlApp *app = data;
    app->main.decoration_known = true;
    app->main.csd = mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE;
    app->dirty = true;
}

static const struct zxdg_toplevel_decoration_v1_listener main_decoration_listener = {
    .configure = on_main_decoration_configure,
};

static void on_activation_token_done(void *data, struct xdg_activation_token_v1 *token, const char *str) {
    WlApp *app = data;

    if (app->globals.activation && app->main.surface && str && str[0]) {
        xdg_activation_v1_activate(app->globals.activation, str, app->main.surface);
    }

    if (app->main.activation_token == token) {
        app->main.activation_token = NULL;
    }

    xdg_activation_token_v1_destroy(token);
}

static const struct xdg_activation_token_v1_listener activation_token_listener = {
    .done = on_activation_token_done,
};

static void on_frame_done(void *data, struct wl_callback *callback, uint32_t time) {
    (void)time;
    WlApp *app = data;

    if (app->main.frame_callback == callback) {
        app->main.frame_callback = NULL;
    }

    wl_callback_destroy(callback);
    app->main.frame_pending = false;
    app->main.frame_arrived = true;

    if (app->controller.scene.animating) {
        app->dirty = true;
    }
}

static const struct wl_callback_listener frame_listener = {
    .done = on_frame_done,
};

static void schedule_frame_callback(WlApp *app) {
    WlMainWindow *win = &app->main;

    if (!win->surface || win->frame_pending) {
        return;
    }

    win->frame_callback = wl_surface_frame(win->surface);
    wl_callback_add_listener(win->frame_callback, &frame_listener, app);
    win->frame_pending = true;
}

static unsigned main_frame_divisor(const WlApp *app) {
    const WlMainWindow *win = &app->main;
    uint64_t period_ns = ui_controller_frame_interval_ns(&app->controller);
    uint64_t vblanks = (period_ns * (uint64_t)win->scale.refresh_hz + 500000000ULL) / 1000000000ULL;
    return vblanks > 0 ? (unsigned)vblanks : 1;
}

static void draw_main(WlApp *app) {
    WlMainWindow *win = &app->main;

    if (!win->surface || !win->configured) {
        return;
    }

    WlScaleState *sc = &win->scale;
    WlShmSlot *slot =
        linux_wl_shm_acquire(app->globals.shm, &win->shm, sc->phys_w, sc->phys_h, WL_SHM_FORMAT_XRGB8888);

    if (!slot) {
        return;
    }

    int stride = cairo_format_stride_for_width(CAIRO_FORMAT_RGB24, sc->phys_w);
    cairo_surface_t *surface =
        cairo_image_surface_create_for_data(slot->data, CAIRO_FORMAT_RGB24, sc->phys_w, sc->phys_h, stride);
    cairo_t *paint = cairo_create(surface);

    float display_scale = linux_wl_display_scale(sc->fractional_scale_120, sc->int_scale);
    int csd_h = linux_wl_csd_height(app);

    if (csd_h > 0) {
        linux_wl_csd_draw(app, paint, (float)sc->logical_w, display_scale);
    }

    float scale = linux_wl_view_scale(app);
    float content_y = (float)csd_h * display_scale;
    float content_h = (float)sc->phys_h - content_y;

    if (content_h < 1.0f) {
        content_h = 1.0f;
    }

    cairo_save(paint);
    cairo_translate(paint, 0.0, content_y);
    cairo_rectangle(paint, 0.0, 0.0, (double)sc->phys_w, (double)content_h);
    cairo_clip(paint);
    cairo_scale(paint, scale, scale);

    Canvas canvas;
    linux_canvas_begin(&app->backend, paint, &canvas);
    ui_controller_draw(&app->controller, (float)sc->phys_w / scale, content_h / scale, &canvas);
    linux_media_update(app->controller.snapshot);
    linux_canvas_end(&app->backend);
    cairo_restore(paint);

    cairo_destroy(paint);
    cairo_surface_flush(surface);
    cairo_surface_destroy(surface);

    linux_wl_scale_commit_surface(app, sc, true);

    if (app->controller.scene.animating && !win->frame_pending) {
        schedule_frame_callback(app);
    }

    slot->busy = true;
    wl_surface_attach(win->surface, slot->buffer, 0, 0);

    if (app->globals.compositor_version >= 4) {
        wl_surface_damage_buffer(win->surface, 0, 0, sc->phys_w, sc->phys_h);
    } else {
        wl_surface_damage(win->surface, 0, 0, sc->logical_w, sc->logical_h);
    }

    wl_surface_commit(win->surface);
    app->dirty = false;
}

static void request_raise(WlApp *app) {
    WlMainWindow *win = &app->main;

    if (!app->globals.activation || !win->surface) {
        return;
    }

    if (win->activation_token) {
        xdg_activation_token_v1_destroy(win->activation_token);
        win->activation_token = NULL;
    }

    win->activation_token = xdg_activation_v1_get_activation_token(app->globals.activation);

    if (!win->activation_token) {
        return;
    }

    xdg_activation_token_v1_add_listener(win->activation_token, &activation_token_listener, app);
    xdg_activation_token_v1_set_app_id(win->activation_token, "native-spotify");
    xdg_activation_token_v1_commit(win->activation_token);
}

void linux_wl_wake(void) {
    if (wl_notifications[1] >= 0) {
        ssize_t count = write(wl_notifications[1], "!", 1);
        (void)count;
    }
}

void linux_wl_paste_engine_key(void) {
    if (!active_wl_app) {
        return;
    }

    linux_wl_request_paste(active_wl_app, true);
}

static void destroy_app(WlApp *app) {
    WlMainWindow *win = &app->main;
    active_wl_app = NULL;
    linux_wl_mini_close(app);
    linux_wl_destroy_toplevel_icon(app);
    linux_wl_input_destroy(app);

    if (win->frame_callback) {
        wl_callback_destroy(win->frame_callback);
    }

    if (win->activation_token) {
        xdg_activation_token_v1_destroy(win->activation_token);
    }

    linux_canvas_destroy(&app->backend);
    linux_wl_shm_destroy_pool(&win->shm);
    linux_wl_scale_destroy(&win->scale);

    if (win->decoration) {
        zxdg_toplevel_decoration_v1_destroy(win->decoration);
    }

    if (win->toplevel) {
        xdg_toplevel_destroy(win->toplevel);
    }

    if (win->xdg_surface) {
        xdg_surface_destroy(win->xdg_surface);
    }

    if (win->surface) {
        wl_surface_destroy(win->surface);
    }

    linux_wl_registry_destroy(app);

    if (app->display) {
        wl_display_disconnect(app->display);
    }

    if (wl_notifications[0] >= 0) {
        close(wl_notifications[0]);
        wl_notifications[0] = -1;
    }

    if (wl_notifications[1] >= 0) {
        close(wl_notifications[1]);
        wl_notifications[1] = -1;
    }

    ui_controller_destroy(&app->controller);
    free(app);
}

static bool wait_for_initial_configure(WlApp *app) {
    uint64_t deadline = linux_milliseconds() + 2000;
    int wl_fd = wl_display_get_fd(app->display);

    while (!app->main.configured) {
        if (wl_display_dispatch_pending(app->display) < 0) {
            return false;
        }

        if (app->main.configured) {
            return true;
        }

        while (wl_display_prepare_read(app->display) != 0) {
            if (wl_display_dispatch_pending(app->display) < 0) {
                return false;
            }
        }

        if (wl_display_flush(app->display) < 0 && errno != EAGAIN) {
            wl_display_cancel_read(app->display);
            return false;
        }

        uint64_t now = linux_milliseconds();

        if (now >= deadline) {
            wl_display_cancel_read(app->display);
            return false;
        }

        struct pollfd pfd = {wl_fd, POLLIN, 0};
        int ready = poll(&pfd, 1, (int)(deadline - now));

        if (ready > 0 && (pfd.revents & POLLIN)) {
            if (wl_display_read_events(app->display) < 0) {
                return false;
            }
        } else {
            wl_display_cancel_read(app->display);

            if (ready <= 0 && errno != EINTR) {
                return false;
            }
        }
    }

    return true;
}

int linux_wl_run(bool smoke_test, bool *connected_out) {
    if (connected_out) {
        *connected_out = false;
    }

    setlocale(LC_CTYPE, "");
    signal(SIGPIPE, SIG_IGN);

    struct wl_display *display = wl_display_connect(NULL);

    if (!display) {
        return 1;
    }

    WlApp *app = calloc(1, sizeof(*app));

    if (!app) {
        wl_display_disconnect(display);
        return 1;
    }

    app->display = display;
    app->kbd.repeat_fd = -1;
    app->clip.paste_fd = -1;
    app->running = true;
    app->dirty = true;
    ui_controller_init(&app->controller, linux_milliseconds());

    if (pipe(wl_notifications) != 0) {
        destroy_app(app);
        return 1;
    }

    fcntl(wl_notifications[0], F_SETFD, FD_CLOEXEC);
    fcntl(wl_notifications[1], F_SETFD, FD_CLOEXEC);
    fcntl(wl_notifications[0], F_SETFL, O_NONBLOCK);
    fcntl(wl_notifications[1], F_SETFL, O_NONBLOCK);

    linux_wl_registry_init(app);

    if (!app->globals.compositor || !app->globals.shm || !app->globals.wm_base) {
        destroy_app(app);
        return 1;
    }

    if (connected_out) {
        *connected_out = true;
    }

    linux_load_font();
    active_wl_app = app;

    WlMainWindow *win = &app->main;
    win->surface = wl_compositor_create_surface(app->globals.compositor);

    if (!win->surface) {
        destroy_app(app);
        return 1;
    }

    linux_wl_scale_init(app, &win->scale, win->surface, 1280, 800);
    win->xdg_surface = xdg_wm_base_get_xdg_surface(app->globals.wm_base, win->surface);
    xdg_surface_add_listener(win->xdg_surface, &main_xdg_surface_listener, app);

    win->toplevel = xdg_surface_get_toplevel(win->xdg_surface);
    xdg_toplevel_add_listener(win->toplevel, &main_toplevel_listener, app);
    xdg_toplevel_set_title(win->toplevel, NATIVE_APP_NAME);
    xdg_toplevel_set_app_id(win->toplevel, "native-spotify");
    xdg_toplevel_set_min_size(win->toplevel, 960, 640);

    if (app->globals.decoration_manager) {
        win->decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(app->globals.decoration_manager,
                                                                             win->toplevel);
        zxdg_toplevel_decoration_v1_add_listener(win->decoration, &main_decoration_listener, app);
        zxdg_toplevel_decoration_v1_set_mode(win->decoration, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    } else {
        win->csd = true;
    }

    linux_wl_set_toplevel_icon(app);
    wl_surface_commit(win->surface);

    if (!wait_for_initial_configure(app)) {
        linux_wl_scale_update_metrics(&win->scale, 1280, 800);
        win->configured = true;
    }

    draw_main(app);
    wl_display_roundtrip(app->display);
    puts("first paint complete");
    fflush(stdout);

    if (smoke_test && getenv("NATIVE_WL_SMOKE_MINI")) {
        linux_wl_mini_open(app);
        wl_display_roundtrip(app->display);
        wl_display_roundtrip(app->display);

        if (app->mini.configured) {
            linux_wl_mini_draw(app);
            wl_display_roundtrip(app->display);
        }

        linux_wl_mini_close(app);
        wl_display_roundtrip(app->display);
        puts("mini paint complete");
        fflush(stdout);
    }

    if (!smoke_test) {
        linux_media_start();
        linux_media_update(app->controller.snapshot);
        app_action(ACTION_RESTORE);
    }

    app->running = !smoke_test;
    int wl_fd = wl_display_get_fd(app->display);

    while (app->running) {
        if (wl_display_dispatch_pending(app->display) < 0) {
            break;
        }

        if (win->scale.scale_dirty) {
            app->dirty = true;
        }

        if (app->mini.surface && app->mini.scale.scale_dirty) {
            app->mini.dirty = true;
        }

        if (win->lyrics_fullscreen != app->controller.scene.lyrics_fullscreen) {
            win->lyrics_fullscreen = app->controller.scene.lyrics_fullscreen;

            if (win->lyrics_fullscreen) {
                xdg_toplevel_set_fullscreen(win->toplevel, NULL);
            } else {
                xdg_toplevel_unset_fullscreen(win->toplevel);
            }

            app->dirty = true;
        }

        if (linux_media_take_raise()) {
            request_raise(app);
        }

        if (app->running && app->controller.scene.mini_player_open != (app->mini.surface != NULL)) {
            if (app->mini.surface) {
                linux_wl_mini_close(app);
            } else {
                linux_wl_mini_open(app);
            }

            app->dirty = true;
        }

        int sync_timeout = app_tick(true);
        char drain[64];

        if (read(wl_notifications[0], drain, sizeof(drain)) > 0) {
            app->dirty = true;

            if (app->mini.surface) {
                app->mini.dirty = true;
            }
        }

        ui_controller_set_refresh_rate(&app->controller, (unsigned)win->scale.refresh_hz);

        uint64_t now = linux_milliseconds();
        linux_wl_check_paste_timeout(app, now);

        bool animating = app->controller.scene.animating;

        if (!animating) {
            win->frame_phase = 0;

            if (win->frame_arrived) {
                win->frame_arrived = false;
            }
        } else if (win->frame_arrived) {
            win->frame_arrived = false;
            unsigned divisor = main_frame_divisor(app);

            if (++win->frame_phase > divisor) {
                win->frame_phase = divisor;
            }

            if (win->frame_phase == divisor) {
                win->frame_phase = 0;
                ui_controller_tick(&app->controller, now);
                app->dirty = true;
                linux_wl_sync_main_cursor(app);
            } else {
                schedule_frame_callback(app);
                wl_surface_commit(win->surface);
            }
        } else if (!win->frame_pending) {
            if (app->dirty) {
                ui_controller_tick(&app->controller, now);
                app->dirty = true;
                linux_wl_sync_main_cursor(app);
            } else {
                schedule_frame_callback(app);
                wl_surface_commit(win->surface);
            }
        }

        animating = app->controller.scene.animating;

        if (app->dirty && (!animating || !win->frame_pending)) {
            draw_main(app);
        }

        if (app->mini.dirty && app->mini.surface && app->mini.configured) {
            linux_wl_mini_draw(app);
        }

        if (!app->running) {
            break;
        }

        while (wl_display_prepare_read(app->display) != 0) {
            if (wl_display_dispatch_pending(app->display) < 0) {
                app->running = false;
                break;
            }
        }

        if (!app->running) {
            break;
        }

        if (wl_display_flush(app->display) < 0 && errno != EAGAIN) {
            wl_display_cancel_read(app->display);
            break;
        }

        struct pollfd fds[4];
        nfds_t nfds = 0;
        int idx_wl = (int)nfds;
        fds[nfds++] = (struct pollfd){wl_fd, POLLIN, 0};
        int idx_notify = (int)nfds;
        fds[nfds++] = (struct pollfd){wl_notifications[0], POLLIN, 0};
        int idx_repeat = -1;
        int idx_paste = -1;

        if (app->kbd.repeat_fd >= 0 && app->kbd.repeat_active) {
            idx_repeat = (int)nfds;
            fds[nfds++] = (struct pollfd){app->kbd.repeat_fd, POLLIN, 0};
        }

        if (app->clip.paste_fd >= 0) {
            idx_paste = (int)nfds;
            fds[nfds++] = (struct pollfd){app->clip.paste_fd, POLLIN, 0};
        }

        struct timespec timeout = {0};
        const struct timespec *timeout_ptr = NULL;

        if (sync_timeout >= 0) {
            timeout.tv_sec = sync_timeout / 1000;
            timeout.tv_nsec = (long)(sync_timeout % 1000) * 1000000L;
            timeout_ptr = &timeout;
        }

        if (app->clip.paste_fd >= 0 && (!timeout_ptr || timeout.tv_sec > 0 ||
                                        timeout.tv_nsec > 100000000L)) {
            timeout.tv_sec = 0;
            timeout.tv_nsec = 100000000L;
            timeout_ptr = &timeout;
        }

        int ready = ppoll(fds, nfds, timeout_ptr, NULL);

        if (ready < 0) {
            wl_display_cancel_read(app->display);

            if (errno == EINTR) {
                continue;
            }

            break;
        }

        if (fds[idx_wl].revents & (POLLERR | POLLHUP)) {
            wl_display_cancel_read(app->display);
            break;
        }

        if (fds[idx_wl].revents & POLLIN) {
            if (wl_display_read_events(app->display) < 0) {
                break;
            }
        } else {
            wl_display_cancel_read(app->display);
        }

        (void)idx_notify;

        if (idx_repeat >= 0 && (fds[idx_repeat].revents & POLLIN)) {
            linux_wl_handle_repeat_timer(app);
        }

        if (idx_paste >= 0 && (fds[idx_paste].revents & (POLLIN | POLLHUP | POLLERR))) {
            linux_wl_handle_paste_fd(app);
        }
    }

    if (!smoke_test) {
        linux_wl_mini_close(app);
        linux_media_stop();
        app_shutdown();
        destroy_app(app);
        exit(0);
    }

    destroy_app(app);
    return 0;
}
