#include "kitsu.h"

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct lua_bridge {
    lua_State *L;
    char script_path[512];
    lua_host_api_t api;
    void *api_ctx;
    int next_job_id;
};

static lua_bridge_t *get_bridge(lua_State *L) {
    return (lua_bridge_t *)lua_touserdata(L, lua_upvalueindex(1));
}

static int l_widget_set_state(lua_State *L) {
    lua_bridge_t *lb = get_bridge(L);
    const char *st_str = luaL_checkstring(L, 1);
    kitsu_state_t st = kitsu_state_from_name(st_str);
    if (st == STATE_IDLE && strcmp(st_str, "idle") != 0 && strcmp(st_str, "idle_static") != 0) {
        fprintf(stderr, "[lua] WARN: estado desconocido '%s', usando 'idle'\n", st_str);
    }
    if (lb && lb->api.set_state) {
        lb->api.set_state(lb->api_ctx, st);
    }
    return 0;
}

static int l_widget_say(lua_State *L) {
    lua_bridge_t *lb = get_bridge(L);
    const char *text = luaL_optstring(L, 1, "");
    double seconds = luaL_optnumber(L, 2, 7.0);
    if (lb && lb->api.say) {
        lb->api.say(lb->api_ctx, text, seconds);
    }
    return 0;
}

static int l_widget_hide_bubble(lua_State *L) {
    lua_bridge_t *lb = get_bridge(L);
    if (lb && lb->api.hide_bubble) {
        lb->api.hide_bubble(lb->api_ctx);
    }
    return 0;
}

static int l_widget_log(lua_State *L) {
    const char *msg = luaL_optstring(L, 1, "");
    fprintf(stderr, "[brain.lua] %s\n", msg);
    return 0;
}

static int l_widget_now_ms(lua_State *L) {
    lua_pushinteger(L, (lua_Integer)kitsu_now_ms());
    return 1;
}

static int l_widget_get_mode(lua_State *L) {
    lua_bridge_t *lb = get_bridge(L);
    kitsu_mode_t m = MODE_WIDGET;
    if (lb && lb->api.get_mode) {
        m = lb->api.get_mode(lb->api_ctx);
    }
    lua_pushstring(L, kitsu_mode_name(m));
    return 1;
}

static int l_widget_set_mode(lua_State *L) {
    lua_bridge_t *lb = get_bridge(L);
    const char *mode_str = luaL_checkstring(L, 1);
    bool persist = lua_isnoneornil(L, 2) ? true : (lua_toboolean(L, 2) != 0);
    kitsu_mode_t target = kitsu_mode_from_name(mode_str);
    kitsu_mode_t res = target;
    if (lb && lb->api.set_mode) {
        res = lb->api.set_mode(lb->api_ctx, target, persist);
    }
    lua_pushstring(L, kitsu_mode_name(res));
    return 1;
}

static int l_widget_toggle_mode(lua_State *L) {
    lua_bridge_t *lb = get_bridge(L);
    bool persist = lua_isnoneornil(L, 1) ? true : (lua_toboolean(L, 1) != 0);
    kitsu_mode_t cur = MODE_WIDGET;
    if (lb && lb->api.get_mode) {
        cur = lb->api.get_mode(lb->api_ctx);
    }
    kitsu_mode_t next = (cur == MODE_ASSISTANT) ? MODE_WIDGET : MODE_ASSISTANT;
    kitsu_mode_t res = next;
    if (lb && lb->api.set_mode) {
        res = lb->api.set_mode(lb->api_ctx, next, persist);
    }
    lua_pushstring(L, kitsu_mode_name(res));
    return 1;
}

static int l_widget_reload_assets(lua_State *L) {
    lua_bridge_t *lb = get_bridge(L);
    if (lb && lb->api.reload_assets) {
        lb->api.reload_assets(lb->api_ctx);
    }
    return 0;
}

static void read_tbl_str(lua_State *L, int idx, const char *key, char *dst, size_t cap) {
    dst[0] = '\0';
    lua_getfield(L, idx, key);
    if (lua_isstring(L, -1)) {
        const char *s = lua_tostring(L, -1);
        if (s) snprintf(dst, cap, "%s", s);
    }
    lua_pop(L, 1);
}

