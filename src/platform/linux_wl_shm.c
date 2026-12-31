#define _GNU_SOURCE
#include "linux_wayland_internal.h"

#include <cairo/cairo.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static int create_shm_file(size_t size) {
    int fd = -1;

#ifdef MFD_CLOEXEC
    fd = memfd_create("native-spotify-shm", MFD_CLOEXEC);
#endif

    if (fd < 0 && (errno == ENOSYS || fd == -1)) {
        char name[64];

        for (unsigned attempt = 0; attempt < 32; ++attempt) {
            snprintf(name, sizeof(name), "/native-spotify-%ld-%u", (long)getpid(), attempt);
            fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);

            if (fd >= 0) {
                shm_unlink(name);
                break;
            }

            if (errno != EEXIST) {
                break;
            }
        }
    }

    if (fd < 0) {
        return -1;
    }

    int rc;

    do {
        rc = ftruncate(fd, (off_t)size);
    } while (rc < 0 && errno == EINTR);

    if (rc < 0) {
        close(fd);
        return -1;
    }

    return fd;
}

static void free_slot_now(WlShmSlot *slot) {
    if (slot->buffer) {
        wl_buffer_destroy(slot->buffer);
    }

    if (slot->data && slot->size > 0) {
        munmap(slot->data, slot->size);
    }

    memset(slot, 0, sizeof(*slot));
}

static void on_buffer_release(void *data, struct wl_buffer *buffer) {
    (void)buffer;
    WlShmSlot *slot = data;
    slot->busy = false;

    if (slot->destroy_on_release) {
        free_slot_now(slot);
    }
}

static const struct wl_buffer_listener buffer_listener = {
    .release = on_buffer_release,
};

static bool alloc_slot(struct wl_shm *shm, WlShmSlot *slot, int width, int height, uint32_t format) {
    if (!shm || width <= 0 || height <= 0) {
        return false;
    }

    int stride = cairo_format_stride_for_width(
        format == WL_SHM_FORMAT_ARGB8888 ? CAIRO_FORMAT_ARGB32 : CAIRO_FORMAT_RGB24, width);

    if (stride <= 0) {
        return false;
    }

    size_t size = (size_t)stride * (size_t)height;
    int fd = create_shm_file(size);

    if (fd < 0) {
        return false;
    }

    void *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);

    if (data == MAP_FAILED) {
        close(fd);
        return false;
    }

    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int)size);
    close(fd);

    if (!pool) {
        munmap(data, size);
        return false;
    }

    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
    wl_shm_pool_destroy(pool);

    if (!buffer) {
        munmap(data, size);
        return false;
    }

    slot->buffer = buffer;
    slot->data = data;
    slot->size = size;
    slot->width = width;
    slot->height = height;
    slot->format = format;
    slot->busy = false;
    slot->destroy_on_release = false;
    wl_buffer_add_listener(buffer, &buffer_listener, slot);
    return true;
}

WlShmSlot *linux_wl_shm_acquire(struct wl_shm *shm, WlShmPool *pool, int width, int height, uint32_t format) {
    if (!shm || !pool || width <= 0 || height <= 0) {
        return NULL;
    }

    for (unsigned i = 0; i < WL_SHM_SLOTS; ++i) {
        WlShmSlot *slot = &pool->slots[i];

        if (slot->buffer && !slot->busy && slot->width == width && slot->height == height &&
            slot->format == format) {
            return slot;
        }
    }

    WlShmSlot *candidate = NULL;

    for (unsigned i = 0; i < WL_SHM_SLOTS; ++i) {
        WlShmSlot *slot = &pool->slots[i];

        if (slot->buffer && (slot->width != width || slot->height != height || slot->format != format)) {
            if (!slot->busy) {
                free_slot_now(slot);
            } else {
                slot->destroy_on_release = true;
            }
        }

        if (!slot->buffer && !candidate) {
            candidate = slot;
        }
    }

    if (!candidate) {
        return NULL;
    }

    if (!alloc_slot(shm, candidate, width, height, format)) {
        return NULL;
    }

    return candidate;
}

void linux_wl_shm_destroy_slot(WlShmSlot *slot) {
    if (slot) {
        free_slot_now(slot);
    }
}

void linux_wl_shm_destroy_pool(WlShmPool *pool) {
    if (!pool) {
        return;
    }

    for (unsigned i = 0; i < WL_SHM_SLOTS; ++i) {
        free_slot_now(&pool->slots[i]);
    }
}

int linux_wl_physical_dimension(int logical, unsigned scale_120) {
    if (logical <= 0) {
        return 1;
    }

    if (scale_120 == 0) {
        return logical;
    }

    int64_t scaled = ((int64_t)logical * (int64_t)scale_120 + 60) / 120;
    return scaled > 0 ? (int)scaled : 1;
}

