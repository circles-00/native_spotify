#ifndef NATIVE_SCENE_H
#define NATIVE_SCENE_H

#include "app.h"
#include <stdint.h>
#include "app_chat.h"
#include "canvas.h"
#include "qr.h"
#include "scroll.h"

#define ROW_SLOTS (HIT_ROW_LAST - HIT_ROW_FIRST + 1)
#define HOME_SHELF_COLUMNS BRIDGE_PLAYLIST_LIMIT
#define HOME_PREVIEW_COLUMNS 7
#define HOME_SEE_ALL_THRESHOLD 5
#define HOME_SHELF_COUNT 8
#define LIBRARY_ROW_HEIGHT 53.33f
#define QUEUE_ROW_HEIGHT 42.67f
#define QUEUE_LIST_TOP 198.0f
#define QUEUE_LIST_BOTTOM 8.0f
#define QUEUE_VISIBLE_SLOTS 24
#define FRIEND_ROW_HEIGHT 68.0f
#define FRIENDS_LIST_TOP 54.0f
#define FRIENDS_VISIBLE_SLOTS 24
#define CHAT_ROW_HEIGHT 64.0f
#define CHAT_LIST_TOP 54.0f
#define CHAT_VISIBLE_SLOTS 16
#define CHAT_SHARE_SLOTS 16
#define CHAT_COMPOSER_HEIGHT 60.0f
#define CHAT_SHARE_FILTERS 5
#define SHARE_DIALOG_ROWS 8
#define SCENE_HISTORY_LIMIT 24
#define HISTORY_ROW_HEIGHT 50.0f
#define DESKTOP_SEARCH_HISTORY_LIMIT 5
#define CONTEXT_MENU_LIMIT 10
#define CREDITS_HIT_LIMIT 48

#define LIBRARY_COLLAPSED_WIDTH 72.0f
#define LIBRARY_MIN_WIDTH 190.0f
#define LIBRARY_MAX_WIDTH 420.0f
#define PANEL_MIN_WIDTH 266.0f
#define PANEL_MAX_WIDTH 520.0f
#define CONTENT_MIN_WIDTH 420.0f

