#include "kitsu.h"

#include "cosmic-toplevel-info-unstable-v1-client-protocol.h"
#include "ext-foreign-toplevel-list-v1-client-protocol.h"
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

typedef struct wayland_ui wayland_ui_t;

typedef struct toplevel_node {
    wayland_ui_t *ui;
    struct ext_foreign_toplevel_handle_v1 *ext_handle;
    struct zcosmic_toplevel_handle_v1 *cosmic_handle;
    struct zwlr_foreign_toplevel_handle_v1 *wlr_handle;
    char title[512];
    char app_id[128];
    bool activated;
    uint64_t activated_seq;
    struct toplevel_node *next;
} toplevel_node_t;

typedef struct output_node {
    wayland_ui_t *ui;
    uint32_t name;
    uint32_t version;
    struct wl_output *wl_out;
    int mode_w;
    int mode_h;
    int scale;
    int32_t transform;
    struct output_node *next;
} output_node_t;

typedef struct {
    uint32_t name;
    uint32_t version;
    bool found;
} reg_global_info_t;

typedef struct {
    int shm_fd;
    void *shm_data;
    size_t shm_size;
    struct wl_shm_pool *shm_pool;
    struct wl_buffer *buffers[2];
    bool buffer_busy[2];
    int w;
    int h;
} shm_set_t;

struct wayland_ui {
    kitsu_queue_t *queue;
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    uint32_t compositor_ver;
    struct wl_shm *shm;
    struct wl_seat *seat;
    uint32_t seat_ver;
    uint32_t seat_name;
    struct wl_pointer *pointer;
    struct zwlr_layer_shell_v1 *layer_shell;

    struct wl_surface *surface;
    struct zwlr_layer_surface_v1 *layer_surface;
    bool configured;
    bool closed;
    int width;
    int height;
    int requested_w;
    int requested_h;

    /* Double-buffered SHM (plus deferred release set during resize) */
    shm_set_t shm_cur;
    shm_set_t shm_old;

    /* Pointer & click-through state */
    int pointer_x;
    int pointer_y;
    bool pointer_inside;
    bool btn1_down;
    bool drag_moved;
    int drag_start_x;
    int drag_start_y;
    struct wl_callback *drag_frame_cb;
    bool drag_frame_pending;
    uint64_t drag_frame_since_ms;
    int margin_right;
    int margin_bottom;
    kitsu_rect_t last_sprite_rect;
    kitsu_rect_t last_bubble_rect;
    bool last_bubble_visible;
    bool input_region_initialized;
    bool debug_input;

    /* Output tracking & foreign toplevel globals/state */
    output_node_t *outputs;
    struct wl_output *active_output;
    reg_global_info_t ext_list_reg;
    reg_global_info_t cosmic_info_reg;
    reg_global_info_t wlr_mgr_reg;
    struct ext_foreign_toplevel_list_v1 *ext_list;
    struct zcosmic_toplevel_info_v1 *cosmic_info;
    struct zwlr_foreign_toplevel_manager_v1 *wlr_toplevel_mgr;
    uint32_t cosmic_info_ver;
    uint64_t next_activated_seq;
    toplevel_node_t *toplevels;
    char last_win_title[512];
    char last_win_app[128];
};

static void emit_active_toplevel_if_changed(wayland_ui_t *ui) {
    toplevel_node_t *best = NULL;
    for (toplevel_node_t *n = ui->toplevels; n != NULL; n = n->next) {
        if (n->activated && (n->title[0] != '\0' || n->app_id[0] != '\0')) {
            if (!best || n->activated_seq >= best->activated_seq) {
                best = n;
            }
        }
    }

    if (best) {
        if (strcmp(best->title, ui->last_win_title) != 0 ||
            strcmp(best->app_id, ui->last_win_app) != 0) {
            snprintf(ui->last_win_title, sizeof(ui->last_win_title), "%s", best->title);
            snprintf(ui->last_win_app, sizeof(ui->last_win_app), "%s", best->app_id);

            kitsu_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = EVT_WINDOW;
            snprintf(ev.data.window.title, sizeof(ev.data.window.title), "%s", best->title);
            snprintf(ev.data.window.app_id, sizeof(ev.data.window.app_id), "%s", best->app_id);
            kitsu_queue_push(ui->queue, &ev);
        }
        return;
    }

    if (ui->last_win_title[0] != '\0' || ui->last_win_app[0] != '\0') {
        ui->last_win_title[0] = '\0';
        ui->last_win_app[0] = '\0';

        kitsu_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = EVT_WINDOW;
        ev.data.window.title[0] = '\0';
        ev.data.window.app_id[0] = '\0';
        kitsu_queue_push(ui->queue, &ev);
    }
}

static void remove_toplevel_node(wayland_ui_t *ui, toplevel_node_t *target) {
    toplevel_node_t **pp = &ui->toplevels;
    while (*pp) {
        if (*pp == target) {
            *pp = target->next;
            if (target->cosmic_handle) zcosmic_toplevel_handle_v1_destroy(target->cosmic_handle);
            if (target->ext_handle) ext_foreign_toplevel_handle_v1_destroy(target->ext_handle);
            if (target->wlr_handle) zwlr_foreign_toplevel_handle_v1_destroy(target->wlr_handle);
            free(target);
            return;
        }
        pp = &(*pp)->next;
    }
}

/* --- ext_foreign_toplevel_handle_v1 listener --- */
static void ext_ctx_closed(void *data, struct ext_foreign_toplevel_handle_v1 *h) {
    (void)h;
    toplevel_node_t *node = data;
    wayland_ui_t *ui = node->ui;
    remove_toplevel_node(ui, node);
    emit_active_toplevel_if_changed(ui);
}

static void ext_ctx_done(void *data, struct ext_foreign_toplevel_handle_v1 *h) {
    (void)h;
    toplevel_node_t *node = data;
    emit_active_toplevel_if_changed(node->ui);
}

static void ext_ctx_title(void *data, struct ext_foreign_toplevel_handle_v1 *h, const char *title) {
    (void)h;
    toplevel_node_t *node = data;
    snprintf(node->title, sizeof(node->title), "%s", title ? title : "");
}

static void ext_ctx_app_id(void *data, struct ext_foreign_toplevel_handle_v1 *h, const char *app_id) {
    (void)h;
    toplevel_node_t *node = data;
    snprintf(node->app_id, sizeof(node->app_id), "%s", app_id ? app_id : "");
}

static void ext_ctx_identifier(void *data, struct ext_foreign_toplevel_handle_v1 *h, const char *id) {
    (void)data; (void)h; (void)id;
}

