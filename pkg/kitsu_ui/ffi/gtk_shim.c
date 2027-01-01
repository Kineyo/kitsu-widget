#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE

#include <cairo.h>
#include <gdk/gdk.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib-unix.h>
#include <gtk/gtk.h>
#include <gtk-layer-shell.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ==================== Event ABI ==================== */
#define KITSU_GTK_EVT_NONE             0
#define KITSU_GTK_EVT_WIDGET_PRESS     1
#define KITSU_GTK_EVT_WIDGET_RELEASE   2
#define KITSU_GTK_EVT_WIDGET_DRAG      3
#define KITSU_GTK_EVT_WIDGET_DBLCLICK  4
#define KITSU_GTK_EVT_WIDGET_MIDDLE    5
#define KITSU_GTK_EVT_WIDGET_RIGHT     6
#define KITSU_GTK_EVT_WIDGET_SHIFT_R   7
#define KITSU_GTK_EVT_CHAT_SEND        8
#define KITSU_GTK_EVT_CHAT_CLEAR       9
#define KITSU_GTK_EVT_PROVIDER_TOGGLE  10
#define KITSU_GTK_EVT_API_KEY_SAVE     11
#define KITSU_GTK_EVT_THEME_SELECT     12
#define KITSU_GTK_EVT_DARK_TOGGLE      13
#define KITSU_GTK_EVT_CORNERS_TOGGLE   14
#define KITSU_GTK_EVT_MODE_TOGGLE      15
#define KITSU_GTK_EVT_AVATAR_PICK      16
#define KITSU_GTK_EVT_AVATAR_RESET     17
#define KITSU_GTK_EVT_THEME_DOWNLOAD   18
#define KITSU_GTK_EVT_SKILL_TOGGLE     19
#define KITSU_GTK_EVT_MUSIC_SOURCE     20
#define KITSU_GTK_EVT_LRC_OFFSET       21
#define KITSU_GTK_EVT_PLAYER_ACTION    22
#define KITSU_GTK_EVT_BUBBLE_NEXT      23
#define KITSU_GTK_EVT_BUBBLE_HIDE      24
#define KITSU_GTK_EVT_LYRICS_HIDE      25
#define KITSU_GTK_EVT_TEXT_SELECTED    26
#define KITSU_GTK_EVT_TEXT_ACTION      27
#define KITSU_GTK_EVT_LAUNCHER_ACTION  28
#define KITSU_GTK_EVT_SIGNAL           29
#define KITSU_GTK_EVT_QUIT             30
#define KITSU_GTK_EVT_THREADS_CHANGE   31

#define KITSU_GTK_QCAP 128
#define KITSU_GTK_PAYLOAD_MAX 2048

typedef struct {
    int32_t kind;
    int32_t a;
    int32_t b;
    int32_t c;
} kitsu_gtk_event_t;

typedef struct {
    kitsu_gtk_event_t hdr;
    char payload[KITSU_GTK_PAYLOAD_MAX];
} queued_evt_t;

typedef struct {
    bool initialized;
    bool quit_requested;
    bool layer_supported;
    bool dark_mode;
    bool rounded_corners;
    bool popup_enabled;
    int32_t screen_w;
    int32_t screen_h;

    /* Event ring */
    queued_evt_t q[KITSU_GTK_QCAP];
    size_t q_head;
    size_t q_tail;
    size_t q_count;

    GtkCssProvider *theme_css;
    GtkCssProvider *base_css;

    /* 1. Transparent character/widget window */
    GtkWidget *widget_win;
    GtkWidget *widget_da;
    cairo_surface_t *widget_surf;
    uint32_t *widget_pixels;
    int32_t widget_w;
    int32_t widget_h;
    int32_t widget_x;
    int32_t widget_y;
    int32_t input_x;
    int32_t input_y;
    int32_t input_w;
    int32_t input_h;
    bool input_init;
    bool widget_dragging;
    bool widget_drag_moved;
    double drag_start_rx;
    double drag_start_ry;
    int32_t drag_start_wx;
    int32_t drag_start_wy;

    /* 2. Floating Chat & Live Settings Panel */
    GtkWidget *chat_win;
    GtkWidget *chat_header_lbl;
    GtkWidget *chat_status_lbl;
    GtkWidget *chat_prov_btn;
    GtkWidget *chat_stack;
    GtkWidget *chat_view;
    GtkTextBuffer *chat_buf;
    GtkWidget *chat_scroll;
    GtkWidget *chat_entry;
    GtkWidget *chat_cloud_combo;
    GtkWidget *chat_apikey_entry;
    GtkWidget *chat_theme_combo;
    GtkWidget *chat_theme_url_entry;
    GtkWidget *chat_lrc_lbl;
    GtkWidget *chat_threads_spin;
    bool chat_visible;
    bool chat_updating;
    int32_t chat_w;
    int32_t chat_h;

    /* 3. MPRIS2 Mini-Player */
    GtkWidget *player_win;
    GtkWidget *player_art_img;
    GtkWidget *player_brand_lbl;
    GtkWidget *player_title_lbl;
    GtkWidget *player_artist_lbl;
    GtkWidget *player_play_btn;
    GtkWidget *player_lyr_btn;
    GtkWidget *player_offset_lbl;
    GtkWidget *player_pin_btn;
    GtkWidget *player_src_auto;
    GtkWidget *player_src_yt;
    GtkWidget *player_src_sp;
    bool player_visible;
    bool player_pinned;
    int32_t player_w;
    int32_t player_h;

    /* 4. Synced LRC Lyrics Bubble */
    GtkWidget *lyrics_win;
    GtkWidget *lyrics_da;
    char lyrics_text[512];
    double lyrics_opacity;
    guint lyrics_fade_id;
    bool lyrics_visible;
    int32_t lyrics_w;
    int32_t lyrics_h;

    /* 5. Telemetry Data Bubble */
    GtkWidget *bubble_win;
    GtkWidget *bubble_da;
    char bubble_text[1024];
    int32_t bubble_cat; /* 0=sys, 1=weather, 2=finance, 3=music, 4=notif */
    double bubble_opacity;
    guint bubble_fade_id;
    guint bubble_hide_id;
    bool bubble_visible;
    int32_t bubble_w;
    int32_t bubble_h;

    /* 6. Global Text-Selection Popup */
    GtkWidget *popup_win;
    GtkWidget *popup_menu_box;
    GtkWidget *popup_result_box;
    GtkWidget *popup_result_view;
    GtkTextBuffer *popup_result_buf;
    GtkWidget *popup_status_lbl;
    char last_selection[1536];
    char last_result[2048];
    bool popup_visible;

    /* 7. Optional Radial Launcher */
    GtkWidget *launcher_win;
    bool launcher_visible;
} kitsu_gtk_state_t;

static kitsu_gtk_state_t G = {0};

static void push_evt(int32_t kind, int32_t a, int32_t b, int32_t c, const char *payload) {
    if (G.q_count >= KITSU_GTK_QCAP) {
        G.q_head = (G.q_head + 1) % KITSU_GTK_QCAP;
        G.q_count--;
    }
    queued_evt_t *slot = &G.q[G.q_tail];
    slot->hdr.kind = kind;
    slot->hdr.a = a;
    slot->hdr.b = b;
    slot->hdr.c = c;
    if (payload && payload[0]) {
        snprintf(slot->payload, sizeof(slot->payload), "%s", payload);
    } else {
        slot->payload[0] = '\0';
    }
    G.q_tail = (G.q_tail + 1) % KITSU_GTK_QCAP;
    G.q_count++;
}

static void update_screen_size(void) {
    G.screen_w = 1920;
    G.screen_h = 1080;
    GdkDisplay *dpy = gdk_display_get_default();
    if (!dpy) return;
    GdkMonitor *mon = gdk_display_get_primary_monitor(dpy);
    if (!mon) mon = gdk_display_get_monitor(dpy, 0);
    if (mon) {
        GdkRectangle geo;
        gdk_monitor_get_geometry(mon, &geo);
        if (geo.width > 100 && geo.height > 100) {
            G.screen_w = geo.width;
            G.screen_h = geo.height;
        }
    }
}

static void setup_rgba_visual(GtkWidget *win) {
    GdkScreen *scr = gtk_widget_get_screen(win);
    if (!scr) return;
    GdkVisual *vis = gdk_screen_get_rgba_visual(scr);
    if (vis) gtk_widget_set_visual(win, vis);
    gtk_widget_set_app_paintable(win, TRUE);
}

static void configure_layer_window(
    GtkWindow *win,
    GtkLayerShellLayer layer,
    GtkLayerShellKeyboardMode kb,
    const char *ns,
    int32_t x, int32_t y
) {
    if (G.layer_supported) {
        gtk_layer_init_for_window(win);
        gtk_layer_set_layer(win, layer);
        gtk_layer_set_namespace(win, ns);
        gtk_layer_set_keyboard_mode(win, kb);
        gtk_layer_set_anchor(win, GTK_LAYER_SHELL_EDGE_TOP, TRUE);
        gtk_layer_set_anchor(win, GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
        gtk_layer_set_margin(win, GTK_LAYER_SHELL_EDGE_LEFT, x < 0 ? 0 : x);
        gtk_layer_set_margin(win, GTK_LAYER_SHELL_EDGE_TOP, y < 0 ? 0 : y);
        gtk_layer_set_exclusive_zone(win, 0);
    } else {
        gtk_window_set_keep_above(win, TRUE);
        gtk_window_stick(win);
        gtk_window_move(win, x, y);
    }
}

static void move_layer_window(GtkWindow *win, int32_t x, int32_t y) {
    if (!win) return;
    if (G.layer_supported && gtk_layer_is_layer_window(win)) {
        gtk_layer_set_margin(win, GTK_LAYER_SHELL_EDGE_LEFT, x < 0 ? 0 : x);
        gtk_layer_set_margin(win, GTK_LAYER_SHELL_EDGE_TOP, y < 0 ? 0 : y);
    } else {
        gtk_window_move(win, x, y);
    }
}

static void cairo_rounded_rect(cairo_t *cr, double x, double y, double w, double h, double r) {
    if (r <= 0.5) {
        cairo_rectangle(cr, x, y, w, h);
        return;
    }
    if (r > w * 0.5) r = w * 0.5;
    if (r > h * 0.5) r = h * 0.5;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2.0, 0.0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0.0, M_PI / 2.0);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2.0, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3.0 * M_PI / 2.0);
    cairo_close_path(cr);
}

