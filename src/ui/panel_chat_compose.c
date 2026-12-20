#include "dark_palette.h"
#include "panel_chat.h"
#include "panel_scene_internal.h"
#include "scene_internal.h"
#include "skeleton.h"

#include <stdio.h>
#include <string.h>

#define COMPOSE_LIST_TOP 100.0f

// NOTE: Rebuilt on every layout so the draw and the click map use the same order.
static ChatRecipient rows[CHAT_RECIPIENT_LIMIT];
static unsigned row_count;

void panel_chat_compose_open(Scene *scene, const View *view) {
    scene->chat_composing = true;
    scene->chat_recipient_query[0] = 0;
    scene->chat_recipient_input = (InputState){0};
    scene->focus = HIT_CHAT_RECIPIENT_SEARCH;
    scene->panel_scroll = (Scroll){0};
    scene->panel_first = 0;

    // NOTE: Friends come from Listening Activity; load them when they were never fetched.
    if (view->friends.connected && !view->friends.count && view->friends.state != FRIENDS_LOADING) {
        app_friends_refresh();
    }
}

void panel_chat_compose_layout(Scene *scene, const View *view, Rect rect) {
    const Chat *chat = panel_chat_state();
    row_count = chat_recipients(view, chat, scene->chat_recipient_query, false, rows, CHAT_RECIPIENT_LIMIT);

    scene->hits[HIT_CHAT_BACK] = (Hit){{rect.x + 8, rect.y + 11, 26, 26}, true};
    scene->hits[HIT_CHAT_RECIPIENT_SEARCH] = (Hit){{rect.x + 12, rect.y + 52, rect.w - 24, 36}, true};

    float top = rect.y + COMPOSE_LIST_TOP;
    float list_h = rect.h - COMPOSE_LIST_TOP - 8.0f;
    scroll_layout(&scene->panel_scroll, row_count * CHAT_ROW_HEIGHT, list_h);
    scene->panel_first = (unsigned)(scene->panel_scroll.offset / CHAT_ROW_HEIGHT);

    if (scene->panel_first >= row_count) {
        scene->panel_first = 0;
    }

    float sub = scene->panel_scroll.offset - scene->panel_first * CHAT_ROW_HEIGHT;
    bool enabled = !chat->starting;

    for (unsigned i = 0; i < CHAT_VISIBLE_SLOTS && scene->panel_first + i < row_count; ++i) {
        float y = top + i * CHAT_ROW_HEIGHT - sub;
        float first = y > top ? y : top;
        float end = y + CHAT_ROW_HEIGHT < top + list_h ? y + CHAT_ROW_HEIGHT : top + list_h;

        if (end > first) {
            scene->hits[HIT_CHAT_RECIPIENT_FIRST + i] =
                (Hit){{rect.x + 8, first, rect.w - 16, end - first}, enabled};
        }
    }

    Rect thumb = scroll_thumb(&scene->panel_scroll, (Rect){rect.x + rect.w - 5, top, 4, list_h});
    scene->hits[HIT_SCROLL_PANEL] = (Hit){thumb, thumb.h > 0};
}

static bool start(unsigned index) {
    if (index >= row_count) {
        return false;
    }

    const ChatRecipient *row = &rows[index];
    return app_chat_start(row->user, row->name, row->image);
}

bool panel_chat_compose_submit(Scene *scene) {
    (void)scene;
    return start(0);
}

bool panel_chat_compose_activate(Scene *scene, HitId id) {
    if (id == HIT_CHAT_RECIPIENT_SEARCH) {
        scene->focus = HIT_CHAT_RECIPIENT_SEARCH;
        return true;
    }

    if (id >= HIT_CHAT_RECIPIENT_FIRST && id <= HIT_CHAT_RECIPIENT_LAST) {
        start(scene->panel_first + (unsigned)(id - HIT_CHAT_RECIPIENT_FIRST));
        return true;
    }

    return false;
}

