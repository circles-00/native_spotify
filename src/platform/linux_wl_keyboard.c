#define _POSIX_C_SOURCE 200809L
#include "linux_backend_internal.h"
#include "linux_keys.h"
#include "linux_wayland_internal.h"

#include <locale.h>
#include <sys/mman.h>
#include <sys/timerfd.h>
#include <unistd.h>

bool linux_wl_ctrl_active(const WlApp *app) {
    return app->kbd.xkb_state &&
           xkb_state_mod_name_is_active(app->kbd.xkb_state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
}

static bool shift_active(const WlApp *app) {
    return app->kbd.xkb_state &&
           xkb_state_mod_name_is_active(app->kbd.xkb_state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
}

static bool alt_active(const WlApp *app) {
    return app->kbd.xkb_state &&
           xkb_state_mod_name_is_active(app->kbd.xkb_state, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0;
}

static void disarm_repeat(WlKeyboardState *kbd) {
    kbd->repeat_active = false;

    if (kbd->repeat_fd >= 0) {
        struct itimerspec off = {{0, 0}, {0, 0}};
        timerfd_settime(kbd->repeat_fd, 0, &off, NULL);
    }
}

static void arm_repeat(WlKeyboardState *kbd, uint32_t key) {
    if (kbd->repeat_fd < 0 || kbd->repeat_rate <= 0) {
        return;
    }

    int delay_ms = kbd->repeat_delay > 0 ? kbd->repeat_delay : 400;
    long interval_ns = 1000000000L / kbd->repeat_rate;
    struct itimerspec spec = {
        .it_interval = {interval_ns / 1000000000L, interval_ns % 1000000000L},
        .it_value = {delay_ms / 1000, (delay_ms % 1000) * 1000000L},
    };
    kbd->repeat_key = key;
    kbd->repeat_active = true;
    timerfd_settime(kbd->repeat_fd, 0, &spec, NULL);
}

static void wl_paste_cb(void *ctx) {
    linux_wl_request_paste((WlApp *)ctx, false);
}

static void wl_copy_cb(void *ctx, const char *utf8) {
    linux_wl_copy_text((WlApp *)ctx, utf8);
}

static void dispatch_key_press(WlApp *app, uint32_t key, bool is_repeat) {
    WlKeyboardState *kbd = &app->kbd;

    if (!kbd->xkb_state) {
        return;
    }

    xkb_keycode_t keycode = key + 8;
    xkb_keysym_t sym = xkb_state_key_get_one_sym(kbd->xkb_state, keycode);
    bool ctrl = linux_wl_ctrl_active(app);
    bool shift = shift_active(app);
    bool alt = alt_active(app);

    if (kbd->surface == app->mini.surface) {
        if (!is_repeat || (sym != XKB_KEY_Return && sym != XKB_KEY_KP_Enter && sym != XKB_KEY_space)) {
            linux_wl_mini_key(app, keycode, sym, shift, true);
        }

        return;
    }

    char utf8[64] = {0};
    int size = 0;

    if (!ctrl && !alt && ui_controller_is_editing(&app->controller)) {
        if (kbd->xkb_compose_state &&
            xkb_compose_state_feed(kbd->xkb_compose_state, sym) == XKB_COMPOSE_FEED_ACCEPTED) {
            enum xkb_compose_status status = xkb_compose_state_get_status(kbd->xkb_compose_state);

            if (status == XKB_COMPOSE_COMPOSING) {
                return;
            }

            if (status == XKB_COMPOSE_COMPOSED) {
                size = xkb_compose_state_get_utf8(kbd->xkb_compose_state, utf8, sizeof(utf8));
                xkb_compose_state_reset(kbd->xkb_compose_state);
            } else if (status == XKB_COMPOSE_CANCELLED) {
                xkb_compose_state_reset(kbd->xkb_compose_state);
                return;
            }
        }

        if (size <= 0) {
            size = xkb_state_key_get_utf8(kbd->xkb_state, keycode, utf8, sizeof(utf8));
        }
    }

    LinuxKeyCallbacks callbacks = {.paste = wl_paste_cb, .copy = wl_copy_cb};

    if (linux_dispatch_main_key(&app->controller, (uint32_t)sym, ctrl, shift, alt, is_repeat,
                                &kbd->space_down, utf8, size > 0 ? (size_t)size : 0, linux_milliseconds(),
                                &callbacks, app)) {
        app->dirty = true;
    }
}

void linux_wl_handle_repeat_timer(WlApp *app) {
    WlKeyboardState *kbd = &app->kbd;

    if (kbd->repeat_fd < 0) {
        return;
    }

    uint64_t expirations = 0;
    ssize_t count = read(kbd->repeat_fd, &expirations, sizeof(expirations));

    if (count <= 0 || !kbd->repeat_active || !kbd->surface) {
        return;
    }

    dispatch_key_press(app, kbd->repeat_key, true);
}

static void on_keyboard_keymap(void *data, struct wl_keyboard *keyboard, uint32_t format, int32_t fd,
                               uint32_t size) {
    (void)keyboard;
    WlApp *app = data;
    WlKeyboardState *kbd = &app->kbd;

    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || size == 0) {
        close(fd);
        return;
    }

    char *map_str = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);

    if (map_str == MAP_FAILED) {
        return;
    }

    if (!kbd->xkb_context) {
        kbd->xkb_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    }

    struct xkb_keymap *keymap =
        kbd->xkb_context ? xkb_keymap_new_from_string(kbd->xkb_context, map_str, XKB_KEYMAP_FORMAT_TEXT_V1,
                                                      XKB_KEYMAP_COMPILE_NO_FLAGS)
                         : NULL;
    munmap(map_str, size);

    if (!keymap) {
        return;
    }

    struct xkb_state *state = xkb_state_new(keymap);

    if (!state) {
        xkb_keymap_unref(keymap);
        return;
    }

    if (kbd->xkb_state) {
        xkb_state_unref(kbd->xkb_state);
    }

    if (kbd->xkb_keymap) {
        xkb_keymap_unref(kbd->xkb_keymap);
    }

    kbd->xkb_keymap = keymap;
    kbd->xkb_state = state;

    if (!kbd->xkb_compose_table && kbd->xkb_context) {
        const char *locale = setlocale(LC_CTYPE, NULL);
        kbd->xkb_compose_table = xkb_compose_table_new_from_locale(
            kbd->xkb_context, locale && locale[0] ? locale : "C", XKB_COMPOSE_COMPILE_NO_FLAGS);

        if (kbd->xkb_compose_table) {
            kbd->xkb_compose_state =
                xkb_compose_state_new(kbd->xkb_compose_table, XKB_COMPOSE_STATE_NO_FLAGS);
        }
    }
}

static void on_keyboard_enter(void *data, struct wl_keyboard *keyboard, uint32_t serial,
                              struct wl_surface *surface, struct wl_array *keys) {
    (void)keyboard;
    (void)serial;
    (void)keys;
    WlApp *app = data;
    app->kbd.surface = surface;
    app->main.focused = surface == app->main.surface;
}

static void on_keyboard_leave(void *data, struct wl_keyboard *keyboard, uint32_t serial,
                              struct wl_surface *surface) {
    (void)keyboard;
    (void)serial;
    WlApp *app = data;
    WlKeyboardState *kbd = &app->kbd;
    disarm_repeat(kbd);
    kbd->space_down = false;

    if (kbd->surface == surface) {
        kbd->surface = NULL;
    }

    if (surface == app->main.surface) {
        app->main.focused = false;
    } else if (surface == app->mini.surface) {
        linux_wl_mini_focus_out(app);
    }
}

static void on_keyboard_key(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t time,
                            uint32_t key, uint32_t state) {
    (void)keyboard;
    (void)time;
    WlApp *app = data;
    WlKeyboardState *kbd = &app->kbd;
    app->last_input_serial = serial;

    if (state == WL_KEYBOARD_KEY_STATE_RELEASED) {
        if (kbd->repeat_active && kbd->repeat_key == key) {
            disarm_repeat(kbd);
        }

        if (kbd->xkb_state) {
            xkb_keysym_t sym = xkb_state_key_get_one_sym(kbd->xkb_state, key + 8);

            if (sym == XKB_KEY_space) {
                kbd->space_down = false;
            }

            if (kbd->surface == app->mini.surface) {
                linux_wl_mini_key(app, key + 8, sym, shift_active(app), false);
            }
        }

        return;
    }

    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        dispatch_key_press(app, key, false);

        if (kbd->xkb_keymap && xkb_keymap_key_repeats(kbd->xkb_keymap, key + 8)) {
            arm_repeat(kbd, key);
        } else {
            disarm_repeat(kbd);
        }
    }
}