static gboolean on_unix_sig(gpointer user_data) {
    int signo = GPOINTER_TO_INT(user_data);
    push_evt(KITSU_GTK_EVT_SIGNAL, signo, 0, 0, NULL);
    if (signo == SIGINT || signo == SIGTERM) {
        G.quit_requested = true;
    }
    return G_SOURCE_CONTINUE;
}

static const char *BASE_CSS =
    ".kitsu-panel { background-color: rgba(14, 16, 24, 0.96); color: #F8FAFC; border: 1px solid #334155; border-radius: 14px; padding: 10px; }\n"
    ".kitsu-sharp .kitsu-panel { border-radius: 0px; }\n"
    ".kitsu-light .kitsu-panel { background-color: rgba(244, 246, 250, 0.98); color: #0F172A; border-color: #CBD5E1; }\n"
    ".kitsu-header { font-weight: bold; font-size: 12px; color: #E2E8F0; }\n"
    ".kitsu-light .kitsu-header { color: #0F172A; }\n"
    ".kitsu-btn { background-color: #1A1E30; background-image: none; color: #F8FAFC; border: 1px solid #334155; border-radius: 7px; padding: 4px 10px; font-size: 11px; font-weight: 600; }\n"
    ".kitsu-btn:hover { background-color: #F8FAFC; color: #090A10; border-color: #FFFFFF; }\n"
    ".kitsu-btn-accent { background-color: #EC5DA3; background-image: none; color: #FFFFFF; border: 1px solid #F472B6; border-radius: 7px; padding: 4px 12px; font-size: 11px; font-weight: bold; }\n"
    ".kitsu-btn-accent:hover { background-color: #F8FAFC; color: #090A10; }\n"
    ".kitsu-tab-active { background-color: #3B82F6; background-image: none; color: #FFFFFF; border: 1px solid #60A5FA; border-radius: 6px; padding: 4px 8px; font-size: 10.5px; font-weight: bold; }\n"
    ".kitsu-chat-view, .kitsu-chat-view text { background-color: #090B12; color: #F8FAFC; font-size: 12px; }\n"
    ".kitsu-light .kitsu-chat-view, .kitsu-light .kitsu-chat-view text { background-color: #FFFFFF; color: #0F172A; }\n"
    ".kitsu-entry { background-color: #121521; color: #F8FAFC; border: 1px solid #334155; border-radius: 7px; padding: 5px 8px; }\n"
    ".kitsu-light .kitsu-entry { background-color: #FFFFFF; color: #0F172A; border-color: #CBD5E1; }\n"
    ".kitsu-dim { color: #94A3B8; font-size: 10px; }\n"
    ".kitsu-brand { color: #EC5DA3; font-weight: bold; font-size: 10.5px; }\n";

static void apply_window_classes(GtkWidget *win) {
    if (!win) return;
    GtkStyleContext *ctx = gtk_widget_get_style_context(win);
    if (G.dark_mode) gtk_style_context_remove_class(ctx, "kitsu-light");
    else gtk_style_context_add_class(ctx, "kitsu-light");
    if (G.rounded_corners) gtk_style_context_remove_class(ctx, "kitsu-sharp");
    else gtk_style_context_add_class(ctx, "kitsu-sharp");
}

/* ==================== 1. Widget Character Window ==================== */

static gboolean on_widget_draw(GtkWidget *w, cairo_t *cr, gpointer data) {
    (void)w; (void)data;
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    if (G.widget_surf) {
        cairo_set_source_surface(cr, G.widget_surf, 0.0, 0.0);
        cairo_paint(cr);
    }
    return TRUE;
}

static gboolean on_widget_button_press(GtkWidget *w, GdkEventButton *ev, gpointer data) {
    (void)w; (void)data;
    if (ev->type == GDK_2BUTTON_PRESS && ev->button == 1) {
        G.widget_dragging = false;
        push_evt(KITSU_GTK_EVT_WIDGET_DBLCLICK, (int32_t)ev->x, (int32_t)ev->y, 0, NULL);
        return TRUE;
    }
    if (ev->type != GDK_BUTTON_PRESS) return FALSE;
    if (ev->button == 1) {
        G.widget_dragging = true;
        G.widget_drag_moved = false;
        G.drag_start_rx = ev->x_root;
        G.drag_start_ry = ev->y_root;
        G.drag_start_wx = G.widget_x;
        G.drag_start_wy = G.widget_y;
        push_evt(KITSU_GTK_EVT_WIDGET_PRESS, G.widget_x, G.widget_y, 1, NULL);
    } else if (ev->button == 2) {
        push_evt(KITSU_GTK_EVT_WIDGET_MIDDLE, G.widget_x, G.widget_y, 0, NULL);
    } else if (ev->button == 3) {
        if ((ev->state & GDK_SHIFT_MASK) != 0) {
            push_evt(KITSU_GTK_EVT_WIDGET_SHIFT_R, G.widget_x, G.widget_y, 0, NULL);
        } else {
            push_evt(KITSU_GTK_EVT_WIDGET_RIGHT, G.widget_x, G.widget_y, 0, NULL);
        }
    }
    return TRUE;
}

static gboolean on_widget_motion(GtkWidget *w, GdkEventMotion *ev, gpointer data) {
    (void)w; (void)data;
    if (!G.widget_dragging) return FALSE;
    double dx = ev->x_root - G.drag_start_rx;
    double dy = ev->y_root - G.drag_start_ry;
    if (!G.widget_drag_moved && (fabs(dx) > 4.0 || fabs(dy) > 4.0)) {
        G.widget_drag_moved = true;
    }
    if (G.widget_drag_moved) {
        int32_t nx = G.drag_start_wx + (int32_t)dx;
        int32_t ny = G.drag_start_wy + (int32_t)dy;
        if (nx < 0) nx = 0;
        if (ny < 0) ny = 0;
        if (nx > G.screen_w - G.widget_w) nx = G.screen_w - G.widget_w;
        if (ny > G.screen_h - G.widget_h) ny = G.screen_h - G.widget_h;
        G.widget_x = nx;
        G.widget_y = ny;
        move_layer_window(GTK_WINDOW(G.widget_win), nx, ny);
        push_evt(KITSU_GTK_EVT_WIDGET_DRAG, nx, ny, 0, NULL);
    }
    return TRUE;
}

static gboolean on_widget_button_release(GtkWidget *w, GdkEventButton *ev, gpointer data) {
    (void)w; (void)data;
    if (ev->button == 1 && G.widget_dragging) {
        bool moved = G.widget_drag_moved;
        G.widget_dragging = false;
        G.widget_drag_moved = false;
        push_evt(KITSU_GTK_EVT_WIDGET_RELEASE, G.widget_x, G.widget_y, moved ? 1 : 0, NULL);
    }
    return TRUE;
}

/* ==================== 2. Chat & Live Settings Panel ==================== */

static void on_chat_send_clicked(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    if (!G.chat_entry) return;
    const char *txt = gtk_entry_get_text(GTK_ENTRY(G.chat_entry));
    if (!txt || !txt[0]) return;
    push_evt(KITSU_GTK_EVT_CHAT_SEND, 0, 0, 0, txt);
    gtk_entry_set_text(GTK_ENTRY(G.chat_entry), "");
}

static void on_chat_quick_cmd(GtkWidget *w, gpointer data) {
    (void)w;
    const char *cmd = (const char *)data;
    if (!cmd) return;
    if (strcmp(cmd, "/clear") == 0) {
        push_evt(KITSU_GTK_EVT_CHAT_CLEAR, 0, 0, 0, NULL);
    } else {
        push_evt(KITSU_GTK_EVT_CHAT_SEND, 0, 0, 0, cmd);
    }
}

static void on_chat_tab_clicked(GtkWidget *w, gpointer data) {
    (void)w;
    const char *page = (const char *)data;
    if (G.chat_stack && page) {
        gtk_stack_set_visible_child_name(GTK_STACK(G.chat_stack), page);
    }
}

static void on_chat_prov_toggle(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    push_evt(KITSU_GTK_EVT_PROVIDER_TOGGLE, 0, 0, 0, NULL);
}

static void on_chat_save_apikey(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    if (!G.chat_cloud_combo || !G.chat_apikey_entry) return;
    const char *prov = gtk_combo_box_get_active_id(GTK_COMBO_BOX(G.chat_cloud_combo));
    const char *key = gtk_entry_get_text(GTK_ENTRY(G.chat_apikey_entry));
    if (!prov || !key || !key[0]) return;
    char buf[1024];
    snprintf(buf, sizeof(buf), "%s=%s", prov, key);
    push_evt(KITSU_GTK_EVT_API_KEY_SAVE, 0, 0, 0, buf);
    gtk_entry_set_text(GTK_ENTRY(G.chat_apikey_entry), "");
}

