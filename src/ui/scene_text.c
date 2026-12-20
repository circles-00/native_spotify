#include "scene_input_internal.h"
#include "builder_scene.h"
#include "platform.h"

#include <string.h>

void scene_query_changed(Scene *scene) {
    scene->search_history_open = !scene->query[0] && scene->focus == HIT_SEARCH;
    scene->search_due = scene->query[0] ? platform_milliseconds() + 180 : 0;
    scene->animating = scene->search_due != 0 || scene->animating;

    if (!scene->query[0] && scene->section == BROWSE_SEARCH) {
        scene->home_page = 0;
        scene->home = true;
        scene->pending_browse = false;
    }
}

static bool is_word_byte(unsigned char byte) {
    return (byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') ||
           byte == '_' || byte >= 0x80;
}

static unsigned utf8_prev(const char *s, unsigned pos) {
    if (pos == 0) {
        return 0;
    }

    pos -= 1;

    while (pos > 0 && ((unsigned char)s[pos] & 0xc0) == 0x80) {
        pos -= 1;
    }

    return pos;
}

static unsigned utf8_next(const char *s, unsigned pos, unsigned len) {
    if (pos >= len) {
        return len;
    }

    ++pos;

    while (pos < len && ((unsigned char)s[pos] & 0xc0) == 0x80) {
        ++pos;
    }

    return pos;
}

static unsigned word_prev(const char *s, unsigned pos) {
    while (pos > 0 && (s[pos - 1] == ' ' || s[pos - 1] == '\t')) {
        pos -= 1;
    }

    if (pos == 0) {
        return 0;
    }

    bool word = is_word_byte((unsigned char)s[pos - 1]);

    while (pos > 0 && s[pos - 1] != ' ' && s[pos - 1] != '\t' &&
           is_word_byte((unsigned char)s[pos - 1]) == word) {
        pos -= 1;
    }

    return pos;
}

static unsigned word_next(const char *s, unsigned pos, unsigned len) {
    if (pos >= len) {
        return len;
    }

    if (s[pos] != ' ' && s[pos] != '\t') {
        bool word = is_word_byte((unsigned char)s[pos]);

        while (pos < len && s[pos] != ' ' && s[pos] != '\t' && is_word_byte((unsigned char)s[pos]) == word) {
            ++pos;
        }
    }

    while (pos < len && (s[pos] == ' ' || s[pos] == '\t')) {
        ++pos;
    }

    return pos;
}

static bool active_input(Scene *scene, char **buffer, InputState **state) {
    if (scene->focus == HIT_LIST_FILTER) {
        *buffer = scene->list_filter;
        *state = &scene->filter_input;
    } else if (scene->focus == HIT_LIBRARY_FILTER) {
        *buffer = scene->library_filter;
        *state = &scene->library_filter_input;
    } else if (scene->focus == HIT_CREATE_NAME) {
        *buffer = scene->create_name;
        *state = &scene->create_input;
    } else if (scene->focus == HIT_PLAYLIST_RENAME) {
        *buffer = scene->playlist_rename;
        *state = &scene->playlist_rename_input;
    } else if (scene->focus == HIT_CLIENT_ID) {
        *buffer = scene->client_id;
        *state = &scene->client_id_input;
    } else if (scene->focus == HIT_BUILDER_SEARCH) {
        *buffer = scene->builder_search;
        *state = &scene->builder_search_input;
    } else if (scene->focus == HIT_ADD_SONG_SEARCH) {
        *buffer = scene->add_song_query;
        *state = &scene->add_song_input;
    } else if (scene->focus == HIT_SEARCH) {
        *buffer = scene->query;
        *state = &scene->search_input;
    } else if (scene->focus == HIT_CHAT_INPUT) {
        *buffer = scene->chat_draft;
        *state = &scene->chat_input;
    } else if (scene->focus == HIT_CHAT_RECIPIENT_SEARCH) {
        *buffer = scene->chat_recipient_query;
        *state = &scene->chat_recipient_input;
    } else if (scene->focus == HIT_SHARE_SEARCH) {
        *buffer = scene->share_query;
        *state = &scene->share_input;
    } else {
        return false;
    }

    unsigned len = (unsigned)strlen(*buffer);

    if ((*state)->cursor > len) {
        (*state)->cursor = len;
    }

    if ((*state)->anchor > len) {
        (*state)->anchor = len;
    }

    if (scene->select_all && len > 0 && (*state)->cursor == (*state)->anchor) {
        (*state)->anchor = 0;
        (*state)->cursor = len;
    }

    return true;
}

static void sync_select_all(Scene *scene, const char *buffer, const InputState *state) {
    unsigned len = (unsigned)strlen(buffer);
    const unsigned start = state->cursor < state->anchor ? state->cursor : state->anchor;
    const unsigned end = state->cursor < state->anchor ? state->anchor : state->cursor;
    scene->select_all = len > 0 && start == 0 && end == len;
}

static void input_notify_changed(Scene *scene) {
    if (scene->focus == HIT_LIST_FILTER) {
        app_list_filter(scene->list_filter);
        return;
    }

    if (scene->focus == HIT_CHAT_RECIPIENT_SEARCH) {
        scene->panel_scroll = (Scroll){0};
        scene->panel_first = 0;
        return;
    }

    if (scene->focus == HIT_LIBRARY_FILTER) {
        scene->library_scroll = (Scroll){0};
        scene->library_first = 0;
        app_library_filter(scene->library_filter);
        return;
    }

    if (scene->focus == HIT_SEARCH) {
        scene_query_changed(scene);
        return;
    }

    if (scene->focus == HIT_BUILDER_SEARCH) {
        builder_scene_search_changed(scene);
        scene->animating = scene->builder_search_due != 0 || scene->animating;
        return;
    }

    if (scene->focus == HIT_ADD_SONG_SEARCH) {
        scene->add_song_due = scene->add_song_query[0] ? platform_milliseconds() + 260 : 0;

        if (!scene->add_song_query[0]) {
            app_rec_seed_search("", SEARCH_SONGS);
        }

        scene->animating = scene->add_song_due != 0 || scene->animating;
    }
}

static bool edit_input_replace(Scene *scene, char *buffer, InputState *state, const char *text, size_t size) {
    if (size > 0 && (!text || !search_input_valid(text, size))) {
        return false;
    }

    // NOTE: The message box holds a longer draft than the search fields.
    size_t capacity = scene->focus == HIT_CHAT_INPUT ? CHAT_DRAFT_CAPACITY : SEARCH_CAPACITY;
    unsigned len = (unsigned)strlen(buffer);
    const unsigned start = state->cursor < state->anchor ? state->cursor : state->anchor;
    const unsigned end = state->cursor < state->anchor ? state->anchor : state->cursor;
    size_t after_len = (size_t)len - (end - start) + size;

    if (after_len >= capacity) {
        return false;
    }

    char next[CHAT_DRAFT_CAPACITY] = {0};

    if (start > 0) {
        memcpy(next, buffer, start);
    }

    if (size > 0) {
        memcpy(next + start, text, size);
    }

    memcpy(next + start + size, buffer + end, (size_t)(len - end) + 1);
    memcpy(buffer, next, after_len + 1);
    state->cursor = (unsigned)(start + size);
    state->anchor = state->cursor;
    scene->select_all = false;
    scene->input_click_pending = false;
    input_notify_changed(scene);
    return true;
}

void scene_select_input_all(Scene *scene) {
    char *buffer = NULL;
    InputState *state = NULL;

    if (!active_input(scene, &buffer, &state)) {
        scene->select_all = false;
        return;
    }

    state->anchor = 0;
    state->cursor = (unsigned)strlen(buffer);
    scene->select_all = true;
    scene->input_click_pending = false;
}

bool scene_copy(Scene *scene, char *out, size_t capacity, bool cut) {
    char *buffer = NULL;
    InputState *state = NULL;

    if (!out || !capacity || !active_input(scene, &buffer, &state)) {
        return false;
    }

    const unsigned start = state->cursor < state->anchor ? state->cursor : state->anchor;
    const unsigned end = state->cursor < state->anchor ? state->anchor : state->cursor;

    if (start == end) {
        out[0] = 0;
        return false;
    }

    size_t count = end - start;

    if (count >= capacity) {
        count = capacity - 1;
    }

    memcpy(out, buffer + start, count);
    out[count] = 0;

    if (cut) {
        edit_input_replace(scene, buffer, state, NULL, 0);
    }

    return true;
}

bool scene_input(Scene *scene, const char *text, size_t size) {
    char *buffer = NULL;
    InputState *state = NULL;

    if (!active_input(scene, &buffer, &state)) {
        return false;
    }

    return edit_input_replace(scene, buffer, state, text, size);
}

bool scene_edit_key(Scene *scene, const View *view, SceneKey key, bool shift, bool ctrl) {
    char *buffer = NULL;
    InputState *state = NULL;

    if (active_input(scene, &buffer, &state)) {
        unsigned len = (unsigned)strlen(buffer);
        const unsigned start = state->cursor < state->anchor ? state->cursor : state->anchor;
        const unsigned end = state->cursor < state->anchor ? state->anchor : state->cursor;

        if (key == KEY_ENTER) {
            if (scene->focus == HIT_CLIENT_ID) {
                if (app_set_client_id(scene->client_id)) {
                    app_connect();
                }

                return true;
            }

            if (scene->focus == HIT_LIST_FILTER) {
                app_list_filter(scene->list_filter);
                return true;
            }

            if (scene->focus == HIT_LIBRARY_FILTER) {
                app_library_filter(scene->library_filter);
                return true;
            }

            if (scene->focus == HIT_CREATE_NAME) {
                scene_activate(scene, view, HIT_CREATE_PRIMARY);
                return true;
            }

            if (scene->focus == HIT_PLAYLIST_RENAME) {
                scene->playlist_editing = false;

                if (scene->playlist_rename[0] && spotify_id_valid(view->list.request.id)) {
                    copy_utf8(scene->collection, sizeof(scene->collection), scene->playlist_rename);
                    app_playlist_update(view->list.request.id, scene->playlist_rename, -1);
                }

                scene->focus = HIT_NONE;
                return true;
            }

            if (scene->focus == HIT_BUILDER_SEARCH) {
                builder_scene_search_submit(scene);
                return true;
            }

            if (scene->focus == HIT_CHAT_INPUT) {
                scene_chat_send(scene);
                return true;
            }

            if (scene->focus == HIT_CHAT_RECIPIENT_SEARCH) {
                scene_chat_start_first(scene);
                return true;
            }

            if (scene->focus == HIT_SHARE_SEARCH) {
                return true;
            }

            if (scene->focus == HIT_ADD_SONG_SEARCH) {
                scene->add_song_due = 0;
                app_rec_seed_search(scene->add_song_query, SEARCH_SONGS);
                return true;
            }

            scene->search_history_open = false;
            scene_search(scene);
            return true;
        }

        if (key == KEY_BACKSPACE) {
            if (start < end) {
                edit_input_replace(scene, buffer, state, NULL, 0);
            } else if (state->cursor > 0) {
                state->anchor = ctrl ? word_prev(buffer, state->cursor) : utf8_prev(buffer, state->cursor);
                edit_input_replace(scene, buffer, state, NULL, 0);
            } else {
                scene->select_all = false;
            }

            return true;
        }

        if (key == KEY_DELETE) {
            if (start < end) {
                edit_input_replace(scene, buffer, state, NULL, 0);
            } else if (state->cursor < len) {
                state->anchor =
                    ctrl ? word_next(buffer, state->cursor, len) : utf8_next(buffer, state->cursor, len);
                edit_input_replace(scene, buffer, state, NULL, 0);
            } else {
                scene->select_all = false;
            }

            return true;
        }

        if (key == KEY_LEFT) {
            unsigned next = (!shift && !ctrl && start < end) ? start
                            : ctrl                           ? word_prev(buffer, state->cursor)
                                                             : utf8_prev(buffer, state->cursor);
            state->cursor = next;

            if (!shift) {
                state->anchor = next;
            }

            scene->input_click_pending = false;
            sync_select_all(scene, buffer, state);
            return true;
        }

        if (key == KEY_RIGHT) {
            unsigned next = (!shift && !ctrl && start < end) ? end
                            : ctrl                           ? word_next(buffer, state->cursor, len)
                                                             : utf8_next(buffer, state->cursor, len);
            state->cursor = next;

            if (!shift) {
                state->anchor = next;
            }

            scene->input_click_pending = false;
            sync_select_all(scene, buffer, state);
            return true;
        }

        if (key == KEY_HOME) {
            state->cursor = 0;

            if (!shift) {
                state->anchor = 0;
            }

            scene->input_click_pending = false;
            sync_select_all(scene, buffer, state);
            return true;
        }

        if (key == KEY_END) {
            state->cursor = len;

            if (!shift) {
                state->anchor = len;
            }

            scene->input_click_pending = false;
            sync_select_all(scene, buffer, state);
            return true;
        }

        if (scene->focus == HIT_SEARCH || key == KEY_SPACE) {
            return true;
        }
    }

    return false;
}