typedef enum {
    HIT_NONE,
    HIT_TOP_HOME,
    HIT_BACK,
    HIT_FORWARD,
    HIT_SEARCH,
    HIT_SEARCH_CLEAR,
    HIT_ACCOUNT,
    HIT_CLIENT_ID,
    HIT_DEV_DASHBOARD,
    HIT_DEV_GUIDE,
    HIT_COPY_REDIRECT,
    HIT_TRACKS,
    HIT_ALBUMS,
    HIT_PLAYLISTS,
    HIT_ARTISTS,
    HIT_QUEUE,
    HIT_DEVICES,
    HIT_REFRESH,
    HIT_PREVIOUS,
    HIT_PLAY,
    HIT_NEXT,
    HIT_SEEK,
    HIT_VOLUME,
    HIT_MINI_PLAYER,
    HIT_SHUFFLE,
    HIT_REPEAT,
    HIT_MUTE,
    HIT_CHAT,
    HIT_FRIENDS,
    HIT_FRIENDS_CONNECT,
    HIT_FRIENDS_REFRESH,
    HIT_FRIENDS_DISCONNECT,
    HIT_FRIEND_PLAY_FIRST,
    HIT_FRIEND_PLAY_LAST = HIT_FRIEND_PLAY_FIRST + FRIENDS_VISIBLE_SLOTS - 1,
    HIT_FRIEND_USER_FIRST,
    HIT_FRIEND_USER_LAST = HIT_FRIEND_USER_FIRST + FRIENDS_VISIBLE_SLOTS - 1,
    HIT_FRIEND_TRACK_FIRST,
    HIT_FRIEND_TRACK_LAST = HIT_FRIEND_TRACK_FIRST + FRIENDS_VISIBLE_SLOTS - 1,
    HIT_FRIEND_ARTIST_FIRST,
    HIT_FRIEND_ARTIST_LAST = HIT_FRIEND_ARTIST_FIRST + FRIENDS_VISIBLE_SLOTS - 1,
    HIT_FRIEND_CONTEXT_FIRST,
    HIT_FRIEND_CONTEXT_LAST = HIT_FRIEND_CONTEXT_FIRST + FRIENDS_VISIBLE_SLOTS - 1,
    HIT_CHAT_BACK,
    HIT_CHAT_REFRESH,
    HIT_CHAT_RETRY,
    HIT_CHAT_INPUT,
    HIT_CHAT_SEND,
    HIT_CHAT_NEW,
    HIT_CHAT_TAB_MESSAGES,
    HIT_CHAT_TAB_SHARES,
    HIT_CHAT_SORT,
    HIT_CHAT_FILTER_FIRST,
    HIT_CHAT_FILTER_LAST = HIT_CHAT_FILTER_FIRST + CHAT_SHARE_FILTERS - 1,
    HIT_CHAT_RECIPIENT_SEARCH,
    HIT_CHAT_RECIPIENT_FIRST,
    HIT_CHAT_RECIPIENT_LAST = HIT_CHAT_RECIPIENT_FIRST + CHAT_VISIBLE_SLOTS - 1,
    HIT_CHAT_ROW_FIRST,
    HIT_CHAT_ROW_LAST = HIT_CHAT_ROW_FIRST + CHAT_VISIBLE_SLOTS - 1,
    HIT_CHAT_SHARE_FIRST,
    HIT_CHAT_SHARE_LAST = HIT_CHAT_SHARE_FIRST + CHAT_SHARE_SLOTS - 1,
    HIT_LYRICS,
    HIT_PANEL_CLOSE,
    HIT_PANEL_QUEUE,
    HIT_PANEL_JAM,
    HIT_JAM_BAR,
    HIT_JAM_INVITE,
    HIT_JAM_END,
    HIT_JAM_INVITE_CLOSE,
    HIT_JAM_COPY,
    HIT_JAM_PLAYBACK_TOGGLE,
    HIT_JAM_VOLUME_TOGGLE,
    HIT_JAM_BACK,
    HIT_JAM_REMOVE_ALL,
    HIT_JAM_REMOVE_FIRST,
    HIT_JAM_REMOVE_LAST = HIT_JAM_REMOVE_FIRST + 11,
    HIT_PANEL_RECENT_TAB,
    HIT_PANEL_QUEUE_TAB,
    HIT_PANEL_RECENT_FIRST,
    HIT_PANEL_RECENT_LAST = HIT_PANEL_RECENT_FIRST + 7,
    HIT_PANEL_PREVIOUS,
    HIT_PANEL_PLAY,
    HIT_PANEL_NEXT,
    HIT_PLAYING_ON,
    HIT_SCROLL_MAIN,
    HIT_SCROLL_LIBRARY,
    HIT_SCROLL_PANEL,
    HIT_DETAIL_PLAY,
    HIT_DETAIL_SAVE,
    HIT_DETAIL_SHUFFLE,
    HIT_DISC_ALL,
    HIT_DISC_ALBUMS,
    HIT_DISC_SINGLES,
    HIT_DETAIL_ARTIST,
    HIT_DETAIL_LINK,
    HIT_DETAIL_ALL,
    HIT_PROFILE_FOLLOWERS,
    HIT_PROFILE_FOLLOWING,
    HIT_PROFILE_FILTER_ALL,
    HIT_PROFILE_FILTER_ARTISTS,
    HIT_PROFILE_FILTER_FRIENDS,
    HIT_PROFILE_COUNT_PLAYLISTS,
    HIT_PROFILE_TOP_ARTIST_FIRST,
    HIT_PROFILE_TOP_ARTIST_LAST = HIT_PROFILE_TOP_ARTIST_FIRST + 5,
    HIT_PROFILE_TOP_TRACK_FIRST,
    HIT_PROFILE_TOP_TRACK_LAST = HIT_PROFILE_TOP_TRACK_FIRST + 5,
    HIT_PROFILE_TOP_TRACK_LIKE_FIRST,
    HIT_PROFILE_TOP_TRACK_LIKE_LAST = HIT_PROFILE_TOP_TRACK_LIKE_FIRST + 5,
    HIT_PROFILE_FOLLOWER_FIRST,
    HIT_PROFILE_FOLLOWER_LAST = HIT_PROFILE_FOLLOWER_FIRST + 5,
    HIT_PROFILE_FOLLOWING_FIRST,
    HIT_PROFILE_FOLLOWING_LAST = HIT_PROFILE_FOLLOWING_FIRST + 5,
    HIT_PROFILE_PLAYLIST_FIRST,
    HIT_PROFILE_PLAYLIST_LAST = HIT_PROFILE_PLAYLIST_FIRST + 5,
    HIT_PROFILE_SHOW_ALL_TOP_ARTISTS,
    HIT_PROFILE_SHOW_ALL_TOP_TRACKS,
    HIT_PROFILE_SHOW_ALL_PLAYLISTS,
    HIT_PROFILE_SHOW_ALL_FOLLOWERS,
    HIT_PROFILE_SHOW_ALL_FOLLOWING,
    HIT_PROFILE,
    HIT_POPULAR_FIRST,
    HIT_POPULAR_LAST = HIT_POPULAR_FIRST + 9,
    HIT_CTX_FIRST,
    HIT_CTX_LAST = HIT_CTX_FIRST + CONTEXT_MENU_LIMIT - 1,
    HIT_OPEN,
    HIT_LINK,
    HIT_TRANSFER,
    HIT_SETUP_KEY,
    HIT_SETUP_PASTE,
    HIT_SETUP_FORGET,
    HIT_CLOSE_SETUP,
    HIT_SEARCH_ALL,
    HIT_SEARCH_SONGS,
    HIT_SEARCH_ARTISTS,
    HIT_SEARCH_ALBUMS,
    HIT_SEARCH_PLAYLISTS,
    HIT_SEARCH_TOP,
    HIT_SEARCH_ARTIST_FIRST,
    HIT_SEARCH_ARTIST_LAST = HIT_SEARCH_ARTIST_FIRST + 4,
    HIT_SEARCH_ALBUM_FIRST,
    HIT_SEARCH_ALBUM_LAST = HIT_SEARCH_ALBUM_FIRST + 4,
    HIT_SEARCH_PLAYLIST_FIRST,
    HIT_SEARCH_PLAYLIST_LAST = HIT_SEARCH_PLAYLIST_FIRST + 4,
    HIT_HOME_QUICK_FIRST,
    HIT_HOME_QUICK_LAST = HIT_HOME_QUICK_FIRST + 7,
    HIT_HOME_HISTORY,
    HIT_CATEGORY_GRID,
    HIT_CATEGORY_LIST,
    HIT_HOME_ALL_FIRST,
    HIT_HOME_ALL_LAST = HIT_HOME_ALL_FIRST + HOME_SHELF_COUNT - 1,
    HIT_CARD_FIRST,
    HIT_CARD_LAST = HIT_CARD_FIRST + HOME_SHELF_COUNT * HOME_SHELF_COLUMNS - 1,
    HIT_LIBRARY_FIRST,
    HIT_LIBRARY_LAST = HIT_LIBRARY_FIRST + 23,
    HIT_ROW_FIRST,
    HIT_ROW_LAST = HIT_ROW_FIRST + 29,
    HIT_DEVICE_FIRST,
    HIT_DEVICE_LAST = HIT_DEVICE_FIRST + DEVICE_LIMIT - 1,
    HIT_PLAYER_LIKE,
    HIT_PLAYER_SONG,
    HIT_PLAYER_ARTIST,
    HIT_ARTIST_LIKES,
    HIT_TOP_LIKE,
    HIT_ROW_LIKE_FIRST,
    HIT_ROW_LIKE_LAST = HIT_ROW_LIKE_FIRST + ROW_SLOTS - 1,
    HIT_POPULAR_LIKE_FIRST,
    HIT_POPULAR_LIKE_LAST = HIT_POPULAR_LIKE_FIRST + 9,
    HIT_QUEUE_ROW_FIRST,
    HIT_QUEUE_ROW_LAST = HIT_QUEUE_ROW_FIRST + QUEUE_VISIBLE_SLOTS - 1,
    HIT_QUEUE_LIKE_FIRST,
    HIT_QUEUE_LIKE_LAST = HIT_QUEUE_LIKE_FIRST + QUEUE_VISIBLE_SLOTS - 1,
    HIT_LYRICS_FULLSCREEN,
    HIT_LYRICS_FOLLOW,
    HIT_LYRIC_FIRST,
    HIT_LYRIC_LAST = HIT_LYRIC_FIRST + LYRICS_LINE_LIMIT - 1,
    HIT_SETTING_SEARCH_RADIO,
    HIT_SETTING_LYRICS_HIDE_BAR,
    HIT_SETTING_FRAME_RATE_SMOOTH,
    HIT_SETTING_FRAME_RATE_LOW_POWER,
    HIT_SETTING_REGEN_MIXES,
    HIT_SETTING_REGEN_PLAYLISTS,
    HIT_SETTING_REGEN_TRACKS,
    HIT_SETTING_REGEN_ALL,
    HIT_SETTING_FRIENDS,
    HIT_SETTING_SOURCE_AUTO,
    HIT_SETTING_SOURCE_BUILTIN,
    HIT_SETTING_SOURCE_SPOTIFY,
    HIT_LIST_FILTER,
    HIT_LIST_FILTER_CLEAR,
    HIT_LIBRARY_FILTER,
    HIT_LIBRARY_FILTER_CLEAR,
    HIT_LIBRARY_SEARCH_TOGGLE,
    HIT_LIBRARY_SORT,
    HIT_LIBRARY_BY_YOU,
    HIT_PLAYLIST_EDIT,
    HIT_PLAYLIST_RENAME,
    HIT_PLAYLIST_MORE,
    HIT_PLAYLIST_SHUFFLE,
    HIT_PLAYLIST_ADD_SONG,
    HIT_ROW_REMOVE_FIRST,
    HIT_ROW_REMOVE_LAST = HIT_ROW_REMOVE_FIRST + ROW_SLOTS - 1,
    HIT_CONFIRM_CANCEL,
    HIT_CONFIRM_REMOVE,
    HIT_PICKER_CLOSE,
    HIT_PICKER_ROW_FIRST,
    HIT_PICKER_ROW_LAST = HIT_PICKER_ROW_FIRST + 7,
    HIT_ADD_SONG_CLOSE,
    HIT_ADD_SONG_SEARCH,
    HIT_ADD_SONG_ROW_FIRST,
    HIT_ADD_SONG_ROW_LAST = HIT_ADD_SONG_ROW_FIRST + 6,
    HIT_SHARE_CLOSE,
    HIT_SHARE_COPY,
    HIT_SHARE_SEARCH,
    HIT_SHARE_ROW_FIRST,
    HIT_SHARE_ROW_LAST = HIT_SHARE_ROW_FIRST + SHARE_DIALOG_ROWS - 1,
    HIT_CREDITS_CLOSE,
    HIT_CREDITS_ACTION,
    HIT_CREDITS_SCROLL,
    HIT_CREDITS_ARTIST_FIRST,
    HIT_CREDITS_ARTIST_LAST = HIT_CREDITS_ARTIST_FIRST + CREDITS_HIT_LIMIT - 1,
    HIT_SORT_INDEX,
    HIT_SORT_TITLE,
    HIT_SORT_ALBUM,
    HIT_SORT_DURATION,
    HIT_QUEUE_CLEAR,
    HIT_LIBRARY_COLLAPSE,
    HIT_LIBRARY_RESIZE,
    HIT_PANEL_RESIZE,
    HIT_MIX_BUILDER,
    HIT_CREATE,
    HIT_CREATE_PLAYLIST,
    HIT_CREATE_JAM,
    HIT_CREATE_NAME,
    HIT_CREATE_PRIMARY,
    HIT_CREATE_SECONDARY,
    HIT_CREATE_CLOSE,
    HIT_BUILDER_SEARCH,
    HIT_BUILDER_SEARCH_CLEAR,
    HIT_BUILDER_TAB_SONGS,
    HIT_BUILDER_TAB_PLAYLISTS,
    HIT_BUILDER_TAB_ALBUMS,
    HIT_BUILDER_SEED_BACK,
    HIT_BUILDER_REMOVE_SEED_FIRST,
    HIT_BUILDER_REMOVE_SEED_LAST = HIT_BUILDER_REMOVE_SEED_FIRST + REC_SEED_LIMIT - 1,
    HIT_BUILDER_RESULT_FIRST,
    HIT_BUILDER_RESULT_LAST = HIT_BUILDER_RESULT_FIRST + 11,
    HIT_BUILDER_SLIDER_DISCOVERY,
    HIT_BUILDER_SLIDER_DIVERSITY,
    HIT_BUILDER_ADVANCED_TOGGLE,
    HIT_BUILDER_SLIDER_POPULARITY,
    HIT_BUILDER_SLIDER_ERA,
    HIT_BUILDER_LEN_FIRST,
    HIT_BUILDER_LEN_LAST = HIT_BUILDER_LEN_FIRST + 3,
    HIT_BUILDER_TOGGLE_SKIP_RECENT,
    HIT_BUILDER_TOGGLE_EXPLICIT,
    HIT_BUILDER_GENERATE,
    HIT_BUILDER_PLAY,
    HIT_BUILDER_SAVE_PLAYLIST,
    HIT_BUILDER_PIN_HOME,
    HIT_BUILDER_RECONNECT,
    HIT_BUILDER_OPEN_PLAYLIST,
    HIT_BUILDER_PREVIEW_FIRST,
    HIT_BUILDER_PREVIEW_LAST = HIT_BUILDER_PREVIEW_FIRST + REC_RESULT_LIMIT - 1,
    HIT_BUILDER_PREVIEW_LIKE_FIRST,
    HIT_BUILDER_PREVIEW_LIKE_LAST = HIT_BUILDER_PREVIEW_LIKE_FIRST + REC_RESULT_LIMIT - 1,
    HIT_BUILDER_PREVIEW_REMOVE_FIRST,
    HIT_BUILDER_PREVIEW_REMOVE_LAST = HIT_BUILDER_PREVIEW_REMOVE_FIRST + REC_RESULT_LIMIT - 1,
    HIT_DISMISS_ANNOUNCEMENT,
    HIT_DISMISS_STATUS,
    HIT_HISTORY_FIRST,
    HIT_HISTORY_LAST = HIT_HISTORY_FIRST + SEARCH_HISTORY_LIMIT - 1,
    HIT_HISTORY_LIKE_FIRST,
    HIT_HISTORY_LIKE_LAST = HIT_HISTORY_LIKE_FIRST + SEARCH_HISTORY_LIMIT - 1,
    HIT_HISTORY_REMOVE_FIRST,
    HIT_HISTORY_REMOVE_LAST = HIT_HISTORY_REMOVE_FIRST + SEARCH_HISTORY_LIMIT - 1,
    HIT_COUNT
} HitId;