static void on_chat_threads_changed(GtkSpinButton *spin, gpointer data) {
    (void)data;
    if (G.chat_updating) return;
    int v = gtk_spin_button_get_value_as_int(spin);
    if (v < 1) v = 1;
    if (v > 3) v = 3;
    push_evt(KITSU_GTK_EVT_THREADS_CHANGE, v, 0, 0, NULL);
}

static void on_chat_theme_changed(GtkComboBox *combo, gpointer data) {
    (void)data;
    if (G.chat_updating) return;
    const char *id = gtk_combo_box_get_active_id(combo);
    if (id && id[0]) push_evt(KITSU_GTK_EVT_THEME_SELECT, 0, 0, 0, id);
}

static void on_chat_dark_clicked(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    push_evt(KITSU_GTK_EVT_DARK_TOGGLE, 0, 0, 0, NULL);
}

static void on_chat_corners_clicked(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    push_evt(KITSU_GTK_EVT_CORNERS_TOGGLE, 0, 0, 0, NULL);
}

static void on_chat_mode_clicked(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    push_evt(KITSU_GTK_EVT_MODE_TOGGLE, 0, 0, 0, NULL);
}

static void on_chat_avatar_pick(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(
        "Seleccionar avatar de Kitsu",
        GTK_WINDOW(G.chat_win),
        GTK_FILE_CHOOSER_ACTION_OPEN,
        "Cancelar", GTK_RESPONSE_CANCEL,
        "Seleccionar", GTK_RESPONSE_ACCEPT,
        NULL
    );
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (path) {
            push_evt(KITSU_GTK_EVT_AVATAR_PICK, 0, 0, 0, path);
            g_free(path);
        }
    }
    gtk_widget_destroy(dlg);
}

static void on_chat_avatar_reset(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    push_evt(KITSU_GTK_EVT_AVATAR_RESET, 0, 0, 0, NULL);
}

static void on_chat_theme_dl(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    if (!G.chat_theme_url_entry) return;
    const char *url = gtk_entry_get_text(GTK_ENTRY(G.chat_theme_url_entry));
    if (url && url[0]) {
        push_evt(KITSU_GTK_EVT_THEME_DOWNLOAD, 0, 0, 0, url);
    }
}

static gboolean on_skill_switch(GtkSwitch *sw, gboolean state, gpointer data) {
    (void)sw;
    if (G.chat_updating) return FALSE;
    const char *skill = (const char *)data;
    if (skill) {
        push_evt(KITSU_GTK_EVT_SKILL_TOGGLE, state ? 1 : 0, 0, 0, skill);
    }
    return FALSE;
}

static void on_music_src_clicked(GtkWidget *w, gpointer data) {
    (void)w;
    const char *src = (const char *)data;
    if (src) push_evt(KITSU_GTK_EVT_MUSIC_SOURCE, 0, 0, 0, src);
}

static void on_lrc_offset_clicked(GtkWidget *w, gpointer data) {
    (void)w;
    int delta = GPOINTER_TO_INT(data);
    push_evt(KITSU_GTK_EVT_LRC_OFFSET, delta, 0, 0, NULL);
}

static void on_chat_close(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    if (G.chat_win) gtk_widget_hide(G.chat_win);
    G.chat_visible = false;
}

static GtkWidget *make_skill_row(const char *label_txt, const char *skill_id, bool initial_on) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *lbl = gtk_label_new(label_txt);
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
    GtkWidget *sw = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(sw), initial_on ? TRUE : FALSE);
    g_signal_connect(sw, "state-set", G_CALLBACK(on_skill_switch), (gpointer)skill_id);
    gtk_box_pack_start(GTK_BOX(row), lbl, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(row), sw, FALSE, FALSE, 0);
    return row;
}

