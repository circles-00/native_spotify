#include "linux_keys.h"
#include "app.h"

// X11 KeySym and xkb_keysym_t share the same standardized keysym codes.
enum {
    SYM_SPACE = 0x0020u,
    SYM_PLUS = 0x002bu,
    SYM_MINUS = 0x002du,
    SYM_0 = 0x0030u,
    SYM_EQUAL = 0x003du,
    SYM_A = 0x0041u,
    SYM_F = 0x0046u,
    SYM_Z = 0x005au,
    SYM_UNDERSCORE = 0x005fu,
    SYM_a = 0x0061u,
    SYM_f = 0x0066u,
    SYM_z = 0x007au,
    SYM_ISO_LEFT_TAB = 0xfe20u,
    SYM_BACKSPACE = 0xff08u,
    SYM_TAB = 0xff09u,
    SYM_RETURN = 0xff0du,
    SYM_ESCAPE = 0xff1bu,
    SYM_HOME = 0xff50u,
    SYM_LEFT = 0xff51u,
    SYM_UP = 0xff52u,
    SYM_RIGHT = 0xff53u,
    SYM_DOWN = 0xff54u,
    SYM_END = 0xff57u,
    SYM_KP_ENTER = 0xff8du,
    SYM_KP_HOME = 0xff95u,
    SYM_KP_LEFT = 0xff96u,
    SYM_KP_UP = 0xff97u,
    SYM_KP_RIGHT = 0xff98u,
    SYM_KP_DOWN = 0xff99u,
    SYM_KP_END = 0xff9cu,
    SYM_KP_INSERT = 0xff9eu,
    SYM_KP_DELETE = 0xff9fu,
    SYM_KP_ADD = 0xffabu,
    SYM_KP_SUBTRACT = 0xffadu,
    SYM_KP_0 = 0xffb0u,
    SYM_DELETE = 0xffffu,
    SYM_XF86_AUDIO_PLAY = 0x1008ff14u,
    SYM_XF86_AUDIO_STOP = 0x1008ff15u,
    SYM_XF86_AUDIO_PREV = 0x1008ff16u,
    SYM_XF86_AUDIO_NEXT = 0x1008ff17u,
    SYM_XF86_AUDIO_PAUSE = 0x1008ff31u,
};

bool linux_keysym_mapped(uint32_t sym, SceneKey *mapped) {
    switch (sym) {
    case SYM_TAB:
    case SYM_ISO_LEFT_TAB:
        *mapped = KEY_TAB;
        return true;
    case SYM_RETURN:
    case SYM_KP_ENTER:
        *mapped = KEY_ENTER;
        return true;
    case SYM_BACKSPACE:
        *mapped = KEY_BACKSPACE;
        return true;
    case SYM_DELETE:
    case SYM_KP_DELETE:
        *mapped = KEY_DELETE;
        return true;
    case SYM_LEFT:
    case SYM_KP_LEFT:
        *mapped = KEY_LEFT;
        return true;
    case SYM_RIGHT:
    case SYM_KP_RIGHT:
        *mapped = KEY_RIGHT;
        return true;
    case SYM_UP:
    case SYM_KP_UP:
        *mapped = KEY_UP;
        return true;
    case SYM_DOWN:
    case SYM_KP_DOWN:
        *mapped = KEY_DOWN;
        return true;
    case SYM_HOME:
    case SYM_KP_HOME:
        *mapped = KEY_HOME;
        return true;
    case SYM_END:
    case SYM_KP_END:
        *mapped = KEY_END;
        return true;
    case SYM_ESCAPE:
        *mapped = KEY_ESCAPE;
        return true;
    case SYM_SPACE:
        *mapped = KEY_SPACE;
        return true;
    default:
        return false;
    }
}

bool linux_keysym_zoom(uint32_t sym, int *direction) {
    switch (sym) {
    case SYM_EQUAL:
    case SYM_PLUS:
    case SYM_KP_ADD:
        *direction = 1;
        return true;
    case SYM_MINUS:
    case SYM_UNDERSCORE:
    case SYM_KP_SUBTRACT:
        *direction = -1;
        return true;
    case SYM_0:
    case SYM_KP_0:
    case SYM_KP_INSERT:
        *direction = 0;
        return true;
    default:
        return false;
    }
}

bool linux_dispatch_main_key(UiController *controller, uint32_t sym, bool ctrl, bool shift, bool alt,
                             bool is_repeat, bool *space_down, const char *utf8, size_t utf8_len,
                             uint64_t now, const LinuxKeyCallbacks *callbacks, void *callback_ctx) {
    int zoom = 0;

    if (ctrl && !alt && linux_keysym_zoom(sym, &zoom)) {
        ui_controller_zoom(controller, zoom);
        return true;
    }

    if (ctrl && !alt && ((sym >= SYM_a && sym <= SYM_z) || (sym >= SYM_A && sym <= SYM_Z))) {
        char letter = (char)(sym >= SYM_A && sym <= SYM_Z ? sym - SYM_A + 'a' : sym);
        UiShortcutResult shortcut = ui_controller_shortcut(controller, letter, true);

        if (shortcut == UI_SHORTCUT_PASTE_SEARCH) {
            if (callbacks && callbacks->paste) {
                callbacks->paste(callback_ctx);
            }

            return true;
        }

        if (shortcut == UI_SHORTCUT_COPY_SEARCH || shortcut == UI_SHORTCUT_CUT_SEARCH) {
            char selected[SEARCH_CAPACITY];

            if (ui_controller_copy(controller, selected, sizeof(selected),
                                   shortcut == UI_SHORTCUT_CUT_SEARCH) &&
                callbacks && callbacks->copy) {
                callbacks->copy(callback_ctx, selected);
            }

            return true;
        }

        if (shortcut == UI_SHORTCUT_HANDLED) {
            return true;
        }
    }

    if (sym == SYM_XF86_AUDIO_PLAY) {
        app_action(ACTION_TOGGLE_PLAYBACK);
        return false;
    }

    if (sym == SYM_XF86_AUDIO_PAUSE || sym == SYM_XF86_AUDIO_STOP) {
        app_action(ACTION_PAUSE);
        return false;
    }

    if (sym == SYM_XF86_AUDIO_NEXT) {
        app_action(ACTION_NEXT);
        return false;
    }

    if (sym == SYM_XF86_AUDIO_PREV) {
        app_action(ACTION_PREVIOUS);
        return false;
    }

    bool editing = ui_controller_is_editing(controller);

    if (sym == SYM_SPACE && !editing) {
        if ((space_down && *space_down) || is_repeat) {
            return false;
        }

        if (space_down) {
            *space_down = true;
        }
    }

    SceneKey mapped;

    if (linux_keysym_mapped(sym, &mapped) && (sym != SYM_SPACE || !editing)) {
        ui_controller_key_mods(controller, mapped, shift, ctrl, now);

        char pending[SEARCH_CAPACITY];

        if (ui_controller_take_clipboard(controller, pending, sizeof(pending)) && callbacks &&
            callbacks->copy) {
            callbacks->copy(callback_ctx, pending);
        }

        return true;
    }

    if (!ctrl && !alt && (sym == SYM_f || sym == SYM_F) && !editing) {
        if (ui_controller_shortcut(controller, 'f', false) == UI_SHORTCUT_HANDLED) {
            return true;
        }
    }

    if (!ctrl && !alt && editing && utf8 && utf8_len > 0 && (unsigned char)utf8[0] >= 0x20 &&
        (unsigned char)utf8[0] != 0x7f) {
        ui_controller_text(controller, utf8, utf8_len);
        return true;
    }

    return false;
}
