#ifndef NATIVE_LINUX_WAYLAND_INTERNAL_H
#define NATIVE_LINUX_WAYLAND_INTERNAL_H

#include "controller.h"
#include "linux_canvas.h"
#include "mini_player.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wayland-client.h>
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>

#include "cursor-shape-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "xdg-activation-v1-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include "xdg-toplevel-icon-v1-client-protocol.h"

#define WL_SHM_SLOTS 3
#define WL_OUTPUT_LIMIT 16
#define WL_SURFACE_OUTPUT_LIMIT 8
#define WL_CSD_HEIGHT 36
#define WL_CSD_BORDER 6
#define WL_BTN_LEFT 0x110u
#define WL_BTN_RIGHT 0x111u

typedef enum {
    WL_CSD_HIT_NONE = 0,
    WL_CSD_HIT_TITLE,
    WL_CSD_HIT_MINIMIZE,
    WL_CSD_HIT_MAXIMIZE,
    WL_CSD_HIT_CLOSE,
    WL_CSD_HIT_LEFT,
    WL_CSD_HIT_RIGHT,
    WL_CSD_HIT_TOP,
    WL_CSD_HIT_BOTTOM,
    WL_CSD_HIT_TOP_LEFT,
    WL_CSD_HIT_TOP_RIGHT,
    WL_CSD_HIT_BOTTOM_LEFT,
    WL_CSD_HIT_BOTTOM_RIGHT,
} WlCsdHit;

typedef enum {
    WL_CURSOR_DEFAULT = 0,
    WL_CURSOR_POINTER,
    WL_CURSOR_TEXT,
    WL_CURSOR_NONE,
    WL_CURSOR_EW_RESIZE,
    WL_CURSOR_NS_RESIZE,
    WL_CURSOR_NW_RESIZE,
    WL_CURSOR_NE_RESIZE,
    WL_CURSOR_SW_RESIZE,
    WL_CURSOR_SE_RESIZE,
    WL_CURSOR_N_RESIZE,
    WL_CURSOR_S_RESIZE,
    WL_CURSOR_W_RESIZE,
    WL_CURSOR_E_RESIZE,
    WL_CURSOR_MOVE,
    WL_CURSOR_NOT_ALLOWED,
} WlCursorKind;

typedef struct {
    struct wl_buffer *buffer;
    void *data;
    size_t size;
    int width;
    int height;
    uint32_t format;
    bool busy;
    bool destroy_on_release;
} WlShmSlot;

typedef struct {
    WlShmSlot slots[WL_SHM_SLOTS];
} WlShmPool;

typedef struct {
    struct wl_output *output;
    uint32_t name;
    int scale;
} WlOutputEntry;

typedef struct {
    struct wl_surface *surface;
    struct wp_viewport *viewport;
    struct wp_fractional_scale_v1 *fractional_scale;
    struct wl_output *entered[WL_SURFACE_OUTPUT_LIMIT];
    unsigned entered_count;
    unsigned fractional_scale_120;
    int int_scale;
    int applied_buffer_scale;
    int logical_w;
    int logical_h;
    int phys_w;
    int phys_h;
    bool scale_dirty;
} WlScaleState;

typedef struct {
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    uint32_t compositor_version;
    struct wl_shm *shm;
    struct wl_seat *seat;
    uint32_t seat_version;
    struct wl_data_device_manager *data_device_manager;
    struct xdg_wm_base *wm_base;
    struct wp_viewporter *viewporter;
    struct wp_fractional_scale_manager_v1 *fractional_scale_manager;
    struct zxdg_decoration_manager_v1 *decoration_manager;
    struct wp_cursor_shape_manager_v1 *cursor_shape_manager;
    struct xdg_activation_v1 *activation;
    struct xdg_toplevel_icon_manager_v1 *icon_manager;
    WlOutputEntry outputs[WL_OUTPUT_LIMIT];
    unsigned output_count;
} WlGlobals;

typedef struct {
    struct wl_surface *surface;
    struct xdg_surface *xdg_surface;
    struct xdg_toplevel *toplevel;
    struct zxdg_toplevel_decoration_v1 *decoration;
    struct wl_callback *frame_callback;
    struct xdg_activation_token_v1 *activation_token;
    struct xdg_toplevel_icon_v1 *toplevel_icon;
    WlShmSlot icon_slots[3];
    WlShmPool shm;
    WlScaleState scale;
    int pending_width;
    int pending_height;
    bool pending_fullscreen;
    bool pending_maximized;
    bool pending_activated;
    bool configured;
    bool fullscreen;
    bool maximized;
    bool focused;
    bool csd;
    bool decoration_known;
    bool lyrics_fullscreen;
    bool frame_pending;
    WlCsdHit csd_hot;
    WlCsdHit csd_pressed;
    uint64_t csd_last_click_ms;
} WlMainWindow;

typedef struct {
    struct wl_pointer *pointer;
    struct wp_cursor_shape_device_v1 *cursor_shape_device;
    struct wl_surface *cursor_surface;
    struct wl_cursor_theme *cursor_theme;
    int cursor_theme_scale;
    WlCursorKind applied_cursor;
    struct wl_surface *surface;
    uint32_t enter_serial;
    float x;
    float y;
    bool left_down;
    bool axis_has_v120;
    bool axis_has_discrete;
    bool axis_has_continuous;
    int axis_v120;
    int axis_discrete;
    double axis_continuous;
    float scroll_zoom_accum;
} WlPointerState;