static void ensure_chat_window(void) {
    if (G.chat_win) return;
    G.chat_w = 420;
    G.chat_h = 540;
    G.chat_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(G.chat_win), "Kitsu AI Workspace");
    gtk_window_set_decorated(GTK_WINDOW(G.chat_win), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(G.chat_win), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(G.chat_win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(G.chat_win), G.chat_w, G.chat_h);
    setup_rgba_visual(G.chat_win);
    configure_layer_window(GTK_WINDOW(G.chat_win), GTK_LAYER_SHELL_LAYER_OVERLAY, GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND, "kitsu-chat", 60, 60);
    apply_window_classes(G.chat_win);

    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(outer), "kitsu-panel");
    gtk_container_add(GTK_CONTAINER(G.chat_win), outer);

    /* Header */
    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    G.chat_header_lbl = gtk_label_new("KITSU // AI WORKSPACE");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.chat_header_lbl), "kitsu-header");
    gtk_label_set_xalign(GTK_LABEL(G.chat_header_lbl), 0.0f);
    G.chat_prov_btn = gtk_button_new_with_label("Local");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.chat_prov_btn), "kitsu-btn");
    g_signal_connect(G.chat_prov_btn, "clicked", G_CALLBACK(on_chat_prov_toggle), NULL);
    GtkWidget *close_btn = gtk_button_new_with_label("X");
    gtk_style_context_add_class(gtk_widget_get_style_context(close_btn), "kitsu-btn");
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_chat_close), NULL);
    gtk_box_pack_start(GTK_BOX(hdr), G.chat_header_lbl, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(hdr), close_btn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(hdr), G.chat_prov_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), hdr, FALSE, FALSE, 0);

    /* Tabs */
    GtkWidget *tabs = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    const char *tab_ids[5] = { "chat", "ai", "theme", "skills", "music" };
    const char *tab_lbl[5] = { "Chat", "IA/API", "Tema", "Skills", "Musica" };
    for (int i = 0; i < 5; i++) {
        GtkWidget *tb = gtk_button_new_with_label(tab_lbl[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(tb), "kitsu-btn");
        g_signal_connect(tb, "clicked", G_CALLBACK(on_chat_tab_clicked), (gpointer)tab_ids[i]);
        gtk_box_pack_start(GTK_BOX(tabs), tb, TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(outer), tabs, FALSE, FALSE, 0);

    G.chat_stack = gtk_stack_new();
    gtk_box_pack_start(GTK_BOX(outer), G.chat_stack, TRUE, TRUE, 0);

    /* Page 1: Chat */
    GtkWidget *p_chat = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    G.chat_scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(G.chat_scroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    G.chat_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(G.chat_view), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(G.chat_view), GTK_WRAP_WORD_CHAR);
    gtk_style_context_add_class(gtk_widget_get_style_context(G.chat_view), "kitsu-chat-view");
    G.chat_buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(G.chat_view));
    gtk_container_add(GTK_CONTAINER(G.chat_scroll), G.chat_view);
    gtk_box_pack_start(GTK_BOX(p_chat), G.chat_scroll, TRUE, TRUE, 0);

    GtkWidget *qbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    const char *qcmds[4] = { "/sys", "/weather", "/help", "/clear" };
    for (int i = 0; i < 4; i++) {
        GtkWidget *qb = gtk_button_new_with_label(qcmds[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(qb), "kitsu-btn");
        g_signal_connect(qb, "clicked", G_CALLBACK(on_chat_quick_cmd), (gpointer)qcmds[i]);
        gtk_box_pack_start(GTK_BOX(qbar), qb, FALSE, FALSE, 0);
    }
    G.chat_status_lbl = gtk_label_new("Listo");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.chat_status_lbl), "kitsu-dim");
    gtk_box_pack_end(GTK_BOX(qbar), G.chat_status_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_chat), qbar, FALSE, FALSE, 0);

    GtkWidget *inrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    G.chat_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(G.chat_entry), "Escribe un mensaje o /help...");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.chat_entry), "kitsu-entry");
    g_signal_connect(G.chat_entry, "activate", G_CALLBACK(on_chat_send_clicked), NULL);
    GtkWidget *send_btn = gtk_button_new_with_label("Enviar");
    gtk_style_context_add_class(gtk_widget_get_style_context(send_btn), "kitsu-btn-accent");
    g_signal_connect(send_btn, "clicked", G_CALLBACK(on_chat_send_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(inrow), G.chat_entry, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(inrow), send_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_chat), inrow, FALSE, FALSE, 0);
    gtk_stack_add_named(GTK_STACK(G.chat_stack), p_chat, "chat");

    /* Page 2: IA / API */
    GtkWidget *p_ai = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *trow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(trow), gtk_label_new("Hilos CPU local (1..3):"), FALSE, FALSE, 0);
    G.chat_threads_spin = gtk_spin_button_new_with_range(1.0, 3.0, 1.0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(G.chat_threads_spin), 3.0);
    g_signal_connect(G.chat_threads_spin, "value-changed", G_CALLBACK(on_chat_threads_changed), NULL);
    gtk_box_pack_end(GTK_BOX(trow), G.chat_threads_spin, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_ai), trow, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(p_ai), gtk_label_new("Proveedor Cloud (claves en secrets.json 0600):"), FALSE, FALSE, 0);
    G.chat_cloud_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(G.chat_cloud_combo), "openai", "OpenAI");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(G.chat_cloud_combo), "gemini", "Gemini");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(G.chat_cloud_combo), "anthropic", "Anthropic");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(G.chat_cloud_combo), "openrouter", "OpenRouter");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(G.chat_cloud_combo), "custom", "Custom");
    gtk_combo_box_set_active(GTK_COMBO_BOX(G.chat_cloud_combo), 0);
    gtk_box_pack_start(GTK_BOX(p_ai), G.chat_cloud_combo, FALSE, FALSE, 0);

    G.chat_apikey_entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(G.chat_apikey_entry), FALSE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(G.chat_apikey_entry), "Pega tu clave de API (se guarda 0600)...");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.chat_apikey_entry), "kitsu-entry");
    gtk_box_pack_start(GTK_BOX(p_ai), G.chat_apikey_entry, FALSE, FALSE, 0);

    GtkWidget *save_key_btn = gtk_button_new_with_label("Guardar clave API");
    gtk_style_context_add_class(gtk_widget_get_style_context(save_key_btn), "kitsu-btn-accent");
    g_signal_connect(save_key_btn, "clicked", G_CALLBACK(on_chat_save_apikey), NULL);
    gtk_box_pack_start(GTK_BOX(p_ai), save_key_btn, FALSE, FALSE, 0);
    gtk_stack_add_named(GTK_STACK(G.chat_stack), p_ai, "ai");

    /* Page 3: Theme / Avatar */
    GtkWidget *p_th = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_box_pack_start(GTK_BOX(p_th), gtk_label_new("Tema activo:"), FALSE, FALSE, 0);
    G.chat_theme_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(G.chat_theme_combo), "default", "Titanium Slate (default)");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(G.chat_theme_combo), "navi_lain", "Lain // NAVI");
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(G.chat_theme_combo), "navi_lain");
    g_signal_connect(G.chat_theme_combo, "changed", G_CALLBACK(on_chat_theme_changed), NULL);
    gtk_box_pack_start(GTK_BOX(p_th), G.chat_theme_combo, FALSE, FALSE, 0);

    GtkWidget *btn_dark = gtk_button_new_with_label("Alternar Claro / Oscuro");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_dark), "kitsu-btn");
    g_signal_connect(btn_dark, "clicked", G_CALLBACK(on_chat_dark_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(p_th), btn_dark, FALSE, FALSE, 0);

    GtkWidget *btn_corners = gtk_button_new_with_label("Alternar Esquinas Redondas / Rectas");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_corners), "kitsu-btn");
    g_signal_connect(btn_corners, "clicked", G_CALLBACK(on_chat_corners_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(p_th), btn_corners, FALSE, FALSE, 0);

    GtkWidget *btn_mode = gtk_button_new_with_label("Alternar Modo Asistente / Widget");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_mode), "kitsu-btn");
    g_signal_connect(btn_mode, "clicked", G_CALLBACK(on_chat_mode_clicked), NULL);
    gtk_box_pack_start(GTK_BOX(p_th), btn_mode, FALSE, FALSE, 0);

    GtkWidget *avrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *btn_av_pick = gtk_button_new_with_label("Elegir Avatar...");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_av_pick), "kitsu-btn");
    g_signal_connect(btn_av_pick, "clicked", G_CALLBACK(on_chat_avatar_pick), NULL);
    GtkWidget *btn_av_rst = gtk_button_new_with_label("Restablecer");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_av_rst), "kitsu-btn");
    g_signal_connect(btn_av_rst, "clicked", G_CALLBACK(on_chat_avatar_reset), NULL);
    gtk_box_pack_start(GTK_BOX(avrow), btn_av_pick, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(avrow), btn_av_rst, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(p_th), avrow, FALSE, FALSE, 0);

    G.chat_theme_url_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(G.chat_theme_url_entry), "URL de tema (.json/.zip)...");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.chat_theme_url_entry), "kitsu-entry");
    gtk_box_pack_start(GTK_BOX(p_th), G.chat_theme_url_entry, FALSE, FALSE, 0);
    GtkWidget *btn_dl_th = gtk_button_new_with_label("Descargar tema");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_dl_th), "kitsu-btn");
    g_signal_connect(btn_dl_th, "clicked", G_CALLBACK(on_chat_theme_dl), NULL);
    gtk_box_pack_start(GTK_BOX(p_th), btn_dl_th, FALSE, FALSE, 0);
    gtk_stack_add_named(GTK_STACK(G.chat_stack), p_th, "theme");

    /* Page 4: Skills */
    GtkWidget *p_sk_scroll = gtk_scrolled_window_new(NULL, NULL);
    GtkWidget *p_sk = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Popup de seleccion de texto", "global_text_menu", true), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Letras sincronizadas LRC", "lyrics", true), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Burbujas de telemetria", "data_bubbles", true), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Mini-reproductor MPRIS2", "player", true), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Informacion del sistema", "system_info", true), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Control multimedia", "media_control", true), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Busqueda web", "web_search", true), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Notas locales", "notes", true), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Temporizadores", "timer", true), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Portapapeles", "clipboard", true), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Capturas de pantalla", "screenshot", true), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(p_sk), make_skill_row("Comandos Bash (opt-in)", "bash", false), FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(p_sk_scroll), p_sk);
    gtk_stack_add_named(GTK_STACK(G.chat_stack), p_sk_scroll, "skills");

    /* Page 5: Music */
    GtkWidget *p_mu = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_box_pack_start(GTK_BOX(p_mu), gtk_label_new("Fuente de musica preferida:"), FALSE, FALSE, 0);
    GtkWidget *msrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    const char *ms_ids[3] = { "auto", "ytmusic", "spotify" };
    const char *ms_lbl[3] = { "Auto", "YT Music", "Spotify" };
    for (int i = 0; i < 3; i++) {
        GtkWidget *mb = gtk_button_new_with_label(ms_lbl[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(mb), "kitsu-btn");
        g_signal_connect(mb, "clicked", G_CALLBACK(on_music_src_clicked), (gpointer)ms_ids[i]);
        gtk_box_pack_start(GTK_BOX(msrow), mb, TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(p_mu), msrow, FALSE, FALSE, 0);

    G.chat_lrc_lbl = gtk_label_new("Offset LRC: 0 ms");
    gtk_box_pack_start(GTK_BOX(p_mu), G.chat_lrc_lbl, FALSE, FALSE, 0);
    GtkWidget *orow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    int deltas[5] = { -500, -100, 0, 100, 500 };
    const char *dlbl[5] = { "-500ms", "-100ms", "0ms", "+100ms", "+500ms" };
    for (int i = 0; i < 5; i++) {
        GtkWidget *ob = gtk_button_new_with_label(dlbl[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(ob), "kitsu-btn");
        g_signal_connect(ob, "clicked", G_CALLBACK(on_lrc_offset_clicked), GINT_TO_POINTER(deltas[i]));
        gtk_box_pack_start(GTK_BOX(orow), ob, TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(p_mu), orow, FALSE, FALSE, 0);
    gtk_stack_add_named(GTK_STACK(G.chat_stack), p_mu, "music");
}

/* ==================== 3. MPRIS2 Mini-Player ==================== */

static void on_player_action(GtkWidget *w, gpointer data) {
    (void)w;
    const char *act = (const char *)data;
    if (!act) return;
    if (strcmp(act, "pin") == 0) {
        G.player_pinned = !G.player_pinned;
        if (G.player_pin_btn) gtk_button_set_label(GTK_BUTTON(G.player_pin_btn), G.player_pinned ? "FIJADO" : "FIJAR");
    } else if (strcmp(act, "close") == 0) {
        if (G.player_win) gtk_widget_hide(G.player_win);
        G.player_visible = false;
    }
    push_evt(KITSU_GTK_EVT_PLAYER_ACTION, 0, 0, 0, act);
}

static void ensure_player_window(void) {
    if (G.player_win) return;
    G.player_w = 372;
    G.player_h = 192;
    G.player_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(G.player_win), "Kitsu Mini-Player");
    gtk_window_set_decorated(GTK_WINDOW(G.player_win), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(G.player_win), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(G.player_win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(G.player_win), G.player_w, G.player_h);
    setup_rgba_visual(G.player_win);
    configure_layer_window(GTK_WINDOW(G.player_win), GTK_LAYER_SHELL_LAYER_OVERLAY, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE, "kitsu-player", 60, 60);
    apply_window_classes(G.player_win);

    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(outer), "kitsu-panel");
    gtk_container_add(GTK_CONTAINER(G.player_win), outer);

    GtkWidget *top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    G.player_brand_lbl = gtk_label_new("MPRIS2");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.player_brand_lbl), "kitsu-brand");
    G.player_pin_btn = gtk_button_new_with_label("FIJAR");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.player_pin_btn), "kitsu-btn");
    g_signal_connect(G.player_pin_btn, "clicked", G_CALLBACK(on_player_action), (gpointer)"pin");
    GtkWidget *pclose = gtk_button_new_with_label("X");
    gtk_style_context_add_class(gtk_widget_get_style_context(pclose), "kitsu-btn");
    g_signal_connect(pclose, "clicked", G_CALLBACK(on_player_action), (gpointer)"close");
    gtk_box_pack_start(GTK_BOX(top), G.player_brand_lbl, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(top), pclose, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(top), G.player_pin_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), top, FALSE, FALSE, 0);

    GtkWidget *mid = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    G.player_art_img = gtk_image_new_from_icon_name("audio-x-generic", GTK_ICON_SIZE_DIALOG);
    GtkWidget *meta = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    G.player_title_lbl = gtk_label_new("Sin reproduccion activa");
    gtk_label_set_ellipsize(GTK_LABEL(G.player_title_lbl), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(G.player_title_lbl), 0.0f);
    G.player_artist_lbl = gtk_label_new("Reproductor");
    gtk_label_set_ellipsize(GTK_LABEL(G.player_artist_lbl), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(G.player_artist_lbl), 0.0f);
    gtk_style_context_add_class(gtk_widget_get_style_context(G.player_artist_lbl), "kitsu-dim");
    gtk_box_pack_start(GTK_BOX(meta), G.player_title_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(meta), G.player_artist_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(mid), G.player_art_img, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(mid), meta, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(outer), mid, TRUE, TRUE, 0);

    GtkWidget *ctrls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *b_prev = gtk_button_new_with_label("ANT");
    G.player_play_btn = gtk_button_new_with_label("PLAY");
    GtkWidget *b_next = gtk_button_new_with_label("SIG");
    G.player_lyr_btn = gtk_button_new_with_label("LETRAS: ON");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_prev), "kitsu-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.player_play_btn), "kitsu-btn-accent");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_next), "kitsu-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.player_lyr_btn), "kitsu-btn");
    g_signal_connect(b_prev, "clicked", G_CALLBACK(on_player_action), (gpointer)"prev");
    g_signal_connect(G.player_play_btn, "clicked", G_CALLBACK(on_player_action), (gpointer)"play_pause");
    g_signal_connect(b_next, "clicked", G_CALLBACK(on_player_action), (gpointer)"next");
    g_signal_connect(G.player_lyr_btn, "clicked", G_CALLBACK(on_player_action), (gpointer)"toggle_lyrics");
    gtk_box_pack_start(GTK_BOX(ctrls), b_prev, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ctrls), G.player_play_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ctrls), b_next, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(ctrls), G.player_lyr_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), ctrls, FALSE, FALSE, 0);

    GtkWidget *pills = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    G.player_src_auto = gtk_button_new_with_label("Auto");
    G.player_src_yt = gtk_button_new_with_label("YT Music");
    G.player_src_sp = gtk_button_new_with_label("Spotify");
    G.player_offset_lbl = gtk_label_new("0ms");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.player_src_auto), "kitsu-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.player_src_yt), "kitsu-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.player_src_sp), "kitsu-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.player_offset_lbl), "kitsu-dim");
    g_signal_connect(G.player_src_auto, "clicked", G_CALLBACK(on_music_src_clicked), (gpointer)"auto");
    g_signal_connect(G.player_src_yt, "clicked", G_CALLBACK(on_music_src_clicked), (gpointer)"ytmusic");
    g_signal_connect(G.player_src_sp, "clicked", G_CALLBACK(on_music_src_clicked), (gpointer)"spotify");
    gtk_box_pack_start(GTK_BOX(pills), G.player_src_auto, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pills), G.player_src_yt, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pills), G.player_src_sp, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(pills), G.player_offset_lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), pills, FALSE, FALSE, 0);
}