typedef struct {
    Rect rect;
    bool enabled;
} Hit;

typedef enum {
    KEY_TAB,
    KEY_ENTER,
    KEY_BACKSPACE,
    KEY_DELETE,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_UP,
    KEY_DOWN,
    KEY_HOME,
    KEY_END,
    KEY_ESCAPE,
    KEY_SPACE
} SceneKey;

typedef struct {
    unsigned cursor;
    unsigned anchor;
    float scroll_x;
} InputState;

typedef enum {
    PANEL_NONE,
    PANEL_DEVICES,
    PANEL_QUEUE,
    PANEL_FRIENDS,
    PANEL_LYRICS,
    PANEL_MESSAGES
} SidePanel;

typedef enum {
    CTX_NONE,
    CTX_PLAY,
    CTX_RADIO,
    CTX_ALBUM,
    CTX_ARTIST,
    CTX_QUEUE,
    CTX_DEQUEUE,
    CTX_LINK,
    CTX_PROFILE,
    CTX_OWNER_PROFILE,
    CTX_SETTINGS,
    CTX_LOGOUT,
    CTX_ADD_TO_PLAYLIST,
    CTX_REMOVE_FROM_PLAYLIST,
    CTX_PLAYLIST_EDIT,
    CTX_PLAYLIST_PRIVACY,
    CTX_PLAYLIST_REMOVE,
    CTX_PLAYLIST_ADD_SONGS,
    CTX_REMOVE_HOME_MIX,
    CTX_CREDITS,
    CTX_SHARE
} ContextAction;

