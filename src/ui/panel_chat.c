#include "panel_chat.h"
#include "artwork_cache.h"
#include "dark_palette.h"
#include "panel_scene_internal.h"
#include "scene_internal.h"
#include "skeleton.h"

#include <string.h>
#include <time.h>

// NOTE: UI-thread copy of the core chat state, refreshed only when its revision changes.
static Chat shown;
static unsigned shown_revision;

const Chat *panel_chat_state(void) {
    return &shown;
}

void panel_chat_sync(Scene *scene) {
    if (!app_chat_copy(&shown, &shown_revision)) {
        return;
    }

    if (shown.open) {
        scene->chat_composing = false;
    }

    if (shown.restore_revision != scene->chat_restore_seen) {
        scene->chat_restore_seen = shown.restore_revision;

        if (!scene->chat_draft[0]) {
            copy_utf8(scene->chat_draft, sizeof(scene->chat_draft), shown.restore_draft);
            scene->chat_input = (InputState){0};
        }
    }
}

void panel_chat_pin(void) {
    if (shown.open) {
        artwork_pin(shown.active.image);

        for (unsigned i = 0; i < shown.history_count; ++i) {
            artwork_pin(shown.history[i].share_artwork);
        }

        return;
    }

    for (unsigned i = 0; i < shown.count; ++i) {
        artwork_pin(shown.chats[i].image);
    }
}

void scene_chat_send(Scene *scene) {
    if (!app_chat_send(scene->chat_draft)) {
        return;
    }

    scene->chat_draft[0] = 0;
    scene->chat_input = (InputState){0};
    scene->chat_follow = true;
}

void scene_chat_start_first(Scene *scene) {
    panel_chat_compose_submit(scene);
}

static void reset_view(Scene *scene) {
    scene->chat_shares = false;
    scene->chat_share_filter = 0;
    scene->chat_share_oldest = false;
    scene->panel_scroll = (Scroll){0};
    scene->panel_first = 0;
    scene->chat_measure_rev = 0;
    scene->chat_content_h = 0;
    scene->chat_seen_count = 0;
    scene->chat_follow = true;
}

static bool share_item(const ChatMessage *message, CatalogItem *item) {
    static const ItemKind kinds[] = {ITEM_TRACK,  ITEM_TRACK,   ITEM_ALBUM,  ITEM_PLAYLIST,
                                     ITEM_ARTIST, ITEM_EPISODE, ITEM_EPISODE};
    ChatShareKind kind = chat_share_kind(message->uri);

    if (kind == CHAT_SHARE_NONE || kind == CHAT_SHARE_SHOW) {
        return false;
    }

    *item = (CatalogItem){.kind = kinds[kind], .playable = true};
    copy_utf8(item->id, sizeof(item->id), strrchr(message->uri, ':') + 1);
    copy_utf8(item->title, sizeof(item->title), message->share_title);
    copy_utf8(item->detail, sizeof(item->detail), message->share_detail);
    copy_utf8(item->artwork, sizeof(item->artwork), message->share_artwork);
    return true;
}

bool panel_chat_share_openable(const ChatMessage *message) {
    CatalogItem item;
    return share_item(message, &item);
}