static const struct ext_foreign_toplevel_handle_v1_listener ext_handle_listener = {
    .closed = ext_ctx_closed,
    .done = ext_ctx_done,
    .title = ext_ctx_title,
    .app_id = ext_ctx_app_id,
    .identifier = ext_ctx_identifier,
};

/* --- zcosmic_toplevel_handle_v1 listener --- */
static void cosmic_handle_closed(void *data, struct zcosmic_toplevel_handle_v1 *h) {
    (void)data; (void)h;
}

static void cosmic_handle_done(void *data, struct zcosmic_toplevel_handle_v1 *h) {
    (void)h;
    toplevel_node_t *node = data;
    emit_active_toplevel_if_changed(node->ui);
}

static void cosmic_handle_title(void *data, struct zcosmic_toplevel_handle_v1 *h, const char *title) {
    (void)h;
    toplevel_node_t *node = data;
    if (title && title[0]) {
        snprintf(node->title, sizeof(node->title), "%s", title);
    }
}

static void cosmic_handle_app_id(void *data, struct zcosmic_toplevel_handle_v1 *h, const char *app_id) {
    (void)h;
    toplevel_node_t *node = data;
    if (app_id && app_id[0]) {
        snprintf(node->app_id, sizeof(node->app_id), "%s", app_id);
    }
}

static void cosmic_handle_output_enter(void *data, struct zcosmic_toplevel_handle_v1 *h, struct wl_output *o) {
    (void)data; (void)h; (void)o;
}

static void cosmic_handle_output_leave(void *data, struct zcosmic_toplevel_handle_v1 *h, struct wl_output *o) {
    (void)data; (void)h; (void)o;
}

static void cosmic_handle_ws_enter(void *data, struct zcosmic_toplevel_handle_v1 *h, struct zcosmic_workspace_handle_v1 *w) {
    (void)data; (void)h; (void)w;
}

static void cosmic_handle_ws_leave(void *data, struct zcosmic_toplevel_handle_v1 *h, struct zcosmic_workspace_handle_v1 *w) {
    (void)data; (void)h; (void)w;
}

static void cosmic_handle_state(void *data, struct zcosmic_toplevel_handle_v1 *h, struct wl_array *state) {
    (void)h;
    toplevel_node_t *node = data;
    bool act = false;
    uint32_t *st;
    wl_array_for_each(st, state) {
        if (*st == ZCOSMIC_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED) {
            act = true;
            break;
        }
    }
    if (act && !node->activated) {
        node->activated_seq = ++node->ui->next_activated_seq;
    }
    node->activated = act;
}

static void cosmic_handle_geometry(
    void *data, struct zcosmic_toplevel_handle_v1 *h,
    struct wl_output *o, int32_t x, int32_t y, int32_t w, int32_t h2
) {
    (void)data; (void)h; (void)o; (void)x; (void)y; (void)w; (void)h2;
}

static void cosmic_handle_ext_ws_enter(void *data, struct zcosmic_toplevel_handle_v1 *h, struct ext_workspace_handle_v1 *w) {
    (void)data; (void)h; (void)w;
}

static void cosmic_handle_ext_ws_leave(void *data, struct zcosmic_toplevel_handle_v1 *h, struct ext_workspace_handle_v1 *w) {
    (void)data; (void)h; (void)w;
}

static const struct zcosmic_toplevel_handle_v1_listener cosmic_handle_listener = {
    .closed = cosmic_handle_closed,
    .done = cosmic_handle_done,
    .title = cosmic_handle_title,
    .app_id = cosmic_handle_app_id,
    .output_enter = cosmic_handle_output_enter,
    .output_leave = cosmic_handle_output_leave,
    .workspace_enter = cosmic_handle_ws_enter,
    .workspace_leave = cosmic_handle_ws_leave,
    .state = cosmic_handle_state,
    .geometry = cosmic_handle_geometry,
    .ext_workspace_enter = cosmic_handle_ext_ws_enter,
    .ext_workspace_leave = cosmic_handle_ext_ws_leave,
};

/* --- ext_foreign_toplevel_list_v1 listener --- */
static void ext_list_toplevel(
    void *data,
    struct ext_foreign_toplevel_list_v1 *list,
    struct ext_foreign_toplevel_handle_v1 *ext_handle
) {
    (void)list;
    wayland_ui_t *ui = data;
    toplevel_node_t *node = calloc(1, sizeof(*node));
    if (!node) {
        ext_foreign_toplevel_handle_v1_destroy(ext_handle);
        return;
    }
    node->ui = ui;
    node->ext_handle = ext_handle;
    node->next = ui->toplevels;
    ui->toplevels = node;

    ext_foreign_toplevel_handle_v1_add_listener(ext_handle, &ext_handle_listener, node);
    if (ui->cosmic_info && ui->cosmic_info_ver >= 2) {
        node->cosmic_handle = zcosmic_toplevel_info_v1_get_cosmic_toplevel(ui->cosmic_info, ext_handle);
        if (node->cosmic_handle) {
            zcosmic_toplevel_handle_v1_add_listener(node->cosmic_handle, &cosmic_handle_listener, node);
        }
    }
}

static void ext_list_finished(void *data, struct ext_foreign_toplevel_list_v1 *list) {
    (void)data; (void)list;
}

static const struct ext_foreign_toplevel_list_v1_listener ext_list_listener = {
    .toplevel = ext_list_toplevel,
    .finished = ext_list_finished,
};

/* --- zcosmic_toplevel_info_v1 listener --- */
static void cosmic_info_toplevel(
    void *data,
    struct zcosmic_toplevel_info_v1 *info,
    struct zcosmic_toplevel_handle_v1 *toplevel
) {
    (void)data; (void)info; (void)toplevel;
}

static void cosmic_info_finished(void *data, struct zcosmic_toplevel_info_v1 *info) {
    (void)data; (void)info;
}

static void cosmic_info_done(void *data, struct zcosmic_toplevel_info_v1 *info) {
    (void)info;
    wayland_ui_t *ui = data;
    emit_active_toplevel_if_changed(ui);
}

static const struct zcosmic_toplevel_info_v1_listener cosmic_info_listener = {
    .toplevel = cosmic_info_toplevel,
    .finished = cosmic_info_finished,
    .done = cosmic_info_done,
};

/* --- wlr_foreign_toplevel_management fallback (Sway/Hyprland/Niri) --- */
static void wlr_ctx_title(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, const char *title) {
    (void)h;
    toplevel_node_t *node = data;
    snprintf(node->title, sizeof(node->title), "%s", title ? title : "");
}

static void wlr_ctx_app_id(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, const char *app_id) {
    (void)h;
    toplevel_node_t *node = data;
    snprintf(node->app_id, sizeof(node->app_id), "%s", app_id ? app_id : "");
}

