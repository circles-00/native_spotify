#include "share_dialog.h"
#include "artwork_cache.h"
#include "dark_palette.h"
#include "panel_chat.h"
#include "scene_draw_internal.h"
#include "scene_internal.h"
#include "skeleton.h"

#include <stdio.h>
#include <string.h>

#define SHARE_ROW_HEIGHT 52.0f
#define SHARE_CARD_TOP 56.0f
#define SHARE_CARD_HEIGHT 72.0f
#define SHARE_SECTION_TOP 146.0f
#define SHARE_SEARCH_TOP 174.0f
#define SHARE_LIST_TOP 222.0f

// NOTE: Rebuilt on every layout so the draw and the click map use the same order.
static ChatRecipient rows[SHARE_DIALOG_ROWS];
static unsigned row_count;

bool share_item_uri(const CatalogItem *item, char *out, size_t capacity) {
    const char *type = item->kind == ITEM_TRACK      ? "track"
                       : item->kind == ITEM_ALBUM    ? "album"
                       : item->kind == ITEM_PLAYLIST ? "playlist"
                       : item->kind == ITEM_ARTIST   ? "artist"
                       : item->kind == ITEM_EPISODE  ? "episode"
                                                     : NULL;

    if (!type || !spotify_id_valid(item->id)) {
        return false;
    }

    int size = snprintf(out, capacity, "spotify:%s:%s", type, item->id);
    return size > 0 && (size_t)size < capacity;
}

bool share_item_link(const CatalogItem *item, char *out, size_t capacity) {
    char uri[CHAT_URI_CAPACITY];

    if (!share_item_uri(item, uri, sizeof(uri))) {
        return false;
    }

    const char *type = uri + strlen("spotify:");
    const char *colon = strchr(type, ':');

    if (!colon) {
        return false;
    }

    int size =
        snprintf(out, capacity, "https://open.spotify.com/%.*s/%s", (int)(colon - type), type, colon + 1);
    return size > 0 && (size_t)size < capacity;
}

static bool messages_ready(const View *view) {
    return friends_available() && view->friends.connected;
}

bool share_dialog_available(const View *view, const CatalogItem *item) {
    (void)view;

    char uri[CHAT_URI_CAPACITY];
    return share_item_uri(item, uri, sizeof(uri));
}

void share_dialog_open(Scene *scene, const View *view, const CatalogItem *item) {
    scene->share_open = true;
    scene->share_item = *item;
    scene->share_query[0] = 0;
    scene->share_input = (InputState){0};
    scene->share_copied = false;
    scene->share_messages = messages_ready(view);
    scene->focus = scene->share_messages ? HIT_SHARE_SEARCH : HIT_SHARE_COPY;

    if (!scene->share_messages) {
        return;
    }

    app_chat_prefetch();

    if (!view->friends.count && view->friends.state != FRIENDS_LOADING) {
        app_friends_refresh();
    }
}

void share_dialog_close(Scene *scene) {
    scene->share_open = false;
    scene->share_query[0] = 0;
    scene->focus = HIT_NONE;
}

