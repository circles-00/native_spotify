#define _POSIX_C_SOURCE 200809L
#include "linux_wayland_internal.h"

#include <string.h>

static void on_output_geometry(void *data, struct wl_output *output, int32_t x, int32_t y, int32_t pw,
                               int32_t ph, int32_t subpixel, const char *make, const char *model,
                               int32_t transform) {
    (void)data;
    (void)output;
    (void)x;
    (void)y;
    (void)pw;
    (void)ph;
    (void)subpixel;
    (void)make;
    (void)model;
    (void)transform;
}

static void on_output_mode(void *data, struct wl_output *output, uint32_t flags, int32_t width,
                           int32_t height, int32_t refresh) {
    (void)width;
    (void)height;
    WlApp *app = data;

    if (!(flags & WL_OUTPUT_MODE_CURRENT) || refresh <= 0) {
        return;
    }

    for (unsigned i = 0; i < app->globals.output_count; ++i) {
        if (app->globals.outputs[i].output == output) {
            app->globals.outputs[i].refresh_mhz = refresh;

            if (app->main.scale.surface) {
                linux_wl_scale_refresh_outputs(app, &app->main.scale);
            }

            if (app->mini.surface) {
                linux_wl_scale_refresh_outputs(app, &app->mini.scale);
            }

            break;
        }
    }
}

static void on_output_done(void *data, struct wl_output *output) {
    (void)output;
    WlApp *app = data;
    linux_wl_scale_refresh_outputs(app, &app->main.scale);

    if (app->mini.surface) {
        linux_wl_scale_refresh_outputs(app, &app->mini.scale);
    }
}

static void on_output_scale(void *data, struct wl_output *output, int32_t factor) {
    WlApp *app = data;
    WlGlobals *g = &app->globals;

    for (unsigned i = 0; i < g->output_count; ++i) {
        if (g->outputs[i].output == output) {
            g->outputs[i].scale = factor > 0 ? factor : 1;
            break;
        }
    }
}

#ifdef WL_OUTPUT_NAME_SINCE_VERSION
static void on_output_name(void *data, struct wl_output *output, const char *name) {
    (void)data;
    (void)output;
    (void)name;
}

static void on_output_description(void *data, struct wl_output *output, const char *desc) {
    (void)data;
    (void)output;
    (void)desc;
}
#endif

static const struct wl_output_listener output_listener = {
    .geometry = on_output_geometry,
    .mode = on_output_mode,
    .done = on_output_done,
    .scale = on_output_scale,
#ifdef WL_OUTPUT_NAME_SINCE_VERSION
    .name = on_output_name,
    .description = on_output_description,
#endif
};

static void on_wm_base_ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {
    .ping = on_wm_base_ping,
};

static uint32_t min_version(uint32_t advertised, uint32_t max_supported) {
    return advertised < max_supported ? advertised : max_supported;
}

static void on_registry_global(void *data, struct wl_registry *registry, uint32_t name, const char *interface,
                               uint32_t version) {
    WlApp *app = data;
    WlGlobals *g = &app->globals;

    if (!strcmp(interface, wl_compositor_interface.name)) {
        uint32_t bind_v = min_version(version, 6);
        g->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, bind_v);
        g->compositor_version = bind_v;
    } else if (!strcmp(interface, wl_shm_interface.name)) {
        g->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (!strcmp(interface, wl_seat_interface.name) && !g->seat) {
        uint32_t bind_v = min_version(version, 8);
        struct wl_seat *seat = wl_registry_bind(registry, name, &wl_seat_interface, bind_v);
        linux_wl_seat_bind(app, seat, bind_v);
    } else if (!strcmp(interface, wl_data_device_manager_interface.name) && !g->data_device_manager) {
        g->data_device_manager =
            wl_registry_bind(registry, name, &wl_data_device_manager_interface, min_version(version, 3));
        linux_wl_data_device_init(app);
    } else if (!strcmp(interface, wl_output_interface.name) && g->output_count < WL_OUTPUT_LIMIT) {
        uint32_t bind_v = min_version(version, 4);
        struct wl_output *output = wl_registry_bind(registry, name, &wl_output_interface, bind_v);
        g->outputs[g->output_count++] = (WlOutputEntry){.output = output, .name = name, .scale = 1};
        wl_output_add_listener(output, &output_listener, app);
    } else if (!strcmp(interface, xdg_wm_base_interface.name) && !g->wm_base) {
        g->wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, min_version(version, 5));
        xdg_wm_base_add_listener(g->wm_base, &wm_base_listener, app);
    } else if (!strcmp(interface, wp_viewporter_interface.name) && !g->viewporter) {
        g->viewporter = wl_registry_bind(registry, name, &wp_viewporter_interface, 1);
    } else if (!strcmp(interface, wp_fractional_scale_manager_v1_interface.name) &&
               !g->fractional_scale_manager) {
        g->fractional_scale_manager =
            wl_registry_bind(registry, name, &wp_fractional_scale_manager_v1_interface, 1);
    } else if (!strcmp(interface, zxdg_decoration_manager_v1_interface.name) && !g->decoration_manager) {
        g->decoration_manager = wl_registry_bind(registry, name, &zxdg_decoration_manager_v1_interface, 1);
    } else if (!strcmp(interface, wp_cursor_shape_manager_v1_interface.name) && !g->cursor_shape_manager) {
        g->cursor_shape_manager = wl_registry_bind(registry, name, &wp_cursor_shape_manager_v1_interface, 1);

        if (app->ptr.pointer && !app->ptr.cursor_shape_device) {
            app->ptr.cursor_shape_device =
                wp_cursor_shape_manager_v1_get_pointer(g->cursor_shape_manager, app->ptr.pointer);
        }
    } else if (!strcmp(interface, xdg_activation_v1_interface.name) && !g->activation) {
        g->activation = wl_registry_bind(registry, name, &xdg_activation_v1_interface, 1);
    } else if (!strcmp(interface, xdg_toplevel_icon_manager_v1_interface.name) && !g->icon_manager) {
        g->icon_manager = wl_registry_bind(registry, name, &xdg_toplevel_icon_manager_v1_interface, 1);
    }
}

