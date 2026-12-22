#define _POSIX_C_SOURCE 200809L
#include "linux_backend_internal.h"
#include "linux_wayland_internal.h"

#include <math.h>
#include <stdlib.h>

static uint32_t cursor_shape_enum(WlCursorKind kind) {
    switch (kind) {
    case WL_CURSOR_POINTER:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER;
    case WL_CURSOR_TEXT:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT;
    case WL_CURSOR_EW_RESIZE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE;
    case WL_CURSOR_NS_RESIZE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE;
    case WL_CURSOR_NW_RESIZE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NW_RESIZE;
    case WL_CURSOR_NE_RESIZE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NE_RESIZE;
    case WL_CURSOR_SW_RESIZE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SW_RESIZE;
    case WL_CURSOR_SE_RESIZE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SE_RESIZE;
    case WL_CURSOR_N_RESIZE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_N_RESIZE;
    case WL_CURSOR_S_RESIZE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_S_RESIZE;
    case WL_CURSOR_W_RESIZE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_W_RESIZE;
    case WL_CURSOR_E_RESIZE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_E_RESIZE;
    case WL_CURSOR_MOVE:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_MOVE;
    case WL_CURSOR_NOT_ALLOWED:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NOT_ALLOWED;
    default:
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    }
}

static const char *cursor_fallback_name(WlCursorKind kind, unsigned alt) {
    switch (kind) {
    case WL_CURSOR_POINTER:
        return alt == 0 ? "pointer" : "hand2";
    case WL_CURSOR_TEXT:
        return alt == 0 ? "text" : "xterm";
    case WL_CURSOR_EW_RESIZE:
        return alt == 0 ? "ew-resize" : "sb_h_double_arrow";
    case WL_CURSOR_NS_RESIZE:
        return alt == 0 ? "ns-resize" : "sb_v_double_arrow";
    case WL_CURSOR_NW_RESIZE:
        return alt == 0 ? "nw-resize" : "top_left_corner";
    case WL_CURSOR_NE_RESIZE:
        return alt == 0 ? "ne-resize" : "top_right_corner";
    case WL_CURSOR_SW_RESIZE:
        return alt == 0 ? "sw-resize" : "bottom_left_corner";
    case WL_CURSOR_SE_RESIZE:
        return alt == 0 ? "se-resize" : "bottom_right_corner";
    case WL_CURSOR_N_RESIZE:
        return alt == 0 ? "n-resize" : "top_side";
    case WL_CURSOR_S_RESIZE:
        return alt == 0 ? "s-resize" : "bottom_side";
    case WL_CURSOR_W_RESIZE:
        return alt == 0 ? "w-resize" : "left_side";
    case WL_CURSOR_E_RESIZE:
        return alt == 0 ? "e-resize" : "right_side";
    case WL_CURSOR_MOVE:
        return alt == 0 ? "move" : "fleur";
    case WL_CURSOR_NOT_ALLOWED:
        return alt == 0 ? "not-allowed" : "crossed_circle";
    default:
        return alt == 0 ? "default" : "left_ptr";
    }
}

void linux_wl_apply_cursor(WlApp *app, WlCursorKind kind) {
    WlPointerState *ptr = &app->ptr;
    ptr->applied_cursor = kind;

    if (!ptr->pointer || !ptr->surface) {
        return;
    }

    if (kind == WL_CURSOR_NONE) {
        wl_pointer_set_cursor(ptr->pointer, ptr->enter_serial, NULL, 0, 0);
        return;
    }

    if (ptr->cursor_shape_device) {
        wp_cursor_shape_device_v1_set_shape(ptr->cursor_shape_device, ptr->enter_serial,
                                            cursor_shape_enum(kind));
        return;
    }

    if (!app->globals.shm || !app->globals.compositor) {
        return;
    }

    int scale = app->main.scale.int_scale > 0 ? app->main.scale.int_scale : 1;

    if (!ptr->cursor_theme || ptr->cursor_theme_scale != scale) {
        if (ptr->cursor_theme) {
            wl_cursor_theme_destroy(ptr->cursor_theme);
        }

        const char *theme_name = getenv("XCURSOR_THEME");
        const char *size_env = getenv("XCURSOR_SIZE");
        int base_size = size_env ? atoi(size_env) : 24;

        if (base_size < 12 || base_size > 96) {
            base_size = 24;
        }

        ptr->cursor_theme = wl_cursor_theme_load(theme_name && theme_name[0] ? theme_name : NULL,
                                                 base_size * scale, app->globals.shm);
        ptr->cursor_theme_scale = scale;
    }

    if (!ptr->cursor_theme) {
        return;
    }

    struct wl_cursor *cursor = wl_cursor_theme_get_cursor(ptr->cursor_theme, cursor_fallback_name(kind, 0));

    if (!cursor) {
        cursor = wl_cursor_theme_get_cursor(ptr->cursor_theme, cursor_fallback_name(kind, 1));
    }

    if (!cursor && kind != WL_CURSOR_DEFAULT) {
        cursor = wl_cursor_theme_get_cursor(ptr->cursor_theme, "left_ptr");
    }

    if (!cursor || cursor->image_count == 0) {
        return;
    }

    struct wl_cursor_image *img = cursor->images[0];
    struct wl_buffer *buf = wl_cursor_image_get_buffer(img);

    if (!buf) {
        return;
    }

    if (!ptr->cursor_surface) {
        ptr->cursor_surface = wl_compositor_create_surface(app->globals.compositor);
    }

    if (!ptr->cursor_surface) {
        return;
    }

    if (app->globals.compositor_version >= 3) {
        wl_surface_set_buffer_scale(ptr->cursor_surface, scale);
    }

    wl_pointer_set_cursor(ptr->pointer, ptr->enter_serial, ptr->cursor_surface,
                          (int)(img->hotspot_x / (unsigned)scale), (int)(img->hotspot_y / (unsigned)scale));
    wl_surface_attach(ptr->cursor_surface, buf, 0, 0);
    wl_surface_damage(ptr->cursor_surface, 0, 0, (int)img->width, (int)img->height);
    wl_surface_commit(ptr->cursor_surface);
}