static void wlr_ctx_output_enter(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {
    (void)data; (void)h; (void)o;
}

static void wlr_ctx_output_leave(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {
    (void)data; (void)h; (void)o;
}

static void wlr_ctx_state(void *data, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *state) {
    (void)h;
    toplevel_node_t *node = data;
    bool act = false;
    uint32_t *st;
    wl_array_for_each(st, state) {
        if (*st == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED) {
            act = true;
            break;
        }
    }
    if (act && !node->activated) {
        node->activated_seq = ++node->ui->next_activated_seq;
    }
    node->activated = act;
}

static void wlr_ctx_done(void *data, struct zwlr_foreign_toplevel_handle_v1 *h) {
    (void)h;
    toplevel_node_t *node = data;
    emit_active_toplevel_if_changed(node->ui);
}

static void wlr_ctx_closed(void *data, struct zwlr_foreign_toplevel_handle_v1 *h) {
    (void)h;
    toplevel_node_t *node = data;
    wayland_ui_t *ui = node->ui;
    remove_toplevel_node(ui, node);
    emit_active_toplevel_if_changed(ui);
}

static void wlr_ctx_parent(
    void *data, struct zwlr_foreign_toplevel_handle_v1 *h,
    struct zwlr_foreign_toplevel_handle_v1 *p
) {
    (void)data; (void)h; (void)p;
}

static const struct zwlr_foreign_toplevel_handle_v1_listener wlr_handle_listener = {
    .title = wlr_ctx_title,
    .app_id = wlr_ctx_app_id,
    .output_enter = wlr_ctx_output_enter,
    .output_leave = wlr_ctx_output_leave,
    .state = wlr_ctx_state,
    .done = wlr_ctx_done,
    .closed = wlr_ctx_closed,
    .parent = wlr_ctx_parent,
};

static void wlr_mgr_toplevel(
    void *data,
    struct zwlr_foreign_toplevel_manager_v1 *mgr,
    struct zwlr_foreign_toplevel_handle_v1 *handle
) {
    (void)mgr;
    wayland_ui_t *ui = data;
    if (ui->ext_list && ui->cosmic_info && ui->cosmic_info_ver >= 2) {
        /* Prefer ext_foreign_toplevel_list + cosmic_info when full activation state is available */
        zwlr_foreign_toplevel_handle_v1_destroy(handle);
        return;
    }
    toplevel_node_t *node = calloc(1, sizeof(*node));
    if (!node) {
        zwlr_foreign_toplevel_handle_v1_destroy(handle);
        return;
    }
    node->ui = ui;
    node->wlr_handle = handle;
    node->next = ui->toplevels;
    ui->toplevels = node;
    zwlr_foreign_toplevel_handle_v1_add_listener(handle, &wlr_handle_listener, node);
}

static void wlr_mgr_finished(void *data, struct zwlr_foreign_toplevel_manager_v1 *mgr) {
    (void)data; (void)mgr;
}

static const struct zwlr_foreign_toplevel_manager_v1_listener wlr_mgr_listener = {
    .toplevel = wlr_mgr_toplevel,
    .finished = wlr_mgr_finished,
};

/* --- drag frame callback & output bounds helpers --- */
static void drag_frame_done(void *data, struct wl_callback *cb, uint32_t time) {
    (void)time;
    wayland_ui_t *ui = data;
    if (ui->drag_frame_cb == cb) {
        ui->drag_frame_cb = NULL;
    }
    ui->drag_frame_pending = false;
    wl_callback_destroy(cb);
}

static const struct wl_callback_listener drag_frame_listener = {
    .done = drag_frame_done,
};

static void cancel_active_drag(wayland_ui_t *ui) {
    if (!ui || !ui->btn1_down) return;
    bool moved = ui->drag_moved;
    ui->btn1_down = false;
    ui->drag_moved = false;
    ui->drag_frame_pending = false;
    if (ui->drag_frame_cb) {
        wl_callback_destroy(ui->drag_frame_cb);
        ui->drag_frame_cb = NULL;
    }
    kitsu_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = EVT_CLICK;
    ev.data.click.button = 1u;
    ev.data.click.on_bubble = false;
    ev.data.click.pressed = false;
    ev.data.click.was_drag = moved;
    kitsu_queue_push(ui->queue, &ev);
}

static void get_active_output_logical_size(const wayland_ui_t *ui, int *out_w, int *out_h) {
    int w = 1920;
    int h = 1080;
    int scale = 1;
    int32_t transform = WL_OUTPUT_TRANSFORM_NORMAL;

    const output_node_t *chosen = NULL;
    if (ui) {
        if (ui->active_output) {
            for (const output_node_t *o = ui->outputs; o != NULL; o = o->next) {
                if (o->wl_out == ui->active_output) {
                    chosen = o;
                    break;
                }
            }
        }
        if (!chosen) {
            chosen = ui->outputs;
        }
        if (chosen && chosen->mode_w > 100 && chosen->mode_h > 100) {
            w = chosen->mode_w;
            h = chosen->mode_h;
            scale = (chosen->scale > 0) ? chosen->scale : 1;
            transform = chosen->transform;
        }
    }

    if (transform == WL_OUTPUT_TRANSFORM_90 ||
        transform == WL_OUTPUT_TRANSFORM_270 ||
        transform == WL_OUTPUT_TRANSFORM_FLIPPED_90 ||
        transform == WL_OUTPUT_TRANSFORM_FLIPPED_270) {
        int tmp = w;
        w = h;
        h = tmp;
    }

    /* Only divide physical mode by integer scale on genuine HiDPI panels (>= 2560x1440);
     * fractional scaling (125%/150%) on 1080p/720p reports ceiling scale=2 which would
     * otherwise halve logical bounds and lock dragging to a tiny corner. */
    if (scale >= 2 && w >= 2560 && h >= 1440) {
        w /= scale;
        h /= scale;
    }

    if (ui) {
        if (w < ui->width) w = ui->width;
        if (h < ui->height) h = ui->height;
    }

    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
}

/* --- wl_pointer listener --- */
static void ptr_enter(
    void *data, struct wl_pointer *p, uint32_t serial,
    struct wl_surface *surface, wl_fixed_t sx, wl_fixed_t sy
) {
    (void)p; (void)serial;
    wayland_ui_t *ui = data;
    if (surface != ui->surface) return;
    ui->pointer_inside = true;
    ui->pointer_x = wl_fixed_to_int(sx);
    ui->pointer_y = wl_fixed_to_int(sy);
    if (ui->debug_input) {
        fprintf(stderr, "[kitsu-ui] pointer_enter pos=(%d,%d)\n", ui->pointer_x, ui->pointer_y);
    }
}

static void ptr_leave(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *surface) {
    (void)p; (void)serial; (void)surface;
    wayland_ui_t *ui = data;
    ui->pointer_inside = false;
    cancel_active_drag(ui);
}

static void ptr_motion(void *data, struct wl_pointer *p, uint32_t time, wl_fixed_t sx, wl_fixed_t sy) {
    (void)p; (void)time;
    wayland_ui_t *ui = data;
    ui->pointer_x = wl_fixed_to_int(sx);
    ui->pointer_y = wl_fixed_to_int(sy);

    if (ui->btn1_down && ui->layer_surface && !ui->closed) {
        int dx = ui->pointer_x - ui->drag_start_x;
        int dy = ui->pointer_y - ui->drag_start_y;
        if (!ui->drag_moved && (abs(dx) > 4 || abs(dy) > 4)) {
            ui->drag_moved = true;
        }
        if (ui->drag_moved && (dx != 0 || dy != 0)) {
            uint64_t now = kitsu_now_ms();
            if (ui->drag_frame_pending && (now - ui->drag_frame_since_ms) < 33ULL) {
                return;
            }
            if (dx > 40) dx = 40;
            if (dx < -40) dx = -40;
            if (dy > 40) dy = 40;
            if (dy < -40) dy = -40;
            int logical_w = 0, logical_h = 0;
            get_active_output_logical_size(ui, &logical_w, &logical_h);
            int max_r = (logical_w > ui->width) ? (logical_w - ui->width) : 0;
            int max_b = (logical_h > ui->height) ? (logical_h - ui->height) : 0;
            int nr = ui->margin_right - dx;
            int nb = ui->margin_bottom - dy;
            if (nr < 0) nr = 0;
            if (nr > max_r) nr = max_r;
            if (nb < 0) nb = 0;
            if (nb > max_b) nb = max_b;
            if (nr != ui->margin_right || nb != ui->margin_bottom) {
                if (ui->drag_frame_cb) {
                    wl_callback_destroy(ui->drag_frame_cb);
                    ui->drag_frame_cb = NULL;
                }
                ui->drag_frame_cb = wl_surface_frame(ui->surface);
                if (ui->drag_frame_cb) {
                    wl_callback_add_listener(ui->drag_frame_cb, &drag_frame_listener, ui);
                    ui->drag_frame_pending = true;
                    ui->drag_frame_since_ms = now;
                } else {
                    ui->drag_frame_pending = false;
                }
                wayland_ui_set_margins(ui, nr, nb);
            }
        }
    }
}

static bool point_in_rect(int px, int py, kitsu_rect_t r) {
    return r.w > 0 && r.h > 0 && px >= r.x && px < r.x + r.w && py >= r.y && py < r.y + r.h;
}

static void ptr_button(
    void *data, struct wl_pointer *p, uint32_t serial,
    uint32_t time, uint32_t button, uint32_t state
) {
    (void)p; (void)serial; (void)time;
    wayland_ui_t *ui = data;
    uint32_t btn = 0u;
    if (button == BTN_LEFT) btn = 1u;
    else if (button == BTN_MIDDLE) btn = 2u;
    else if (button == BTN_RIGHT) btn = 3u;
    else return;

    if (btn == 1u) {
        if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
            bool on_bubble = ui->last_bubble_visible &&
                             ui->pointer_inside &&
                             point_in_rect(ui->pointer_x, ui->pointer_y, ui->last_bubble_rect);
            if (!on_bubble) {
                ui->btn1_down = true;
                ui->drag_moved = false;
                ui->drag_frame_pending = false;
                ui->drag_start_x = ui->pointer_x;
                ui->drag_start_y = ui->pointer_y;
            }
            kitsu_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = EVT_CLICK;
            ev.data.click.button = btn;
            ev.data.click.on_bubble = on_bubble;
            ev.data.click.pressed = true;
            ev.data.click.was_drag = false;
            kitsu_queue_push(ui->queue, &ev);
        } else if (state == WL_POINTER_BUTTON_STATE_RELEASED && ui->btn1_down) {
            cancel_active_drag(ui);
        }
        return;
    }

    if (state != WL_POINTER_BUTTON_STATE_PRESSED) return;
    if (ui->btn1_down) return;

    bool on_bubble = ui->last_bubble_visible &&
                     ui->pointer_inside &&
                     point_in_rect(ui->pointer_x, ui->pointer_y, ui->last_bubble_rect);

    kitsu_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = EVT_CLICK;
    ev.data.click.button = btn;
    ev.data.click.on_bubble = on_bubble;
    ev.data.click.pressed = true;
    ev.data.click.was_drag = false;
    kitsu_queue_push(ui->queue, &ev);
}

static void ptr_axis(void *data, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t val) {
    (void)data; (void)p; (void)time; (void)axis; (void)val;
}
static void ptr_frame(void *data, struct wl_pointer *p) { (void)data; (void)p; }
static void ptr_axis_source(void *data, struct wl_pointer *p, uint32_t src) { (void)data; (void)p; (void)src; }
static void ptr_axis_stop(void *data, struct wl_pointer *p, uint32_t time, uint32_t axis) { (void)data; (void)p; (void)time; (void)axis; }
static void ptr_axis_discrete(void *data, struct wl_pointer *p, uint32_t axis, int32_t disc) { (void)data; (void)p; (void)axis; (void)disc; }

static const struct wl_pointer_listener pointer_listener = {
    .enter = ptr_enter,
    .leave = ptr_leave,
    .motion = ptr_motion,
    .button = ptr_button,
    .axis = ptr_axis,
    .frame = ptr_frame,
    .axis_source = ptr_axis_source,
    .axis_stop = ptr_axis_stop,
    .axis_discrete = ptr_axis_discrete,
};

/* --- wl_seat listener --- */
static void release_pointer(wayland_ui_t *ui) {
    if (!ui || !ui->pointer) return;
    if (ui->seat_ver >= 3) {
        wl_pointer_release(ui->pointer);
    } else {
        wl_pointer_destroy(ui->pointer);
    }
    ui->pointer = NULL;
}

static void seat_capabilities(void *data, struct wl_seat *seat, uint32_t caps) {
    wayland_ui_t *ui = data;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !ui->pointer) {
        ui->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(ui->pointer, &pointer_listener, ui);
    } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && ui->pointer) {
        ui->pointer_inside = false;
        cancel_active_drag(ui);
        release_pointer(ui);
    }
}

