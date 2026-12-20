#define _POSIX_C_SOURCE 200809L
#include "linux_backend_internal.h"
#include "linux_wayland_internal.h"
#include "app.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void on_data_source_target(void *data, struct wl_data_source *source, const char *mime_type) {
    (void)data;
    (void)source;
    (void)mime_type;
}

static void on_data_source_send(void *data, struct wl_data_source *source, const char *mime_type,
                                int32_t fd) {
    (void)source;
    WlApp *app = data;
    WlClipboardState *clip = &app->clip;

    if (mime_type && (!strcmp(mime_type, "text/plain;charset=utf-8") || !strcmp(mime_type, "text/plain")) &&
        clip->size > 0) {
        size_t sent = 0;

        while (sent < clip->size) {
            ssize_t wrote = write(fd, clip->text + sent, clip->size - sent);

            if (wrote < 0) {
                if (errno == EINTR) {
                    continue;
                }

                break;
            }

            sent += (size_t)wrote;
        }
    }

    close(fd);
}

static void on_data_source_cancelled(void *data, struct wl_data_source *source) {
    WlApp *app = data;

    if (app->clip.selection_source == source) {
        app->clip.selection_source = NULL;
    }

    wl_data_source_destroy(source);
}

static void on_data_source_dnd_drop_performed(void *data, struct wl_data_source *source) {
    (void)data;
    (void)source;
}

static void on_data_source_dnd_finished(void *data, struct wl_data_source *source) {
    (void)data;
    (void)source;
}

static void on_data_source_action(void *data, struct wl_data_source *source, uint32_t action) {
    (void)data;
    (void)source;
    (void)action;
}

static const struct wl_data_source_listener data_source_listener = {
    .target = on_data_source_target,
    .send = on_data_source_send,
    .cancelled = on_data_source_cancelled,
    .dnd_drop_performed = on_data_source_dnd_drop_performed,
    .dnd_finished = on_data_source_dnd_finished,
    .action = on_data_source_action,
};

void linux_wl_copy_text(WlApp *app, const char *utf8) {
    WlClipboardState *clip = &app->clip;

    if (!app->globals.data_device_manager || !clip->data_device) {
        return;
    }

    size_t length = strlen(utf8);

    if (length >= sizeof(clip->text)) {
        length = sizeof(clip->text) - 1;
    }

    memcpy(clip->text, utf8, length);
    clip->text[length] = 0;
    clip->size = length;

    if (clip->selection_source) {
        wl_data_source_destroy(clip->selection_source);
        clip->selection_source = NULL;
    }

    struct wl_data_source *source =
        wl_data_device_manager_create_data_source(app->globals.data_device_manager);

    if (!source) {
        return;
    }

    wl_data_source_add_listener(source, &data_source_listener, app);
    wl_data_source_offer(source, "text/plain;charset=utf-8");
    wl_data_source_offer(source, "text/plain");
    wl_data_device_set_selection(clip->data_device, source, app->last_input_serial);
    clip->selection_source = source;
}

typedef struct {
    bool has_utf8;
    bool has_text;
} OfferMimeFlags;

static void on_data_offer_offer(void *data, struct wl_data_offer *offer, const char *mime_type) {
    (void)offer;
    OfferMimeFlags *flags = data;

    if (!mime_type) {
        return;
    }

    if (!strcmp(mime_type, "text/plain;charset=utf-8")) {
        flags->has_utf8 = true;
    } else if (!strcmp(mime_type, "text/plain")) {
        flags->has_text = true;
    }
}

static void on_data_offer_source_actions(void *data, struct wl_data_offer *offer, uint32_t actions) {
    (void)data;
    (void)offer;
    (void)actions;
}

static void on_data_offer_action(void *data, struct wl_data_offer *offer, uint32_t action) {
    (void)data;
    (void)offer;
    (void)action;
}

static const struct wl_data_offer_listener data_offer_listener = {
    .offer = on_data_offer_offer,
    .source_actions = on_data_offer_source_actions,
    .action = on_data_offer_action,
};

static void destroy_offer(struct wl_data_offer *offer) {
    if (!offer) {
        return;
    }

    OfferMimeFlags *flags = wl_data_offer_get_user_data(offer);
    free(flags);
    wl_data_offer_destroy(offer);
}

static void on_data_device_offer(void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
    (void)data;
    (void)device;
    OfferMimeFlags *flags = calloc(1, sizeof(*flags));

    if (!flags) {
        wl_data_offer_destroy(offer);
        return;
    }

    wl_data_offer_add_listener(offer, &data_offer_listener, flags);
}

static void on_data_device_enter(void *data, struct wl_data_device *device, uint32_t serial,
                                 struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y,
                                 struct wl_data_offer *offer) {
    (void)data;
    (void)device;
    (void)serial;
    (void)surface;
    (void)x;
    (void)y;

    if (offer) {
        destroy_offer(offer);
    }
}

static void on_data_device_leave(void *data, struct wl_data_device *device) {
    (void)data;
    (void)device;
}

static void on_data_device_motion(void *data, struct wl_data_device *device, uint32_t time, wl_fixed_t x,
                                  wl_fixed_t y) {
    (void)data;
    (void)device;
    (void)time;
    (void)x;
    (void)y;
}

static void on_data_device_drop(void *data, struct wl_data_device *device) {
    (void)data;
    (void)device;
}