bool panel_chat_activate(Scene *scene, const View *view, HitId id) {
    if (id == HIT_CHAT_BACK) {
        if (scene->chat_composing && !shown.open) {
            scene->chat_composing = false;
            scene->focus = HIT_NONE;
            reset_view(scene);
            return true;
        }

        app_chat_back();
        reset_view(scene);
        return true;
    }

    if (id == HIT_CHAT_NEW) {
        reset_view(scene);
        panel_chat_compose_open(scene, view);
        return true;
    }

    if (id == HIT_CHAT_TAB_MESSAGES || id == HIT_CHAT_TAB_SHARES) {
        bool shares = id == HIT_CHAT_TAB_SHARES;

        if (scene->chat_shares != shares) {
            scene->chat_shares = shares;
            scene->panel_scroll = (Scroll){0};
            scene->chat_follow = !shares;
            scene->chat_measure_rev = 0;
        }

        return true;
    }

    if (id >= HIT_CHAT_FILTER_FIRST && id <= HIT_CHAT_FILTER_LAST) {
        unsigned filter = (unsigned)(id - HIT_CHAT_FILTER_FIRST) + 1;
        scene->chat_share_filter = scene->chat_share_filter == filter ? 0 : filter;
        scene->panel_scroll = (Scroll){0};
        return true;
    }

    if (id == HIT_CHAT_SORT) {
        scene->chat_share_oldest = !scene->chat_share_oldest;
        scene->panel_scroll = (Scroll){0};
        return true;
    }

    if (panel_chat_compose_activate(scene, id)) {
        return true;
    }

    if (id == HIT_CHAT_REFRESH || id == HIT_CHAT_RETRY) {
        app_chat_refresh();
        return true;
    }

    if (id == HIT_CHAT_SEND) {
        scene_chat_send(scene);
        return true;
    }

    if (id == HIT_CHAT_INPUT) {
        scene->focus = HIT_CHAT_INPUT;
        return true;
    }

    if (id >= HIT_CHAT_ROW_FIRST && id <= HIT_CHAT_ROW_LAST) {
        unsigned index = scene->panel_first + (unsigned)(id - HIT_CHAT_ROW_FIRST);
        reset_view(scene);
        app_chat_open(index);
        return true;
    }

    if (id >= HIT_CHAT_SHARE_FIRST && id <= HIT_CHAT_SHARE_LAST) {
        unsigned index = scene->chat_share_message[id - HIT_CHAT_SHARE_FIRST];
        CatalogItem item;

        if (index >= shown.history_count || !share_item(&shown.history[index], &item)) {
            return true;
        }

        if (item.kind == ITEM_TRACK || item.kind == ITEM_EPISODE) {
            app_play_track(&item);
        } else {
            scene_open_collection(scene, &item);
        }

        return true;
    }

    return false;
}

void panel_chat_round_button(Scene *scene, Canvas *canvas, HitId id, Icon icon, float inset) {
    if (!scene->hits[id].enabled) {
        return;
    }

    Rect rect = scene->hits[id].rect;

    if (scene->hover[id] > .01f) {
        canvas->box(canvas->context, rect, rect.h / 2, color_mix(DARK_CHROME, DARK_HOVER, scene->hover[id]));
    }

    canvas_icon(canvas, icon, (Rect){rect.x + inset, rect.y + inset, rect.w - inset * 2, rect.h - inset * 2},
                color_mix(DARK_MUTED, DARK_TEXT, scene->hover[id]));
}

void panel_chat_draw_avatar(Canvas *canvas, const ChatConversation *chat, Rect rect) {
    canvas_cover(canvas, chat->image, rect, rect.w / 2, chat->group ? ICON_FRIENDS : ICON_USER);
}

static void layout_inbox(Scene *scene, Rect rect) {
    float list_h = rect.h - CHAT_LIST_TOP - 8.0f;

    if (shown.count == 0) {
        scene->panel_scroll = (Scroll){0};
        Rect card = {rect.x + 12, rect.y + 52, rect.w - 24, 150};
        scene->hits[HIT_CHAT_RETRY] =
            (Hit){{card.x + 16, card.y + card.h - 52, card.w - 32, 36}, shown.inbox_state == CHAT_FAILED};
        return;
    }

    scroll_layout(&scene->panel_scroll, shown.count * CHAT_ROW_HEIGHT, list_h);
    scene->panel_first = (unsigned)(scene->panel_scroll.offset / CHAT_ROW_HEIGHT);

    if (scene->panel_first >= shown.count) {
        scene->panel_first = 0;
    }

    float top = rect.y + CHAT_LIST_TOP;
    float sub = scene->panel_scroll.offset - scene->panel_first * CHAT_ROW_HEIGHT;

    for (unsigned i = 0; i < CHAT_VISIBLE_SLOTS && scene->panel_first + i < shown.count; ++i) {
        float y = top + i * CHAT_ROW_HEIGHT - sub;
        float first = y > top ? y : top;
        float end = y + CHAT_ROW_HEIGHT < top + list_h ? y + CHAT_ROW_HEIGHT : top + list_h;

        if (end > first) {
            scene->hits[HIT_CHAT_ROW_FIRST + i] = (Hit){{rect.x + 8, first, rect.w - 16, end - first}, true};
        }
    }

    Rect thumb = scroll_thumb(&scene->panel_scroll, (Rect){rect.x + rect.w - 5, top, 4, list_h});
    scene->hits[HIT_SCROLL_PANEL] = (Hit){thumb, thumb.h > 0};
}

