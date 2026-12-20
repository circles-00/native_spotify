#define _POSIX_C_SOURCE 200809L
#include "linux_backend_internal.h"
#include "linux_wayland_internal.h"
#include "app_name.h"
#include "dark_palette.h"

#define CSD_BUTTON_W 42.0f
#define CSD_CORNER 12.0f

int linux_wl_csd_height(const WlApp *app) {
    if (!app || !app->main.csd || app->main.fullscreen) {
        return 0;
    }

    return WL_CSD_HEIGHT;
}

WlCsdHit linux_wl_csd_hit_test(int width, int height, bool maximized, float x, float y) {
    if (width <= 0 || height <= 0 || x < 0.0f || y < 0.0f || x >= (float)width || y >= (float)height) {
        return WL_CSD_HIT_NONE;
    }

    if (!maximized) {
        bool left = x < (float)WL_CSD_BORDER;
        bool right = x >= (float)(width - WL_CSD_BORDER);
        bool top = y < (float)WL_CSD_BORDER;
        bool bottom = y >= (float)(height - WL_CSD_BORDER);

        if (top && left) {
            return WL_CSD_HIT_TOP_LEFT;
        }

        if (top && right) {
            return WL_CSD_HIT_TOP_RIGHT;
        }

        if (bottom && left) {
            return WL_CSD_HIT_BOTTOM_LEFT;
        }

        if (bottom && right) {
            return WL_CSD_HIT_BOTTOM_RIGHT;
        }

        if (x < CSD_CORNER && y < (float)WL_CSD_BORDER) {
            return WL_CSD_HIT_TOP_LEFT;
        }

        if (x >= (float)width - CSD_CORNER && y < (float)WL_CSD_BORDER) {
            return WL_CSD_HIT_TOP_RIGHT;
        }

        if (x < CSD_CORNER && y >= (float)(height - WL_CSD_BORDER)) {
            return WL_CSD_HIT_BOTTOM_LEFT;
        }

        if (x >= (float)width - CSD_CORNER && y >= (float)(height - WL_CSD_BORDER)) {
            return WL_CSD_HIT_BOTTOM_RIGHT;
        }

        if (top) {
            return WL_CSD_HIT_TOP;
        }

        if (bottom) {
            return WL_CSD_HIT_BOTTOM;
        }

        if (left) {
            return WL_CSD_HIT_LEFT;
        }

        if (right) {
            return WL_CSD_HIT_RIGHT;
        }
    }

    if (y >= (float)WL_CSD_HEIGHT) {
        return WL_CSD_HIT_NONE;
    }

    float close_x = (float)width - CSD_BUTTON_W;
    float max_x = close_x - CSD_BUTTON_W;
    float min_x = max_x - CSD_BUTTON_W;

    if (x >= close_x) {
        return WL_CSD_HIT_CLOSE;
    }

    if (x >= max_x) {
        return WL_CSD_HIT_MAXIMIZE;
    }

    if (x >= min_x) {
        return WL_CSD_HIT_MINIMIZE;
    }

    return WL_CSD_HIT_TITLE;
}

WlCursorKind linux_wl_csd_cursor(WlCsdHit hit) {
    switch (hit) {
    case WL_CSD_HIT_LEFT:
        return WL_CURSOR_W_RESIZE;
    case WL_CSD_HIT_RIGHT:
        return WL_CURSOR_E_RESIZE;
    case WL_CSD_HIT_TOP:
        return WL_CURSOR_N_RESIZE;
    case WL_CSD_HIT_BOTTOM:
        return WL_CURSOR_S_RESIZE;
    case WL_CSD_HIT_TOP_LEFT:
        return WL_CURSOR_NW_RESIZE;
    case WL_CSD_HIT_TOP_RIGHT:
        return WL_CURSOR_NE_RESIZE;
    case WL_CSD_HIT_BOTTOM_LEFT:
        return WL_CURSOR_SW_RESIZE;
    case WL_CSD_HIT_BOTTOM_RIGHT:
        return WL_CURSOR_SE_RESIZE;
    case WL_CSD_HIT_MINIMIZE:
    case WL_CSD_HIT_MAXIMIZE:
    case WL_CSD_HIT_CLOSE:
        return WL_CURSOR_POINTER;
    default:
        return WL_CURSOR_DEFAULT;
    }
}