static WlCursorKind map_ui_cursor(UiCursor cursor) {
    switch (cursor) {
    case UI_CURSOR_NONE:
        return WL_CURSOR_NONE;
    case UI_CURSOR_IBEAM:
        return WL_CURSOR_TEXT;
    case UI_CURSOR_HAND:
        return WL_CURSOR_POINTER;
    case UI_CURSOR_RESIZE:
        return WL_CURSOR_EW_RESIZE;
    case UI_CURSOR_NOT_ALLOWED:
        return WL_CURSOR_NOT_ALLOWED;
    default:
        return WL_CURSOR_DEFAULT;
    }
}

void linux_wl_sync_main_cursor(WlApp *app) {
    if (app->ptr.surface != app->main.surface) {
        return;
    }

    if (app->main.csd_hot != WL_CSD_HIT_NONE) {
        WlCursorKind kind = linux_wl_csd_cursor(app->main.csd_hot);

        if (kind != app->ptr.applied_cursor) {
            linux_wl_apply_cursor(app, kind);
        }

        return;
    }

    WlCursorKind kind = map_ui_cursor(ui_controller_cursor(&app->controller));

    if (kind != app->ptr.applied_cursor) {
        linux_wl_apply_cursor(app, kind);
    }
}

static void on_pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial,
                             struct wl_surface *surface, wl_fixed_t sx, wl_fixed_t sy) {
    (void)pointer;
    WlApp *app = data;
    WlPointerState *ptr = &app->ptr;
    ptr->surface = surface;
    ptr->enter_serial = serial;
    ptr->x = (float)wl_fixed_to_double(sx);
    ptr->y = (float)wl_fixed_to_double(sy);

    if (surface == app->mini.surface) {
        linux_wl_mini_pointer_motion(app, ptr->x, ptr->y);
        return;
    }

    if (surface == app->main.surface) {
        if (linux_wl_csd_motion(app, ptr->x, ptr->y)) {
            linux_wl_sync_main_cursor(app);
            return;
        }

        float x = 0.0f;
        float y = 0.0f;
        linux_wl_surface_to_scene(app, ptr->x, ptr->y, &x, &y);
        bool cursor_changed = false;

        if (ui_controller_motion(&app->controller, x, y, linux_milliseconds(), &cursor_changed)) {
            app->dirty = true;
        }

        linux_wl_apply_cursor(app, map_ui_cursor(ui_controller_cursor(&app->controller)));
    }
}

static void on_pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial,
                             struct wl_surface *surface) {
    (void)pointer;
    (void)serial;
    WlApp *app = data;

    if (app->ptr.surface == surface) {
        app->ptr.surface = NULL;
    }

    if (surface == app->mini.surface) {
        linux_wl_mini_pointer_leave(app);
        return;
    }

    if (surface == app->main.surface) {
        linux_wl_csd_leave(app);
        ui_controller_leave(&app->controller, linux_milliseconds());
        app->dirty = true;
    }
}