float linux_wl_display_scale(unsigned fractional_120, int int_scale) {
    if (fractional_120 > 0) {
        return (float)fractional_120 / 120.0f;
    }

    return (float)(int_scale > 0 ? int_scale : 1);
}

static void on_preferred_scale(void *data, struct wp_fractional_scale_v1 *fractional, uint32_t scale) {
    (void)fractional;
    WlScaleState *state = data;

    if (scale > 0 && state->fractional_scale_120 != scale) {
        state->fractional_scale_120 = scale;
        state->scale_dirty = true;
        linux_wl_scale_update_metrics(state, state->logical_w, state->logical_h);
    }
}

static const struct wp_fractional_scale_v1_listener fractional_scale_listener = {
    .preferred_scale = on_preferred_scale,
};

static void on_surface_enter(void *data, struct wl_surface *surface, struct wl_output *output) {
    WlApp *app = data;
    WlScaleState *state = surface == app->mini.surface ? &app->mini.scale : &app->main.scale;

    for (unsigned i = 0; i < state->entered_count; ++i) {
        if (state->entered[i] == output) {
            return;
        }
    }

    if (state->entered_count < WL_SURFACE_OUTPUT_LIMIT) {
        state->entered[state->entered_count++] = output;
    }

    linux_wl_scale_refresh_outputs(app, state);
}

static void on_surface_leave(void *data, struct wl_surface *surface, struct wl_output *output) {
    WlApp *app = data;
    WlScaleState *state = surface == app->mini.surface ? &app->mini.scale : &app->main.scale;

    for (unsigned i = 0; i < state->entered_count; ++i) {
        if (state->entered[i] == output) {
            state->entered[i] = state->entered[--state->entered_count];
            break;
        }
    }

    linux_wl_scale_refresh_outputs(app, state);
}

#ifdef WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION
static void on_preferred_buffer_scale(void *data, struct wl_surface *surface, int32_t factor) {
    WlApp *app = data;
    WlScaleState *state = surface == app->mini.surface ? &app->mini.scale : &app->main.scale;

    if (factor > 0 && state->int_scale != factor) {
        state->int_scale = factor;
        state->scale_dirty = true;
        linux_wl_scale_update_metrics(state, state->logical_w, state->logical_h);
    }
}

static void on_preferred_buffer_transform(void *data, struct wl_surface *surface, uint32_t transform) {
    (void)data;
    (void)surface;
    (void)transform;
}
#endif

static const struct wl_surface_listener surface_listener = {
    .enter = on_surface_enter,
    .leave = on_surface_leave,
#ifdef WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION
    .preferred_buffer_scale = on_preferred_buffer_scale,
    .preferred_buffer_transform = on_preferred_buffer_transform,
#endif
};

void linux_wl_scale_init(WlApp *app, WlScaleState *state, struct wl_surface *surface, int initial_w,
                         int initial_h) {
    memset(state, 0, sizeof(*state));
    state->surface = surface;
    state->int_scale = 1;
    state->applied_buffer_scale = 1;
    state->logical_w = initial_w;
    state->logical_h = initial_h;
    state->phys_w = initial_w;
    state->phys_h = initial_h;
    state->refresh_hz = 60;

    wl_surface_add_listener(surface, &surface_listener, app);

    if (app->globals.viewporter) {
        state->viewport = wp_viewporter_get_viewport(app->globals.viewporter, surface);
    }

    if (app->globals.fractional_scale_manager && state->viewport) {
        state->fractional_scale = wp_fractional_scale_manager_v1_get_fractional_scale(
            app->globals.fractional_scale_manager, surface);
        wp_fractional_scale_v1_add_listener(state->fractional_scale, &fractional_scale_listener, state);
    }
}

void linux_wl_scale_destroy(WlScaleState *state) {
    if (state->fractional_scale) {
        wp_fractional_scale_v1_destroy(state->fractional_scale);
        state->fractional_scale = NULL;
    }

    if (state->viewport) {
        wp_viewport_destroy(state->viewport);
        state->viewport = NULL;
    }
}

void linux_wl_scale_refresh_outputs(WlApp *app, WlScaleState *state) {
    int max_scale = 1;
    int refresh_hz = 0;

    for (unsigned i = 0; i < state->entered_count; ++i) {
        for (unsigned j = 0; j < app->globals.output_count; ++j) {
            if (app->globals.outputs[j].output != state->entered[i]) {
                continue;
            }

            if (app->globals.outputs[j].scale > max_scale) {
                max_scale = app->globals.outputs[j].scale;
            }

            int hz = (app->globals.outputs[j].refresh_mhz + 500) / 1000;

            if (hz >= 24 && hz <= 1000 && hz > refresh_hz) {
                refresh_hz = hz;
            }
        }
    }

    if (!refresh_hz) {
        refresh_hz = state->refresh_hz;
    }

    if (state->int_scale != max_scale) {
        state->int_scale = max_scale;
        state->scale_dirty = true;
        linux_wl_scale_update_metrics(state, state->logical_w, state->logical_h);
    }

    if (state->refresh_hz != refresh_hz) {
        state->refresh_hz = refresh_hz;
        state->scale_dirty = true;
    }
}

