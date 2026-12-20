#ifndef NATIVE_LINUX_BACKEND_INTERNAL_H
#define NATIVE_LINUX_BACKEND_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    LINUX_BACKEND_AUTO,
    LINUX_BACKEND_WAYLAND_ONLY,
    LINUX_BACKEND_X11_ONLY,
} LinuxBackendChoice;

uint64_t linux_milliseconds(void);
LinuxBackendChoice linux_backend_choice(const char *override_env, const char *wayland_display,
                                        bool wayland_compiled);

int linux_x11_run(bool smoke_test);
void linux_x11_wake(void);
void linux_x11_paste_engine_key(void);

#ifdef HAVE_WAYLAND
int linux_wl_run(bool smoke_test, bool *connected_out);
void linux_wl_wake(void);
void linux_wl_paste_engine_key(void);
#endif

#endif
