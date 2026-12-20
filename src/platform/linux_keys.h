#ifndef NATIVE_LINUX_KEYS_H
#define NATIVE_LINUX_KEYS_H

#include "controller.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    void (*paste)(void *ctx);
    void (*copy)(void *ctx, const char *utf8);
} LinuxKeyCallbacks;

bool linux_keysym_mapped(uint32_t sym, SceneKey *mapped);
bool linux_keysym_zoom(uint32_t sym, int *direction);

// Shared keyboard dispatch for the main Linux window (X11 and Wayland use identical keysym values).
// Returns true if the scene state may have changed and should be repainted.
bool linux_dispatch_main_key(UiController *controller, uint32_t sym, bool ctrl, bool shift, bool alt,
                             bool is_repeat, bool *space_down, const char *utf8, size_t utf8_len,
                             uint64_t now, const LinuxKeyCallbacks *callbacks, void *callback_ctx);

#endif