static void on_pointer_motion(void *data, struct wl_pointer *pointer, uint32_t time, wl_fixed_t sx,
                              wl_fixed_t sy) {
    (void)pointer;
    (void)time;
    WlApp *app = data;
    WlPointerState *ptr = &app->ptr;
    ptr->x = (float)wl_fixed_to_double(sx);
    ptr->y = (float)wl_fixed_to_double(sy);

    if (ptr->surface == app->mini.surface) {
        linux_wl_mini_pointer_motion(app, ptr->x, ptr->y);
        return;
    }

    if (ptr->surface == app->main.surface) {
        if (!ptr->left_down && linux_wl_csd_motion(app, ptr->x, ptr->y)) {
            linux_wl_sync_main_cursor(app);
            return;
        }

        float x = 0.0f;
        float y = 0.0f;
        linux_wl_surface_to_scene(app, ptr->x, ptr->y, &x, &y);
        bool cursor_changed = false;

        if (ui_controller_motion(&app->controller, x, y, linux_milliseconds(), &cursor_changed)) {
            app->dirty = true;
        }

        if (cursor_changed || app->main.csd_hot != WL_CSD_HIT_NONE) {
            app->main.csd_hot = WL_CSD_HIT_NONE;
            linux_wl_sync_main_cursor(app);
        }
    }
}

static void on_pointer_button(void *data, struct wl_pointer *pointer, uint32_t serial, uint32_t time,
                              uint32_t button, uint32_t state) {
    (void)pointer;
    (void)time;
    WlApp *app = data;
    WlPointerState *ptr = &app->ptr;
    app->last_input_serial = serial;

    if (ptr->surface == app->mini.surface) {
        linux_wl_mini_pointer_button(app, button, state, serial);
        return;
    }

    if (ptr->surface != app->main.surface) {
        return;
    }

    bool pressed = state == WL_POINTER_BUTTON_STATE_PRESSED;

    if (button == WL_BTN_LEFT) {
        if (pressed) {
            if (linux_wl_csd_press(app, ptr->x, ptr->y, serial)) {
                app->dirty = true;
                return;
            }

            float x = 0.0f;
            float y = 0.0f;
            linux_wl_surface_to_scene(app, ptr->x, ptr->y, &x, &y);
            ptr->left_down = true;
            ui_controller_press(&app->controller, x, y, linux_milliseconds());
            app->dirty = true;
        } else {
            if (linux_wl_csd_release(app, ptr->x, ptr->y)) {
                app->dirty = true;
                return;
            }

            ptr->left_down = false;
            float x = 0.0f;
            float y = 0.0f;
            linux_wl_surface_to_scene(app, ptr->x, ptr->y, &x, &y);
            ui_controller_release(&app->controller, x, y, linux_milliseconds());

            char pending[SEARCH_CAPACITY];

            if (ui_controller_take_clipboard(&app->controller, pending, sizeof(pending))) {
                linux_wl_copy_text(app, pending);
            }

            app->dirty = true;
        }
    } else if (button == WL_BTN_RIGHT && pressed) {
        if (app->main.csd_hot == WL_CSD_HIT_NONE) {
            float x = 0.0f;
            float y = 0.0f;
            linux_wl_surface_to_scene(app, ptr->x, ptr->y, &x, &y);
            ui_controller_context_press(&app->controller, x, y);
            app->dirty = true;
        }
    }
}

static void on_pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis,
                            wl_fixed_t value) {
    (void)pointer;
    (void)time;
    WlApp *app = data;

    if (axis != WL_POINTER_AXIS_VERTICAL_SCROLL) {
        return;
    }

    app->ptr.axis_has_continuous = true;
    app->ptr.axis_continuous += wl_fixed_to_double(value);
}

static void on_pointer_axis_source(void *data, struct wl_pointer *pointer, uint32_t source) {
    (void)data;
    (void)pointer;
    (void)source;
}

static void on_pointer_axis_stop(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis) {
    (void)pointer;
    (void)time;
    WlApp *app = data;

    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
        app->ptr.scroll_zoom_accum = 0.0f;
    }
}

static void on_pointer_axis_discrete(void *data, struct wl_pointer *pointer, uint32_t axis,
                                     int32_t discrete) {
    (void)pointer;
    WlApp *app = data;

    if (axis != WL_POINTER_AXIS_VERTICAL_SCROLL) {
        return;
    }

    app->ptr.axis_has_discrete = true;
    app->ptr.axis_discrete += discrete;
}

#ifdef WL_POINTER_AXIS_VALUE120_SINCE_VERSION
static void on_pointer_axis_value120(void *data, struct wl_pointer *pointer, uint32_t axis,
                                     int32_t value120) {
    (void)pointer;
    WlApp *app = data;

    if (axis != WL_POINTER_AXIS_VERTICAL_SCROLL) {
        return;
    }

    app->ptr.axis_has_v120 = true;
    app->ptr.axis_v120 += value120;
}
#endif