/* ==================== 4. Synced LRC Lyrics Bubble ==================== */

static gboolean on_lyrics_draw(GtkWidget *w, cairo_t *cr, gpointer data) {
    (void)data;
    int ww = gtk_widget_get_allocated_width(w);
    int hh = gtk_widget_get_allocated_height(w);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    double t = G.lyrics_opacity;
    if (t < 0.01) return TRUE;

    cairo_rounded_rect(cr, 1.5, 1.5, ww - 3.0, hh - 3.0, G.rounded_corners ? 12.0 : 0.0);
    cairo_set_source_rgba(cr, 0.07, 0.08, 0.14, 0.95 * t);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.925, 0.365, 0.640, 0.88 * t);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);

    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string("Sans Bold 10.5");
    pango_layout_set_font_description(layout, fd);
    pango_font_description_free(fd);
    pango_layout_set_width(layout, (ww - 24) * PANGO_SCALE);
    pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);

    char *esc = g_markup_escape_text(G.lyrics_text, -1);
    char markup[1024];
    snprintf(markup, sizeof(markup),
             "<span foreground=\"#EC5DA3\" weight=\"bold\">| </span>"
             "<span foreground=\"#F8FAFC\" weight=\"bold\">%s</span>"
             "<span foreground=\"#EC5DA3\" weight=\"bold\"> |</span>",
             esc ? esc : "");
    g_free(esc);
    pango_layout_set_markup(layout, markup, -1);

    int tw = 0, th = 0;
    pango_layout_get_pixel_size(layout, &tw, &th);
    cairo_move_to(cr, 12.0, (hh - th) * 0.5);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
    return TRUE;
}

static gboolean on_lyrics_press(GtkWidget *w, GdkEventButton *ev, gpointer data) {
    (void)w; (void)ev; (void)data;
    if (G.lyrics_win) gtk_widget_hide(G.lyrics_win);
    G.lyrics_visible = false;
    push_evt(KITSU_GTK_EVT_LYRICS_HIDE, 0, 0, 0, NULL);
    return TRUE;
}

static gboolean on_lyrics_fade_in(gpointer data) {
    (void)data;
    G.lyrics_opacity += 0.14;
    if (G.lyrics_opacity >= 1.0) {
        G.lyrics_opacity = 1.0;
        G.lyrics_fade_id = 0;
        if (G.lyrics_da) gtk_widget_queue_draw(G.lyrics_da);
        return G_SOURCE_REMOVE;
    }
    if (G.lyrics_da) gtk_widget_queue_draw(G.lyrics_da);
    return G_SOURCE_CONTINUE;
}

/* ==================== 5. Telemetry Data Bubble ==================== */

static gboolean on_bubble_draw(GtkWidget *w, cairo_t *cr, gpointer data) {
    (void)data;
    int ww = gtk_widget_get_allocated_width(w);
    int hh = gtk_widget_get_allocated_height(w);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    double t = G.bubble_opacity;
    if (t < 0.01) return TRUE;

    double br = 0.380, bg = 0.540, bb = 0.980;
    if (G.bubble_cat == 1) { br = 0.133; bg = 0.827; bb = 0.933; }
    else if (G.bubble_cat == 2) { br = 0.204; bg = 0.780; bb = 0.349; }
    else if (G.bubble_cat == 3) { br = 0.925; bg = 0.365; bb = 0.640; }
    else if (G.bubble_cat == 4) { br = 0.960; bg = 0.620; bb = 0.040; }

    cairo_rounded_rect(cr, 1.5, 1.5, ww - 3.0, hh - 3.0, G.rounded_corners ? 12.0 : 0.0);
    cairo_set_source_rgba(cr, 0.075, 0.082, 0.133, 0.96 * t);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, br, bg, bb, 0.75 * t);
    cairo_set_line_width(cr, 1.4);
    cairo_stroke(cr);

    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string("Sans 10");
    pango_layout_set_font_description(layout, fd);
    pango_font_description_free(fd);
    pango_layout_set_width(layout, (ww - 24) * PANGO_SCALE);
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_text(layout, G.bubble_text, -1);

    int tw = 0, th = 0;
    pango_layout_get_pixel_size(layout, &tw, &th);
    cairo_set_source_rgba(cr, 0.97, 0.98, 0.99, t);
    cairo_move_to(cr, 12.0, (hh - th) * 0.5);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
    return TRUE;
}

static gboolean on_bubble_press(GtkWidget *w, GdkEventButton *ev, gpointer data) {
    (void)w; (void)data;
    if (ev->button == 1) {
        push_evt(KITSU_GTK_EVT_BUBBLE_NEXT, 0, 0, 0, NULL);
    } else {
        if (G.bubble_win) gtk_widget_hide(G.bubble_win);
        G.bubble_visible = false;
        push_evt(KITSU_GTK_EVT_BUBBLE_HIDE, 0, 0, 0, NULL);
    }
    return TRUE;
}

static gboolean on_bubble_fade_in(gpointer data) {
    (void)data;
    G.bubble_opacity += 0.14;
    if (G.bubble_opacity >= 1.0) {
        G.bubble_opacity = 1.0;
        G.bubble_fade_id = 0;
        if (G.bubble_da) gtk_widget_queue_draw(G.bubble_da);
        return G_SOURCE_REMOVE;
    }
    if (G.bubble_da) gtk_widget_queue_draw(G.bubble_da);
    return G_SOURCE_CONTINUE;
}

static gboolean on_bubble_auto_hide(gpointer data) {
    (void)data;
    G.bubble_hide_id = 0;
    if (G.bubble_win) gtk_widget_hide(G.bubble_win);
    G.bubble_visible = false;
    return G_SOURCE_REMOVE;
}

/* ==================== 6. Text Selection Writing Popup ==================== */

static void on_popup_action(GtkWidget *w, gpointer data) {
    (void)w;
    const char *action = (const char *)data;
    if (!action) return;
    push_evt(KITSU_GTK_EVT_TEXT_ACTION, 0, 0, 0, action);
}

static void on_popup_copy(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    GtkClipboard *cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    if (cb && G.last_result[0]) {
        gtk_clipboard_set_text(cb, G.last_result, -1);
    }
    if (G.popup_win) gtk_widget_hide(G.popup_win);
    G.popup_visible = false;
}

static void on_popup_close(GtkWidget *w, gpointer data) {
    (void)w; (void)data;
    if (G.popup_win) gtk_widget_hide(G.popup_win);
    G.popup_visible = false;
}

static void on_primary_text_received(GtkClipboard *cb, const gchar *text, gpointer data) {
    (void)cb; (void)data;
    if (!G.popup_enabled || !text) return;
    size_t len = strlen(text);
    if (len < 3 || len > 1400) return;
    if (strcmp(text, G.last_selection) == 0) return;
    snprintf(G.last_selection, sizeof(G.last_selection), "%s", text);
    push_evt(KITSU_GTK_EVT_TEXT_SELECTED, (int32_t)len, 0, 0, G.last_selection);
}