typedef enum { CREATE_CLOSED, CREATE_MENU, CREATE_PLAYLIST, CREATE_JAM, CREATE_CONFIRM } CreateMode;

// What the Jam confirmation dialog (CREATE_CONFIRM) will do.
typedef enum { JAM_CONFIRM_EXIT, JAM_CONFIRM_REMOVE, JAM_CONFIRM_REMOVE_ALL } JamConfirm;

typedef enum {
    CONFIRM_NONE,
    CONFIRM_PLAYLIST_REMOVE,
    CONFIRM_HOME_MIX_REMOVE,
    CONFIRM_PLAYLIST_TRACK_REMOVE,
    CONFIRM_MIX_TRACK_REMOVE,
    CONFIRM_DISCONNECT,
    CONFIRM_FRIENDS_DISCONNECT,
    CONFIRM_QUEUE_CLEAR
} ConfirmKind;

typedef struct {
    bool open;
    Rect rect;
    CatalogItem item;
    ContextAction actions[CONTEXT_MENU_LIMIT];
    char labels[CONTEXT_MENU_LIMIT][64];
    unsigned count;
} ContextMenu;

typedef struct {
    bool home;
    unsigned home_page;
    bool category_list;
    bool profile_playlists_full;
    float home_offset;
    BrowseKind kind;
    SearchFilter filter;
    char query[SEARCH_CAPACITY];
    CatalogItem item;
} SceneRoute;