void share_dialog_layout(Scene *scene, const View *view, float width, float height) {
    if (!scene->share_open) {
        return;
    }

    scene->share_messages = messages_ready(view);
    row_count = 0;

    if (scene->share_messages) {
        panel_chat_sync(scene);
        row_count =
            chat_recipients(view, panel_chat_state(), scene->share_query, true, rows, SHARE_DIALOG_ROWS);
    }

    // NOTE: Size to the matches, keeping room for four rows so typing does not shrink it to nothing.
    unsigned shown_rows = row_count > 4 ? row_count : 4;
    float list_h = shown_rows * SHARE_ROW_HEIGHT;
    float panel_h = scene->share_messages ? SHARE_LIST_TOP + list_h + 16.0f : SHARE_SEARCH_TOP + 36.0f;

    if (panel_h > height - 40.0f) {
        panel_h = height - 40.0f;
    }

    Rect panel = {width / 2 - 210, height / 2 - panel_h / 2, 420, panel_h};
    scene->share_panel = panel;
    scene->hits[HIT_SHARE_CLOSE] = (Hit){{panel.x + panel.w - 40, panel.y + 16, 26, 26}, true};

    Rect card = {panel.x + 20, panel.y + SHARE_CARD_TOP, panel.w - 40, SHARE_CARD_HEIGHT};
    scene->hits[HIT_SHARE_COPY] = (Hit){{card.x + card.w - 92, card.y + 20, 80, 32}, true};
    scene->hits[HIT_SHARE_SEARCH] =
        (Hit){{panel.x + 20, panel.y + SHARE_SEARCH_TOP, panel.w - 40, 36}, scene->share_messages};

    for (unsigned i = 0; i < SHARE_DIALOG_ROWS; ++i) {
        scene->hits[HIT_SHARE_ROW_FIRST + i] = (Hit){0};
    }

    for (unsigned i = 0; i < row_count; ++i) {
        Rect row = {panel.x + 12, panel.y + SHARE_LIST_TOP + i * SHARE_ROW_HEIGHT, panel.w - 24,
                    SHARE_ROW_HEIGHT - 4};
        scene->hits[HIT_SHARE_ROW_FIRST + i] = (Hit){row, row.y + row.h <= panel.y + panel.h - 8};
    }
}

HitId share_dialog_hit(const Scene *scene, float x, float y) {
    static const HitId order[] = {HIT_SHARE_CLOSE, HIT_SHARE_COPY, HIT_SHARE_SEARCH};

    for (unsigned i = 0; i < 3; ++i) {
        Hit hit = scene->hits[order[i]];

        if (hit.enabled && scene_contains(hit.rect, x, y)) {
            return order[i];
        }
    }

    for (unsigned i = 0; i < SHARE_DIALOG_ROWS; ++i) {
        Hit hit = scene->hits[HIT_SHARE_ROW_FIRST + i];

        if (hit.enabled && scene_contains(hit.rect, x, y)) {
            return (HitId)(HIT_SHARE_ROW_FIRST + i);
        }
    }

    return HIT_NONE;
}

bool share_dialog_activate(Scene *scene, HitId id) {
    if (id == HIT_SHARE_CLOSE) {
        share_dialog_close(scene);
        return true;
    }

    if (id == HIT_SHARE_COPY) {
        if (share_item_link(&scene->share_item, scene->clipboard, sizeof(scene->clipboard))) {
            scene->clipboard_pending = true;
            scene->share_copied = true;
        }

        return true;
    }

    if (id == HIT_SHARE_SEARCH) {
        scene->focus = HIT_SHARE_SEARCH;
        return true;
    }

    if (id < HIT_SHARE_ROW_FIRST || id > HIT_SHARE_ROW_LAST) {
        return false;
    }

    unsigned index = (unsigned)(id - HIT_SHARE_ROW_FIRST);
    char uri[CHAT_URI_CAPACITY];

    if (index < row_count && share_item_uri(&scene->share_item, uri, sizeof(uri))) {
        const ChatRecipient *row = &rows[index];
        app_chat_share(row->chat_id, row->user, row->name, uri);
    }

    share_dialog_close(scene);
    return true;
}

void share_dialog_pin(const Scene *scene) {
    if (scene->share_open) {
        artwork_pin(scene->share_item.artwork);
    }

    for (unsigned i = 0; i < row_count; ++i) {
        artwork_pin(rows[i].image);
    }
}