static void on_primary_owner_change(GtkClipboard *cb, GdkEvent *ev, gpointer data) {
    (void)ev; (void)data;
    if (!G.popup_enabled) return;
    gtk_clipboard_request_text(cb, on_primary_text_received, NULL);
}

static void ensure_popup_window(void) {
    if (G.popup_win) return;
    G.popup_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(G.popup_win), "Kitsu Writing Skills");
    gtk_window_set_decorated(GTK_WINDOW(G.popup_win), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(G.popup_win), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(G.popup_win), TRUE);
    setup_rgba_visual(G.popup_win);
    configure_layer_window(GTK_WINDOW(G.popup_win), GTK_LAYER_SHELL_LAYER_OVERLAY, GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND, "kitsu-popup", 120, 120);
    apply_window_classes(G.popup_win);

    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(outer), "kitsu-panel");
    gtk_container_add(GTK_CONTAINER(G.popup_win), outer);

    G.popup_status_lbl = gtk_label_new("Acciones de escritura");
    gtk_style_context_add_class(gtk_widget_get_style_context(G.popup_status_lbl), "kitsu-header");
    gtk_box_pack_start(GTK_BOX(outer), G.popup_status_lbl, FALSE, FALSE, 0);

    G.popup_menu_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    const char *act_ids[7] = { "grammar", "rewrite", "summarize", "translate", "explain", "formal", "casual" };
    const char *act_lbl[7] = {
        "Corregir gramatica", "Reescribir mejor", "Resumir",
        "Traducir ES/EN", "Explicar", "Tono formal", "Tono casual"
    };
    for (int i = 0; i < 7; i++) {
        GtkWidget *b = gtk_button_new_with_label(act_lbl[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "kitsu-btn");
        g_signal_connect(b, "clicked", G_CALLBACK(on_popup_action), (gpointer)act_ids[i]);
        gtk_box_pack_start(GTK_BOX(G.popup_menu_box), b, FALSE, FALSE, 0);
    }
    GtkWidget *b_dismiss = gtk_button_new_with_label("Cerrar");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_dismiss), "kitsu-btn");
    g_signal_connect(b_dismiss, "clicked", G_CALLBACK(on_popup_close), NULL);
    gtk_box_pack_start(GTK_BOX(G.popup_menu_box), b_dismiss, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), G.popup_menu_box, FALSE, FALSE, 0);

    G.popup_result_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_size_request(sc, 320, 140);
    G.popup_result_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(G.popup_result_view), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(G.popup_result_view), GTK_WRAP_WORD_CHAR);
    gtk_style_context_add_class(gtk_widget_get_style_context(G.popup_result_view), "kitsu-chat-view");
    G.popup_result_buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(G.popup_result_view));
    gtk_container_add(GTK_CONTAINER(sc), G.popup_result_view);
    gtk_box_pack_start(GTK_BOX(G.popup_result_box), sc, TRUE, TRUE, 0);

    GtkWidget *rbtns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *b_copy = gtk_button_new_with_label("Copiar");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_copy), "kitsu-btn-accent");
    g_signal_connect(b_copy, "clicked", G_CALLBACK(on_popup_copy), NULL);
    GtkWidget *b_close = gtk_button_new_with_label("Cerrar");
    gtk_style_context_add_class(gtk_widget_get_style_context(b_close), "kitsu-btn");
    g_signal_connect(b_close, "clicked", G_CALLBACK(on_popup_close), NULL);
    gtk_box_pack_start(GTK_BOX(rbtns), b_copy, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(rbtns), b_close, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(G.popup_result_box), rbtns, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), G.popup_result_box, FALSE, FALSE, 0);
}

/* ==================== 7. Optional Radial Launcher ==================== */

static void on_launcher_btn(GtkWidget *w, gpointer data) {
    (void)w;
    const char *id = (const char *)data;
    if (G.launcher_win) gtk_widget_hide(G.launcher_win);
    G.launcher_visible = false;
    if (id) push_evt(KITSU_GTK_EVT_LAUNCHER_ACTION, 0, 0, 0, id);
}

static void ensure_launcher_window(void) {
    if (G.launcher_win) return;
    G.launcher_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(G.launcher_win), "Kitsu Launcher");
    gtk_window_set_decorated(GTK_WINDOW(G.launcher_win), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(G.launcher_win), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(G.launcher_win), TRUE);
    setup_rgba_visual(G.launcher_win);
    configure_layer_window(GTK_WINDOW(G.launcher_win), GTK_LAYER_SHELL_LAYER_OVERLAY, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE, "kitsu-launcher", 100, 100);
    apply_window_classes(G.launcher_win);

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(grid), "kitsu-panel");
    const char *ids[6] = { "chat", "bubble", "music", "sys", "shot", "quit" };
    const char *lbl[6] = { "Chat AI", "Datos", "Musica", "Sistema", "Captura", "Cerrar" };
    for (int i = 0; i < 6; i++) {
        GtkWidget *b = gtk_button_new_with_label(lbl[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "kitsu-btn");
        g_signal_connect(b, "clicked", G_CALLBACK(on_launcher_btn), (gpointer)ids[i]);
        gtk_grid_attach(GTK_GRID(grid), b, i % 3, i / 3, 1, 1);
    }
    gtk_container_add(GTK_CONTAINER(G.launcher_win), grid);
}

/* ==================== Exported C-ABI ==================== */

