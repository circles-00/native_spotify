#include "dark_palette.h"
#include "panel_chat.h"
#include "panel_scene_internal.h"
#include "platform.h"
#include "scene_internal.h"
#include "skeleton.h"

#include <string.h>

#define CHAT_LINE_LIMIT 24
#define CHAT_LINE_HEIGHT 18.0f
#define CHAT_FONT 13.0f
#define CHAT_GAP 8.0f
#define CHAT_PAD 12.0f
#define CHAT_CARD_HEIGHT 60.0f
#define CHAT_AUTHOR_HEIGHT 16.0f
#define CHAT_EVENT_HEIGHT 22.0f
#define CHAT_HEADER_HEIGHT 86.0f

typedef struct {
    unsigned start;
    unsigned length;
} ChatLine;

typedef struct {
    ChatLine lines[CHAT_LINE_LIMIT];
    unsigned count;
    float width;
} ChatWrap;

static float measure_span(Canvas *canvas, const char *text, unsigned length) {
    char piece[CHAT_TEXT_CAPACITY];
    unsigned size = length < sizeof(piece) - 1 ? length : (unsigned)sizeof(piece) - 1;
    memcpy(piece, text, size);
    piece[size] = 0;

    if (!canvas->measure) {
        return (float)size * 7.0f;
    }

    return canvas->measure(canvas->context, piece, CHAT_FONT);
}

static unsigned next_char(const char *text, unsigned pos, unsigned length) {
    ++pos;

    while (pos < length && ((unsigned char)text[pos] & 0xc0) == 0x80) {
        ++pos;
    }

    return pos;
}

// NOTE: Greedy word wrap. A word wider than the bubble is split between characters.
static void wrap_text(Canvas *canvas, const char *text, float width, ChatWrap *wrap) {
    unsigned length = (unsigned)strlen(text);
    unsigned pos = 0;
    *wrap = (ChatWrap){0};

    while (pos < length && wrap->count < CHAT_LINE_LIMIT) {
        while (pos < length && text[pos] == ' ') {
            ++pos;
        }

        if (pos >= length) {
            break;
        }

        unsigned fit = pos;
        unsigned scan = pos;

        while (scan < length) {
            unsigned end = scan;

            while (end < length && text[end] != ' ') {
                ++end;
            }

            if (measure_span(canvas, text + pos, end - pos) > width) {
                break;
            }

            fit = end;
            scan = end + 1;
        }

        if (fit == pos) {
            fit = next_char(text, pos, length);

            while (fit < length &&
                   measure_span(canvas, text + pos, next_char(text, fit, length) - pos) <= width) {
                fit = next_char(text, fit, length);
            }
        }

        if (wrap->count == CHAT_LINE_LIMIT - 1) {
            fit = length;
        }

        float line_w = measure_span(canvas, text + pos, fit - pos);
        wrap->lines[wrap->count++] = (ChatLine){pos, fit - pos};
        wrap->width = line_w > wrap->width ? (line_w < width ? line_w : width) : wrap->width;
        pos = fit;
    }
}

static float bubble_limit(Rect rect) {
    return (rect.w - CHAT_PAD * 2) * 0.8f;
}

static bool show_text(const ChatMessage *message) {
    return message->text[0] || chat_share_kind(message->uri) == CHAT_SHARE_NONE;
}

static float message_height(Canvas *canvas, const Chat *chat, const ChatMessage *message, Rect rect) {
    if (message->event) {
        return CHAT_EVENT_HEIGHT + CHAT_GAP;
    }

    float height = chat->active.group && !message->mine ? CHAT_AUTHOR_HEIGHT : 0.0f;
    bool share = chat_share_kind(message->uri) != CHAT_SHARE_NONE;

    if (show_text(message)) {
        char label[CHAT_TEXT_CAPACITY];
        ChatWrap wrap;
        chat_message_label(message, label, sizeof(label));
        wrap_text(canvas, label, bubble_limit(rect) - 24.0f, &wrap);
        height += wrap.count * CHAT_LINE_HEIGHT + 16.0f + (share ? 6.0f : 0.0f);
    }

    if (share) {
        height += CHAT_CARD_HEIGHT;
    }

    return height + CHAT_GAP;
}

