#ifndef NATIVE_MINI_PLAYER_H
#define NATIVE_MINI_PLAYER_H

#include "scene.h"

enum {
    MINI_MIN_WIDTH = 280,
    MINI_MIN_HEIGHT = 290,
    MINI_WIDTH = 340,
    MINI_HEIGHT = 380,
    MINI_CORNER_RADIUS = 10
};

typedef enum {
    MINI_FRAME_NONE = 0,
    MINI_FRAME_LEFT = 1,
    MINI_FRAME_RIGHT = 2,
    MINI_FRAME_TOP = 4,
    MINI_FRAME_BOTTOM = 8,
    MINI_FRAME_MOVE = 16
} MiniFrameHit;

typedef struct {
    Scene scene;
    View *snapshot;
    float width, height;
    bool pointer_inside;
    bool frame_dragging;
} MiniPlayer;

bool mini_player_init(MiniPlayer *mini);
void mini_player_destroy(MiniPlayer *mini);
void mini_player_draw(MiniPlayer *mini, Canvas *canvas, float width, float height);
MiniFrameHit mini_player_frame_hit(const MiniPlayer *mini, float x, float y);
void mini_player_blur(MiniPlayer *mini);
bool mini_player_motion(MiniPlayer *mini, float x, float y);
void mini_player_press(MiniPlayer *mini, float x, float y);
bool mini_player_release(MiniPlayer *mini, float x, float y);
bool mini_player_key(MiniPlayer *mini, SceneKey key, bool shift);
void mini_player_scroll(MiniPlayer *mini, int direction);

#endif
