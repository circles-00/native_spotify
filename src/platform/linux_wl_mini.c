#define _POSIX_C_SOURCE 200809L
#include "linux_keys.h"
#include "linux_wayland_internal.h"
#include "app_name.h"

#include <cairo/cairo.h>

static uint32_t mini_resize_edge(MiniFrameHit hit) {
    uint32_t edge = XDG_TOPLEVEL_RESIZE_EDGE_NONE;

    if (hit & MINI_FRAME_TOP) {
        edge |= XDG_TOPLEVEL_RESIZE_EDGE_TOP;
    }

    if (hit & MINI_FRAME_BOTTOM) {
        edge |= XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM;
    }

    if (hit & MINI_FRAME_LEFT) {
        edge |= XDG_TOPLEVEL_RESIZE_EDGE_LEFT;
    }

    if (hit & MINI_FRAME_RIGHT) {
        edge |= XDG_TOPLEVEL_RESIZE_EDGE_RIGHT;
    }

    return edge;
}

static WlCursorKind mini_frame_cursor(MiniFrameHit hit) {
    switch ((unsigned)hit) {
    case MINI_FRAME_LEFT:
        return WL_CURSOR_W_RESIZE;
    case MINI_FRAME_RIGHT:
        return WL_CURSOR_E_RESIZE;
    case MINI_FRAME_TOP:
        return WL_CURSOR_N_RESIZE;
    case MINI_FRAME_BOTTOM:
        return WL_CURSOR_S_RESIZE;
    case MINI_FRAME_TOP | MINI_FRAME_LEFT:
        return WL_CURSOR_NW_RESIZE;
    case MINI_FRAME_TOP | MINI_FRAME_RIGHT:
        return WL_CURSOR_NE_RESIZE;
    case MINI_FRAME_BOTTOM | MINI_FRAME_LEFT:
        return WL_CURSOR_SW_RESIZE;
    case MINI_FRAME_BOTTOM | MINI_FRAME_RIGHT:
        return WL_CURSOR_SE_RESIZE;
    case MINI_FRAME_MOVE:
        return WL_CURSOR_MOVE;
    default:
        return WL_CURSOR_DEFAULT;
    }
}

static void on_mini_xdg_surface_configure(void *data, struct xdg_surface *surface, uint32_t serial) {
    WlApp *app = data;
    WlMiniWindow *mini = &app->mini;
    xdg_surface_ack_configure(surface, serial);

    int width = mini->pending_width > 0 ? mini->pending_width : MINI_WIDTH;
    int height = mini->pending_height > 0 ? mini->pending_height : MINI_HEIGHT;

    if (width < MINI_MIN_WIDTH) {
        width = MINI_MIN_WIDTH;
    }

    if (height < MINI_MIN_HEIGHT) {
        height = MINI_MIN_HEIGHT;
    }

    linux_wl_scale_update_metrics(&mini->scale, width, height);
    mini->player.width = width;
    mini->player.height = height;
    mini->configured = true;
    mini->dirty = true;
}

static const struct xdg_surface_listener mini_xdg_surface_listener = {
    .configure = on_mini_xdg_surface_configure,
};

static void on_mini_toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width,
                                       int32_t height, struct wl_array *states) {
    (void)toplevel;
    (void)states;
    WlApp *app = data;
    app->mini.pending_width = width;
    app->mini.pending_height = height;
}

static void on_mini_toplevel_close(void *data, struct xdg_toplevel *toplevel) {
    (void)toplevel;
    WlApp *app = data;
    app->controller.scene.mini_player_open = false;
    app->dirty = true;
}

static void on_mini_toplevel_configure_bounds(void *data, struct xdg_toplevel *toplevel, int32_t width,
                                              int32_t height) {
    (void)data;
    (void)toplevel;
    (void)width;
    (void)height;
}

static void on_mini_toplevel_wm_capabilities(void *data, struct xdg_toplevel *toplevel,
                                             struct wl_array *capabilities) {
    (void)data;
    (void)toplevel;
    (void)capabilities;
}

static const struct xdg_toplevel_listener mini_toplevel_listener = {
    .configure = on_mini_toplevel_configure,
    .close = on_mini_toplevel_close,
    .configure_bounds = on_mini_toplevel_configure_bounds,
    .wm_capabilities = on_mini_toplevel_wm_capabilities,
};

static void on_mini_decoration_configure(void *data, struct zxdg_toplevel_decoration_v1 *decoration,
                                         uint32_t mode) {
    (void)data;
    (void)decoration;
    (void)mode;
}

static const struct zxdg_toplevel_decoration_v1_listener mini_decoration_listener = {
    .configure = on_mini_decoration_configure,
};

