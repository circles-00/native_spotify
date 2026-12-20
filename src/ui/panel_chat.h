#ifndef NATIVE_PANEL_CHAT_H
#define NATIVE_PANEL_CHAT_H

#include "scene.h"

#define CHAT_RECIPIENT_LIMIT 64

typedef struct {
    char chat_id[CHAT_ID_CAPACITY];
    char user[128];
    char name[128];
    char image[ARTWORK_IMAGE_URL_CAPACITY];
    bool group;
    bool recent;
    bool exact;
} ChatRecipient;

unsigned chat_recipients(const View *view, const Chat *chat, const char *query, bool groups,
                         ChatRecipient *out, unsigned limit);

const Chat *panel_chat_state(void);
void panel_chat_sync(Scene *scene);
void panel_chat_pin(void);
bool panel_chat_activate(Scene *scene, const View *view, HitId id);
bool panel_chat_share_openable(const ChatMessage *message);
void panel_chat_round_button(Scene *scene, Canvas *canvas, HitId id, Icon icon, float inset);
void panel_chat_draw_avatar(Canvas *canvas, const ChatConversation *chat, Rect rect);
void panel_chat_layout(Scene *scene, const View *view, Rect rect);
void panel_chat_draw(Scene *scene, const View *view, Canvas *canvas, Rect rect);
void panel_chat_thread_layout(Scene *scene, const Chat *chat, Rect rect);
void panel_chat_thread_draw(Scene *scene, const Chat *chat, Canvas *canvas, Rect rect);
void panel_chat_shares_layout(Scene *scene, const Chat *chat, Rect area);
void panel_chat_shares_draw(Scene *scene, const Chat *chat, Canvas *canvas, Rect area);
void panel_chat_compose_open(Scene *scene, const View *view);
void panel_chat_compose_layout(Scene *scene, const View *view, Rect rect);
void panel_chat_compose_draw(Scene *scene, Canvas *canvas, Rect rect);
bool panel_chat_compose_activate(Scene *scene, HitId id);
bool panel_chat_compose_submit(Scene *scene);

#endif