static void draw_row(Scene *scene, Canvas *canvas, unsigned index) {
    HitId id = (HitId)(HIT_SHARE_ROW_FIRST + index);
    const ChatRecipient *row = &rows[index];
    Rect box = scene->hits[id].rect;
    float hover = scene->hover[id];

    if (!scene->hits[id].enabled) {
        return;
    }

    if (hover > .01f || scene->focus == id) {
        canvas->box(canvas->context, box, 8, color_mix(DARK_TILE, DARK_HOVER, hover));
    }

    ChatConversation avatar = {.group = row->group};
    copy_utf8(avatar.image, sizeof(avatar.image), row->image);
    panel_chat_draw_avatar(canvas, &avatar, (Rect){box.x + 8, box.y + 6, 36, 36});

    char detail[160];

    if (row->group) {
        copy_utf8(detail, sizeof(detail), "Group");
    } else if (row->exact) {
        copy_utf8(detail, sizeof(detail), "Exact username");
    } else {
        snprintf(detail, sizeof(detail), "@%s", row->user);
    }

    scene_draw_text(canvas, row->name, (Rect){box.x + 54, box.y + 7, box.w - 130, 18}, 13, true, DARK_TEXT);
    scene_draw_text(canvas, detail, (Rect){box.x + 54, box.y + 25, box.w - 130, 16}, 11.5f, false,
                    DARK_MUTED);

    Rect send = {box.x + box.w - 70, box.y + 10, 62, 28};
    canvas->box(canvas->context, send, send.h / 2,
                hover > .01f ? color_mix(DARK_CONTROL, DARK_ACCENT, hover) : DARK_CONTROL);
    canvas->text(canvas->context, "Send", send, 12, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                 hover > .5f ? DARK_BODY : DARK_TEXT);
}

// NOTE: Shortens with a trailing ellipsis so long titles and links never run under the Copy button.
static void fit_text(Canvas *canvas, const char *value, float size, bool bold, float width, char *out,
                     size_t capacity) {
    copy_utf8(out, capacity, value);

    float (*measure)(void *, const char *, float) =
        bold && canvas->measure_bold ? canvas->measure_bold : canvas->measure;

    if (!measure || measure(canvas->context, out, size) <= width) {
        return;
    }

    size_t length = strlen(out);

    while (length > 0) {
        --length;

        while (length > 0 && ((unsigned char)out[length] & 0xC0) == 0x80) {
            --length;
        }

        char trimmed[CHAT_URI_CAPACITY + 64];
        snprintf(trimmed, sizeof(trimmed), "%.*s\xE2\x80\xA6", (int)length, out);

        if (measure(canvas->context, trimmed, size) <= width) {
            copy_utf8(out, capacity, trimmed);
            return;
        }
    }
}

static void draw_link_card(Scene *scene, Canvas *canvas, Rect panel) {
    Rect card = {panel.x + 20, panel.y + SHARE_CARD_TOP, panel.w - 40, SHARE_CARD_HEIGHT};
    canvas->box(canvas->context, card, 10, DARK_SHEET);

    Icon fallback = scene->share_item.kind == ITEM_ARTIST     ? ICON_USER
                    : scene->share_item.kind == ITEM_PLAYLIST ? ICON_PLAYLIST
                                                              : ICON_ALBUM;
    float radius = scene->share_item.kind == ITEM_ARTIST ? 24.0f : 4.0f;
    canvas_cover(canvas, scene->share_item.artwork, (Rect){card.x + 12, card.y + 12, 48, 48}, radius,
                 fallback);

    Rect copy = scene->hits[HIT_SHARE_COPY].rect;
    float text_x = card.x + 72;
    float text_w = copy.x - text_x - 12;

    char title[sizeof(scene->share_item.title)];
    fit_text(canvas, scene->share_item.title, 13, true, text_w, title, sizeof(title));
    scene_draw_text(canvas, title, (Rect){text_x, card.y + 15, text_w, 18}, 13, true, DARK_TEXT);

    char link[CHAT_URI_CAPACITY + 64];
    char shown[sizeof(link)];

    if (share_item_link(&scene->share_item, link, sizeof(link))) {
        fit_text(canvas, link + strlen("https://"), 11.5f, false, text_w, shown, sizeof(shown));
        scene_draw_text(canvas, shown, (Rect){text_x, card.y + 37, text_w, 16}, 11.5f, false, DARK_MUTED);
    }

    float hover = scene->hover[HIT_SHARE_COPY];
    bool focused = scene->focus == HIT_SHARE_COPY && scene->keyboard_focus;
    canvas->box(canvas->context, copy, copy.h / 2,
                color_mix(DARK_CONTROL, DARK_HOVER, focused ? 1.0f : hover));

    const char *label = scene->share_copied ? "Copied" : "Copy";
    Color tint = scene->share_copied ? DARK_ACCENT : DARK_TEXT;
    canvas_icon(canvas, scene->share_copied ? ICON_CHECK : ICON_COPY, (Rect){copy.x + 11, copy.y + 8, 16, 16},
                tint);
    canvas->text(canvas->context, label, (Rect){copy.x + 32, copy.y, copy.w - 38, copy.h}, 12,
                 TEXT_BOLD | TEXT_VCENTER, tint);
}