void panel_chat_layout(Scene *scene, const View *view, Rect rect) {
    panel_chat_sync(scene);

    if (scene->chat_composing && !shown.open) {
        panel_chat_compose_layout(scene, view, rect);
        return;
    }

    scene->hits[HIT_CHAT_REFRESH] = (Hit){{rect.x + rect.w - 71, rect.y + 11, 25, 26}, true};

    if (shown.open) {
        scene->hits[HIT_CHAT_BACK] = (Hit){{rect.x + 8, rect.y + 11, 26, 26}, true};
        panel_chat_thread_layout(scene, &shown, rect);
        return;
    }

    scene->hits[HIT_CHAT_NEW] = (Hit){{rect.x + rect.w - 102, rect.y + 11, 25, 26}, true};
    layout_inbox(scene, rect);
}

static void draw_inbox_empty(Scene *scene, Canvas *canvas, Rect rect) {
    if (shown.inbox_state == CHAT_LOADING || shown.inbox_state == CHAT_IDLE) {
        float top = rect.y + CHAT_LIST_TOP;

        for (unsigned i = 0; i < 6; ++i) {
            Rect row = {rect.x + 8, top + i * CHAT_ROW_HEIGHT + 2, rect.w - 16, CHAT_ROW_HEIGHT - 4};
            float text_w = row.w - 64;
            skeleton_block(canvas, (Rect){row.x + 6, row.y + 10, 40, 40}, 20);
            skeleton_block(canvas, (Rect){row.x + 56, row.y + 14, text_w * (i % 2 ? .42f : .55f), 11}, 4);
            skeleton_block(canvas, (Rect){row.x + 56, row.y + 34, text_w * (i % 3 ? .70f : .82f), 9}, 4);
        }

        return;
    }

    Rect card = {rect.x + 12, rect.y + 52, rect.w - 24, 150};
    canvas->box(canvas->context, card, 8, DARK_TILE);

    if (shown.inbox_state == CHAT_FAILED) {
        panel_label(canvas, "Messages unavailable", (Rect){card.x + 16, card.y + 16, card.w - 32, 22}, 15,
                    true, DARK_TEXT);
        panel_label(canvas, shown.error[0] ? shown.error : "Could not load your conversations.",
                    (Rect){card.x + 16, card.y + 44, card.w - 32, 44}, 12, false, DARK_MUTED);

        Rect button = scene->hits[HIT_CHAT_RETRY].rect;
        canvas->box(canvas->context, button, button.h / 2,
                    color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, scene->hover[HIT_CHAT_RETRY]));
        canvas->text(canvas->context, "Try again", button, 13, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                     DARK_TEXT);
        return;
    }

    panel_label(canvas, "No conversations yet", (Rect){card.x + 16, card.y + 16, card.w - 32, 22}, 15, true,
                DARK_TEXT);
    panel_label(canvas, "Conversations you start in Spotify on your phone will appear here.",
                (Rect){card.x + 16, card.y + 44, card.w - 32, 60}, 12, false, DARK_MUTED);
}