void linux_wl_scale_update_metrics(WlScaleState *state, int logical_w, int logical_h) {
    if (logical_w <= 0) {
        logical_w = 1;
    }

    if (logical_h <= 0) {
        logical_h = 1;
    }

    state->logical_w = logical_w;
    state->logical_h = logical_h;

    if (state->fractional_scale_120 > 0 && state->viewport) {
        state->phys_w = linux_wl_physical_dimension(logical_w, state->fractional_scale_120);
        state->phys_h = linux_wl_physical_dimension(logical_h, state->fractional_scale_120);
    } else {
        int factor = state->int_scale > 0 ? state->int_scale : 1;
        state->phys_w = logical_w * factor;
        state->phys_h = logical_h * factor;
    }
}

void linux_wl_scale_commit_surface(WlApp *app, WlScaleState *state, bool opaque) {
    if (!state->surface) {
        return;
    }

    if (state->fractional_scale_120 > 0 && state->viewport) {
        if (state->applied_buffer_scale != 1 && app->globals.compositor_version >= 3) {
            wl_surface_set_buffer_scale(state->surface, 1);
            state->applied_buffer_scale = 1;
        }

        wp_viewport_set_destination(state->viewport, state->logical_w, state->logical_h);
    } else {
        if (state->viewport) {
            wp_viewport_set_destination(state->viewport, -1, -1);
        }

        int factor = state->int_scale > 0 ? state->int_scale : 1;

        if (state->applied_buffer_scale != factor && app->globals.compositor_version >= 3) {
            wl_surface_set_buffer_scale(state->surface, factor);
            state->applied_buffer_scale = factor;
        }
    }

    if (opaque && app->globals.compositor) {
        struct wl_region *region = wl_compositor_create_region(app->globals.compositor);

        if (region) {
            wl_region_add(region, 0, 0, state->logical_w, state->logical_h);
            wl_surface_set_opaque_region(state->surface, region);
            wl_region_destroy(region);
        }
    }

    state->scale_dirty = false;
}

void linux_wl_set_toplevel_icon(WlApp *app) {
    if (!app->globals.icon_manager || !app->main.toplevel || !app->globals.shm) {
        return;
    }

    static const unsigned sizes[3] = {32, 64, 128};
    struct xdg_toplevel_icon_v1 *icon = xdg_toplevel_icon_manager_v1_create_icon(app->globals.icon_manager);

    if (!icon) {
        return;
    }

    bool added = false;

    for (unsigned i = 0; i < 3; ++i) {
        unsigned side = sizes[i];
        WlShmSlot *slot = &app->main.icon_slots[i];

        if (!alloc_slot(app->globals.shm, slot, (int)side, (int)side, WL_SHM_FORMAT_ARGB8888)) {
            continue;
        }

        uint32_t *pixels = slot->data;
        canvas_brand_icon_pixels(side, pixels);

        // Premultiply alpha for WL_SHM_FORMAT_ARGB8888.
        for (size_t p = 0; p < (size_t)side * side; ++p) {
            uint32_t px = pixels[p];
            uint32_t a = px >> 24;
            uint32_t r = (((px >> 16) & 0xffu) * a + 127u) / 255u;
            uint32_t g = (((px >> 8) & 0xffu) * a + 127u) / 255u;
            uint32_t b = ((px & 0xffu) * a + 127u) / 255u;
            pixels[p] = (a << 24) | (r << 16) | (g << 8) | b;
        }

        xdg_toplevel_icon_v1_add_buffer(icon, slot->buffer, 1);
        added = true;
    }

    if (added) {
        xdg_toplevel_icon_manager_v1_set_icon(app->globals.icon_manager, app->main.toplevel, icon);
        app->main.toplevel_icon = icon;
    } else {
        xdg_toplevel_icon_v1_destroy(icon);
    }
}

void linux_wl_destroy_toplevel_icon(WlApp *app) {
    if (app->main.toplevel_icon) {
        xdg_toplevel_icon_v1_destroy(app->main.toplevel_icon);
        app->main.toplevel_icon = NULL;
    }

    for (unsigned i = 0; i < 3; ++i) {
        free_slot_now(&app->main.icon_slots[i]);
    }
}
