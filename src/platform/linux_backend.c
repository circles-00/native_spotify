#define _POSIX_C_SOURCE 200809L
#include "linux_backend_internal.h"
#include "ui.h"

#include <ctype.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

typedef enum {
    ACTIVE_NONE = 0,
    ACTIVE_X11 = 1,
    ACTIVE_WAYLAND = 2,
} ActiveBackend;

static _Atomic int active_backend = ACTIVE_NONE;

uint64_t linux_milliseconds(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
}

static bool equals_ci(const char *left, const char *right) {
    if (!left || !right) {
        return false;
    }

    while (*left && *right) {
        if (tolower((unsigned char)*left) != tolower((unsigned char)*right)) {
            return false;
        }

        ++left;
        ++right;
    }

    return *left == 0 && *right == 0;
}

LinuxBackendChoice linux_backend_choice(const char *override_env, const char *wayland_display,
                                        bool wayland_compiled) {
    if (equals_ci(override_env, "x11")) {
        return LINUX_BACKEND_X11_ONLY;
    }

    if (equals_ci(override_env, "wayland")) {
        return wayland_compiled ? LINUX_BACKEND_WAYLAND_ONLY : LINUX_BACKEND_X11_ONLY;
    }

    if (wayland_compiled && wayland_display && wayland_display[0]) {
        return LINUX_BACKEND_AUTO;
    }

    return LINUX_BACKEND_X11_ONLY;
}

void ui_wake(void) {
    int backend = atomic_load_explicit(&active_backend, memory_order_acquire);

#ifdef HAVE_WAYLAND
    if (backend == ACTIVE_WAYLAND) {
        linux_wl_wake();
        return;
    }
#endif

    if (backend == ACTIVE_X11) {
        linux_x11_wake();
    }
}

void ui_paste_engine_key(void) {
    int backend = atomic_load_explicit(&active_backend, memory_order_acquire);

#ifdef HAVE_WAYLAND
    if (backend == ACTIVE_WAYLAND) {
        linux_wl_paste_engine_key();
        return;
    }
#endif

    if (backend == ACTIVE_X11) {
        linux_x11_paste_engine_key();
    }
}

int ui_run(bool smoke_test) {
    const char *override_env = getenv("NATIVE_SPOTIFY_BACKEND");

#ifdef HAVE_WAYLAND
    const char *wayland_display = getenv("WAYLAND_DISPLAY");
    LinuxBackendChoice choice = linux_backend_choice(override_env, wayland_display, true);

    if (choice == LINUX_BACKEND_WAYLAND_ONLY || choice == LINUX_BACKEND_AUTO) {
        bool connected = false;
        atomic_store_explicit(&active_backend, ACTIVE_WAYLAND, memory_order_release);
        int result = linux_wl_run(smoke_test, &connected);

        if (connected || choice == LINUX_BACKEND_WAYLAND_ONLY) {
            atomic_store_explicit(&active_backend, ACTIVE_NONE, memory_order_release);

            if (!connected) {
                fprintf(stderr, "No Wayland display.\n");
            }

            return result;
        }
    }
#else
    if (equals_ci(override_env, "wayland")) {
        fprintf(stderr, "Wayland backend was not enabled in this build.\n");
        return 1;
    }
#endif

    atomic_store_explicit(&active_backend, ACTIVE_X11, memory_order_release);
    int result = linux_x11_run(smoke_test);
    atomic_store_explicit(&active_backend, ACTIVE_NONE, memory_order_release);
    return result;
}
