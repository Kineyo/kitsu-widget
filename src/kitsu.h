#ifndef KITSU_H
#define KITSU_H

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KITSU_WIDGET_SPRITE_SIZE   112
#define KITSU_WIDGET_SURFACE_W     460
#define KITSU_WIDGET_SURFACE_H     144
#define KITSU_WIDGET_FRAME_MS      500

#define KITSU_SPRITE_SIZE          KITSU_WIDGET_SPRITE_SIZE
#define KITSU_SURFACE_W            KITSU_WIDGET_SURFACE_W
#define KITSU_SURFACE_H            KITSU_WIDGET_SURFACE_H
#define KITSU_FRAME_MS             KITSU_WIDGET_FRAME_MS

#define KITSU_ASSISTANT_MAX_W      220
#define KITSU_ASSISTANT_MAX_H      240
#define KITSU_ASSISTANT_SURFACE_W  580
#define KITSU_ASSISTANT_SURFACE_H  320
#define KITSU_ASSISTANT_DEFAULT_FPS 20
#define KITSU_MAX_ANIM_FRAMES      16

#define KITSU_PREMID_DEFAULT_PORT 9932
#define KITSU_LLAMA_DEFAULT_URL   "http://127.0.0.1:9931/v1/chat/completions"
#define KITSU_QUEUE_CAP           64

typedef enum {
    MODE_WIDGET = 0,
    MODE_ASSISTANT = 1
} kitsu_mode_t;

typedef enum {
    STATE_IDLE = 0,
    STATE_MUSIC = 1,
    STATE_VIDEO = 2,
    STATE_CODING = 3,
    STATE_MUSIC_CODING = 4,
    STATE_COLLAB_LAPTOP = 5,
    STATE_COLLAB_PHONE = 6,
    STATE_COLLAB_BOOK = 7,
    STATE_DRAGGED = 8,
    STATE_FALLING = 9,
    STATE_WALKING = 10,
    STATE_TALKING = 11,
    STATE_COUNT = 12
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
            char bus_name[128];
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
            bool pressed;
            bool was_drag;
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
    int w;
    int h;
    uint32_t *pixels; /* premultiplied ARGB8888, w * h */
} kitsu_anim_frame_t;

typedef struct {
    kitsu_anim_frame_t frames[KITSU_MAX_ANIM_FRAMES];
    int frame_count;
    uint32_t frame_duration_ms;
    bool has_custom_frames;
} kitsu_anim_seq_t;

typedef struct {
    kitsu_sprites_t widget;
    kitsu_anim_seq_t assistant[STATE_COUNT];
    kitsu_anim_frame_t assistant_blink; /* optional global blink frame */
    bool has_blink;
    kitsu_anim_frame_t assistant_blinks[STATE_COUNT];
    bool has_state_blink[STATE_COUNT];
    kitsu_anim_frame_t assistant_talkings[STATE_COUNT];
    bool has_state_talking[STATE_COUNT];
    char assistant_source_dir[512];
    int assistant_anim_fps; /* optional fps from anim.json (0 = unset) */
} kitsu_assets_t;

typedef struct {
    kitsu_mode_t mode;
    char assistant_dir[512];
    int assistant_fps;   /* clamped 5..60, default 20 */
    int assistant_max_h; /* clamped 96..260, default 220 */
} kitsu_config_t;

typedef struct {
    int job_id;
    char kind[32];      /* "music", "series", "anime", "colab", "code", "web" */
    char title[256];
    char subtitle[256]; /* artist, show info, or app */
    char url[512];
    char system_prompt[512];
    char user_prompt[1024]; /* contains optional {{RAG}} placeholder */
} kitsu_ai_job_t;

/* Time, state & mode utilities (implemented in json_mini.c) */
uint64_t kitsu_now_ms(void);
const char *kitsu_state_name(kitsu_state_t st);
kitsu_state_t kitsu_state_from_name(const char *name);
const char *kitsu_mode_name(kitsu_mode_t mode);
kitsu_mode_t kitsu_mode_from_name(const char *name);

/* Persistent configuration (src/config.c) */
void kitsu_config_default(kitsu_config_t *cfg);
void kitsu_config_resolve_path(char *out, size_t cap);
bool kitsu_config_load(kitsu_config_t *cfg);
bool kitsu_config_save(const kitsu_config_t *cfg);