static Rect list_area(Rect rect) {
    float top = rect.y + CHAT_HEADER_HEIGHT;
    float bottom = rect.y + rect.h - CHAT_COMPOSER_HEIGHT;
    return (Rect){rect.x, top, rect.w, bottom > top ? bottom - top : 0};
}

static bool can_reply(const Chat *chat) {
    return chat->active.request != 2 && chat->active.request != 3;
}

static Rect shares_area(Rect rect) {
    return (Rect){rect.x, rect.y + CHAT_HEADER_HEIGHT, rect.w, rect.h - CHAT_HEADER_HEIGHT - 8.0f};
}

void panel_chat_thread_layout(Scene *scene, const Chat *chat, Rect rect) {
    float bottom = rect.y + rect.h - CHAT_COMPOSER_HEIGHT;
    scene->hits[HIT_CHAT_TAB_MESSAGES] = (Hit){{rect.x + 14, rect.y + 46, 76, 34}, true};
    scene->hits[HIT_CHAT_TAB_SHARES] = (Hit){{rect.x + 100, rect.y + 46, 58, 34}, true};

    if (scene->chat_shares) {
        panel_chat_shares_layout(scene, chat, shares_area(rect));
        return;
    }

    if (can_reply(chat)) {
        bool ready = scene->chat_draft[0] && !chat->sending && !chat->pending[0];
        scene->hits[HIT_CHAT_INPUT] = (Hit){{rect.x + 12, bottom + 12, rect.w - 68, 36}, true};
        scene->hits[HIT_CHAT_SEND] = (Hit){{rect.x + rect.w - 48, bottom + 12, 36, 36}, ready};
    }

    if (chat->history_state == CHAT_FAILED && !chat->history_count) {
        Rect card = {rect.x + 12, rect.y + CHAT_HEADER_HEIGHT + 4, rect.w - 24, 150};
        scene->hits[HIT_CHAT_RETRY] = (Hit){{card.x + 16, card.y + card.h - 52, card.w - 32, 36}, true};
    }
}

static void draw_text_block(Canvas *canvas, const char *label, Rect rect, float y, bool mine, Color text) {
    ChatWrap wrap;
    wrap_text(canvas, label, bubble_limit(rect) - 24.0f, &wrap);

    float width = wrap.width + 24.0f < 44.0f ? 44.0f : wrap.width + 24.0f;
    float height = wrap.count * CHAT_LINE_HEIGHT + 16.0f;
    float x = mine ? rect.x + rect.w - CHAT_PAD - width : rect.x + CHAT_PAD;
    canvas->box(canvas->context, (Rect){x, y, width, height}, 14, mine ? DARK_ACCENT_TINT : DARK_TILE);

    for (unsigned i = 0; i < wrap.count; ++i) {
        char line[CHAT_TEXT_CAPACITY];
        memcpy(line, label + wrap.lines[i].start, wrap.lines[i].length);
        line[wrap.lines[i].length] = 0;
        canvas->text(canvas->context, line,
                     (Rect){x + 12, y + 8 + i * CHAT_LINE_HEIGHT, width - 22, CHAT_LINE_HEIGHT}, CHAT_FONT,
                     TEXT_VCENTER, text);
    }
}

static Icon share_icon(ChatShareKind kind) {
    return kind == CHAT_SHARE_ALBUM      ? ICON_ALBUM
           : kind == CHAT_SHARE_PLAYLIST ? ICON_PLAYLIST
           : kind == CHAT_SHARE_ARTIST   ? ICON_USER
           : kind == CHAT_SHARE_TRACK    ? ICON_SONG
                                         : ICON_RADIO;
}