static void on_keyboard_modifiers(void *data, struct wl_keyboard *keyboard, uint32_t serial,
                                  uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
    (void)keyboard;
    (void)serial;
    WlApp *app = data;

    if (app->kbd.xkb_state) {
        xkb_state_update_mask(app->kbd.xkb_state, depressed, latched, locked, 0, 0, group);
    }
}

static void on_keyboard_repeat_info(void *data, struct wl_keyboard *keyboard, int32_t rate, int32_t delay) {
    (void)keyboard;
    WlApp *app = data;
    app->kbd.repeat_rate = rate;
    app->kbd.repeat_delay = delay;
}

static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = on_keyboard_keymap,
    .enter = on_keyboard_enter,
    .leave = on_keyboard_leave,
    .key = on_keyboard_key,
    .modifiers = on_keyboard_modifiers,
    .repeat_info = on_keyboard_repeat_info,
};

static void on_seat_capabilities(void *data, struct wl_seat *seat, uint32_t caps) {
    WlApp *app = data;
    WlKeyboardState *kbd = &app->kbd;

    if (caps & WL_SEAT_CAPABILITY_POINTER) {
        linux_wl_pointer_attach(app);
    } else {
        linux_wl_pointer_detach(app);
    }

    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !kbd->keyboard) {
        kbd->keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(kbd->keyboard, &keyboard_listener, app);
    } else if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD) && kbd->keyboard) {
        disarm_repeat(kbd);

        if (app->globals.seat_version >= WL_KEYBOARD_RELEASE_SINCE_VERSION) {
            wl_keyboard_release(kbd->keyboard);
        } else {
            wl_keyboard_destroy(kbd->keyboard);
        }

        kbd->keyboard = NULL;
    }
}