uint32_t linux_wl_csd_resize_edge(WlCsdHit hit) {
    switch (hit) {
    case WL_CSD_HIT_LEFT:
        return XDG_TOPLEVEL_RESIZE_EDGE_LEFT;
    case WL_CSD_HIT_RIGHT:
        return XDG_TOPLEVEL_RESIZE_EDGE_RIGHT;
    case WL_CSD_HIT_TOP:
        return XDG_TOPLEVEL_RESIZE_EDGE_TOP;
    case WL_CSD_HIT_BOTTOM:
        return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM;
    case WL_CSD_HIT_TOP_LEFT:
        return XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT;
    case WL_CSD_HIT_TOP_RIGHT:
        return XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT;
    case WL_CSD_HIT_BOTTOM_LEFT:
        return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT;
    case WL_CSD_HIT_BOTTOM_RIGHT:
        return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT;
    default:
        return XDG_TOPLEVEL_RESIZE_EDGE_NONE;
    }
}

static void set_rgb(cairo_t *paint, Color color) {
    cairo_set_source_rgb(paint, ((color >> 16) & 255u) / 255.0, ((color >> 8) & 255u) / 255.0,
                         (color & 255u) / 255.0);
}

void linux_wl_csd_draw(WlApp *app, cairo_t *paint, float width, float scale) {
    if (linux_wl_csd_height(app) <= 0) {
        return;
    }

    const WlMainWindow *win = &app->main;
    cairo_save(paint);
    cairo_scale(paint, scale, scale);

    float h = (float)WL_CSD_HEIGHT;
    set_rgb(paint, DARK_CHROME);
    cairo_rectangle(paint, 0.0, 0.0, width, h);
    cairo_fill(paint);

    set_rgb(paint, DARK_BORDER);
    cairo_rectangle(paint, 0.0, h - 1.0, width, 1.0);
    cairo_fill(paint);

    Canvas canvas;
    linux_canvas_begin(&app->backend, paint, &canvas);
    canvas_brand_logo(&canvas, (Rect){12.0f, 9.0f, 18.0f, 18.0f});
    canvas.text(canvas.context, NATIVE_APP_NAME, (Rect){38.0f, 0.0f, width - 38.0f - CSD_BUTTON_W * 3.0f, h},
                13.0f, TEXT_BOLD | TEXT_VCENTER, win->focused ? DARK_TEXT : DARK_MUTED);
    linux_canvas_end(&app->backend);

    const WlCsdHit buttons[3] = {WL_CSD_HIT_MINIMIZE, WL_CSD_HIT_MAXIMIZE, WL_CSD_HIT_CLOSE};

    for (unsigned i = 0; i < 3; ++i) {
        float bx = width - CSD_BUTTON_W * (float)(3 - i);
        bool hovered = win->csd_hot == buttons[i];

        if (hovered) {
            set_rgb(paint, buttons[i] == WL_CSD_HIT_CLOSE ? DARK_DANGER : DARK_HOVER);
            cairo_rectangle(paint, bx, 0.0, CSD_BUTTON_W, h - 1.0);
            cairo_fill(paint);
        }

        double cx = bx + CSD_BUTTON_W * 0.5;
        double cy = h * 0.5;
        set_rgb(paint, hovered ? DARK_WHITE : (win->focused ? DARK_TEXT : DARK_MUTED));
        cairo_set_line_width(paint, 1.4);
        cairo_set_line_cap(paint, CAIRO_LINE_CAP_ROUND);

        if (buttons[i] == WL_CSD_HIT_MINIMIZE) {
            cairo_move_to(paint, cx - 5.0, cy + 0.5);
            cairo_line_to(paint, cx + 5.0, cy + 0.5);
            cairo_stroke(paint);
        } else if (buttons[i] == WL_CSD_HIT_MAXIMIZE) {
            if (win->maximized) {
                cairo_rectangle(paint, cx - 4.5, cy - 2.5, 7.0, 7.0);
                cairo_stroke(paint);
                cairo_move_to(paint, cx - 2.0, cy - 4.5);
                cairo_line_to(paint, cx + 4.5, cy - 4.5);
                cairo_line_to(paint, cx + 4.5, cy + 2.0);
                cairo_stroke(paint);
            } else {
                cairo_rectangle(paint, cx - 4.5, cy - 4.5, 9.0, 9.0);
                cairo_stroke(paint);
            }
        } else {
            cairo_move_to(paint, cx - 4.5, cy - 4.5);
            cairo_line_to(paint, cx + 4.5, cy + 4.5);
            cairo_move_to(paint, cx + 4.5, cy - 4.5);
            cairo_line_to(paint, cx - 4.5, cy + 4.5);
            cairo_stroke(paint);
        }
    }

    cairo_restore(paint);
}