static void draw_inbox(Scene *scene, Canvas *canvas, Rect rect) {
    if (shown.count == 0) {
        draw_inbox_empty(scene, canvas, rect);
        return;
    }

    float list_h = rect.h - CHAT_LIST_TOP - 8.0f;
    float top = rect.y + CHAT_LIST_TOP;
    float sub = scene->panel_scroll.offset - scene->panel_first * CHAT_ROW_HEIGHT;
    uint64_t now_ms = (uint64_t)time(NULL) * 1000ULL;

    canvas->clip(canvas->context, (Rect){rect.x + 4, top, rect.w - 8, list_h > 0 ? list_h : 0}, 0);

    for (unsigned i = 0; i < CHAT_VISIBLE_SLOTS && scene->panel_first + i < shown.count; ++i) {
        const ChatConversation *chat = &shown.chats[scene->panel_first + i];
        HitId id = (HitId)(HIT_CHAT_ROW_FIRST + i);
        float y = top + i * CHAT_ROW_HEIGHT - sub;

        if (y + CHAT_ROW_HEIGHT <= top || y >= top + list_h) {
            continue;
        }

        Rect row = {rect.x + 8, y + 2, rect.w - 16, CHAT_ROW_HEIGHT - 4};

        if (scene->hover[id] > .01f || scene->focus == id) {
            canvas->box(canvas->context, row, 6, color_mix(DARK_CHROME, DARK_HOVER, scene->hover[id]));
        }

        panel_chat_draw_avatar(canvas, chat, (Rect){row.x + 6, row.y + 10, 40, 40});

        char age[16] = {0};

        if (chat->time_ms) {
            friends_format_age(chat->time_ms, now_ms, age, sizeof(age));
        }

        float age_w = age[0] && canvas->measure ? canvas->measure(canvas->context, age, 11) + 4.0f : 0.0f;
        float text_x = row.x + 56;
        float text_w = row.w - 64 - age_w - (chat->unread ? 16.0f : 0.0f);

        panel_label(canvas, chat->name, (Rect){text_x, row.y + 11, text_w, 18}, 13, true, DARK_TEXT);
        panel_label(canvas, chat->preview,
                    (Rect){text_x, row.y + 31, row.w - 72 - (chat->unread ? 16 : 0), 17}, 12, chat->unread,
                    chat->unread ? DARK_TEXT : DARK_MUTED);

        if (age[0]) {
            canvas->text(canvas->context, age, (Rect){row.x + row.w - age_w - 6, row.y + 11, age_w, 18}, 11,
                         TEXT_VCENTER, DARK_MUTED);
        }

        if (chat->unread) {
            canvas->box(canvas->context, (Rect){row.x + row.w - 16, row.y + 36, 8, 8}, 4, DARK_ACCENT);
        }
    }

    canvas->unclip(canvas->context);
}

void panel_chat_draw(Scene *scene, const View *view, Canvas *canvas, Rect rect) {
    (void)view;
    canvas->box(canvas->context, rect, 0, DARK_CHROME);
    canvas->box(canvas->context, (Rect){rect.x, rect.y, 1, rect.h}, 0, DARK_BORDER);
    canvas->clip(canvas->context, rect, 0);

    if (scene->chat_composing && !shown.open) {
        panel_chat_round_button(scene, canvas, HIT_PANEL_CLOSE, ICON_CLOSE, 6);
        panel_chat_compose_draw(scene, canvas, rect);
        canvas->unclip(canvas->context);
        return;
    }

    if (shown.open) {
        panel_chat_round_button(scene, canvas, HIT_CHAT_BACK, ICON_CHEVRON_LEFT, 5);
        panel_chat_draw_avatar(canvas, &shown.active, (Rect){rect.x + 40, rect.y + 11, 26, 26});
        panel_label(canvas, shown.active.name, (Rect){rect.x + 74, rect.y + 13, rect.w - 150, 22}, 15, true,
                    DARK_TEXT);
    } else {
        panel_label(canvas, "Messages", (Rect){rect.x + 12, rect.y + 10, rect.w - 90, 24}, 15, true,
                    DARK_TEXT);
    }

    panel_chat_round_button(scene, canvas, HIT_CHAT_REFRESH, ICON_REFRESH, 5);
    panel_chat_round_button(scene, canvas, HIT_CHAT_NEW, ICON_PLUS, 5);
    panel_chat_round_button(scene, canvas, HIT_PANEL_CLOSE, ICON_CLOSE, 6);

    if (shown.open) {
        panel_chat_thread_draw(scene, &shown, canvas, rect);
    } else {
        draw_inbox(scene, canvas, rect);
    }

    canvas->unclip(canvas->context);
}