static void on_seat_name(void *data, struct wl_seat *seat, const char *name) {
    (void)data;
    (void)seat;
    (void)name;
}

static const struct wl_seat_listener seat_listener = {
    .capabilities = on_seat_capabilities,
    .name = on_seat_name,
};

void linux_wl_seat_bind(WlApp *app, struct wl_seat *seat, uint32_t version) {
    app->globals.seat = seat;
    app->globals.seat_version = version;
    app->kbd.repeat_rate = 25;
    app->kbd.repeat_delay = 400;
    app->kbd.repeat_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    app->clip.paste_fd = -1;
    wl_seat_add_listener(seat, &seat_listener, app);
    linux_wl_data_device_init(app);
}

void linux_wl_input_destroy(WlApp *app) {
    WlKeyboardState *kbd = &app->kbd;
    linux_wl_clipboard_destroy(app);
    linux_wl_pointer_destroy(app);

    if (kbd->repeat_fd >= 0) {
        close(kbd->repeat_fd);
        kbd->repeat_fd = -1;
    }

    if (kbd->keyboard) {
        if (app->globals.seat_version >= WL_KEYBOARD_RELEASE_SINCE_VERSION) {
            wl_keyboard_release(kbd->keyboard);
        } else {
            wl_keyboard_destroy(kbd->keyboard);
        }

        kbd->keyboard = NULL;
    }

    if (kbd->xkb_compose_state) {
        xkb_compose_state_unref(kbd->xkb_compose_state);
        kbd->xkb_compose_state = NULL;
    }

    if (kbd->xkb_compose_table) {
        xkb_compose_table_unref(kbd->xkb_compose_table);
        kbd->xkb_compose_table = NULL;
    }

    if (kbd->xkb_state) {
        xkb_state_unref(kbd->xkb_state);
        kbd->xkb_state = NULL;
    }

    if (kbd->xkb_keymap) {
        xkb_keymap_unref(kbd->xkb_keymap);
        kbd->xkb_keymap = NULL;
    }

    if (kbd->xkb_context) {
        xkb_context_unref(kbd->xkb_context);
        kbd->xkb_context = NULL;
    }
}