bool linux_wl_csd_motion(WlApp *app, float x, float y) {
    WlMainWindow *win = &app->main;

    if (linux_wl_csd_height(app) <= 0) {
        if (win->csd_hot != WL_CSD_HIT_NONE) {
            win->csd_hot = WL_CSD_HIT_NONE;
            app->dirty = true;
        }

        return false;
    }

    WlCsdHit hit = linux_wl_csd_hit_test(win->scale.logical_w, win->scale.logical_h, win->maximized, x, y);

    if (hit != win->csd_hot) {
        win->csd_hot = hit;
        app->dirty = true;
    }

    return hit != WL_CSD_HIT_NONE;
}

bool linux_wl_csd_press(WlApp *app, float x, float y, uint32_t serial) {
    WlMainWindow *win = &app->main;

    if (linux_wl_csd_height(app) <= 0) {
        return false;
    }

    WlCsdHit hit = linux_wl_csd_hit_test(win->scale.logical_w, win->scale.logical_h, win->maximized, x, y);

    if (hit == WL_CSD_HIT_NONE) {
        return false;
    }

    win->csd_hot = hit;

    if (hit == WL_CSD_HIT_TITLE) {
        uint64_t now = linux_milliseconds();

        if (win->csd_last_click_ms > 0 && now - win->csd_last_click_ms <= 400) {
            win->csd_last_click_ms = 0;

            if (win->toplevel) {
                if (win->maximized) {
                    xdg_toplevel_unset_maximized(win->toplevel);
                } else {
                    xdg_toplevel_set_maximized(win->toplevel);
                }
            }

            return true;
        }

        win->csd_last_click_ms = now;

        if (win->toplevel && app->globals.seat) {
            xdg_toplevel_move(win->toplevel, app->globals.seat, serial);
        }

        return true;
    }

    uint32_t edge = linux_wl_csd_resize_edge(hit);

    if (edge != XDG_TOPLEVEL_RESIZE_EDGE_NONE) {
        if (win->toplevel && app->globals.seat) {
            xdg_toplevel_resize(win->toplevel, app->globals.seat, serial, edge);
        }

        return true;
    }

    win->csd_pressed = hit;
    return true;
}

bool linux_wl_csd_release(WlApp *app, float x, float y) {
    WlMainWindow *win = &app->main;

    if (win->csd_pressed == WL_CSD_HIT_NONE) {
        return false;
    }

    WlCsdHit pressed = win->csd_pressed;
    win->csd_pressed = WL_CSD_HIT_NONE;

    if (linux_wl_csd_height(app) <= 0) {
        return true;
    }

    WlCsdHit hit = linux_wl_csd_hit_test(win->scale.logical_w, win->scale.logical_h, win->maximized, x, y);

    if (hit != pressed) {
        return true;
    }

    if (pressed == WL_CSD_HIT_CLOSE) {
        app->running = false;
    } else if (pressed == WL_CSD_HIT_MINIMIZE && win->toplevel) {
        xdg_toplevel_set_minimized(win->toplevel);
    } else if (pressed == WL_CSD_HIT_MAXIMIZE && win->toplevel) {
        if (win->maximized) {
            xdg_toplevel_unset_maximized(win->toplevel);
        } else {
            xdg_toplevel_set_maximized(win->toplevel);
        }
    }

    return true;
}

void linux_wl_csd_leave(WlApp *app) {
    WlMainWindow *win = &app->main;

    if (win->csd_hot != WL_CSD_HIT_NONE || win->csd_pressed != WL_CSD_HIT_NONE) {
        win->csd_hot = WL_CSD_HIT_NONE;
        win->csd_pressed = WL_CSD_HIT_NONE;
        app->dirty = true;
    }
}