static void seat_name(void *data, struct wl_seat *seat, const char *name) {
    (void)data; (void)seat; (void)name;
}

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_capabilities,
    .name = seat_name,
};

static void destroy_shm_set(shm_set_t *s) {
    if (!s) return;
    for (int i = 0; i < 2; i++) {
        if (s->buffers[i]) {
            wl_buffer_destroy(s->buffers[i]);
            s->buffers[i] = NULL;
        }
        s->buffer_busy[i] = false;
    }
    if (s->shm_pool) {
        wl_shm_pool_destroy(s->shm_pool);
        s->shm_pool = NULL;
    }
    if (s->shm_data) {
        munmap(s->shm_data, s->shm_size);
        s->shm_data = NULL;
    }
    if (s->shm_fd >= 0) {
        close(s->shm_fd);
        s->shm_fd = -1;
    }
    s->shm_size = 0;
    s->w = 0;
    s->h = 0;
}

/* --- wl_buffer listener --- */
static void buffer_release(void *data, struct wl_buffer *buf) {
    wayland_ui_t *ui = data;
    if (ui->shm_cur.buffers[0] == buf) ui->shm_cur.buffer_busy[0] = false;
    if (ui->shm_cur.buffers[1] == buf) ui->shm_cur.buffer_busy[1] = false;

    if (ui->shm_old.buffers[0] == buf) ui->shm_old.buffer_busy[0] = false;
    if (ui->shm_old.buffers[1] == buf) ui->shm_old.buffer_busy[1] = false;

    if (ui->shm_old.shm_pool && !ui->shm_old.buffer_busy[0] && !ui->shm_old.buffer_busy[1]) {
        destroy_shm_set(&ui->shm_old);
    }
}