#ifdef WL_POINTER_AXIS_RELATIVE_DIRECTION_SINCE_VERSION
static void on_pointer_axis_relative_direction(void *data, struct wl_pointer *pointer, uint32_t axis,
                                               uint32_t direction) {
    (void)data;
    (void)pointer;
    (void)axis;
    (void)direction;
}
#endif

static void on_pointer_frame(void *data, struct wl_pointer *pointer) {
    (void)pointer;
    WlApp *app = data;
    WlPointerState *ptr = &app->ptr;

    if (!ptr->axis_has_v120 && !ptr->axis_has_discrete && !ptr->axis_has_continuous) {
        return;
    }

    float notches = 0.0f;

    if (ptr->axis_has_v120) {
        notches = (float)ptr->axis_v120 / 120.0f;
    } else if (ptr->axis_has_discrete) {
        notches = (float)ptr->axis_discrete;
    } else {
        notches = (float)(ptr->axis_continuous / 15.0);
    }

    ptr->axis_has_v120 = false;
    ptr->axis_has_discrete = false;
    ptr->axis_has_continuous = false;
    ptr->axis_v120 = 0;
    ptr->axis_discrete = 0;
    ptr->axis_continuous = 0.0;

    if (fabsf(notches) < 0.001f) {
        return;
    }

    if (ptr->surface == app->mini.surface) {
        linux_wl_mini_pointer_scroll(app, notches < 0.0f ? -1 : 1);
        return;
    }

    if (ptr->surface != app->main.surface) {
        return;
    }

    if (linux_wl_ctrl_active(app)) {
        ptr->scroll_zoom_accum += notches;

        if (ptr->scroll_zoom_accum <= -0.5f) {
            ui_controller_zoom(&app->controller, 1);
            ptr->scroll_zoom_accum = 0.0f;
            app->dirty = true;
        } else if (ptr->scroll_zoom_accum >= 0.5f) {
            ui_controller_zoom(&app->controller, -1);
            ptr->scroll_zoom_accum = 0.0f;
            app->dirty = true;
        }

        return;
    }

    float x = 0.0f;
    float y = 0.0f;
    linux_wl_surface_to_scene(app, ptr->x, ptr->y, &x, &y);
    ui_controller_wheel(&app->controller, x, y, notches, UI_WHEEL_LINES, false, linux_milliseconds());
    app->dirty = true;
}

static const struct wl_pointer_listener pointer_listener = {
    .enter = on_pointer_enter,
    .leave = on_pointer_leave,
    .motion = on_pointer_motion,
    .button = on_pointer_button,
    .axis = on_pointer_axis,
    .frame = on_pointer_frame,
    .axis_source = on_pointer_axis_source,
    .axis_stop = on_pointer_axis_stop,
    .axis_discrete = on_pointer_axis_discrete,
#ifdef WL_POINTER_AXIS_VALUE120_SINCE_VERSION
    .axis_value120 = on_pointer_axis_value120,
#endif
#ifdef WL_POINTER_AXIS_RELATIVE_DIRECTION_SINCE_VERSION
    .axis_relative_direction = on_pointer_axis_relative_direction,
#endif
};

void linux_wl_pointer_attach(WlApp *app) {
    if (!app->globals.seat || app->ptr.pointer) {
        return;
    }

    app->ptr.pointer = wl_seat_get_pointer(app->globals.seat);
    wl_pointer_add_listener(app->ptr.pointer, &pointer_listener, app);

    if (app->globals.cursor_shape_manager && !app->ptr.cursor_shape_device) {
        app->ptr.cursor_shape_device =
            wp_cursor_shape_manager_v1_get_pointer(app->globals.cursor_shape_manager, app->ptr.pointer);
    }
}

void linux_wl_pointer_detach(WlApp *app) {
    WlPointerState *ptr = &app->ptr;

    if (ptr->cursor_shape_device) {
        wp_cursor_shape_device_v1_destroy(ptr->cursor_shape_device);
        ptr->cursor_shape_device = NULL;
    }

    if (ptr->pointer) {
        if (app->globals.seat_version >= WL_POINTER_RELEASE_SINCE_VERSION) {
            wl_pointer_release(ptr->pointer);
        } else {
            wl_pointer_destroy(ptr->pointer);
        }

        ptr->pointer = NULL;
    }
}

void linux_wl_pointer_destroy(WlApp *app) {
    WlPointerState *ptr = &app->ptr;
    linux_wl_pointer_detach(app);

    if (ptr->cursor_theme) {
        wl_cursor_theme_destroy(ptr->cursor_theme);
        ptr->cursor_theme = NULL;
    }

    if (ptr->cursor_surface) {
        wl_surface_destroy(ptr->cursor_surface);
        ptr->cursor_surface = NULL;
    }
}