int32_t kitsu_gtk_init(void) {
    if (G.initialized) return 1;
    int argc = 0;
    char **argv = NULL;
    if (!gtk_init_check(&argc, &argv)) {
        fprintf(stderr, "[kitsu-gtk] ERROR: gtk_init_check fallo (DISPLAY/WAYLAND_DISPLAY no disponible)\n");
        return 0;
    }
    G.initialized = true;
    G.dark_mode = true;
    G.rounded_corners = true;
    G.popup_enabled = true;
    G.layer_supported = gtk_layer_is_supported() ? true : false;
    update_screen_size();

    GtkSettings *s = gtk_settings_get_default();
    if (s) g_object_set(s, "gtk-application-prefer-dark-theme", TRUE, NULL);

    G.base_css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(G.base_css, BASE_CSS, -1, NULL);
    GdkScreen *scr = gdk_screen_get_default();
    if (scr) {
        gtk_style_context_add_provider_for_screen(scr, GTK_STYLE_PROVIDER(G.base_css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }

    g_unix_signal_add(SIGINT, on_unix_sig, GINT_TO_POINTER(SIGINT));
    g_unix_signal_add(SIGTERM, on_unix_sig, GINT_TO_POINTER(SIGTERM));
    g_unix_signal_add(SIGHUP, on_unix_sig, GINT_TO_POINTER(SIGHUP));
    g_unix_signal_add(SIGUSR1, on_unix_sig, GINT_TO_POINTER(SIGUSR1));

    GtkClipboard *prim = gtk_clipboard_get(GDK_SELECTION_PRIMARY);
    if (prim) {
        g_signal_connect(prim, "owner-change", G_CALLBACK(on_primary_owner_change), NULL);
    }

    fprintf(stderr, "[kitsu-gtk] GTK3 listo (layer_shell=%d screen=%dx%d)\n",
            G.layer_supported ? 1 : 0, G.screen_w, G.screen_h);
    return 1;
}

int32_t kitsu_gtk_iteration(int32_t blocking) {
    if (!G.initialized) return 0;
    if (blocking) {
        gtk_main_iteration_do(TRUE);
    } else {
        while (gtk_events_pending()) {
            gtk_main_iteration_do(FALSE);
        }
    }
    return G.quit_requested ? 0 : 1;
}

void kitsu_gtk_quit(void) {
    G.quit_requested = true;
}

int32_t kitsu_gtk_is_layer_shell_supported(void) {
    return G.layer_supported ? 1 : 0;
}

void kitsu_gtk_screen_size(int32_t *out_w, int32_t *out_h) {
    if (out_w) *out_w = G.screen_w > 0 ? G.screen_w : 1920;
    if (out_h) *out_h = G.screen_h > 0 ? G.screen_h : 1080;
}

void kitsu_gtk_set_dark_theme(int32_t dark) {
    G.dark_mode = (dark != 0);
    GtkSettings *s = gtk_settings_get_default();
    if (s) g_object_set(s, "gtk-application-prefer-dark-theme", G.dark_mode ? TRUE : FALSE, NULL);
    apply_window_classes(G.chat_win);
    apply_window_classes(G.player_win);
    apply_window_classes(G.popup_win);
    apply_window_classes(G.launcher_win);
}

void kitsu_gtk_set_rounded_corners(int32_t rounded) {
    G.rounded_corners = (rounded != 0);
    apply_window_classes(G.chat_win);
    apply_window_classes(G.player_win);
    apply_window_classes(G.popup_win);
    apply_window_classes(G.launcher_win);
    if (G.lyrics_da) gtk_widget_queue_draw(G.lyrics_da);
    if (G.bubble_da) gtk_widget_queue_draw(G.bubble_da);
}

static char *dup_slice(const uint8_t *ptr, size_t len) {
    char *s = malloc(len + 1);
    if (!s) return NULL;
    if (ptr && len > 0) memcpy(s, ptr, len);
    s[len] = '\0';
    return s;
}

int32_t kitsu_gtk_apply_css(const uint8_t *css_ptr, size_t css_len) {
    if (!G.initialized || !css_ptr || css_len == 0) return 0;
    GdkScreen *scr = gdk_screen_get_default();
    if (!scr) return 0;
    GtkCssProvider *prov = gtk_css_provider_new();
    GError *err = NULL;
    if (!gtk_css_provider_load_from_data(prov, (const gchar *)css_ptr, (gssize)css_len, &err)) {
        if (err) g_error_free(err);
        g_object_unref(prov);
        return 0;
    }
    if (G.theme_css) {
        gtk_style_context_remove_provider_for_screen(scr, GTK_STYLE_PROVIDER(G.theme_css));
        g_object_unref(G.theme_css);
    }
    gtk_style_context_add_provider_for_screen(scr, GTK_STYLE_PROVIDER(prov), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 10);
    G.theme_css = prov;
    return 1;
}

int32_t kitsu_gtk_poll_event(kitsu_gtk_event_t *out, uint8_t *payload, size_t payload_cap, size_t *out_len) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (out_len) *out_len = 0;
    if (G.q_count == 0) return 0;
    queued_evt_t ev = G.q[G.q_head];
    G.q_head = (G.q_head + 1) % KITSU_GTK_QCAP;
    G.q_count--;
    *out = ev.hdr;
    if (payload && payload_cap > 0 && ev.payload[0]) {
        size_t n = strlen(ev.payload);
        if (n > payload_cap) n = payload_cap;
        memcpy(payload, ev.payload, n);
        if (out_len) *out_len = n;
    }
    return 1;
}

/* Widget window */
int32_t kitsu_gtk_widget_create(int32_t w, int32_t h, int32_t x, int32_t y) {
    if (!G.initialized) return 0;
    if (G.widget_win) return 1;
    G.widget_w = w > 16 ? w : 260;
    G.widget_h = h > 16 ? h : 280;
    G.widget_x = x;
    G.widget_y = y;

    G.widget_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(G.widget_win), "Kitsu");
    gtk_window_set_decorated(GTK_WINDOW(G.widget_win), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(G.widget_win), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(G.widget_win), TRUE);
    gtk_window_set_resizable(GTK_WINDOW(G.widget_win), FALSE);
    gtk_window_set_accept_focus(GTK_WINDOW(G.widget_win), FALSE);
    gtk_widget_set_size_request(G.widget_win, G.widget_w, G.widget_h);
    setup_rgba_visual(G.widget_win);
    configure_layer_window(GTK_WINDOW(G.widget_win), GTK_LAYER_SHELL_LAYER_OVERLAY, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE, "kitsu-widget", x, y);

    G.widget_da = gtk_drawing_area_new();
    gtk_widget_add_events(G.widget_da, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
    g_signal_connect(G.widget_da, "draw", G_CALLBACK(on_widget_draw), NULL);
    g_signal_connect(G.widget_da, "button-press-event", G_CALLBACK(on_widget_button_press), NULL);
    g_signal_connect(G.widget_da, "button-release-event", G_CALLBACK(on_widget_button_release), NULL);
    g_signal_connect(G.widget_da, "motion-notify-event", G_CALLBACK(on_widget_motion), NULL);
    gtk_container_add(GTK_CONTAINER(G.widget_win), G.widget_da);
    gtk_widget_show_all(G.widget_win);
    return 1;
}

int32_t kitsu_gtk_widget_present(const uint32_t *argb, size_t count, int32_t w, int32_t h) {
    if (!G.widget_da || !argb || w <= 0 || h <= 0) return 0;
    size_t needed = (size_t)w * (size_t)h;
    if (count < needed) return 0;
    if (!G.widget_surf || cairo_image_surface_get_width(G.widget_surf) != w || cairo_image_surface_get_height(G.widget_surf) != h) {
        if (G.widget_surf) { cairo_surface_destroy(G.widget_surf); G.widget_surf = NULL; }
        free(G.widget_pixels);
        G.widget_pixels = malloc(needed * sizeof(uint32_t));
        if (!G.widget_pixels) return 0;
        G.widget_surf = cairo_image_surface_create_for_data(
            (unsigned char *)G.widget_pixels, CAIRO_FORMAT_ARGB32, w, h, w * 4
        );
    }
    memcpy(G.widget_pixels, argb, needed * sizeof(uint32_t));
    cairo_surface_mark_dirty(G.widget_surf);
    gtk_widget_queue_draw(G.widget_da);
    return 1;
}

void kitsu_gtk_widget_set_input_rect(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!G.widget_win || w <= 0 || h <= 0) return;
    if (G.input_init && G.input_x == x && G.input_y == y && G.input_w == w && G.input_h == h) return;
    cairo_rectangle_int_t rect = { x, y, w, h };
    cairo_region_t *reg = cairo_region_create_rectangle(&rect);
    if (!reg) return;
    gtk_widget_input_shape_combine_region(G.widget_win, reg);
    if (G.widget_da) {
        gtk_widget_input_shape_combine_region(G.widget_da, reg);
    }
    cairo_region_destroy(reg);
    G.input_x = x;
    G.input_y = y;
    G.input_w = w;
    G.input_h = h;
    G.input_init = true;
}

void kitsu_gtk_widget_move_resize(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!G.widget_win) return;
    if (w > 16 && h > 16 && (w != G.widget_w || h != G.widget_h)) {
        G.widget_w = w;
        G.widget_h = h;
        gtk_widget_set_size_request(G.widget_win, w, h);
        gtk_window_resize(GTK_WINDOW(G.widget_win), w, h);
    }
    G.widget_x = x;
    G.widget_y = y;
    move_layer_window(GTK_WINDOW(G.widget_win), x, y);
}

/* Chat panel */
void kitsu_gtk_chat_show(int32_t x, int32_t y) {
    ensure_chat_window();
    move_layer_window(GTK_WINDOW(G.chat_win), x, y);
    gtk_widget_show_all(G.chat_win);
    G.chat_visible = true;
}

void kitsu_gtk_chat_hide(void) {
    if (G.chat_win) gtk_widget_hide(G.chat_win);
    G.chat_visible = false;
}

int32_t kitsu_gtk_chat_is_visible(void) {
    return G.chat_visible ? 1 : 0;
}

void kitsu_gtk_chat_append_markup(const uint8_t *markup_ptr, size_t markup_len) {
    ensure_chat_window();
    if (!G.chat_buf || !markup_ptr || markup_len == 0) return;
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(G.chat_buf, &end);
    gtk_text_buffer_insert_markup(G.chat_buf, &end, (const gchar *)markup_ptr, (gint)markup_len);
    GtkTextMark *mark = gtk_text_buffer_create_mark(G.chat_buf, NULL, &end, FALSE);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(G.chat_view), mark);
    gtk_text_buffer_delete_mark(G.chat_buf, mark);
}

void kitsu_gtk_chat_clear(void) {
    if (G.chat_buf) gtk_text_buffer_set_text(G.chat_buf, "", 0);
}

void kitsu_gtk_chat_set_header(
    const uint8_t *h_ptr, size_t h_len,
    const uint8_t *p_ptr, size_t p_len,
    const uint8_t *s_ptr, size_t s_len
) {
    ensure_chat_window();
    char *header = dup_slice(h_ptr, h_len);
    char *prov = dup_slice(p_ptr, p_len);
    char *st = dup_slice(s_ptr, s_len);
    if (G.chat_header_lbl && header && header[0]) gtk_label_set_text(GTK_LABEL(G.chat_header_lbl), header);
    if (G.chat_prov_btn && prov && prov[0]) gtk_button_set_label(GTK_BUTTON(G.chat_prov_btn), prov);
    if (G.chat_status_lbl && st && st[0]) gtk_label_set_text(GTK_LABEL(G.chat_status_lbl), st);
    free(header);
    free(prov);
    free(st);
}

void kitsu_gtk_chat_set_lrc_offset_label(const uint8_t *t_ptr, size_t t_len) {
    char *txt = dup_slice(t_ptr, t_len);
    if (G.chat_lrc_lbl && txt) gtk_label_set_text(GTK_LABEL(G.chat_lrc_lbl), txt);
    free(txt);
}

/* Mini-player */
void kitsu_gtk_player_show(int32_t x, int32_t y) {
    ensure_player_window();
    move_layer_window(GTK_WINDOW(G.player_win), x, y);
    gtk_widget_show_all(G.player_win);
    G.player_visible = true;
}

void kitsu_gtk_player_hide(void) {
    if (G.player_win) gtk_widget_hide(G.player_win);
    G.player_visible = false;
}

int32_t kitsu_gtk_player_is_visible(void) {
    return G.player_visible ? 1 : 0;
}

void kitsu_gtk_player_update(
    const uint8_t *brand_p, size_t brand_l,
    const uint8_t *title_p, size_t title_l,
    const uint8_t *artist_p, size_t artist_l,
    int32_t is_playing, int32_t lyrics_on,
    const uint8_t *off_p, size_t off_l,
    const uint8_t *art_p, size_t art_l
) {
    ensure_player_window();
    char *brand = dup_slice(brand_p, brand_l);
    char *title = dup_slice(title_p, title_l);
    char *artist = dup_slice(artist_p, artist_l);
    char *offset_txt = dup_slice(off_p, off_l);
    char *art_path = dup_slice(art_p, art_l);
    if (G.player_brand_lbl && brand) gtk_label_set_text(GTK_LABEL(G.player_brand_lbl), brand);
    if (G.player_title_lbl && title) gtk_label_set_text(GTK_LABEL(G.player_title_lbl), title);
    if (G.player_artist_lbl && artist) gtk_label_set_text(GTK_LABEL(G.player_artist_lbl), artist);
    if (G.player_play_btn) gtk_button_set_label(GTK_BUTTON(G.player_play_btn), is_playing ? "PAUSA" : "PLAY");
    if (G.player_lyr_btn) gtk_button_set_label(GTK_BUTTON(G.player_lyr_btn), lyrics_on ? "LETRAS: ON" : "LETRAS: OFF");
    if (G.player_offset_lbl && offset_txt) gtk_label_set_text(GTK_LABEL(G.player_offset_lbl), offset_txt);
    if (G.player_art_img && art_path && art_path[0]) {
        GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(art_path, 56, 56, TRUE, NULL);
        if (pb) {
            gtk_image_set_from_pixbuf(GTK_IMAGE(G.player_art_img), pb);
            g_object_unref(pb);
        }
    }
    free(brand); free(title); free(artist); free(offset_txt); free(art_path);
}