typedef struct {
    float width, height;
    float caption_width;
    Rect header;
    Rect sidebar, library_rows, content, search, player;
    Rect side_panel;
    float library_width;
    float panel_width;
    bool library_collapsed;
    bool library_search_open;
    bool layout_restored;
    float resize_grab;
    SidePanel panel;
    unsigned panel_first;
    bool over_panel;
    bool panel_recent;
    bool lyrics_fullscreen;
    bool lyrics_hide_bar_enabled;
    float player_bar_reveal;
    bool player_bar_hover;
    uint64_t player_bar_hide_at;
    Rect lyrics_controls;
    float lyrics_volume_open;
    bool pointer_inside;
    float pointer_x;
    float pointer_y;
    bool mini_player_open;
    bool mini_lyrics;
    bool lyrics_follow;
    int lyric_active;
    int lyric_prev_active;
    uint64_t lyric_transition_ms;
    bool lyric_animating;
    LyricsState lyric_state;
    char lyric_uri[128];
    Rect lyric_list;
    float lyric_layout_width;
    float lyric_y[LYRICS_LINE_LIMIT + 1];
    Rect search_history_panel;
    Scroll search_history_scroll;
    bool search_history_open, over_search_history;
    Rect announcement;
    float notice_text_width;
    Hit hits[HIT_COUNT];
    float hover[HIT_COUNT];
    HitId hot, focus, dragging, pressed;
    bool keyboard_focus;
    bool home, setup_popup, pending_browse, select_all, animating, intro_screen, login_screen;
    Rect damage, eq_damage;
    bool damage_full;
    BrowseKind section;
    SearchFilter search_filter;
    float search_scroll;
    float home_scroll;
    Scroll main_scroll;
    Scroll library_scroll;
    Scroll panel_scroll;
    unsigned friend_measure_rev;
    unsigned friend_measure_first;
    bool eq_active;
    float eq_phase;
    float friend_user_w[FRIENDS_VISIBLE_SLOTS];
    float friend_track_w[FRIENDS_VISIBLE_SLOTS];
    float friend_artist_w[FRIENDS_VISIBLE_SLOTS];
    float friend_context_w[FRIENDS_VISIBLE_SLOTS];
    char chat_draft[CHAT_DRAFT_CAPACITY];
    InputState chat_input;
    unsigned chat_restore_seen;
    unsigned chat_measure_rev;
    float chat_measure_width;
    float chat_heights[CHAT_HISTORY_LIMIT];
    float chat_content_h;
    bool chat_follow;
    unsigned chat_seen_count;
    unsigned chat_share_message[CHAT_SHARE_SLOTS];
    bool chat_shares;
    unsigned chat_share_filter;
    bool chat_share_oldest;
    bool chat_composing;
    char chat_recipient_query[SEARCH_CAPACITY];
    InputState chat_recipient_input;
    bool share_open;
    CatalogItem share_item;
    Rect share_panel;
    char share_query[SEARCH_CAPACITY];
    InputState share_input;
    bool share_copied;
    bool share_messages;
    CreateMode create_mode;
    Rect create_panel;
    char create_name[SEARCH_CAPACITY];
    InputState create_input;
    bool invite_copied;
    bool redirect_copied;
    JamPeople jam_people;
    QrCode jam_qr;
    unsigned jam_qr_revision;
    bool jam_was_active;
    // Knob positions (0 off, 1 on) of the volume and playback switches, eased toward their state.
    float jam_knob[2];
    float jam_knob_target[2];
    bool jam_knob_known;
    bool jam_invite_open;
    bool jam_people_open;
    float queue_jam_h;
    Rect jam_bar;
    JamConfirm jam_confirm;
    unsigned jam_confirm_member;
    unsigned jam_confirm_revision;
    char clipboard[SEARCH_CAPACITY];
    bool clipboard_pending;
    float main_origin;
    float main_row_height;
    unsigned main_columns;
    float sticky_offset;
    float profile_playlists_y;
    bool profile_playlists_full;
    float scroll_grab;
    unsigned popular_selected;
    bool popular_expanded;
    float home_extent;
    unsigned home_page;
    bool category_list;
    float home_headings[HOME_SHELF_COUNT];
    uint64_t search_due;
    char query[SEARCH_CAPACITY];
    char list_filter[SEARCH_CAPACITY];
    char library_filter[SEARCH_CAPACITY];
    char playlist_rename[SEARCH_CAPACITY];
    bool playlist_editing;
    bool confirm_remove_open;
    ConfirmKind confirm_kind;
    char confirm_remove_id[23];
    char confirm_parent_id[23];
    char confirm_parent_title[128];
    char confirm_remove_title[128];
    Rect confirm_panel;
    bool playlist_picker_open;
    CatalogItem playlist_picker_track;
    Rect picker_panel;
    bool add_song_open;
    char add_song_playlist_id[23];
    char add_song_playlist_title[128];
    char add_song_query[SEARCH_CAPACITY];
    InputState add_song_input;
    uint64_t add_song_due;
    Rect add_song_panel;
    unsigned add_song_revision;
    RecSeedItem add_song_items[7];
    SongAddState add_song_states[7];
    unsigned add_song_count;
    bool credits_open;
    Rect credits_panel;
    Scroll credits_scroll;
    unsigned credits_revision;
    float credits_artist_w[CREDITS_HIT_LIMIT];
    char client_id[SEARCH_CAPACITY];
    char builder_search[SEARCH_CAPACITY];
    SearchFilter builder_search_filter;
    uint64_t builder_search_due;
    InputState search_input, filter_input, library_filter_input, playlist_rename_input, client_id_input,
        builder_search_input;
    RecEngine builder_draft;
    bool builder_initialized;
    bool builder_advanced_open;
    bool builder_loading;
    bool refreshing;
    float refresh_spin;
    bool home_refreshing;
    float home_refresh_spin;
    bool play_preparing;
    float play_spin;
    bool client_id_synced;
    float input_click_x;
    bool input_click_pending;
    bool input_drag_pending;
    Rect login_panel;
    Rect setup_panel;
    unsigned setup_revision;
    char collection[256];
    char collection_artwork[ARTWORK_URL_CAPACITY];
    unsigned first_row;
    unsigned library_first;
    bool over_library;
    int last_selected;
    unsigned session_revision;
    unsigned device_first;
    unsigned device_visible;
    unsigned unmute_volume;
    float entrance;
    bool retain_content;
    uint64_t last_ms;
    uint64_t click_ms;
    HitId last_click;
    bool double_click;
    bool pressed_song_art;
    PlayerDraft draft;
    ContextMenu menu;
    SceneRoute history[SCENE_HISTORY_LIMIT];
    unsigned history_index, history_count;
    bool restoring_route;
    float player_text_w;
    float player_title_w;
    float player_artist_w;
    bool player_text_measured;
    char player_measured_title[512];
    char player_measured_artist[512];
    float playing_on_text_w;
    bool playing_on_text_measured;
    char playing_on_measured_device[256];
} Scene;