static void draw_row(Scene *scene, Canvas *canvas, const ChatRecipient *row, HitId id, Rect box) {
    if (scene->hover[id] > .01f || scene->focus == id) {
        canvas->box(canvas->context, box, 6, color_mix(DARK_CHROME, DARK_HOVER, scene->hover[id]));
    }

    ChatConversation avatar = {.group = row->group};
    copy_utf8(avatar.image, sizeof(avatar.image), row->image);
    panel_chat_draw_avatar(canvas, &avatar, (Rect){box.x + 6, box.y + 10, 40, 40});

    char detail[192];
    const char *source = row->exact ? "Exact username" : row->recent ? "Recent conversation" : "Friend";

    if (row->exact || !row->user[0]) {
        copy_utf8(detail, sizeof(detail), source);
    } else {
        snprintf(detail, sizeof(detail), "@%s · %s", row->user, source);
    }

    panel_label(canvas, row->name, (Rect){box.x + 56, box.y + 11, box.w - 64, 18}, 13, true, DARK_TEXT);
    panel_label(canvas, detail, (Rect){box.x + 56, box.y + 31, box.w - 64, 17}, 12, false, DARK_MUTED);
}

void panel_chat_compose_draw(Scene *scene, Canvas *canvas, Rect rect) {
    const Chat *chat = panel_chat_state();
    panel_chat_round_button(scene, canvas, HIT_CHAT_BACK, ICON_CHEVRON_LEFT, 5);
    panel_label(canvas, "New message", (Rect){rect.x + 42, rect.y + 13, rect.w - 120, 22}, 15, true,
                DARK_TEXT);

    Rect input = scene->hits[HIT_CHAT_RECIPIENT_SEARCH].rect;
    bool focused = scene->focus == HIT_CHAT_RECIPIENT_SEARCH;
    canvas->box(canvas->context, input, input.h / 2,
                focused ? DARK_CONTROL
                        : color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_CHAT_RECIPIENT_SEARCH]));
    canvas_icon(canvas, ICON_SEARCH, (Rect){input.x + 12, input.y + 10, 16, 16}, DARK_MUTED);
    scene_draw_input_text(scene, canvas, (Rect){input.x + 36, input.y, input.w - 46, input.h},
                          scene->chat_recipient_query, "Name or Spotify username", HIT_CHAT_RECIPIENT_SEARCH,
                          focused);

    float top = rect.y + COMPOSE_LIST_TOP;
    float list_h = rect.h - COMPOSE_LIST_TOP - 8.0f;

    if (chat->starting || chat->error[0]) {
        Rect banner = {rect.x + 12, rect.y + rect.h - 40, rect.w - 24, 30};
        canvas->box(canvas->context, banner, 8, DARK_SHEET);
        panel_label(canvas, chat->starting ? "Opening conversation…" : chat->error,
                    (Rect){banner.x + 10, banner.y + 7, banner.w - 20, 16}, 12, false,
                    chat->starting ? DARK_MUTED : DARK_ERROR);
        list_h -= 40.0f;
    }

    if (!row_count) {
        if (chat->inbox_state == CHAT_LOADING) {
            for (unsigned i = 0; i < 5; ++i) {
                Rect row = {rect.x + 8, top + i * CHAT_ROW_HEIGHT + 2, rect.w - 16, CHAT_ROW_HEIGHT - 4};
                skeleton_block(canvas, (Rect){row.x + 6, row.y + 10, 40, 40}, 20);
                skeleton_block(canvas, (Rect){row.x + 56, row.y + 14, (row.w - 64) * .5f, 11}, 4);
                skeleton_block(canvas, (Rect){row.x + 56, row.y + 34, (row.w - 64) * .7f, 9}, 4);
            }

            return;
        }

        panel_label(canvas, "Enter an exact Spotify username to start a conversation.",
                    (Rect){rect.x + 16, top + 8, rect.w - 32, 40}, 12, false, DARK_MUTED);
        return;
    }

    float sub = scene->panel_scroll.offset - scene->panel_first * CHAT_ROW_HEIGHT;
    canvas->clip(canvas->context, (Rect){rect.x + 4, top, rect.w - 8, list_h > 0 ? list_h : 0}, 0);

    for (unsigned i = 0; i < CHAT_VISIBLE_SLOTS && scene->panel_first + i < row_count; ++i) {
        float y = top + i * CHAT_ROW_HEIGHT - sub;

        if (y + CHAT_ROW_HEIGHT <= top || y >= top + list_h) {
            continue;
        }

        Rect box = {rect.x + 8, y + 2, rect.w - 16, CHAT_ROW_HEIGHT - 4};
        draw_row(scene, canvas, &rows[scene->panel_first + i], (HitId)(HIT_CHAT_RECIPIENT_FIRST + i), box);
    }

    canvas->unclip(canvas->context);
}