static void remove_output_from_scale(WlScaleState *state, struct wl_output *gone) {
    for (unsigned j = 0; j < state->entered_count; ++j) {
        if (state->entered[j] == gone) {
            state->entered[j] = state->entered[--state->entered_count];
            break;
        }
    }
}

static void on_registry_global_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)registry;
    WlApp *app = data;
    WlGlobals *g = &app->globals;

    for (unsigned i = 0; i < g->output_count; ++i) {
        if (g->outputs[i].name == name) {
            struct wl_output *gone = g->outputs[i].output;
            remove_output_from_scale(&app->main.scale, gone);

            if (app->mini.surface) {
                remove_output_from_scale(&app->mini.scale, gone);
            }

            wl_output_destroy(gone);
            g->outputs[i] = g->outputs[--g->output_count];
            linux_wl_scale_refresh_outputs(app, &app->main.scale);
            break;
        }
    }
}

static const struct wl_registry_listener registry_listener = {
    .global = on_registry_global,
    .global_remove = on_registry_global_remove,
};

void linux_wl_registry_init(WlApp *app) {
    app->globals.registry = wl_display_get_registry(app->display);
    wl_registry_add_listener(app->globals.registry, &registry_listener, app);
    wl_display_roundtrip(app->display);
    wl_display_roundtrip(app->display);
}

void linux_wl_registry_destroy(WlApp *app) {
    WlGlobals *g = &app->globals;

    for (unsigned i = 0; i < g->output_count; ++i) {
        wl_output_destroy(g->outputs[i].output);
    }

    g->output_count = 0;

    if (g->icon_manager) {
        xdg_toplevel_icon_manager_v1_destroy(g->icon_manager);
        g->icon_manager = NULL;
    }

    if (g->activation) {
        xdg_activation_v1_destroy(g->activation);
        g->activation = NULL;
    }

    if (g->cursor_shape_manager) {
        wp_cursor_shape_manager_v1_destroy(g->cursor_shape_manager);
        g->cursor_shape_manager = NULL;
    }

    if (g->decoration_manager) {
        zxdg_decoration_manager_v1_destroy(g->decoration_manager);
        g->decoration_manager = NULL;
    }

    if (g->fractional_scale_manager) {
        wp_fractional_scale_manager_v1_destroy(g->fractional_scale_manager);
        g->fractional_scale_manager = NULL;
    }

    if (g->viewporter) {
        wp_viewporter_destroy(g->viewporter);
        g->viewporter = NULL;
    }

    if (g->wm_base) {
        xdg_wm_base_destroy(g->wm_base);
        g->wm_base = NULL;
    }

    if (g->data_device_manager) {
        wl_data_device_manager_destroy(g->data_device_manager);
        g->data_device_manager = NULL;
    }

    if (g->seat) {
        if (g->seat_version >= WL_SEAT_RELEASE_SINCE_VERSION) {
            wl_seat_release(g->seat);
        } else {
            wl_seat_destroy(g->seat);
        }

        g->seat = NULL;
    }

    if (g->shm) {
        wl_shm_destroy(g->shm);
        g->shm = NULL;
    }

    if (g->compositor) {
        wl_compositor_destroy(g->compositor);
        g->compositor = NULL;
    }

    if (g->registry) {
        wl_registry_destroy(g->registry);
        g->registry = NULL;
    }
}