// Queue rows: songs queued by the app or by people come first, then a
// "Next up" heading row, then the playing context, as in Spotify.
#define QUEUE_HEADING UINT32_MAX

static inline unsigned scene_queue_split(const View *view) {
    unsigned split = view->queue.queued + view->queue.added;
    return split && split < view->queue.total ? split : 0;
}

static inline unsigned scene_queue_slots(const View *view) {
    return view->queue.total + (scene_queue_split(view) ? 1 : 0);
}

static inline unsigned scene_queue_item(const View *view, unsigned slot) {
    unsigned split = scene_queue_split(view);

    if (!split || slot < split) {
        return slot;
    }

    return slot == split ? QUEUE_HEADING : slot - 1;
}

// The queue list starts lower while a Jam shows its controls above it.
static inline float scene_queue_top(const Scene *scene) {
    return QUEUE_LIST_TOP + scene->queue_jam_h;
}

Rect scene_song_art(const Scene *scene, HitId id);
bool scene_queued(const View *view, const char *id);

void scene_init(Scene *scene);
#define SCENE_ZOOM_DEFAULT 100
#define SCENE_MIN_VIEW_WIDTH 720.0f
#define SCENE_MIN_VIEW_HEIGHT 520.0f

float scene_view_scale(float width, float height, float display_scale, int zoom_percent);
int scene_zoom_step(int zoom_percent, int direction);
unsigned scene_columns(float width);
void scene_layout(Scene *scene, const View *view, float width, float height);
void scene_draw(Scene *scene, const View *view, Canvas *canvas);
bool scene_contains(Rect rect, float x, float y);