void share_dialog_draw(Scene *scene, Canvas *canvas) {
    if (!scene->share_open) {
        return;
    }

    Rect panel = scene->share_panel;
    canvas->box(canvas->context, (Rect){0, 0, scene->width, scene->height}, 0, DARK_SCRIM);
    canvas->box(canvas->context, panel, 12, DARK_BORDER);
    canvas->box(canvas->context, (Rect){panel.x + 1, panel.y + 1, panel.w - 2, panel.h - 2}, 11, DARK_TILE);

    scene_draw_text(canvas, "Share", (Rect){panel.x + 20, panel.y + 16, panel.w - 64, 24}, 16, true,
                    DARK_TEXT);

    Rect close = scene->hits[HIT_SHARE_CLOSE].rect;
    canvas_icon(canvas, ICON_CLOSE, (Rect){close.x + 6, close.y + 6, 14, 14},
                color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_SHARE_CLOSE]));

    draw_link_card(scene, canvas, panel);

    scene_draw_text(canvas, "Send in Messages",
                    (Rect){panel.x + 20, panel.y + SHARE_SECTION_TOP, panel.w - 40, 20}, 13, true, DARK_TEXT);

    if (!scene->share_messages) {
        scene_draw_text(canvas, "Connect Spotify in Settings to share in Messages.",
                        (Rect){panel.x + 20, panel.y + SHARE_SEARCH_TOP, panel.w - 40, 20}, 12, false,
                        DARK_MUTED);
        return;
    }

    Rect input = scene->hits[HIT_SHARE_SEARCH].rect;
    bool focused = scene->focus == HIT_SHARE_SEARCH;
    canvas->box(canvas->context, input, input.h / 2,
                focused ? DARK_CONTROL : color_mix(DARK_SHEET, DARK_HOVER, scene->hover[HIT_SHARE_SEARCH]));
    canvas_icon(canvas, ICON_SEARCH, (Rect){input.x + 12, input.y + 10, 16, 16}, DARK_MUTED);
    scene_draw_input_text(scene, canvas, (Rect){input.x + 36, input.y, input.w - 46, input.h},
                          scene->share_query, "Search conversations and friends", HIT_SHARE_SEARCH, focused);

    if (!row_count) {
        const Chat *chat = panel_chat_state();
        float top = panel.y + SHARE_LIST_TOP;

        if (chat->inbox_state == CHAT_LOADING) {
            for (unsigned i = 0; i < 4; ++i) {
                Rect row = {panel.x + 20, top + i * SHARE_ROW_HEIGHT, panel.w - 40, SHARE_ROW_HEIGHT - 4};
                skeleton_block(canvas, (Rect){row.x, row.y + 6, 36, 36}, 18);
                skeleton_block(canvas, (Rect){row.x + 46, row.y + 12, (row.w - 46) * .5f, 10}, 4);
                skeleton_block(canvas, (Rect){row.x + 46, row.y + 29, (row.w - 46) * .3f, 8}, 4);
            }

            return;
        }

        scene_draw_text(canvas, "No matches. Enter an exact Spotify username to send it to someone new.",
                        (Rect){panel.x + 20, top + 6, panel.w - 40, 36}, 12, false, DARK_MUTED);
        return;
    }

    for (unsigned i = 0; i < row_count; ++i) {
        draw_row(scene, canvas, i);
    }
}
