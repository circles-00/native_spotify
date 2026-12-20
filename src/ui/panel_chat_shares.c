#include "dark_palette.h"
#include "panel_chat.h"
#include "panel_scene_internal.h"
#include "scene_internal.h"
#include "skeleton.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#define SHARE_ROW_HEIGHT 56.0f
#define SHARE_HEADING_HEIGHT 34.0f

static const char *const filter_labels[CHAT_SHARE_FILTERS] = {"Songs", "Podcasts", "Albums", "Artists",
                                                              "Playlists"};

typedef struct {
    bool heading;
    unsigned index;
    float y;
    char label[40];
} ShareEntry;

// NOTE: Rebuilt on every layout; the draw and the click map read the same entries.
static ShareEntry entries[CHAT_HISTORY_LIMIT * 2];
static unsigned entry_count;
static Rect list_rect;

static bool filter_matches(unsigned filter, ChatShareKind kind) {
    switch (filter) {
    case 1:
        return kind == CHAT_SHARE_TRACK;
    case 2:
        return kind == CHAT_SHARE_EPISODE || kind == CHAT_SHARE_SHOW;
    case 3:
        return kind == CHAT_SHARE_ALBUM;
    case 4:
        return kind == CHAT_SHARE_ARTIST;
    case 5:
        return kind == CHAT_SHARE_PLAYLIST;
    default:
        return kind != CHAT_SHARE_NONE;
    }
}

static void format_time(uint64_t time_ms, const char *pattern, char *out, size_t capacity) {
    time_t seconds = (time_t)(time_ms / 1000);
    struct tm local;
    out[0] = 0;

#ifdef _WIN32
    bool ok = time_ms && localtime_s(&local, &seconds) == 0;
#else
    bool ok = time_ms && localtime_r(&seconds, &local) != NULL;
#endif

    if (!ok || !strftime(out, capacity, pattern, &local)) {
        copy_utf8(out, capacity, "Undated");
    }
}

static float build_entries(const Scene *scene, const Chat *chat) {
    char last[40] = {0};
    float y = 0.0f;
    entry_count = 0;

    for (unsigned k = 0; k < chat->history_count; ++k) {
        unsigned index = scene->chat_share_oldest ? k : chat->history_count - 1 - k;
        const ChatMessage *message = &chat->history[index];

        if (!filter_matches(scene->chat_share_filter, chat_share_kind(message->uri))) {
            continue;
        }

        char month[40];
        format_time(message->time_ms, "%B %Y", month, sizeof(month));

        if (strcmp(month, last) != 0) {
            entries[entry_count++] = (ShareEntry){.heading = true, .y = y};
            copy_utf8(entries[entry_count - 1].label, sizeof(entries[entry_count - 1].label), month);
            copy_utf8(last, sizeof(last), month);
            y += SHARE_HEADING_HEIGHT;
        }

        entries[entry_count] = (ShareEntry){.index = index, .y = y};
        format_time(message->time_ms, "%b %d", entries[entry_count].label,
                    sizeof(entries[entry_count].label));
        ++entry_count;
        y += SHARE_ROW_HEIGHT;
    }

    return y + 8.0f;
}

void panel_chat_shares_layout(Scene *scene, const Chat *chat, Rect area) {
    float x = area.x + 12;
    float y = area.y + 6;

    for (unsigned i = 0; i < CHAT_SHARE_FILTERS; ++i) {
        float width = (float)strlen(filter_labels[i]) * 7.2f + 26.0f;

        if (x + width > area.x + area.w - 12 && x > area.x + 12) {
            x = area.x + 12;
            y += 36;
        }

        scene->hits[HIT_CHAT_FILTER_FIRST + i] = (Hit){{x, y, width, 30}, true};
        x += width + 8;
    }

    scene->hits[HIT_CHAT_SORT] = (Hit){{area.x + 8, y + 38, 132, 28}, true};

    float top = y + 72;
    list_rect = (Rect){area.x, top, area.w, area.y + area.h > top ? area.y + area.h - top : 0};
    float extent = build_entries(scene, chat);
    scroll_layout(&scene->panel_scroll, extent, list_rect.h);

    unsigned slot = 0;

    for (unsigned i = 0; i < entry_count && slot < CHAT_SHARE_SLOTS; ++i) {
        float row_y = list_rect.y + entries[i].y - scene->panel_scroll.offset;
        float first = row_y > list_rect.y ? row_y : list_rect.y;
        float end = row_y + SHARE_ROW_HEIGHT < list_rect.y + list_rect.h ? row_y + SHARE_ROW_HEIGHT
                                                                         : list_rect.y + list_rect.h;

        if (entries[i].heading || end <= first ||
            !panel_chat_share_openable(&chat->history[entries[i].index])) {
            continue;
        }

        scene->chat_share_message[slot] = entries[i].index;
        scene->hits[HIT_CHAT_SHARE_FIRST + slot] = (Hit){{area.x + 8, first, area.w - 16, end - first}, true};
        ++slot;
    }

    Rect thumb = scroll_thumb(&scene->panel_scroll, (Rect){area.x + area.w - 5, list_rect.y, 4, list_rect.h});
    scene->hits[HIT_SCROLL_PANEL] = (Hit){thumb, thumb.h > 0};
}