static void draw_card(Scene *scene, Canvas *canvas, const ChatMessage *message, unsigned index, Rect rect,
                      Rect area, float y, unsigned *slot) {
    static const char *const kinds[] = {"", "Song", "Album", "Playlist", "Artist", "Episode", "Podcast"};
    ChatShareKind kind = chat_share_kind(message->uri);
    float limit = bubble_limit(rect);
    float width = limit < 280.0f ? limit : 280.0f;
    float x = message->mine ? rect.x + rect.w - CHAT_PAD - width : rect.x + CHAT_PAD;
    Rect card = {x, y, width, CHAT_CARD_HEIGHT};
    HitId id = HIT_NONE;
    float top = card.y > area.y ? card.y : area.y;
    float end = card.y + card.h < area.y + area.h ? card.y + card.h : area.y + area.h;

    if (*slot < CHAT_SHARE_SLOTS && end > top && panel_chat_share_openable(message)) {
        id = (HitId)(HIT_CHAT_SHARE_FIRST + *slot);
        scene->chat_share_message[*slot] = index;
        scene->hits[id] = (Hit){{card.x, top, card.w, end - top}, true};
        ++*slot;
    }

    float hover = id != HIT_NONE ? scene->hover[id] : 0.0f;
    Color fill = message->mine ? DARK_ACCENT_TINT : DARK_TILE;
    canvas->box(canvas->context, card, 12,
                color_mix(fill, message->mine ? DARK_ACCENT_TINT_HOVER : DARK_HOVER, hover));

    Rect cover = {card.x + 8, card.y + 8, 44, 44};
    canvas_cover(canvas, message->share_artwork, cover, kind == CHAT_SHARE_ARTIST ? 22 : 6, share_icon(kind));

    if (kind == CHAT_SHARE_TRACK || kind == CHAT_SHARE_EPISODE) {
        canvas_song_play(canvas, cover, 6, hover, id != HIT_NONE);
    }

    char detail[192];
    const char *title = message->share_title[0]   ? message->share_title
                        : message->share_resolved ? "Spotify content"
                                                  : "Loading…";
    snprintf(detail, sizeof(detail), "%s%s%s", kinds[kind], message->share_detail[0] ? " • " : "",
             message->share_detail);
    panel_label(canvas, title, (Rect){card.x + 60, card.y + 11, card.w - 70, 18}, 13, true, DARK_TEXT);
    panel_label(canvas, detail, (Rect){card.x + 60, card.y + 31, card.w - 70, 17}, 11.5f, false, DARK_MUTED);
}

static void draw_message(Scene *scene, Canvas *canvas, const Chat *chat, unsigned index, Rect rect, Rect area,
                         float y, unsigned *slot) {
    const ChatMessage *message = &chat->history[index];

    if (message->event) {
        canvas->text(canvas->context, "Group update", (Rect){rect.x, y, rect.w, CHAT_EVENT_HEIGHT}, 11,
                     TEXT_CENTER | TEXT_VCENTER, DARK_MUTED);
        return;
    }

    if (chat->active.group && !message->mine) {
        panel_label(canvas, message->author,
                    (Rect){rect.x + CHAT_PAD + 4, y, rect.w * .6f, CHAT_AUTHOR_HEIGHT}, 11, true,
                    DARK_ACCENT);
        y += CHAT_AUTHOR_HEIGHT;
    }

    if (show_text(message)) {
        char label[CHAT_TEXT_CAPACITY];
        ChatWrap wrap;
        chat_message_label(message, label, sizeof(label));
        wrap_text(canvas, label, bubble_limit(rect) - 24.0f, &wrap);
        draw_text_block(canvas, label, rect, y, message->mine, message->text[0] ? DARK_TEXT : DARK_MUTED);
        y += wrap.count * CHAT_LINE_HEIGHT + 16.0f + 6.0f;
    }

    if (chat_share_kind(message->uri) != CHAT_SHARE_NONE) {
        draw_card(scene, canvas, message, index, rect, area, y, slot);
    }
}

static void draw_skeleton(Canvas *canvas, Rect rect, Rect area) {
    float y = area.y + 16;

    for (unsigned i = 0; i < 7 && y + 40 < area.y + area.h; ++i) {
        bool mine = i % 3 == 1;
        float width = (rect.w - 24) * (i % 2 ? .46f : .62f);
        float height = i % 3 == 2 ? 52.0f : 34.0f;
        float x = mine ? rect.x + rect.w - CHAT_PAD - width : rect.x + CHAT_PAD;
        skeleton_block(canvas, (Rect){x, y, width, height}, 14);
        y += height + 12;
    }
}