static const struct wl_buffer_listener buffer_listener = {
    .release = buffer_release,
};

/* --- zwlr_layer_surface_v1 listener --- */
static int clamp_surface_dim(uint32_t v, int fallback) {
    int d = (v > 0) ? (int)v : fallback;
    if (d < 1) d = 1;
    if (d > 4096) d = 4096;
    return d;
}

static void layer_surface_configure(
    void *data, struct zwlr_layer_surface_v1 *ls,
    uint32_t serial, uint32_t w, uint32_t h
) {
    wayland_ui_t *ui = data;
    ui->width = clamp_surface_dim(w, ui->requested_w);
    ui->height = clamp_surface_dim(h, ui->requested_h);
    zwlr_layer_surface_v1_ack_configure(ls, serial);
    ui->configured = true;
}

static void layer_surface_closed(void *data, struct zwlr_layer_surface_v1 *ls) {
    (void)ls;
    wayland_ui_t *ui = data;
    ui->closed = true;
}

static const struct zwlr_layer_surface_v1_listener layer_surface_listener = {
    .configure = layer_surface_configure,
    .closed = layer_surface_closed,
};

/* --- wl_surface listener (track active wl_output) --- */
static void surface_enter(void *data, struct wl_surface *surface, struct wl_output *output) {
    (void)surface;
    wayland_ui_t *ui = data;
    ui->active_output = output;
}

static void surface_leave(void *data, struct wl_surface *surface, struct wl_output *output) {
    (void)surface;
    wayland_ui_t *ui = data;
    if (ui->active_output == output) {
        ui->active_output = NULL;
    }
}

static const struct wl_surface_listener surface_listener = {
    .enter = surface_enter,
    .leave = surface_leave,
};

/* --- wl_output listener --- */
static void output_geometry(
    void *data, struct wl_output *o, int32_t x, int32_t y,
    int32_t phys_w, int32_t phys_h, int32_t subpixel,
    const char *make, const char *model, int32_t transform
) {
    (void)o; (void)x; (void)y; (void)phys_w; (void)phys_h;
    (void)subpixel; (void)make; (void)model;
    output_node_t *node = data;
    node->transform = transform;
}

static void output_mode(
    void *data, struct wl_output *o, uint32_t flags,
    int32_t width, int32_t height, int32_t refresh
) {
    (void)o; (void)refresh;
    output_node_t *node = data;
    if ((flags & WL_OUTPUT_MODE_CURRENT) && width > 100 && height > 100) {
        node->mode_w = width;
        node->mode_h = height;
    }
}

static void output_done(void *data, struct wl_output *o) { (void)data; (void)o; }
static void output_scale(void *data, struct wl_output *o, int32_t factor) {
    (void)o;
    output_node_t *node = data;
    if (factor > 0) node->scale = factor;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
};

static void destroy_output_node(output_node_t *node) {
    if (!node) return;
    if (node->wl_out) {
        if (node->version >= 3) {
            wl_output_release(node->wl_out);
        } else {
            wl_output_destroy(node->wl_out);
        }
    }
    free(node);
}

/* --- wl_registry listener --- */
static void registry_global(
    void *data, struct wl_registry *reg,
    uint32_t name, const char *iface, uint32_t version
) {
    wayland_ui_t *ui = data;
    if (strcmp(iface, wl_compositor_interface.name) == 0 && !ui->compositor) {
        uint32_t v = version < 4 ? version : 4;
        ui->compositor = wl_registry_bind(reg, name, &wl_compositor_interface, v);
        ui->compositor_ver = v;
    } else if (strcmp(iface, wl_shm_interface.name) == 0 && !ui->shm) {
        ui->shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
    } else if (strcmp(iface, wl_seat_interface.name) == 0 && !ui->seat) {
        uint32_t v = version < 5 ? version : 5;
        ui->seat = wl_registry_bind(reg, name, &wl_seat_interface, v);
        ui->seat_ver = v;
        ui->seat_name = name;
        wl_seat_add_listener(ui->seat, &seat_listener, ui);
    } else if (strcmp(iface, wl_output_interface.name) == 0) {
        for (output_node_t *o = ui->outputs; o != NULL; o = o->next) {
            if (o->name == name) return;
        }
        output_node_t *node = calloc(1, sizeof(*node));
        if (!node) return;
        uint32_t v = version < 3 ? version : 3;
        node->ui = ui;
        node->name = name;
        node->version = v;
        node->mode_w = 1920;
        node->mode_h = 1080;
        node->scale = 1;
        node->transform = WL_OUTPUT_TRANSFORM_NORMAL;
        node->wl_out = wl_registry_bind(reg, name, &wl_output_interface, v);
        if (!node->wl_out) {
            free(node);
            return;
        }
        wl_output_add_listener(node->wl_out, &output_listener, node);
        node->next = ui->outputs;
        ui->outputs = node;
    } else if (strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0 && !ui->layer_shell) {
        uint32_t v = version < 4 ? version : 4;
        ui->layer_shell = wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, v);
    } else if (strcmp(iface, ext_foreign_toplevel_list_v1_interface.name) == 0 && !ui->ext_list_reg.found) {
        ui->ext_list_reg.name = name;
        ui->ext_list_reg.version = version;
        ui->ext_list_reg.found = true;
    } else if (strcmp(iface, zcosmic_toplevel_info_v1_interface.name) == 0 && !ui->cosmic_info_reg.found) {
        ui->cosmic_info_reg.name = name;
        ui->cosmic_info_reg.version = version;
        ui->cosmic_info_reg.found = true;
    } else if (strcmp(iface, zwlr_foreign_toplevel_manager_v1_interface.name) == 0 && !ui->wlr_mgr_reg.found) {
        ui->wlr_mgr_reg.name = name;
        ui->wlr_mgr_reg.version = version;
        ui->wlr_mgr_reg.found = true;
    }
}