/* Lyrics bubble */
void kitsu_gtk_lyrics_show(const uint8_t *t_ptr, size_t t_len, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!G.initialized || !t_ptr || t_len == 0) return;
    if (!G.lyrics_win) {
        G.lyrics_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_decorated(GTK_WINDOW(G.lyrics_win), FALSE);
        gtk_window_set_skip_taskbar_hint(GTK_WINDOW(G.lyrics_win), TRUE);
        gtk_window_set_skip_pager_hint(GTK_WINDOW(G.lyrics_win), TRUE);
        gtk_window_set_accept_focus(GTK_WINDOW(G.lyrics_win), FALSE);
        setup_rgba_visual(G.lyrics_win);
        configure_layer_window(GTK_WINDOW(G.lyrics_win), GTK_LAYER_SHELL_LAYER_OVERLAY, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE, "kitsu-lyrics", x, y);
        G.lyrics_da = gtk_drawing_area_new();
        gtk_widget_add_events(G.lyrics_da, GDK_BUTTON_PRESS_MASK);
        g_signal_connect(G.lyrics_da, "draw", G_CALLBACK(on_lyrics_draw), NULL);
        g_signal_connect(G.lyrics_da, "button-press-event", G_CALLBACK(on_lyrics_press), NULL);
        gtk_container_add(GTK_CONTAINER(G.lyrics_win), G.lyrics_da);
    }
    size_t cp = t_len < sizeof(G.lyrics_text) - 1 ? t_len : sizeof(G.lyrics_text) - 1;
    memcpy(G.lyrics_text, t_ptr, cp);
    G.lyrics_text[cp] = '\0';
    G.lyrics_w = w > 120 ? w : 280;
    G.lyrics_h = h > 36 ? h : 48;
    gtk_widget_set_size_request(G.lyrics_win, G.lyrics_w, G.lyrics_h);
    gtk_window_resize(GTK_WINDOW(G.lyrics_win), G.lyrics_w, G.lyrics_h);
    move_layer_window(GTK_WINDOW(G.lyrics_win), x, y);
    gtk_widget_show_all(G.lyrics_win);
    G.lyrics_visible = true;
    if (G.lyrics_fade_id) { g_source_remove(G.lyrics_fade_id); G.lyrics_fade_id = 0; }
    if (G.lyrics_opacity < 0.85) {
        G.lyrics_opacity = 0.05;
        G.lyrics_fade_id = g_timeout_add(16, on_lyrics_fade_in, NULL);
    }
    gtk_widget_queue_draw(G.lyrics_da);
}

void kitsu_gtk_lyrics_reposition(int32_t x, int32_t y) {
    if (G.lyrics_win && G.lyrics_visible) move_layer_window(GTK_WINDOW(G.lyrics_win), x, y);
}

void kitsu_gtk_lyrics_hide(void) {
    if (G.lyrics_fade_id) { g_source_remove(G.lyrics_fade_id); G.lyrics_fade_id = 0; }
    if (G.lyrics_win) gtk_widget_hide(G.lyrics_win);
    G.lyrics_visible = false;
    G.lyrics_opacity = 0.0;
}

/* Telemetry Data Bubble */
void kitsu_gtk_bubble_show(const uint8_t *t_ptr, size_t t_len, int32_t category, int32_t x, int32_t y, int32_t w, int32_t h, int32_t duration_ms) {
    if (!G.initialized || !t_ptr || t_len == 0) return;
    if (!G.bubble_win) {
        G.bubble_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_decorated(GTK_WINDOW(G.bubble_win), FALSE);
        gtk_window_set_skip_taskbar_hint(GTK_WINDOW(G.bubble_win), TRUE);
        gtk_window_set_skip_pager_hint(GTK_WINDOW(G.bubble_win), TRUE);
        gtk_window_set_accept_focus(GTK_WINDOW(G.bubble_win), FALSE);
        setup_rgba_visual(G.bubble_win);
        configure_layer_window(GTK_WINDOW(G.bubble_win), GTK_LAYER_SHELL_LAYER_OVERLAY, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE, "kitsu-bubble", x, y);
        G.bubble_da = gtk_drawing_area_new();
        gtk_widget_add_events(G.bubble_da, GDK_BUTTON_PRESS_MASK);
        g_signal_connect(G.bubble_da, "draw", G_CALLBACK(on_bubble_draw), NULL);
        g_signal_connect(G.bubble_da, "button-press-event", G_CALLBACK(on_bubble_press), NULL);
        gtk_container_add(GTK_CONTAINER(G.bubble_win), G.bubble_da);
    }
    size_t cp = t_len < sizeof(G.bubble_text) - 1 ? t_len : sizeof(G.bubble_text) - 1;
    memcpy(G.bubble_text, t_ptr, cp);
    G.bubble_text[cp] = '\0';
    G.bubble_cat = category;
    G.bubble_w = w > 140 ? w : 300;
    G.bubble_h = h > 44 ? h : 68;
    gtk_widget_set_size_request(G.bubble_win, G.bubble_w, G.bubble_h);
    gtk_window_resize(GTK_WINDOW(G.bubble_win), G.bubble_w, G.bubble_h);
    move_layer_window(GTK_WINDOW(G.bubble_win), x, y);
    gtk_widget_show_all(G.bubble_win);
    G.bubble_visible = true;
    if (G.bubble_fade_id) { g_source_remove(G.bubble_fade_id); G.bubble_fade_id = 0; }
    if (G.bubble_hide_id) { g_source_remove(G.bubble_hide_id); G.bubble_hide_id = 0; }
    G.bubble_opacity = 0.05;
    G.bubble_fade_id = g_timeout_add(16, on_bubble_fade_in, NULL);
    if (duration_ms > 0) {
        G.bubble_hide_id = g_timeout_add((guint)duration_ms, on_bubble_auto_hide, NULL);
    }
    gtk_widget_queue_draw(G.bubble_da);
}

void kitsu_gtk_bubble_reposition(int32_t x, int32_t y) {
    if (G.bubble_win && G.bubble_visible) move_layer_window(GTK_WINDOW(G.bubble_win), x, y);
}

void kitsu_gtk_bubble_hide(void) {
    if (G.bubble_fade_id) { g_source_remove(G.bubble_fade_id); G.bubble_fade_id = 0; }
    if (G.bubble_hide_id) { g_source_remove(G.bubble_hide_id); G.bubble_hide_id = 0; }
    if (G.bubble_win) gtk_widget_hide(G.bubble_win);
    G.bubble_visible = false;
    G.bubble_opacity = 0.0;
}

/* Text Selection Popup */
void kitsu_gtk_popup_set_enabled(int32_t enabled) {
    G.popup_enabled = (enabled != 0);
}

void kitsu_gtk_popup_show_menu(int32_t x, int32_t y) {
    ensure_popup_window();
    gtk_label_set_text(GTK_LABEL(G.popup_status_lbl), "Acciones de escritura");
    move_layer_window(GTK_WINDOW(G.popup_win), x, y);
    gtk_widget_show_all(G.popup_win);
    gtk_widget_hide(G.popup_result_box);
    G.popup_visible = true;
}

void kitsu_gtk_popup_show_result(const uint8_t *ti_p, size_t ti_l, const uint8_t *re_p, size_t re_l) {
    ensure_popup_window();
    char *title = dup_slice(ti_p, ti_l);
    if (title && title[0]) gtk_label_set_text(GTK_LABEL(G.popup_status_lbl), title);
    free(title);
    size_t cp = re_l < sizeof(G.last_result) - 1 ? re_l : sizeof(G.last_result) - 1;
    if (re_p && cp > 0) memcpy(G.last_result, re_p, cp);
    G.last_result[cp] = '\0';
    gtk_text_buffer_set_text(G.popup_result_buf, G.last_result, -1);
    gtk_widget_hide(G.popup_menu_box);
    gtk_widget_show_all(G.popup_result_box);
    gtk_widget_show(G.popup_win);
    G.popup_visible = true;
}

void kitsu_gtk_popup_hide(void) {
    if (G.popup_win) gtk_widget_hide(G.popup_win);
    G.popup_visible = false;
}

/* Radial Launcher */
void kitsu_gtk_launcher_show(int32_t x, int32_t y) {
    ensure_launcher_window();
    move_layer_window(GTK_WINDOW(G.launcher_win), x, y);
    gtk_widget_show_all(G.launcher_win);
    G.launcher_visible = true;
}

void kitsu_gtk_launcher_hide(void) {
    if (G.launcher_win) gtk_widget_hide(G.launcher_win);
    G.launcher_visible = false;
}

int32_t kitsu_gtk_launcher_is_visible(void) {
    return G.launcher_visible ? 1 : 0;
}