static int l_widget_request_ai(lua_State *L) {
    lua_bridge_t *lb = get_bridge(L);
    luaL_checktype(L, 1, LUA_TTABLE);

    if (!lb || !lb->api.request_ai) {
        lua_pushinteger(L, 0);
        return 1;
    }

    kitsu_ai_job_t job;
    memset(&job, 0, sizeof(job));
    job.job_id = ++lb->next_job_id;
    read_tbl_str(L, 1, "kind", job.kind, sizeof(job.kind));
    read_tbl_str(L, 1, "title", job.title, sizeof(job.title));
    read_tbl_str(L, 1, "subtitle", job.subtitle, sizeof(job.subtitle));
    read_tbl_str(L, 1, "url", job.url, sizeof(job.url));
    read_tbl_str(L, 1, "system_prompt", job.system_prompt, sizeof(job.system_prompt));
    read_tbl_str(L, 1, "user_prompt", job.user_prompt, sizeof(job.user_prompt));

    lb->api.request_ai(lb->api_ctx, &job);
    lua_pushinteger(L, job.job_id);
    return 1;
}

static void register_widget_api(lua_bridge_t *lb) {
    static const luaL_Reg funcs[] = {
        {"set_state",     l_widget_set_state},
        {"say",           l_widget_say},
        {"hide_bubble",   l_widget_hide_bubble},
        {"log",           l_widget_log},
        {"now_ms",        l_widget_now_ms},
        {"request_ai",    l_widget_request_ai},
        {"get_mode",      l_widget_get_mode},
        {"set_mode",      l_widget_set_mode},
        {"toggle_mode",   l_widget_toggle_mode},
        {"reload_assets", l_widget_reload_assets},
        {NULL, NULL}
    };

    lua_newtable(lb->L);
    for (int i = 0; funcs[i].name != NULL; i++) {
        lua_pushlightuserdata(lb->L, lb);
        lua_pushcclosure(lb->L, funcs[i].func, 1);
        lua_setfield(lb->L, -2, funcs[i].name);
    }
    lua_setglobal(lb->L, "widget");
}

static void clear_known_hooks(lua_State *L) {
    static const char *const hooks[] = {
        "on_init",
        "on_tick",
        "on_mode_change",
        "on_mpris",
        "on_window",
        "on_premid",
        "on_ai_result",
        "on_click",
        NULL
    };
    for (int i = 0; hooks[i] != NULL; i++) {
        lua_pushnil(L);
        lua_setglobal(L, hooks[i]);
    }
}

static bool load_script(lua_bridge_t *lb, bool clear_before_exec) {
    if (luaL_loadfile(lb->L, lb->script_path) != LUA_OK) {
        fprintf(stderr, "[lua] ERROR cargando %s: %s\n",
                lb->script_path, lua_tostring(lb->L, -1));
        lua_pop(lb->L, 1);
        return false;
    }
    if (clear_before_exec) {
        clear_known_hooks(lb->L);
    }
    if (lua_pcall(lb->L, 0, 0, 0) != LUA_OK) {
        fprintf(stderr, "[lua] ERROR ejecutando %s: %s\n",
                lb->script_path, lua_tostring(lb->L, -1));
        lua_pop(lb->L, 1);
        return false;
    }
    return true;
}

lua_bridge_t *lua_bridge_init(const char *script_path, const lua_host_api_t *api, void *api_ctx) {
    lua_bridge_t *lb = calloc(1, sizeof(*lb));
    if (!lb) return NULL;

    snprintf(lb->script_path, sizeof(lb->script_path), "%s", script_path ? script_path : "lua/brain.lua");
    if (api) lb->api = *api;
    lb->api_ctx = api_ctx;

    lb->L = luaL_newstate();
    if (!lb->L) {
        free(lb);
        return NULL;
    }
    luaL_openlibs(lb->L);
    register_widget_api(lb);

    if (!load_script(lb, false)) {
        fprintf(stderr, "[lua] WARN: Continuando en modo degradado sin brain.lua\n");
    }
    return lb;
}

bool lua_bridge_reload(lua_bridge_t *lb) {
    if (!lb || !lb->L) return false;
    fprintf(stderr, "[lua] Recargando %s...\n", lb->script_path);
    register_widget_api(lb);
    bool ok = load_script(lb, true);
    if (ok) {
        lua_gc(lb->L, LUA_GCCOLLECT, 0);
        lua_bridge_on_init(lb);
    }
    return ok;
}

void lua_bridge_destroy(lua_bridge_t *lb) {
    if (!lb) return;
    if (lb->L) lua_close(lb->L);
    free(lb);
}

static void call_hook(lua_bridge_t *lb, const char *fn_name, int nargs) {
    if (lua_pcall(lb->L, nargs, 0, 0) != LUA_OK) {
        fprintf(stderr, "[lua] ERROR en %s: %s\n", fn_name, lua_tostring(lb->L, -1));
        lua_pop(lb->L, 1);
    }
}