static void registry_global_remove(void *data, struct wl_registry *reg, uint32_t name) {
    (void)reg;
    wayland_ui_t *ui = data;
    output_node_t **pp = &ui->outputs;
    while (*pp) {
        if ((*pp)->name == name) {
            output_node_t *target = *pp;
            *pp = target->next;
            if (ui->active_output == target->wl_out) {
                ui->active_output = NULL;
            }
            destroy_output_node(target);
            return;
        }
        pp = &(*pp)->next;
    }
    if (ui->seat && ui->seat_name == name) {
        ui->pointer_inside = false;
        cancel_active_drag(ui);
        release_pointer(ui);
        if (ui->seat_ver >= 5) {
            wl_seat_release(ui->seat);
        } else {
            wl_seat_destroy(ui->seat);
        }
        ui->seat = NULL;
        ui->seat_ver = 0;
        ui->seat_name = 0;
    }
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static bool init_shm_set(wayland_ui_t *ui, shm_set_t *s, int w, int h) {
    destroy_shm_set(s);
    if (w < 1 || h < 1 || w > 4096 || h > 4096) return false;
    s->w = w;
    s->h = h;
    int stride = w * 4;
    size_t one_size = (size_t)stride * (size_t)h;
    s->shm_size = one_size * 2;

    s->shm_fd = memfd_create("kitsu-widget-shm", MFD_CLOEXEC);
    if (s->shm_fd < 0) return false;
    int ftr_rc = 0;
    do {
        ftr_rc = ftruncate(s->shm_fd, (off_t)s->shm_size);
    } while (ftr_rc != 0 && errno == EINTR);
    if (ftr_rc != 0) {
        destroy_shm_set(s);
        return false;
    }

    s->shm_data = mmap(NULL, s->shm_size, PROT_READ | PROT_WRITE, MAP_SHARED, s->shm_fd, 0);
    if (s->shm_data == MAP_FAILED) {
        s->shm_data = NULL;
        destroy_shm_set(s);
        return false;
    }

    s->shm_pool = wl_shm_create_pool(ui->shm, s->shm_fd, (int32_t)s->shm_size);
    if (!s->shm_pool) {
        destroy_shm_set(s);
        return false;
    }
    for (int i = 0; i < 2; i++) {
        s->buffers[i] = wl_shm_pool_create_buffer(
            s->shm_pool,
            (int32_t)((size_t)i * one_size),
            w, h, stride,
            WL_SHM_FORMAT_ARGB8888
        );
        if (!s->buffers[i]) {
            destroy_shm_set(s);
            return false;
        }
        wl_buffer_add_listener(s->buffers[i], &buffer_listener, ui);
        s->buffer_busy[i] = false;
    }
    return true;
}

static bool recreate_shm_for_size(wayland_ui_t *ui, int w, int h) {
    if (!ui) return false;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w > 4096) w = 4096;
    if (h > 4096) h = 4096;

    destroy_shm_set(&ui->shm_old);
    ui->shm_old = ui->shm_cur;
    memset(&ui->shm_cur, 0, sizeof(ui->shm_cur));
    ui->shm_cur.shm_fd = -1;

    if (!ui->shm_old.buffer_busy[0] && !ui->shm_old.buffer_busy[1]) {
        destroy_shm_set(&ui->shm_old);
    }

    if (!init_shm_set(ui, &ui->shm_cur, w, h)) {
        fprintf(stderr, "[kitsu-ui] ERROR: No se pudo recrear buffer wl_shm (%dx%d)\n", w, h);
        return false;
    }

    ui->input_region_initialized = false;
    return true;
}

static void update_input_region(
    wayland_ui_t *ui,
    kitsu_rect_t sprite_rect,
    bool bubble_visible,
    kitsu_rect_t bubble_rect
) {
    bool changed = !ui->input_region_initialized ||
                   ui->last_bubble_visible != bubble_visible ||
                   memcmp(&ui->last_sprite_rect, &sprite_rect, sizeof(sprite_rect)) != 0 ||
                   (bubble_visible && memcmp(&ui->last_bubble_rect, &bubble_rect, sizeof(bubble_rect)) != 0);

    if (!changed) return;

    struct wl_region *reg = wl_compositor_create_region(ui->compositor);
    if (!reg) return;

    if (sprite_rect.w > 0 && sprite_rect.h > 0) {
        wl_region_add(reg, sprite_rect.x, sprite_rect.y, sprite_rect.w, sprite_rect.h);
    }
    if (bubble_visible && bubble_rect.w > 0 && bubble_rect.h > 0) {
        wl_region_add(reg, bubble_rect.x, bubble_rect.y, bubble_rect.w, bubble_rect.h);
    }

    wl_surface_set_input_region(ui->surface, reg);
    wl_region_destroy(reg);

    ui->last_sprite_rect = sprite_rect;
    ui->last_bubble_rect = bubble_rect;
    ui->last_bubble_visible = bubble_visible;
    ui->input_region_initialized = true;

    if (ui->debug_input) {
        fprintf(stderr,
                "[kitsu-ui] input_region sprite=(%d,%d,%dx%d) bubble_visible=%d bubble=(%d,%d,%dx%d)\n",
                sprite_rect.x, sprite_rect.y, sprite_rect.w, sprite_rect.h,
                bubble_visible ? 1 : 0,
                bubble_rect.x, bubble_rect.y, bubble_rect.w, bubble_rect.h);
    }
}