static void on_data_device_selection(void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
    (void)device;
    WlApp *app = data;
    WlClipboardState *clip = &app->clip;

    if (clip->selection_offer) {
        destroy_offer(clip->selection_offer);
        clip->selection_offer = NULL;
    }

    clip->selection_offer = offer;
    clip->selection_has_utf8 = false;
    clip->selection_has_text = false;

    if (offer) {
        OfferMimeFlags *flags = wl_data_offer_get_user_data(offer);

        if (flags) {
            clip->selection_has_utf8 = flags->has_utf8;
            clip->selection_has_text = flags->has_text;
        }
    }
}

static const struct wl_data_device_listener data_device_listener = {
    .data_offer = on_data_device_offer,
    .enter = on_data_device_enter,
    .leave = on_data_device_leave,
    .motion = on_data_device_motion,
    .drop = on_data_device_drop,
    .selection = on_data_device_selection,
};

void linux_wl_data_device_init(WlApp *app) {
    if (!app->globals.data_device_manager || !app->globals.seat || app->clip.data_device) {
        return;
    }

    app->clip.data_device =
        wl_data_device_manager_get_data_device(app->globals.data_device_manager, app->globals.seat);

    if (app->clip.data_device) {
        wl_data_device_add_listener(app->clip.data_device, &data_device_listener, app);
    }
}

static void deliver_paste(WlApp *app, const char *data, size_t len, bool engine_key) {
    if (!data || len == 0) {
        return;
    }

    if (engine_key) {
        app_engine_key(data, len);
    } else if (ui_controller_is_editing(&app->controller)) {
        while (len > 0 && (data[len - 1] == '\n' || data[len - 1] == '\r')) {
            --len;
        }

        if (len > 0) {
            ui_controller_text(&app->controller, data, len);
        }
    }

    app->dirty = true;
}

static void close_paste_pipe(WlClipboardState *clip) {
    if (clip->paste_fd >= 0) {
        close(clip->paste_fd);
        clip->paste_fd = -1;
    }

    clip->paste_len = 0;
    clip->paste_deadline_ms = 0;
}

void linux_wl_request_paste(WlApp *app, bool engine_key) {
    WlClipboardState *clip = &app->clip;

    if (clip->selection_source && clip->size > 0) {
        deliver_paste(app, clip->text, clip->size, engine_key);
        return;
    }

    if (!clip->selection_offer || (!clip->selection_has_utf8 && !clip->selection_has_text)) {
        return;
    }

    close_paste_pipe(clip);
    int fds[2];

    if (pipe(fds) != 0) {
        return;
    }

    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    fcntl(fds[0], F_SETFL, O_NONBLOCK);

    const char *mime = clip->selection_has_utf8 ? "text/plain;charset=utf-8" : "text/plain";
    wl_data_offer_receive(clip->selection_offer, mime, fds[1]);
    close(fds[1]);
    wl_display_flush(app->display);

    clip->paste_fd = fds[0];
    clip->paste_engine_key = engine_key;
    clip->paste_len = 0;
    clip->paste_deadline_ms = linux_milliseconds() + 500;
}

void linux_wl_handle_paste_fd(WlApp *app) {
    WlClipboardState *clip = &app->clip;

    if (clip->paste_fd < 0) {
        return;
    }

    const size_t limit = clip->paste_engine_key ? 1024 : sizeof(clip->paste_buf) - 1;

    while (clip->paste_len < limit) {
        ssize_t count = read(clip->paste_fd, clip->paste_buf + clip->paste_len, limit - clip->paste_len);

        if (count > 0) {
            clip->paste_len += (size_t)count;
            continue;
        }

        if (count == 0) {
            clip->paste_buf[clip->paste_len] = 0;
            size_t len = clip->paste_len;
            bool engine_key = clip->paste_engine_key;
            close_paste_pipe(clip);
            deliver_paste(app, clip->paste_buf, len, engine_key);
            return;
        }

        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return;
        }

        if (errno == EINTR) {
            continue;
        }

        close_paste_pipe(clip);
        return;
    }

    clip->paste_buf[clip->paste_len] = 0;
    size_t len = clip->paste_len;
    bool engine_key = clip->paste_engine_key;
    close_paste_pipe(clip);
    deliver_paste(app, clip->paste_buf, len, engine_key);
}

void linux_wl_check_paste_timeout(WlApp *app, uint64_t now) {
    WlClipboardState *clip = &app->clip;

    if (clip->paste_fd >= 0 && clip->paste_deadline_ms > 0 && now >= clip->paste_deadline_ms) {
        if (clip->paste_len > 0) {
            clip->paste_buf[clip->paste_len] = 0;
            size_t len = clip->paste_len;
            bool engine_key = clip->paste_engine_key;
            close_paste_pipe(clip);
            deliver_paste(app, clip->paste_buf, len, engine_key);
        } else {
            close_paste_pipe(clip);
        }
    }
}

void linux_wl_clipboard_destroy(WlApp *app) {
    WlClipboardState *clip = &app->clip;
    close_paste_pipe(clip);

    if (clip->selection_offer) {
        destroy_offer(clip->selection_offer);
        clip->selection_offer = NULL;
    }

    if (clip->selection_source) {
        wl_data_source_destroy(clip->selection_source);
        clip->selection_source = NULL;
    }

    if (clip->data_device) {
        wl_data_device_destroy(clip->data_device);
        clip->data_device = NULL;
    }
}