typedef struct {
    struct wl_keyboard *keyboard;
    struct wl_surface *surface;
    struct xkb_context *xkb_context;
    struct xkb_keymap *xkb_keymap;
    struct xkb_state *xkb_state;
    struct xkb_compose_table *xkb_compose_table;
    struct xkb_compose_state *xkb_compose_state;
    int repeat_fd;
    int32_t repeat_rate;
    int32_t repeat_delay;
    uint32_t repeat_key;
    bool repeat_active;
    bool space_down;
    uint32_t mini_activation_key;
} WlKeyboardState;

typedef struct {
    struct wl_data_device *data_device;
    struct wl_data_offer *selection_offer;
    bool selection_has_utf8;
    bool selection_has_text;
    struct wl_data_source *selection_source;
    char text[SEARCH_CAPACITY];
    size_t size;
    int paste_fd;
    bool paste_engine_key;
    char paste_buf[SEARCH_CAPACITY];
    size_t paste_len;
    uint64_t paste_deadline_ms;
} WlClipboardState;

typedef struct {
    struct wl_surface *surface;
    struct xdg_surface *xdg_surface;
    struct xdg_toplevel *toplevel;
    struct zxdg_toplevel_decoration_v1 *decoration;
    WlShmPool shm;
    WlScaleState scale;
    LinuxCanvas backend;
    MiniPlayer player;
    int pending_width;
    int pending_height;
    bool configured;
    bool dirty;
} WlMiniWindow;

typedef struct WlApp {
    struct wl_display *display;
    WlGlobals globals;
    WlMainWindow main;
    WlPointerState ptr;
    WlKeyboardState kbd;
    WlClipboardState clip;
    WlMiniWindow mini;
    uint32_t last_input_serial;
    bool dirty;
    bool running;
    UiController controller;
    LinuxCanvas backend;
} WlApp;

// SHM, scaling, and icon helpers (linux_wl_shm.c)
int linux_wl_physical_dimension(int logical, unsigned scale_120);
float linux_wl_display_scale(unsigned fractional_120, int int_scale);
WlShmSlot *linux_wl_shm_acquire(struct wl_shm *shm, WlShmPool *pool, int width, int height, uint32_t format);
void linux_wl_shm_destroy_pool(WlShmPool *pool);
void linux_wl_shm_destroy_slot(WlShmSlot *slot);
void linux_wl_scale_init(WlApp *app, WlScaleState *state, struct wl_surface *surface, int initial_w,
                         int initial_h);
void linux_wl_scale_destroy(WlScaleState *state);
void linux_wl_scale_refresh_outputs(WlApp *app, WlScaleState *state);
void linux_wl_scale_update_metrics(WlScaleState *state, int logical_w, int logical_h);
void linux_wl_scale_commit_surface(WlApp *app, WlScaleState *state, bool opaque);
void linux_wl_set_toplevel_icon(WlApp *app);
void linux_wl_destroy_toplevel_icon(WlApp *app);

// Registry and output tracking (linux_wl_registry.c)
void linux_wl_registry_init(WlApp *app);
void linux_wl_registry_destroy(WlApp *app);

// Clipboard (linux_wl_clipboard.c)
void linux_wl_data_device_init(WlApp *app);
void linux_wl_clipboard_destroy(WlApp *app);
void linux_wl_copy_text(WlApp *app, const char *utf8);
void linux_wl_request_paste(WlApp *app, bool engine_key);
void linux_wl_handle_paste_fd(WlApp *app);
void linux_wl_check_paste_timeout(WlApp *app, uint64_t now);

// Pointer and cursors (linux_wl_pointer.c)
void linux_wl_pointer_attach(WlApp *app);
void linux_wl_pointer_detach(WlApp *app);
void linux_wl_pointer_destroy(WlApp *app);
void linux_wl_apply_cursor(WlApp *app, WlCursorKind kind);
void linux_wl_sync_main_cursor(WlApp *app);

// Keyboard and seat (linux_wl_keyboard.c)
bool linux_wl_ctrl_active(const WlApp *app);
void linux_wl_seat_bind(WlApp *app, struct wl_seat *seat, uint32_t version);
void linux_wl_input_destroy(WlApp *app);
void linux_wl_handle_repeat_timer(WlApp *app);

// Client-side decorations fallback (linux_wl_csd.c)
int linux_wl_csd_height(const WlApp *app);
WlCsdHit linux_wl_csd_hit_test(int width, int height, bool maximized, float x, float y);
WlCursorKind linux_wl_csd_cursor(WlCsdHit hit);
uint32_t linux_wl_csd_resize_edge(WlCsdHit hit);
void linux_wl_csd_draw(WlApp *app, cairo_t *paint, float width, float scale);
bool linux_wl_csd_motion(WlApp *app, float x, float y);
bool linux_wl_csd_press(WlApp *app, float x, float y, uint32_t serial);
bool linux_wl_csd_release(WlApp *app, float x, float y);
void linux_wl_csd_leave(WlApp *app);

// Mini player on Wayland (linux_wl_mini.c)
void linux_wl_mini_open(WlApp *app);
void linux_wl_mini_close(WlApp *app);
void linux_wl_mini_draw(WlApp *app);
void linux_wl_mini_pointer_motion(WlApp *app, float x, float y);
void linux_wl_mini_pointer_leave(WlApp *app);
void linux_wl_mini_pointer_button(WlApp *app, uint32_t button, uint32_t state, uint32_t serial);
void linux_wl_mini_pointer_scroll(WlApp *app, int direction);
void linux_wl_mini_key(WlApp *app, uint32_t keycode, xkb_keysym_t sym, bool shift, bool pressed);
void linux_wl_mini_focus_out(WlApp *app);

// Main window coordinate helpers (linux_wl_window.c)
float linux_wl_view_scale(const WlApp *app);
void linux_wl_surface_to_scene(const WlApp *app, float sx, float sy, float *out_x, float *out_y);

#endif