wayland_ui_t *wayland_ui_init(kitsu_queue_t *q, int init_w, int init_h) {
    wayland_ui_t *ui = calloc(1, sizeof(*ui));
    if (!ui) return NULL;
    ui->queue = q;
    ui->shm_cur.shm_fd = -1;
    ui->shm_old.shm_fd = -1;
    ui->requested_w = clamp_surface_dim((init_w > 0) ? (uint32_t)init_w : (uint32_t)KITSU_SURFACE_W, KITSU_SURFACE_W);
    ui->requested_h = clamp_surface_dim((init_h > 0) ? (uint32_t)init_h : (uint32_t)KITSU_SURFACE_H, KITSU_SURFACE_H);
    ui->width = ui->requested_w;
    ui->height = ui->requested_h;
    const char *dbg = getenv("KITSU_DEBUG_INPUT");
    ui->debug_input = (dbg && dbg[0] == '1');

    ui->display = wl_display_connect(NULL);
    if (!ui->display) {
        fprintf(stderr, "[kitsu-ui] ERROR: No se pudo conectar al display Wayland\n");
        free(ui);
        return NULL;
    }

    ui->registry = wl_display_get_registry(ui->display);
    wl_registry_add_listener(ui->registry, &registry_listener, ui);
    wl_display_roundtrip(ui->display);

    if (!ui->compositor || !ui->shm || !ui->layer_shell) {
        if (!ui->layer_shell) {
            fprintf(stderr,
                    "[kitsu-ui] ERROR: El compositor Wayland no soporta zwlr_layer_shell_v1 "
                    "(ej. GNOME/Mutter). Usa './run.sh' para ejecutar la suite GTK3.\n");
        } else {
            fprintf(stderr, "[kitsu-ui] ERROR: Falta wl_compositor o wl_shm\n");
        }
        wayland_ui_destroy(ui);
        return NULL;
    }

    /* Single-backend toplevel binding: bind ONLY the chosen backend, attach listeners before roundtrip 2 */
    if (ui->ext_list_reg.found && ui->cosmic_info_reg.found && ui->cosmic_info_reg.version >= 2) {
        ui->cosmic_info_ver = ui->cosmic_info_reg.version < 3 ? ui->cosmic_info_reg.version : 3;
        ui->cosmic_info = wl_registry_bind(
            ui->registry, ui->cosmic_info_reg.name,
            &zcosmic_toplevel_info_v1_interface, ui->cosmic_info_ver
        );
        ui->ext_list = wl_registry_bind(
            ui->registry, ui->ext_list_reg.name,
            &ext_foreign_toplevel_list_v1_interface, 1
        );
        if (ui->cosmic_info) {
            zcosmic_toplevel_info_v1_add_listener(ui->cosmic_info, &cosmic_info_listener, ui);
        }
        if (ui->ext_list) {
            ext_foreign_toplevel_list_v1_add_listener(ui->ext_list, &ext_list_listener, ui);
        }
    } else if (ui->wlr_mgr_reg.found) {
        uint32_t v = ui->wlr_mgr_reg.version < 3 ? ui->wlr_mgr_reg.version : 3;
        ui->wlr_toplevel_mgr = wl_registry_bind(
            ui->registry, ui->wlr_mgr_reg.name,
            &zwlr_foreign_toplevel_manager_v1_interface, v
        );
        if (ui->wlr_toplevel_mgr) {
            zwlr_foreign_toplevel_manager_v1_add_listener(ui->wlr_toplevel_mgr, &wlr_mgr_listener, ui);
        }
    }

    ui->surface = wl_compositor_create_surface(ui->compositor);
    if (!ui->surface) {
        wayland_ui_destroy(ui);
        return NULL;
    }
    wl_surface_add_listener(ui->surface, &surface_listener, ui);

    /* Default layer 3 (OVERLAY), optional KITSU_LAYER=top (layer 2) */
    uint32_t layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
    const char *env_layer = getenv("KITSU_LAYER");
    if (env_layer && strcmp(env_layer, "top") == 0) {
        layer = ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    }

    ui->layer_surface = zwlr_layer_shell_v1_get_layer_surface(
        ui->layer_shell,
        ui->surface,
        NULL,
        layer,
        "kitsu-widget"
    );
    if (!ui->layer_surface) {
        wayland_ui_destroy(ui);
        return NULL;
    }

    zwlr_layer_surface_v1_set_size(ui->layer_surface, (uint32_t)ui->width, (uint32_t)ui->height);
    zwlr_layer_surface_v1_set_anchor(
        ui->layer_surface,
        ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT
    );
    ui->margin_right = 16;
    ui->margin_bottom = 20;
    zwlr_layer_surface_v1_set_margin(ui->layer_surface, 0, ui->margin_right, ui->margin_bottom, 0);
    zwlr_layer_surface_v1_set_exclusive_zone(ui->layer_surface, 0);
    zwlr_layer_surface_v1_set_keyboard_interactivity(
        ui->layer_surface,
        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE
    );
    zwlr_layer_surface_v1_add_listener(ui->layer_surface, &layer_surface_listener, ui);

    /* Leave input_region_initialized = false so first wayland_ui_present commits it with buffer */
    ui->input_region_initialized = false;

    /* Commit without buffer first as required by wlr-layer-shell */
    wl_surface_commit(ui->surface);
    wl_display_roundtrip(ui->display);

    if (!init_shm_set(ui, &ui->shm_cur, ui->width, ui->height)) {
        fprintf(stderr, "[kitsu-ui] ERROR: No se pudo crear buffer wl_shm\n");
        wayland_ui_destroy(ui);
        return NULL;
    }

    fprintf(stderr,
            "[kitsu-ui] Wayland layer-shell listo: layer=%u (%s), size=%dx%d, exclusive_zone=0, keyboard=NONE, toplevel=%s\n",
            layer,
            (layer == ZWLR_LAYER_SHELL_V1_LAYER_TOP) ? "TOP" : "OVERLAY",
            ui->width, ui->height,
            ui->ext_list ? (ui->cosmic_info ? "ext+cosmic" : "ext") : (ui->wlr_toplevel_mgr ? "wlr" : "none"));

    return ui;
}

bool wayland_ui_resize(wayland_ui_t *ui, int new_w, int new_h) {
    if (!ui || new_w <= 0 || new_h <= 0 || ui->closed) return false;
    new_w = clamp_surface_dim((uint32_t)new_w, KITSU_SURFACE_W);
    new_h = clamp_surface_dim((uint32_t)new_h, KITSU_SURFACE_H);
    if (ui->width == new_w && ui->height == new_h &&
        ui->shm_cur.shm_data != NULL && ui->shm_cur.w == new_w &&
        ui->shm_cur.h == new_h && ui->configured) {
        return true;
    }

    bool was_configured = ui->configured;
    ui->requested_w = new_w;
    ui->requested_h = new_h;
    ui->configured = false;

    zwlr_layer_surface_v1_set_size(ui->layer_surface, (uint32_t)new_w, (uint32_t)new_h);
    wl_surface_commit(ui->surface);
    wl_display_roundtrip(ui->display);

    if (ui->closed) return false;
    if (!ui->configured) {
        ui->width = new_w;
        ui->height = new_h;
        ui->configured = was_configured;
    }

    if (!recreate_shm_for_size(ui, ui->width, ui->height)) {
        return false;
    }

    fprintf(stderr, "[kitsu-ui] Superficie redimensionada a %dx%d\n", ui->width, ui->height);
    return true;
}