static HitId hit_for(const Scene *scene, unsigned index) {
    for (unsigned slot = 0; slot < CHAT_SHARE_SLOTS; ++slot) {
        HitId id = (HitId)(HIT_CHAT_SHARE_FIRST + slot);

        if (scene->hits[id].enabled && scene->chat_share_message[slot] == index) {
            return id;
        }
    }

    return HIT_NONE;
}

static void draw_row(Scene *scene, Canvas *canvas, const ChatMessage *message, const ShareEntry *entry,
                     Rect row) {
    static const char *const kinds[] = {"", "Song", "Album", "Playlist", "Artist", "Episode", "Podcast"};
    ChatShareKind kind = chat_share_kind(message->uri);
    HitId id = hit_for(scene, entry->index);
    float hover = id != HIT_NONE ? scene->hover[id] : 0.0f;

    if (hover > .01f) {
        canvas->box(canvas->context, row, 6, color_mix(DARK_CHROME, DARK_HOVER, hover));
    }

    Rect cover = {row.x + 6, row.y + 6, 44, 44};
    Icon icon = kind == CHAT_SHARE_ALBUM      ? ICON_ALBUM
                : kind == CHAT_SHARE_PLAYLIST ? ICON_PLAYLIST
                : kind == CHAT_SHARE_ARTIST   ? ICON_USER
                : kind == CHAT_SHARE_TRACK    ? ICON_SONG
                                              : ICON_RADIO;
    canvas_cover(canvas, message->share_artwork, cover, kind == CHAT_SHARE_ARTIST ? 22 : 5, icon);

    if (kind == CHAT_SHARE_TRACK || kind == CHAT_SHARE_EPISODE) {
        canvas_song_play(canvas, cover, 5, hover, id != HIT_NONE);
    }

    char detail[200];
    snprintf(detail, sizeof(detail), "%s%s%s%s", kinds[kind], message->share_detail[0] ? " • " : "",
             message->share_detail, message->mine ? " • Sent by you" : "");
    const char *title = message->share_title[0]   ? message->share_title
                        : message->share_resolved ? kinds[kind]
                                                  : "Loading…";
    float date_w = canvas->measure ? canvas->measure(canvas->context, entry->label, 11) + 4.0f : 44.0f;

    panel_label(canvas, title, (Rect){row.x + 60, row.y + 10, row.w - 72 - date_w, 18}, 13, true, DARK_TEXT);
    panel_label(canvas, detail, (Rect){row.x + 60, row.y + 30, row.w - 68, 17}, 12, false, DARK_MUTED);
    canvas->text(canvas->context, entry->label, (Rect){row.x + row.w - date_w - 6, row.y + 10, date_w, 18},
                 11, TEXT_VCENTER, DARK_MUTED);
}

void panel_chat_shares_draw(Scene *scene, const Chat *chat, Canvas *canvas, Rect area) {
    for (unsigned i = 0; i < CHAT_SHARE_FILTERS; ++i) {
        HitId id = (HitId)(HIT_CHAT_FILTER_FIRST + i);
        Rect chip = scene->hits[id].rect;
        bool active = scene->chat_share_filter == i + 1;
        canvas->box(canvas->context, chip, chip.h / 2,
                    active ? DARK_TEXT : color_mix(DARK_CONTROL, DARK_CONTROL_HOVER, scene->hover[id]));
        canvas->text(canvas->context, filter_labels[i], chip, 12, TEXT_CENTER | TEXT_VCENTER,
                     active ? DARK_BODY : DARK_TEXT);
    }

    Rect sort = scene->hits[HIT_CHAT_SORT].rect;
    canvas_icon(canvas, ICON_CHEVRON_DOWN, (Rect){sort.x + 6, sort.y + 7, 14, 14},
                color_mix(DARK_MUTED, DARK_TEXT, scene->hover[HIT_CHAT_SORT]));
    panel_label(canvas, scene->chat_share_oldest ? "Oldest first" : "Recents",
                (Rect){sort.x + 26, sort.y + 5, sort.w - 30, 18}, 13, true, DARK_TEXT);

    if (!entry_count) {
        if (chat->history_state == CHAT_LOADING) {
            for (unsigned i = 0; i < 3; ++i) {
                skeleton_row(
                    canvas,
                    (Rect){area.x + 8, list_rect.y + i * SHARE_ROW_HEIGHT, area.w - 16, SHARE_ROW_HEIGHT}, 6,
                    44, 60);
            }

            return;
        }

        panel_label(canvas, "No matching shares in recent messages",
                    (Rect){area.x + 16, list_rect.y + 8, area.w - 32, 20}, 12, false, DARK_MUTED);
        return;
    }

    canvas->clip(canvas->context, list_rect, 0);

    for (unsigned i = 0; i < entry_count; ++i) {
        const ShareEntry *entry = &entries[i];
        float y = list_rect.y + entry->y - scene->panel_scroll.offset;
        float height = entry->heading ? SHARE_HEADING_HEIGHT : SHARE_ROW_HEIGHT;

        if (y + height <= list_rect.y || y >= list_rect.y + list_rect.h) {
            continue;
        }

        if (entry->heading) {
            panel_label(canvas, entry->label, (Rect){area.x + 14, y + 10, area.w - 28, 20}, 15, true,
                        DARK_MUTED);
            continue;
        }

        draw_row(scene, canvas, &chat->history[entry->index], entry,
                 (Rect){area.x + 8, y, area.w - 16, height});
    }

    canvas->unclip(canvas->context);
}