static void clip_rounded(cairo_t *paint, double width, double height, double radius) {
    static const double half_pi = 1.5707963267948966;
    static const double pi = 3.1415926535897932;
    static const double three_half_pi = 4.7123889803846899;

    if (radius * 2.0 > width) {
        radius = width * 0.5;
    }

    if (radius * 2.0 > height) {
        radius = height * 0.5;
    }

    cairo_new_sub_path(paint);
    cairo_arc(paint, width - radius, radius, radius, -half_pi, 0.0);
    cairo_arc(paint, width - radius, height - radius, radius, 0.0, half_pi);
    cairo_arc(paint, radius, height - radius, radius, half_pi, pi);
    cairo_arc(paint, radius, radius, radius, pi, three_half_pi);
    cairo_close_path(paint);
    cairo_clip(paint);
}

void linux_wl_mini_open(WlApp *app) {
    WlMiniWindow *mini = &app->mini;

    if (mini->surface || !app->globals.compositor || !app->globals.wm_base) {
        return;
    }

    if (!mini_player_init(&mini->player)) {
        app->controller.scene.mini_player_open = false;
        return;
    }

    mini->surface = wl_compositor_create_surface(app->globals.compositor);

    if (!mini->surface) {
        mini_player_destroy(&mini->player);
        app->controller.scene.mini_player_open = false;
        return;
    }

    linux_wl_scale_init(app, &mini->scale, mini->surface, MINI_WIDTH, MINI_HEIGHT);
    mini->player.width = MINI_WIDTH;
    mini->player.height = MINI_HEIGHT;
    mini->pending_width = MINI_WIDTH;
    mini->pending_height = MINI_HEIGHT;
    mini->configured = false;
    mini->dirty = false;

    mini->xdg_surface = xdg_wm_base_get_xdg_surface(app->globals.wm_base, mini->surface);
    xdg_surface_add_listener(mini->xdg_surface, &mini_xdg_surface_listener, app);

    mini->toplevel = xdg_surface_get_toplevel(mini->xdg_surface);
    xdg_toplevel_add_listener(mini->toplevel, &mini_toplevel_listener, app);
    xdg_toplevel_set_title(mini->toplevel, NATIVE_APP_NAME);
    xdg_toplevel_set_app_id(mini->toplevel, "native-spotify");
    xdg_toplevel_set_min_size(mini->toplevel, MINI_MIN_WIDTH, MINI_MIN_HEIGHT);

    if (app->main.toplevel) {
        xdg_toplevel_set_parent(mini->toplevel, app->main.toplevel);
    }

    if (app->globals.decoration_manager) {
        mini->decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(app->globals.decoration_manager,
                                                                              mini->toplevel);
        zxdg_toplevel_decoration_v1_add_listener(mini->decoration, &mini_decoration_listener, app);
        zxdg_toplevel_decoration_v1_set_mode(mini->decoration, ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
    }

    wl_surface_commit(mini->surface);
}

void linux_wl_mini_close(WlApp *app) {
    WlMiniWindow *mini = &app->mini;

    if (!mini->surface) {
        return;
    }

    if (app->ptr.surface == mini->surface) {
        app->ptr.surface = NULL;
    }

    if (app->kbd.surface == mini->surface) {
        app->kbd.surface = NULL;
    }

    mini_player_destroy(&mini->player);
    linux_canvas_destroy(&mini->backend);
    mini->backend = (LinuxCanvas){0};
    linux_wl_shm_destroy_pool(&mini->shm);
    linux_wl_scale_destroy(&mini->scale);

    if (mini->decoration) {
        zxdg_toplevel_decoration_v1_destroy(mini->decoration);
        mini->decoration = NULL;
    }

    if (mini->toplevel) {
        xdg_toplevel_destroy(mini->toplevel);
        mini->toplevel = NULL;
    }

    if (mini->xdg_surface) {
        xdg_surface_destroy(mini->xdg_surface);
        mini->xdg_surface = NULL;
    }

    wl_surface_destroy(mini->surface);
    mini->surface = NULL;
    mini->configured = false;
    mini->dirty = false;
    app->kbd.mini_activation_key = 0;
    app->controller.scene.mini_player_open = false;
}

void linux_wl_mini_draw(WlApp *app) {
    WlMiniWindow *mini = &app->mini;

    if (!mini->surface || !mini->configured) {
        return;
    }

    WlScaleState *sc = &mini->scale;
    WlShmSlot *slot =
        linux_wl_shm_acquire(app->globals.shm, &mini->shm, sc->phys_w, sc->phys_h, WL_SHM_FORMAT_ARGB8888);

    if (!slot) {
        return;
    }

    int stride = cairo_format_stride_for_width(CAIRO_FORMAT_ARGB32, sc->phys_w);
    cairo_surface_t *surface =
        cairo_image_surface_create_for_data(slot->data, CAIRO_FORMAT_ARGB32, sc->phys_w, sc->phys_h, stride);
    cairo_t *paint = cairo_create(surface);

    cairo_save(paint);
    cairo_set_operator(paint, CAIRO_OPERATOR_CLEAR);
    cairo_paint(paint);
    cairo_restore(paint);

    float scale = linux_wl_display_scale(sc->fractional_scale_120, sc->int_scale);
    cairo_scale(paint, scale, scale);
    clip_rounded(paint, (double)sc->logical_w, (double)sc->logical_h, (double)MINI_CORNER_RADIUS);

    Canvas canvas;
    linux_canvas_begin(&mini->backend, paint, &canvas);
    mini_player_draw(&mini->player, &canvas, sc->logical_w, sc->logical_h);
    linux_canvas_end(&mini->backend);

    cairo_destroy(paint);
    cairo_surface_flush(surface);
    cairo_surface_destroy(surface);

    linux_wl_scale_commit_surface(app, sc, false);
    slot->busy = true;
    wl_surface_attach(mini->surface, slot->buffer, 0, 0);

    if (app->globals.compositor_version >= 4) {
        wl_surface_damage_buffer(mini->surface, 0, 0, sc->phys_w, sc->phys_h);
    } else {
        wl_surface_damage(mini->surface, 0, 0, sc->logical_w, sc->logical_h);
    }

    wl_surface_commit(mini->surface);
    mini->dirty = false;
}

void linux_wl_mini_pointer_motion(WlApp *app, float x, float y) {
    WlMiniWindow *mini = &app->mini;

    if (!mini->surface) {
        return;
    }

    mini->dirty |= mini_player_motion(&mini->player, x, y);
    MiniFrameHit hit = mini_player_frame_hit(&mini->player, x, y);
    WlCursorKind cursor = hit != MINI_FRAME_NONE ? mini_frame_cursor(hit) : WL_CURSOR_DEFAULT;

    if (cursor != app->ptr.applied_cursor) {
        linux_wl_apply_cursor(app, cursor);
    }
}

void linux_wl_mini_pointer_leave(WlApp *app) {
    WlMiniWindow *mini = &app->mini;

    if (!mini->surface) {
        return;
    }

    mini->dirty |= mini_player_motion(&mini->player, -1.0f, -1.0f);
}

void linux_wl_mini_pointer_button(WlApp *app, uint32_t button, uint32_t state, uint32_t serial) {
    WlMiniWindow *mini = &app->mini;

    if (!mini->surface || button != WL_BTN_LEFT) {
        return;
    }

    if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
        MiniFrameHit hit = mini_player_frame_hit(&mini->player, app->ptr.x, app->ptr.y);

        if (hit == MINI_FRAME_MOVE && mini->toplevel && app->globals.seat) {
            xdg_toplevel_move(mini->toplevel, app->globals.seat, serial);
            return;
        }

        if (hit != MINI_FRAME_NONE && mini->toplevel && app->globals.seat) {
            uint32_t edge = mini_resize_edge(hit);

            if (edge != XDG_TOPLEVEL_RESIZE_EDGE_NONE) {
                xdg_toplevel_resize(mini->toplevel, app->globals.seat, serial, edge);
                return;
            }
        }

        mini_player_press(&mini->player, app->ptr.x, app->ptr.y);
        mini->dirty = true;
    } else {
        if (mini_player_release(&mini->player, app->ptr.x, app->ptr.y)) {
            app->controller.scene.mini_player_open = false;
            app->dirty = true;
            return;
        }

        mini->dirty = true;
    }
}