static void draw_empty(Scene *scene, Canvas *canvas, const Chat *chat, Rect rect, Rect area) {
    if (chat->history_state == CHAT_LOADING || chat->history_state == CHAT_IDLE) {
        draw_skeleton(canvas, rect, area);
        return;
    }

    if (chat->history_state == CHAT_FAILED) {
        Rect card = {rect.x + 12, area.y + 4, rect.w - 24, 150};
        canvas->box(canvas->context, card, 8, DARK_TILE);
        panel_label(canvas, "Couldn’t load this conversation",
                    (Rect){card.x + 16, card.y + 16, card.w - 32, 22}, 15, true, DARK_TEXT);
        panel_label(canvas, chat->error[0] ? chat->error : "Try again in a moment.",
                    (Rect){card.x + 16, card.y + 44, card.w - 32, 44}, 12, false, DARK_MUTED);

        Rect button = scene->hits[HIT_CHAT_RETRY].rect;
        canvas->box(canvas->context, button, button.h / 2,
                    color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, scene->hover[HIT_CHAT_RETRY]));
        canvas->text(canvas->context, "Try again", button, 13, TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER,
                     DARK_TEXT);
        return;
    }

    if (!chat->pending[0]) {
        canvas->text(canvas->context, "Start the conversation", area, 13, TEXT_CENTER | TEXT_VCENTER,
                     DARK_MUTED);
    }
}

static void measure_history(Scene *scene, Canvas *canvas, const Chat *chat, Rect rect) {
    if (scene->chat_measure_rev == chat->revision && scene->chat_measure_width == rect.w) {
        return;
    }

    scene->chat_measure_rev = chat->revision;
    scene->chat_measure_width = rect.w;
    float total = CHAT_PAD * 2;

    for (unsigned i = 0; i < chat->history_count; ++i) {
        scene->chat_heights[i] = message_height(canvas, chat, &chat->history[i], rect);
        total += scene->chat_heights[i];
    }

    if (chat->pending[0]) {
        ChatMessage pending = {.mine = true};
        copy_utf8(pending.text, sizeof(pending.text), chat->pending);
        total += message_height(canvas, chat, &pending, rect) + 14.0f;
    }

    scene->chat_content_h = total;
}

static void draw_composer(Scene *scene, Canvas *canvas, const Chat *chat, Rect rect) {
    float bottom = rect.y + rect.h - CHAT_COMPOSER_HEIGHT;
    canvas->box(canvas->context, (Rect){rect.x + 1, bottom, rect.w - 1, 1}, 0, DARK_BORDER);

    if (!can_reply(chat)) {
        const char *note = chat->active.request == 2
                               ? "Message request. Accept it in Spotify on your phone to reply."
                               : "Waiting for your request to be accepted.";
        panel_label(canvas, note, (Rect){rect.x + 16, bottom + 12, rect.w - 32, 36}, 12, false, DARK_MUTED);
        return;
    }

    Rect input = scene->hits[HIT_CHAT_INPUT].rect;
    bool focused = scene->focus == HIT_CHAT_INPUT;
    canvas->box(canvas->context, input, input.h / 2,
                focused ? DARK_CONTROL : color_mix(DARK_TILE, DARK_HOVER, scene->hover[HIT_CHAT_INPUT]));
    scene_draw_input_text(scene, canvas, (Rect){input.x + 14, input.y, input.w - 24, input.h},
                          scene->chat_draft, "Message", HIT_CHAT_INPUT, focused);

    Rect send = scene->hits[HIT_CHAT_SEND].rect;
    bool ready = scene->hits[HIT_CHAT_SEND].enabled;
    canvas->box(canvas->context, send, send.h / 2,
                ready ? color_mix(DARK_ACCENT, DARK_ACCENT_HOVER, scene->hover[HIT_CHAT_SEND]) : DARK_TILE);
    canvas_icon(canvas, ICON_SEND, (Rect){send.x + 9, send.y + 9, 18, 18}, ready ? DARK_BODY : DARK_MUTED);
}