bool wayland_ui_is_configured(const wayland_ui_t *ui) {
    return ui && ui->configured && !ui->closed;
}

bool wayland_ui_is_closed(const wayland_ui_t *ui) {
    return !ui || ui->closed;
}

void wayland_ui_set_margins(wayland_ui_t *ui, int margin_right, int margin_bottom) {
    if (!ui || !ui->layer_surface || !ui->surface || ui->closed) return;
    if (margin_right < 0) margin_right = 0;
    if (margin_bottom < 0) margin_bottom = 0;
    ui->margin_right = margin_right;
    ui->margin_bottom = margin_bottom;
    zwlr_layer_surface_v1_set_margin(ui->layer_surface, 0, margin_right, margin_bottom, 0);
    wl_surface_commit(ui->surface);
    wl_display_flush(ui->display);
}

void wayland_ui_get_margins(const wayland_ui_t *ui, int *out_right, int *out_bottom) {
    if (out_right) *out_right = ui ? ui->margin_right : 16;
    if (out_bottom) *out_bottom = ui ? ui->margin_bottom : 20;
}

bool wayland_ui_present(
    wayland_ui_t *ui,
    const kitsu_assets_t *assets,
    kitsu_mode_t mode,
    kitsu_state_t state,
    int widget_frame_idx,
    uint64_t anim_time_ms,
    bool is_talking,
    float extra_lift_y,
    bool bubble_visible,
    const char *bubble_text
) {
    if (!ui || !ui->configured || ui->closed) return false;

    if (!ui->shm_cur.shm_data || ui->shm_cur.w != ui->width || ui->shm_cur.h != ui->height) {
        if (!recreate_shm_for_size(ui, ui->width, ui->height)) {
            return false;
        }
    }

    int idx = -1;
    if (!ui->shm_cur.buffer_busy[0]) idx = 0;
    else if (!ui->shm_cur.buffer_busy[1]) idx = 1;
    if (idx < 0) return false;

    size_t one_pixels = (size_t)ui->width * (size_t)ui->height;
    uint32_t *dst = (uint32_t *)ui->shm_cur.shm_data + (size_t)idx * one_pixels;

    kitsu_rect_t sprite_rect = {0};
    kitsu_rect_t bubble_rect = {0};
    render_compose_frame(
        dst, ui->width, ui->height, assets, mode, state, widget_frame_idx, anim_time_ms,
        is_talking, extra_lift_y, bubble_visible, bubble_text, &sprite_rect, &bubble_rect
    );

    update_input_region(ui, sprite_rect, bubble_visible && bubble_rect.w > 0, bubble_rect);

    ui->shm_cur.buffer_busy[idx] = true;
    wl_surface_attach(ui->surface, ui->shm_cur.buffers[idx], 0, 0);
    if (ui->compositor && wl_compositor_get_version(ui->compositor) >= 4) {
        wl_surface_damage_buffer(ui->surface, 0, 0, ui->width, ui->height);
    } else {
        wl_surface_damage(ui->surface, 0, 0, ui->width, ui->height);
    }
    wl_surface_commit(ui->surface);
    wl_display_flush(ui->display);
    return true;
}

int wayland_ui_fd(wayland_ui_t *ui) {
    return ui && ui->display ? wl_display_get_fd(ui->display) : -1;
}

int wayland_ui_prepare_read(wayland_ui_t *ui) {
    if (!ui || !ui->display) return -1;
    return wl_display_prepare_read(ui->display);
}

int wayland_ui_read_events(wayland_ui_t *ui) {
    if (!ui || !ui->display) return -1;
    return wl_display_read_events(ui->display);
}

void wayland_ui_cancel_read(wayland_ui_t *ui) {
    if (!ui || !ui->display) return;
    wl_display_cancel_read(ui->display);
}

int wayland_ui_dispatch_pending(wayland_ui_t *ui) {
    if (!ui || !ui->display) return -1;
    return wl_display_dispatch_pending(ui->display);
}

int wayland_ui_flush(wayland_ui_t *ui) {
    if (!ui || !ui->display) return -1;
    return wl_display_flush(ui->display);
}

void wayland_ui_destroy(wayland_ui_t *ui) {
    if (!ui) return;

    if (ui->drag_frame_cb) {
        wl_callback_destroy(ui->drag_frame_cb);
        ui->drag_frame_cb = NULL;
    }

    while (ui->toplevels) {
        toplevel_node_t *n = ui->toplevels;
        ui->toplevels = n->next;
        if (n->cosmic_handle) zcosmic_toplevel_handle_v1_destroy(n->cosmic_handle);
        if (n->ext_handle) ext_foreign_toplevel_handle_v1_destroy(n->ext_handle);
        if (n->wlr_handle) zwlr_foreign_toplevel_handle_v1_destroy(n->wlr_handle);
        free(n);
    }

    while (ui->outputs) {
        output_node_t *o = ui->outputs;
        ui->outputs = o->next;
        destroy_output_node(o);
    }

    destroy_shm_set(&ui->shm_cur);
    destroy_shm_set(&ui->shm_old);

    if (ui->layer_surface) zwlr_layer_surface_v1_destroy(ui->layer_surface);
    if (ui->surface) wl_surface_destroy(ui->surface);
    release_pointer(ui);
    if (ui->seat) {
        if (ui->seat_ver >= 5) {
            wl_seat_release(ui->seat);
        } else {
            wl_seat_destroy(ui->seat);
        }
    }
    if (ui->cosmic_info) zcosmic_toplevel_info_v1_destroy(ui->cosmic_info);
    if (ui->ext_list) ext_foreign_toplevel_list_v1_destroy(ui->ext_list);
    if (ui->wlr_toplevel_mgr) zwlr_foreign_toplevel_manager_v1_destroy(ui->wlr_toplevel_mgr);
    if (ui->layer_shell) zwlr_layer_shell_v1_destroy(ui->layer_shell);
    if (ui->shm) wl_shm_destroy(ui->shm);
    if (ui->compositor) wl_compositor_destroy(ui->compositor);
    if (ui->registry) wl_registry_destroy(ui->registry);
    if (ui->display) wl_display_disconnect(ui->display);

    free(ui);
}