void linux_wl_mini_pointer_scroll(WlApp *app, int direction) {
    WlMiniWindow *mini = &app->mini;

    if (!mini->surface) {
        return;
    }

    mini_player_scroll(&mini->player, direction);
    mini->dirty = true;
}

void linux_wl_mini_key(WlApp *app, uint32_t keycode, xkb_keysym_t sym, bool shift, bool pressed) {
    WlMiniWindow *mini = &app->mini;

    if (!mini->surface) {
        return;
    }

    if (!pressed) {
        if (app->kbd.mini_activation_key == keycode) {
            app->kbd.mini_activation_key = 0;
        }

        return;
    }

    SceneKey mapped;

    if (!linux_keysym_mapped((uint32_t)sym, &mapped)) {
        return;
    }

    if (mapped == KEY_ENTER || mapped == KEY_SPACE) {
        if (app->kbd.mini_activation_key == keycode) {
            return;
        }

        app->kbd.mini_activation_key = keycode;
    }

    if (mini_player_key(&mini->player, mapped, shift)) {
        app->controller.scene.mini_player_open = false;
        app->dirty = true;
        return;
    }

    mini->dirty = true;
}

void linux_wl_mini_focus_out(WlApp *app) {
    WlMiniWindow *mini = &app->mini;

    if (!mini->surface) {
        return;
    }

    app->kbd.mini_activation_key = 0;
    mini_player_blur(&mini->player);
    mini->dirty = true;
}
