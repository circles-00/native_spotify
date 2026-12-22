#ifndef NATIVE_PROFILE_SKELETON_H
#define NATIVE_PROFILE_SKELETON_H

#include "dark_palette.h"
#include "scene.h"

static inline void profile_skeleton_block(Canvas *canvas, Rect rect, float radius) {
    if (rect.w > 0 && rect.h > 0) {
        canvas->box(canvas->context, rect, radius, DARK_HOVER);
    }
}

static inline void profile_skeleton_card(Canvas *canvas, Rect card, bool circle) {
    if (card.w <= 0 || card.h <= 0) {
        return;
    }

    canvas->box(canvas->context, card, 10, DARK_TILE);

    Rect art = {card.x, card.y, card.w, card.w};
    profile_skeleton_block(canvas, art, circle ? art.w / 2.0f : 8.0f);

    float text_y = art.y + art.h;
    profile_skeleton_block(canvas, (Rect){card.x, text_y + (circle ? 10.0f : 14.0f), card.w * 0.76f, 12.0f},
                           4);
    profile_skeleton_block(canvas, (Rect){card.x, text_y + (circle ? 34.0f : 44.0f), card.w * 0.54f, 9.0f},
                           4);
}

static inline void profile_skeleton_people_card(Canvas *canvas, Rect card) {
    if (card.w <= 0 || card.h <= 0) {
        return;
    }

    canvas->box(canvas->context, card, 8, DARK_TILE);

    float side = card.w - 24.0f;
    Rect avatar = {card.x + 12.0f, card.y + 12.0f, side, side};
    profile_skeleton_block(canvas, avatar, side / 2.0f);
    profile_skeleton_block(canvas, (Rect){avatar.x, avatar.y + side + 14.0f, side * 0.76f, 12.0f}, 4);
    profile_skeleton_block(canvas, (Rect){avatar.x, avatar.y + side + 42.0f, side * 0.54f, 9.0f}, 4);
}

#endif
