#ifndef KITSU_H
#define KITSU_H

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KITSU_SPRITE_SIZE         112
#define KITSU_SURFACE_W           460
#define KITSU_SURFACE_H           144
#define KITSU_FRAME_MS            500
#define KITSU_PREMID_DEFAULT_PORT 9932
#define KITSU_LLAMA_DEFAULT_URL   "http://127.0.0.1:9931/v1/chat/completions"
#define KITSU_QUEUE_CAP           64

typedef enum {
    STATE_IDLE = 0,
    STATE_MUSIC = 1,
    STATE_THINKING = 2,
    STATE_TALKING = 3,
    STATE_COUNT = 4
} kitsu_state_t;

typedef enum {
    EVT_NONE = 0,
    EVT_MPRIS,
    EVT_WINDOW,
    EVT_PREMID,
    EVT_AI_RESULT,
    EVT_CLICK
} kitsu_event_type_t;

typedef struct {
    int x;
    int y;
    int w;
    int h;
} kitsu_rect_t;

typedef struct {
    kitsu_event_type_t type;
    union {
        struct {
            char status[32];
            char title[256];
            char artist[256];
            char album[256];
            char player[64];
        } mpris;
        struct {
            char title[512];
            char app_id[128];
        } window;
        struct {
            char activity[32];
            char title[256];
            char subtitle[256];
            char url[512];
            char app[64];
        } premid;
        struct {
            int job_id;
            bool ok;
            bool rag_used;
            int latency_ms;
            char text[512];
            char error[128];
        } ai;
        struct {
            uint32_t button;
            bool on_bubble;
        } click;
    } data;
} kitsu_event_t;

typedef struct {
    kitsu_event_t items[KITSU_QUEUE_CAP];
    size_t head;
    size_t tail;
    size_t count;
    int efd;
    pthread_mutex_t mu;
} kitsu_queue_t;

typedef struct {
    /* Premultiplied ARGB8888 frames: [state][frame_idx (0..1)] */
    uint32_t frames[STATE_COUNT][2][KITSU_SPRITE_SIZE * KITSU_SPRITE_SIZE];
} kitsu_sprites_t;

typedef struct {
    int job_id;
    char kind[32];      /* "music", "series", "anime", "colab", "code", "web" */
    char title[256];
    char subtitle[256]; /* artist, show info, or app */
    char url[512];
    char system_prompt[512];
    char user_prompt[1024]; /* contains optional {{RAG}} placeholder */
} kitsu_ai_job_t;

/* Time & state utilities (implemented in main.c or json_mini.c) */
uint64_t kitsu_now_ms(void);
const char *kitsu_state_name(kitsu_state_t st);
kitsu_state_t kitsu_state_from_name(const char *name);

/* Event queue */
int kitsu_queue_init(kitsu_queue_t *q);
void kitsu_queue_destroy(kitsu_queue_t *q);
bool kitsu_queue_push(kitsu_queue_t *q, const kitsu_event_t *ev);
bool kitsu_queue_pop(kitsu_queue_t *q, kitsu_event_t *out);
void kitsu_queue_drain_efd(kitsu_queue_t *q);

/* JSON, URL & text helpers (src/json_mini.c) */
size_t json_escape(const char *src, char *dst, size_t dst_cap);
bool json_extract_string(const char *json, const char *key, char *out, size_t out_cap);
bool json_extract_nested_content(const char *json, char *out, size_t out_cap);
size_t url_encode(const char *src, char *dst, size_t dst_cap);
void strip_html_tags(const char *src, char *dst, size_t dst_cap);
void lrc_strip_timestamps(const char *src, char *dst, size_t dst_cap, int max_lines);

/* Sprite preloader (src/png_loader.c) */
void sprites_load_all(kitsu_sprites_t *sp, const char *base_dir);

/* 2D software renderer (src/render.c) */
void render_compose_frame(
    uint32_t *dst_pixels,
    int surf_w,
    int surf_h,
    const kitsu_sprites_t *sp,
    kitsu_state_t state,
    int frame_idx,
    bool bubble_visible,
    const char *bubble_text,
    kitsu_rect_t *out_sprite_rect,
    kitsu_rect_t *out_bubble_rect
);

/* Wayland overlay UI + foreign toplevel sensor (src/wayland_ui.c) */
typedef struct wayland_ui wayland_ui_t;

wayland_ui_t *wayland_ui_init(kitsu_queue_t *q);
void wayland_ui_destroy(wayland_ui_t *ui);
int wayland_ui_fd(wayland_ui_t *ui);
int wayland_ui_prepare_read(wayland_ui_t *ui);
int wayland_ui_read_events(wayland_ui_t *ui);
void wayland_ui_cancel_read(wayland_ui_t *ui);
int wayland_ui_dispatch_pending(wayland_ui_t *ui);
int wayland_ui_flush(wayland_ui_t *ui);
bool wayland_ui_is_configured(const wayland_ui_t *ui);
bool wayland_ui_present(
    wayland_ui_t *ui,
    const kitsu_sprites_t *sp,
    kitsu_state_t state,
    int frame_idx,
    bool bubble_visible,
    const char *bubble_text
);

/* MPRIS D-Bus sensor (src/sensor_mpris.c) */
typedef struct sensor_mpris sensor_mpris_t;
sensor_mpris_t *sensor_mpris_start(kitsu_queue_t *q);
void sensor_mpris_stop(sensor_mpris_t *m);

/* PreMiD local HTTP JSON server (src/sensor_premid.c) */
typedef struct sensor_premid sensor_premid_t;
sensor_premid_t *sensor_premid_start(kitsu_queue_t *q, int port);
void sensor_premid_stop(sensor_premid_t *p);

/* RAG + Liquid AI worker thread (src/rag_llm.c) */
typedef struct rag_llm rag_llm_t;
rag_llm_t *rag_llm_start(kitsu_queue_t *q);
void rag_llm_stop(rag_llm_t *r);
void rag_llm_submit(rag_llm_t *r, const kitsu_ai_job_t *job);

/* Embedded Lua 5.3 bridge (src/lua_bridge.c) */
typedef struct lua_bridge lua_bridge_t;

typedef struct {
    void (*set_state)(void *ctx, kitsu_state_t st);
    void (*say)(void *ctx, const char *text, double seconds);
    void (*hide_bubble)(void *ctx);
    void (*request_ai)(void *ctx, const kitsu_ai_job_t *job);
} lua_host_api_t;

lua_bridge_t *lua_bridge_init(const char *script_path, const lua_host_api_t *api, void *api_ctx);
bool lua_bridge_reload(lua_bridge_t *lb);
void lua_bridge_destroy(lua_bridge_t *lb);
void lua_bridge_on_init(lua_bridge_t *lb);
void lua_bridge_on_tick(lua_bridge_t *lb, uint64_t now_ms);
void lua_bridge_on_event(lua_bridge_t *lb, const kitsu_event_t *ev);

#endif /* KITSU_H */