static inline void scene_damage_union(Rect *damage, Rect rect) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }

    if (damage->w <= 0.0f || damage->h <= 0.0f) {
        *damage = rect;
        return;
    }

    float right = damage->x + damage->w > rect.x + rect.w ? damage->x + damage->w : rect.x + rect.w;
    float bottom = damage->y + damage->h > rect.y + rect.h ? damage->y + damage->h : rect.y + rect.h;
    float left = damage->x < rect.x ? damage->x : rect.x;
    float top = damage->y < rect.y ? damage->y : rect.y;
    *damage = (Rect){left, top, right - left, bottom - top};
}
#define LYRICS_CHROME_IDLE_MS 2000u

float scene_chrome_reveal(const Scene *scene);
bool scene_lyrics_volume_wanted(const Scene *scene);
float scene_lyrics_header_offset(const Scene *scene);
bool scene_resize_hit(HitId id);
float scene_library_max(float width);
float scene_panel_max(float width, float rail);
HitId scene_hit(const Scene *scene, float x, float y);
bool scene_header_draggable(const Scene *scene, float x, float y);
HitId scene_scrollbar_zone(const Scene *scene, float x, float y);
void scene_hover(Scene *scene, HitId hit, uint64_t now);
bool scene_tick(Scene *scene, uint64_t now);
void scene_activate(Scene *scene, const View *view, HitId hit);
void scene_press(Scene *scene, const View *view, float x, float y, uint64_t now);
void scene_context_press(Scene *scene, const View *view, float x, float y);
bool scene_is_text_input(HitId id);
void scene_motion(Scene *scene, float x);
void scene_pointer_motion(Scene *scene, float x, float y);
void scene_scrollbars(Scene *scene, Canvas *canvas);
void scene_release(Scene *scene, const View *view, float x, float y);
void scene_save_layout(const Scene *scene);
bool scene_key(Scene *scene, const View *view, SceneKey key, bool shift);
bool scene_key_mods(Scene *scene, const View *view, SceneKey key, bool shift, bool ctrl);
bool scene_input(Scene *scene, const char *text, size_t size);
void scene_select_input_all(Scene *scene);
void scene_chat_send(Scene *scene);
void scene_chat_start_first(Scene *scene);
bool scene_copy(Scene *scene, char *out, size_t capacity, bool cut);
void scene_query_changed(Scene *scene);
void scene_search(Scene *scene);
void scene_scroll(Scene *scene, const View *view, int direction);
void scene_wheel(Scene *scene, const View *view, float notches, unsigned lines, bool page);
const CatalogItem *scene_like_item(const Scene *scene, const View *view, HitId id);

// The state of one song's like button. Unknown means no answer has arrived yet: the heart is drawn
// dimmed, ignores clicks, shows the not-allowed cursor, and explains the wait on hover.
typedef struct {
    bool liked;
    bool unknown;
} SongHeart;

// The like state behind any like button hit (rows, popular, queue, search, player, mix preview).
// Returns false for a hit that is not a like button.
bool scene_song_heart(const Scene *scene, const View *view, HitId id, SongHeart *heart);
bool scene_song_heart_unknown(const Scene *scene, const View *view, HitId id);
// The one like button every song list and the player bar draw, centered in its hit.
void scene_draw_song_heart(const Scene *scene, Canvas *canvas, HitId id, SongHeart heart, float size);
const CatalogItem *scene_home_item(const View *view, unsigned index);
const CatalogItem *scene_home_quick_item(const View *view, unsigned index);
bool scene_home_made_for_you(const View *view);

#endif
