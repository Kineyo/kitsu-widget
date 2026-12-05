#include "lua.h"
#include "lauxlib.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wayland-client.h>

typedef struct wl_display *(*fn_get_wl_display_t)(void *gdk_display);
typedef struct wl_surface *(*fn_get_wl_surface_t)(void *gdk_window);
typedef void (*fn_set_use_custom_surface_t)(void *gdk_window);

static fn_get_wl_display_t p_get_wl_display = NULL;
static fn_get_wl_surface_t p_get_wl_surface = NULL;
static fn_set_use_custom_surface_t p_set_use_custom_surface = NULL;
static bool g_syms_probed = false;

static struct wl_display *g_wl_display = NULL;
static struct zwlr_layer_shell_v1 *g_layer_shell = NULL;
static uint32_t g_layer_shell_ver = 0;

typedef struct {
    struct wl_surface *wl_surf;
    struct zwlr_layer_surface_v1 *layer_surf;
    bool move_pending;
    uint64_t move_pending_since_ms;
    bool configured;
    bool closed;
    int x;
    int y;
    int w;
    int h;
} layer_handle_t;

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

static bool resolve_gdk_syms(void) {
    if (g_syms_probed) {
        return p_get_wl_display && p_get_wl_surface && p_set_use_custom_surface;
    }
    g_syms_probed = true;

    void *lib = RTLD_DEFAULT;
    p_get_wl_display = (fn_get_wl_display_t)dlsym(lib, "gdk_wayland_display_get_wl_display");
    p_get_wl_surface = (fn_get_wl_surface_t)dlsym(lib, "gdk_wayland_window_get_wl_surface");
    p_set_use_custom_surface = (fn_set_use_custom_surface_t)dlsym(lib, "gdk_wayland_window_set_use_custom_surface");

    if (!p_get_wl_display || !p_get_wl_surface || !p_set_use_custom_surface) {
        void *gdk_handle = dlopen("libgdk-3.so.0", RTLD_LAZY | RTLD_NOLOAD);
        if (!gdk_handle) {
            gdk_handle = dlopen("libgdk-3.so.0", RTLD_LAZY);
        }
        if (gdk_handle) {
            if (!p_get_wl_display)
                p_get_wl_display = (fn_get_wl_display_t)dlsym(gdk_handle, "gdk_wayland_display_get_wl_display");
            if (!p_get_wl_surface)
                p_get_wl_surface = (fn_get_wl_surface_t)dlsym(gdk_handle, "gdk_wayland_window_get_wl_surface");
            if (!p_set_use_custom_surface)
                p_set_use_custom_surface = (fn_set_use_custom_surface_t)dlsym(gdk_handle, "gdk_wayland_window_set_use_custom_surface");
        }
    }

    return p_get_wl_display && p_get_wl_surface && p_set_use_custom_surface;
}

static void registry_global(
    void *data, struct wl_registry *reg,
    uint32_t name, const char *iface, uint32_t version
) {
    (void)data;
    if (strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0 && !g_layer_shell) {
        uint32_t v = version < 4 ? version : 4;
        g_layer_shell = wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, v);
        g_layer_shell_ver = v;
    }
}