void lua_bridge_on_init(lua_bridge_t *lb) {
    if (!lb || !lb->L) return;
    lua_getglobal(lb->L, "on_init");
    if (lua_isfunction(lb->L, -1)) {
        call_hook(lb, "on_init", 0);
    } else {
        lua_pop(lb->L, 1);
    }
}

void lua_bridge_on_tick(lua_bridge_t *lb, uint64_t now_ms) {
    if (!lb || !lb->L) return;
    lua_getglobal(lb->L, "on_tick");
    if (lua_isfunction(lb->L, -1)) {
        lua_pushinteger(lb->L, (lua_Integer)now_ms);
        call_hook(lb, "on_tick", 1);
    } else {
        lua_pop(lb->L, 1);
    }
}

void lua_bridge_on_mode_change(lua_bridge_t *lb, kitsu_mode_t mode) {
    if (!lb || !lb->L) return;
    lua_getglobal(lb->L, "on_mode_change");
    if (lua_isfunction(lb->L, -1)) {
        lua_pushstring(lb->L, kitsu_mode_name(mode));
        call_hook(lb, "on_mode_change", 1);
    } else {
        lua_pop(lb->L, 1);
    }
}

static void push_str_field(lua_State *L, const char *k, const char *v) {
    lua_pushstring(L, v ? v : "");
    lua_setfield(L, -2, k);
}

void lua_bridge_on_event(lua_bridge_t *lb, const kitsu_event_t *ev) {
    if (!lb || !lb->L || !ev) return;
    lua_State *L = lb->L;

    switch (ev->type) {
    case EVT_MPRIS:
        lua_getglobal(L, "on_mpris");
        if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
        lua_newtable(L);
        push_str_field(L, "status", ev->data.mpris.status);
        push_str_field(L, "title", ev->data.mpris.title);
        push_str_field(L, "artist", ev->data.mpris.artist);
        push_str_field(L, "album", ev->data.mpris.album);
        push_str_field(L, "player", ev->data.mpris.player);
        push_str_field(L, "bus_name", ev->data.mpris.bus_name);
        call_hook(lb, "on_mpris", 1);
        break;

    case EVT_WINDOW:
        lua_getglobal(L, "on_window");
        if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
        lua_newtable(L);
        push_str_field(L, "title", ev->data.window.title);
        push_str_field(L, "app_id", ev->data.window.app_id);
        call_hook(lb, "on_window", 1);
        break;

    case EVT_PREMID:
        lua_getglobal(L, "on_premid");
        if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
        lua_newtable(L);
        push_str_field(L, "activity", ev->data.premid.activity);
        push_str_field(L, "title", ev->data.premid.title);
        push_str_field(L, "subtitle", ev->data.premid.subtitle);
        push_str_field(L, "url", ev->data.premid.url);
        push_str_field(L, "app", ev->data.premid.app);
        call_hook(lb, "on_premid", 1);
        break;

    case EVT_AI_RESULT:
        lua_getglobal(L, "on_ai_result");
        if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
        lua_newtable(L);
        lua_pushinteger(L, ev->data.ai.job_id); lua_setfield(L, -2, "job_id");
        lua_pushboolean(L, ev->data.ai.ok ? 1 : 0); lua_setfield(L, -2, "ok");
        lua_pushboolean(L, ev->data.ai.rag_used ? 1 : 0); lua_setfield(L, -2, "rag_used");
        lua_pushinteger(L, ev->data.ai.latency_ms); lua_setfield(L, -2, "latency_ms");
        push_str_field(L, "text", ev->data.ai.text);
        push_str_field(L, "error", ev->data.ai.error);
        call_hook(lb, "on_ai_result", 1);
        break;

    case EVT_CLICK:
        lua_getglobal(L, "on_click");
        if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
        lua_newtable(L);
        lua_pushinteger(L, (lua_Integer)ev->data.click.button); lua_setfield(L, -2, "button");
        lua_pushboolean(L, ev->data.click.on_bubble ? 1 : 0); lua_setfield(L, -2, "on_bubble");
        lua_pushboolean(L, ev->data.click.pressed ? 1 : 0); lua_setfield(L, -2, "pressed");
        lua_pushboolean(L, ev->data.click.was_drag ? 1 : 0); lua_setfield(L, -2, "was_drag");
        call_hook(lb, "on_click", 1);
        break;

    default:
        break;
    }
}