static void draw_tabs(Scene *scene, Canvas *canvas, Rect rect) {
    static const char *const names[] = {"Messages", "Shares"};

    for (unsigned i = 0; i < 2; ++i) {
        HitId id = i ? HIT_CHAT_TAB_SHARES : HIT_CHAT_TAB_MESSAGES;
        Rect tab = scene->hits[id].rect;
        bool selected = scene->chat_shares == (i == 1);
        Color ink = selected ? DARK_TEXT : color_mix(DARK_MUTED, DARK_TEXT, scene->hover[id]);
        canvas->text(canvas->context, names[i], (Rect){tab.x, tab.y, tab.w, tab.h - 4}, 13,
                     TEXT_BOLD | TEXT_CENTER | TEXT_VCENTER, ink);

        if (selected) {
            canvas->box(canvas->context, (Rect){tab.x + 4, tab.y + tab.h - 3, tab.w - 8, 3}, 1.5f,
                        DARK_ACCENT);
        }
    }

    canvas->box(canvas->context, (Rect){rect.x + 1, rect.y + CHAT_HEADER_HEIGHT - 1, rect.w - 1, 1}, 0,
                DARK_BORDER);
}

void panel_chat_thread_draw(Scene *scene, const Chat *chat, Canvas *canvas, Rect rect) {
    Rect area = list_area(rect);
    draw_tabs(scene, canvas, rect);

    if (scene->chat_shares) {
        panel_chat_shares_draw(scene, chat, canvas, shares_area(rect));
        return;
    }

    draw_composer(scene, canvas, chat, rect);

    if (!chat->history_count) {
        draw_empty(scene, canvas, chat, rect, area);
        scene->panel_scroll = (Scroll){0};
    }

    if (!chat->history_count && !chat->pending[0]) {
        return;
    }

    measure_history(scene, canvas, chat, rect);

    Scroll *scroll = &scene->panel_scroll;
    bool at_bottom = scroll->offset + scroll->viewport >= scroll->extent - 8.0f;
    bool grew = chat->history_count > scene->chat_seen_count;
    scroll_layout(scroll, scene->chat_content_h, area.h);

    // NOTE: Keep the newest message in view unless the user scrolled back through history.
    if (scene->chat_follow || (grew && at_bottom)) {
        scroll_to(scroll, scene->chat_content_h, platform_milliseconds(), false);
        scene->chat_follow = chat->history_state != CHAT_READY;
    }

    scene->chat_seen_count = chat->history_count;

    float lead = area.h > scene->chat_content_h ? area.h - scene->chat_content_h : 0.0f;
    float y = area.y + lead + CHAT_PAD - scroll->offset;
    unsigned slot = 0;
    canvas->clip(canvas->context, area, 0);

    for (unsigned i = 0; i < chat->history_count; ++i) {
        float height = scene->chat_heights[i];

        if (y + height >= area.y && y <= area.y + area.h) {
            draw_message(scene, canvas, chat, i, rect, area, y, &slot);
        }

        y += height;
    }

    if (chat->pending[0]) {
        ChatWrap wrap;
        wrap_text(canvas, chat->pending, bubble_limit(rect) - 24.0f, &wrap);
        draw_text_block(canvas, chat->pending, rect, y, true, DARK_MUTED);
        const char *status = chat->sending ? "Sending…" : "Checking delivery…";
        float status_w = canvas->measure ? canvas->measure(canvas->context, status, 11) + 2.0f : 90.0f;
        canvas->text(canvas->context, status,
                     (Rect){rect.x + rect.w - CHAT_PAD - 4 - status_w, y + wrap.count * CHAT_LINE_HEIGHT + 18,
                            status_w, 14},
                     11, TEXT_VCENTER, DARK_MUTED);
    }

    canvas->unclip(canvas->context);

    if (chat->error[0]) {
        Rect banner = {rect.x + 12, area.y + area.h - 34, rect.w - 24, 28};
        canvas->box(canvas->context, banner, 8, DARK_SHEET);
        panel_label(canvas, chat->error, (Rect){banner.x + 10, banner.y + 6, banner.w - 20, 16}, 11.5f, false,
                    DARK_ERROR);
    }

    Rect thumb = scroll_thumb(scroll, (Rect){rect.x + rect.w - 5, area.y, 4, area.h});
    scene->hits[HIT_SCROLL_PANEL] = (Hit){thumb, thumb.h > 0};
}