static void registry_global_remove(void *data, struct wl_registry *reg, uint32_t name) {
    (void)data; (void)reg; (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static bool ensure_layer_shell(void *gdk_dpy_ptr) {
    if (!resolve_gdk_syms()) return false;
    if (!gdk_dpy_ptr) return false;

    struct wl_display *dpy = p_get_wl_display(gdk_dpy_ptr);
    if (!dpy) return false;

    if (g_wl_display == dpy && g_layer_shell != NULL) {
        return true;
    }

    if (g_layer_shell) {
        zwlr_layer_shell_v1_destroy(g_layer_shell);
        g_layer_shell = NULL;
        g_layer_shell_ver = 0;
    }

    g_wl_display = dpy;

    /* Use a dedicated wl_event_queue so roundtrip never dispatches GDK's default queue re-entrantly */
    struct wl_event_queue *q = wl_display_create_queue(dpy);
    if (!q) return false;

    struct wl_display *dpy_wrap = wl_proxy_create_wrapper(dpy);
    if (!dpy_wrap) {
        wl_event_queue_destroy(q);
        return false;
    }
    wl_proxy_set_queue((struct wl_proxy *)dpy_wrap, q);
    struct wl_registry *reg = wl_display_get_registry(dpy_wrap);
    wl_proxy_wrapper_destroy(dpy_wrap);
    if (!reg) {
        wl_event_queue_destroy(q);
        return false;
    }

    wl_registry_add_listener(reg, &registry_listener, NULL);
    wl_display_roundtrip_queue(dpy, q);
    wl_registry_destroy(reg);

    if (g_layer_shell) {
        /* Return bound global to default queue so GDK dispatches subsequent layer events */
        wl_proxy_set_queue((struct wl_proxy *)g_layer_shell, NULL);
    }
    wl_event_queue_destroy(q);
    return g_layer_shell != NULL;
}

static void layer_surface_configure(
    void *data, struct zwlr_layer_surface_v1 *ls,
    uint32_t serial, uint32_t w, uint32_t h
) {
    layer_handle_t *lh = data;
    bool was_configured = false;
    if (lh) {
        was_configured = lh->configured;
        if (w > 0) lh->w = (int)w;
        if (h > 0) lh->h = (int)h;
        lh->configured = true;
    }
    zwlr_layer_surface_v1_ack_configure(ls, serial);
    if (was_configured && lh && lh->wl_surf) {
        wl_surface_commit(lh->wl_surf);
        if (g_wl_display) wl_display_flush(g_wl_display);
    }
}

static void layer_surface_closed(void *data, struct zwlr_layer_surface_v1 *ls) {
    (void)ls;
    layer_handle_t *lh = data;
    if (lh) {
        lh->closed = true;
    }
}

static const struct zwlr_layer_surface_v1_listener layer_surface_listener = {
    .configure = layer_surface_configure,
    .closed = layer_surface_closed,
};

static void detach_handle(layer_handle_t *lh) {
    if (!lh) return;
    lh->move_pending = false;
    if (lh->layer_surf) {
        zwlr_layer_surface_v1_destroy(lh->layer_surf);
        lh->layer_surf = NULL;
    }
    if (g_wl_display) {
        wl_display_flush(g_wl_display);
    }
    lh->wl_surf = NULL;
}

static int l_is_available(lua_State *L) {
    void *dpy_ptr = lua_touserdata(L, 1);
    lua_pushboolean(L, ensure_layer_shell(dpy_ptr) ? 1 : 0);
    return 1;
}

static int l_attach(lua_State *L) {
    void *dpy_ptr = lua_touserdata(L, 1);
    void *gdk_win_ptr = lua_touserdata(L, 2);
    int w = (int)luaL_optinteger(L, 3, 72);
    int h = (int)luaL_optinteger(L, 4, 72);
    int x = (int)luaL_optinteger(L, 5, 0);
    int y = (int)luaL_optinteger(L, 6, 0);
    const char *layer_str = luaL_optstring(L, 7, "overlay");
    const char *kb_str = luaL_optstring(L, 8, "none");
    const char *ns_str = luaL_optstring(L, 9, "kitsu-widget");

    if (!ensure_layer_shell(dpy_ptr)) {
        lua_pushnil(L);
        lua_pushstring(L, "zwlr_layer_shell_v1 or GDK Wayland symbols unavailable");
        return 2;
    }
    if (!gdk_win_ptr) {
        lua_pushnil(L);
        lua_pushstring(L, "invalid gdk_window pointer");
        return 2;
    }

    p_set_use_custom_surface(gdk_win_ptr);
    struct wl_surface *wl_surf = p_get_wl_surface(gdk_win_ptr);
    if (!wl_surf) {
        lua_pushnil(L);
        lua_pushstring(L, "gdk_wayland_window_get_wl_surface returned NULL");
        return 2;
    }

    uint32_t layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY;
    if (layer_str && strcmp(layer_str, "top") == 0) {
        layer = ZWLR_LAYER_SHELL_V1_LAYER_TOP;
    } else if (layer_str && strcmp(layer_str, "bottom") == 0) {
        layer = ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM;
    } else if (layer_str && strcmp(layer_str, "background") == 0) {
        layer = ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
    }

    uint32_t kb = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
    if (kb_str && strcmp(kb_str, "on_demand") == 0) {
        kb = (g_layer_shell_ver >= 4)
            ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND
            : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE;
    } else if (kb_str && strcmp(kb_str, "exclusive") == 0) {
        kb = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE;
    }

    if (w < 1) w = 1;
    if (h < 1) h = 1;

    layer_handle_t *lh = (layer_handle_t *)lua_newuserdata(L, sizeof(layer_handle_t));
    memset(lh, 0, sizeof(*lh));
    luaL_getmetatable(L, "KitsuLayerHandle");
    lua_setmetatable(L, -2);

    lh->wl_surf = wl_surf;
    lh->x = x;
    lh->y = y;
    lh->w = w;
    lh->h = h;

    /* Dedicated event queue for initial configure roundtrip so GDK queue is not dispatched re-entrantly */
    struct wl_event_queue *aq = wl_display_create_queue(g_wl_display);
    struct zwlr_layer_shell_v1 *ls_wrap = aq ? wl_proxy_create_wrapper(g_layer_shell) : NULL;
    if (ls_wrap) {
        wl_proxy_set_queue((struct wl_proxy *)ls_wrap, aq);
    }

    lh->layer_surf = zwlr_layer_shell_v1_get_layer_surface(
        ls_wrap ? ls_wrap : g_layer_shell,
        wl_surf,
        NULL,
        layer,
        ns_str ? ns_str : "kitsu-widget"
    );
    if (ls_wrap) {
        wl_proxy_wrapper_destroy(ls_wrap);
    }
    if (!lh->layer_surf) {
        if (aq) wl_event_queue_destroy(aq);
        lua_pop(L, 1);
        lua_pushnil(L);
        lua_pushstring(L, "zwlr_layer_shell_v1_get_layer_surface failed");
        return 2;
    }

    zwlr_layer_surface_v1_set_anchor(
        lh->layer_surf,
        ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT
    );
    zwlr_layer_surface_v1_set_size(lh->layer_surf, (uint32_t)w, (uint32_t)h);
    zwlr_layer_surface_v1_set_margin(lh->layer_surf, y, 0, 0, x);
    zwlr_layer_surface_v1_set_exclusive_zone(lh->layer_surf, 0);
    zwlr_layer_surface_v1_set_keyboard_interactivity(lh->layer_surf, kb);
    zwlr_layer_surface_v1_add_listener(lh->layer_surf, &layer_surface_listener, lh);

    wl_surface_commit(wl_surf);
    if (aq) {
        wl_display_roundtrip_queue(g_wl_display, aq);
        wl_proxy_set_queue((struct wl_proxy *)lh->layer_surf, NULL);
        wl_event_queue_destroy(aq);
    } else {
        wl_display_flush(g_wl_display);
    }

    return 1;
}

static layer_handle_t *check_handle(lua_State *L, int idx) {
    return (layer_handle_t *)luaL_checkudata(L, idx, "KitsuLayerHandle");
}

static int l_move(lua_State *L) {
    layer_handle_t *lh = check_handle(L, 1);
    int x = (int)luaL_checkinteger(L, 2);
    int y = (int)luaL_checkinteger(L, 3);
    if (!lh->layer_surf || !lh->wl_surf || lh->closed) return 0;

    lh->x = x;
    lh->y = y;
    zwlr_layer_surface_v1_set_margin(lh->layer_surf, y, 0, 0, x);
    wl_surface_commit(lh->wl_surf);
    if (g_wl_display) wl_display_flush(g_wl_display);
    return 0;
}

static int l_move_drag(lua_State *L) {
    layer_handle_t *lh = check_handle(L, 1);
    int x = (int)luaL_checkinteger(L, 2);
    int y = (int)luaL_checkinteger(L, 3);
    if (!lh->layer_surf || !lh->wl_surf || lh->closed) return 0;

    lh->x = x;
    lh->y = y;
    zwlr_layer_surface_v1_set_margin(lh->layer_surf, y, 0, 0, x);
    wl_surface_commit(lh->wl_surf);
    if (g_wl_display) wl_display_flush(g_wl_display);
    lh->move_pending = true;
    lh->move_pending_since_ms = now_ms();
    return 0;
}

static int l_is_move_pending(lua_State *L) {
    layer_handle_t *lh = check_handle(L, 1);
    bool pending = false;
    if (lh->move_pending) {
        uint64_t age = now_ms() - lh->move_pending_since_ms;
        if (age < 16ULL) {
            pending = true;
        } else {
            lh->move_pending = false;
        }
    }
    lua_pushboolean(L, pending ? 1 : 0);
    return 1;
}

static int l_resize(lua_State *L) {
    layer_handle_t *lh = check_handle(L, 1);
    int w = (int)luaL_checkinteger(L, 2);
    int h = (int)luaL_checkinteger(L, 3);
    if (!lh->layer_surf || !lh->wl_surf || lh->closed) return 0;

    if (w < 1) w = 1;
    if (h < 1) h = 1;
    lh->w = w;
    lh->h = h;
    zwlr_layer_surface_v1_set_size(lh->layer_surf, (uint32_t)w, (uint32_t)h);
    wl_surface_commit(lh->wl_surf);
    if (g_wl_display) wl_display_flush(g_wl_display);
    return 0;
}

static int l_detach(lua_State *L) {
    layer_handle_t *lh = check_handle(L, 1);
    detach_handle(lh);
    return 0;
}

static int l_handle_gc(lua_State *L) {
    layer_handle_t *lh = (layer_handle_t *)luaL_checkudata(L, 1, "KitsuLayerHandle");
    detach_handle(lh);
    return 0;
}

static const luaL_Reg handle_meta[] = {
    {"__gc", l_handle_gc},
    {NULL, NULL}
};

static const luaL_Reg module_funcs[] = {
    {"is_available",    l_is_available},
    {"attach",          l_attach},
    {"move",            l_move},
    {"move_drag",       l_move_drag},
    {"is_move_pending", l_is_move_pending},
    {"resize",          l_resize},
    {"detach",          l_detach},
    {NULL, NULL}
};

int luaopen_kitsu_layer_shell(lua_State *L);

int luaopen_kitsu_layer_shell(lua_State *L) {
    if (luaL_newmetatable(L, "KitsuLayerHandle")) {
        luaL_setfuncs(L, handle_meta, 0);
    }
    lua_pop(L, 1);

    luaL_newlib(L, module_funcs);
    return 1;
}