/* Event queue */
int kitsu_queue_init(kitsu_queue_t *q);
void kitsu_queue_destroy(kitsu_queue_t *q);
bool kitsu_queue_push(kitsu_queue_t *q, const kitsu_event_t *ev);
bool kitsu_queue_push_priority(kitsu_queue_t *q, const kitsu_event_t *ev);
bool kitsu_queue_pop(kitsu_queue_t *q, kitsu_event_t *out);
void kitsu_queue_drain_efd(kitsu_queue_t *q);

/* JSON, URL & text helpers (src/json_mini.c) */
void utf8_sanitize_inplace(char *s, size_t max_bytes);
size_t json_escape(const char *src, char *dst, size_t dst_cap);
bool json_extract_string(const char *json, const char *key, char *out, size_t out_cap);
bool json_extract_int(const char *json, const char *key, int *out);
bool json_extract_nested_content(const char *json, char *out, size_t out_cap);
size_t url_encode(const char *src, char *dst, size_t dst_cap);
void strip_html_tags(const char *src, char *dst, size_t dst_cap);
void lrc_strip_timestamps(const char *src, char *dst, size_t dst_cap, int max_lines);

/* Sprite & assistant animation preloader (src/png_loader.c) */
void sprites_load_all(kitsu_sprites_t *sp, const char *base_dir);
void assets_load_all(kitsu_assets_t *assets, const char *base_dir, const kitsu_config_t *cfg);
void assets_destroy(kitsu_assets_t *assets);

/* 2D software renderer (src/render.c) */
void render_compose_frame(
    uint32_t *dst_pixels,
    int surf_w,
    int surf_h,
    const kitsu_assets_t *assets,
    kitsu_mode_t mode,
    kitsu_state_t state,
    int widget_frame_idx,
    uint64_t anim_time_ms,
    bool is_talking,
    float extra_lift_y,
    bool bubble_visible,
    const char *bubble_text,
    kitsu_rect_t *out_sprite_rect,
    kitsu_rect_t *out_bubble_rect
);

/* Wayland overlay UI + foreign toplevel sensor (src/wayland_ui.c) */
typedef struct wayland_ui wayland_ui_t;

wayland_ui_t *wayland_ui_init(kitsu_queue_t *q, int init_w, int init_h);
void wayland_ui_destroy(wayland_ui_t *ui);
bool wayland_ui_resize(wayland_ui_t *ui, int new_w, int new_h);
void wayland_ui_set_margins(wayland_ui_t *ui, int margin_right, int margin_bottom);
void wayland_ui_get_margins(const wayland_ui_t *ui, int *out_right, int *out_bottom);
int wayland_ui_fd(wayland_ui_t *ui);
int wayland_ui_prepare_read(wayland_ui_t *ui);
int wayland_ui_read_events(wayland_ui_t *ui);
void wayland_ui_cancel_read(wayland_ui_t *ui);
int wayland_ui_dispatch_pending(wayland_ui_t *ui);
int wayland_ui_flush(wayland_ui_t *ui);
bool wayland_ui_is_configured(const wayland_ui_t *ui);
bool wayland_ui_is_closed(const wayland_ui_t *ui);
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
rag_llm_t *rag_llm_start(kitsu_queue_t *q, const char *base_dir);
void rag_llm_stop(rag_llm_t *r);
void rag_llm_submit(rag_llm_t *r, const kitsu_ai_job_t *job);

/* Embedded Lua 5.3 bridge (src/lua_bridge.c) */
typedef struct lua_bridge lua_bridge_t;

typedef struct {
    void (*set_state)(void *ctx, kitsu_state_t st);
    void (*say)(void *ctx, const char *text, double seconds);
    void (*hide_bubble)(void *ctx);
    void (*request_ai)(void *ctx, const kitsu_ai_job_t *job);
    kitsu_mode_t (*get_mode)(void *ctx);
    kitsu_mode_t (*set_mode)(void *ctx, kitsu_mode_t mode, bool persist);
    void (*reload_assets)(void *ctx);
} lua_host_api_t;

lua_bridge_t *lua_bridge_init(const char *script_path, const lua_host_api_t *api, void *api_ctx);
bool lua_bridge_reload(lua_bridge_t *lb);
void lua_bridge_destroy(lua_bridge_t *lb);
void lua_bridge_on_init(lua_bridge_t *lb);
void lua_bridge_on_tick(lua_bridge_t *lb, uint64_t now_ms);
void lua_bridge_on_event(lua_bridge_t *lb, const kitsu_event_t *ev);
void lua_bridge_on_mode_change(lua_bridge_t *lb, kitsu_mode_t mode);

#endif /* KITSU_H */
