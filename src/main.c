#include "kitsu.h"

#include <curl/curl.h>
#include <errno.h>
#include <libgen.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <unistd.h>

typedef struct {
    kitsu_state_t state;
    int frame_idx;
    bool bubble_visible;
    char bubble_text[512];
    uint64_t bubble_expire_ms;
    bool dirty;
    rag_llm_t *rag_llm;
} app_ctx_t;

static void host_set_state(void *ctx, kitsu_state_t st) {
    app_ctx_t *app = ctx;
    if (app->state != st) {
        app->state = st;
        app->dirty = true;
    }
}

static void host_say(void *ctx, const char *text, double seconds) {
    app_ctx_t *app = ctx;
    if (!text || !text[0]) {
        app->bubble_visible = false;
        app->bubble_text[0] = '\0';
        app->bubble_expire_ms = 0;
        app->dirty = true;
        return;
    }
    snprintf(app->bubble_text, sizeof(app->bubble_text), "%s", text);
    app->bubble_visible = true;
    if (seconds <= 0.1) seconds = 7.0;
    app->bubble_expire_ms = kitsu_now_ms() + (uint64_t)(seconds * 1000.0);
    app->dirty = true;
}

static void host_hide_bubble(void *ctx) {
    app_ctx_t *app = ctx;
    if (app->bubble_visible) {
        app->bubble_visible = false;
        app->bubble_text[0] = '\0';
        app->bubble_expire_ms = 0;
        app->dirty = true;
    }
}

static void host_request_ai(void *ctx, const kitsu_ai_job_t *job) {
    app_ctx_t *app = ctx;
    rag_llm_submit(app->rag_llm, job);
}

static void resolve_base_dir(char *out, size_t cap) {
    const char *env = getenv("KITSU_DIR");
    if (env && env[0]) {
        snprintf(out, cap, "%s", env);
        return;
    }
    char exe[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0) {
        exe[n] = '\0';
        char *bin_dir = dirname(exe);
        char *root = dirname(bin_dir);
        snprintf(out, cap, "%s", root);
        return;
    }
    snprintf(out, cap, ".");
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    /* Block SIGINT/SIGTERM/SIGHUP before spawning worker threads so signalfd owns them */
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    sigaddset(&mask, SIGHUP);
    sigprocmask(SIG_BLOCK, &mask, NULL);

    int sig_fd = signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC);
    if (sig_fd < 0) {
        perror("signalfd");
        return 1;
    }

    curl_global_init(CURL_GLOBAL_DEFAULT);

    char base_dir[PATH_MAX];
    resolve_base_dir(base_dir, sizeof(base_dir));

    kitsu_queue_t queue;
    if (kitsu_queue_init(&queue) != 0) {
        fprintf(stderr, "[kitsu] ERROR: No se pudo crear eventfd\n");
        close(sig_fd);
        return 1;
    }

    kitsu_sprites_t *sprites = calloc(1, sizeof(*sprites));
    if (!sprites) {
        kitsu_queue_destroy(&queue);
        close(sig_fd);
        return 1;
    }
    sprites_load_all(sprites, base_dir);
    fprintf(stderr, "[kitsu] 8 frames RGBA32 (4 estados x 2 FPS) precargados en RAM (%zu KB)\n",
            sizeof(*sprites) / 1024);

    wayland_ui_t *ui = wayland_ui_init(&queue);
    if (!ui) {
        free(sprites);
        kitsu_queue_destroy(&queue);
        close(sig_fd);
        return 1;
    }

    int tfd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (tfd < 0) {
        perror("timerfd_create");
        wayland_ui_destroy(ui);
        free(sprites);
        kitsu_queue_destroy(&queue);
        close(sig_fd);
        return 1;
    }

    struct itimerspec its = {
        .it_interval = { .tv_sec = 0, .tv_nsec = KITSU_FRAME_MS * 1000000L },
        .it_value    = { .tv_sec = 0, .tv_nsec = KITSU_FRAME_MS * 1000000L },
    };
    timerfd_settime(tfd, 0, &its, NULL);

    int premid_port = KITSU_PREMID_DEFAULT_PORT;
    const char *env_port = getenv("KITSU_PREMID_PORT");
    if (env_port && env_port[0]) {
        int p = atoi(env_port);
        if (p > 0 && p < 65536) premid_port = p;
    }

    sensor_mpris_t *mpris = sensor_mpris_start(&queue);
    sensor_premid_t *premid = sensor_premid_start(&queue, premid_port);
    rag_llm_t *rag_llm = rag_llm_start(&queue);

    app_ctx_t app;
    memset(&app, 0, sizeof(app));
    app.state = STATE_IDLE;
    app.dirty = true;
    app.rag_llm = rag_llm;

    lua_host_api_t host_api = {
        .set_state = host_set_state,
        .say = host_say,
        .hide_bubble = host_hide_bubble,
        .request_ai = host_request_ai,
    };

    char brain_path[PATH_MAX + 32];
    const char *env_brain = getenv("KITSU_BRAIN_LUA");
    if (env_brain && env_brain[0]) {
        snprintf(brain_path, sizeof(brain_path), "%s", env_brain);
    } else {
        snprintf(brain_path, sizeof(brain_path), "%s/lua/brain.lua", base_dir);
    }

    lua_bridge_t *lua = lua_bridge_init(brain_path, &host_api, &app);
    lua_bridge_on_init(lua);

    /* Initial frame draw */
    if (wayland_ui_is_configured(ui)) {
        wayland_ui_present(ui, sprites, app.state, app.frame_idx, app.bubble_visible, app.bubble_text);
        app.dirty = false;
    }

    int wl_fd = wayland_ui_fd(ui);
    bool running = true;

    while (running) {
        while (wayland_ui_prepare_read(ui) != 0) {
            wayland_ui_dispatch_pending(ui);
        }
        wayland_ui_flush(ui);

        struct pollfd fds[4];
        fds[0].fd = wl_fd;     fds[0].events = POLLIN; fds[0].revents = 0;
        fds[1].fd = tfd;       fds[1].events = POLLIN; fds[1].revents = 0;
        fds[2].fd = queue.efd; fds[2].events = POLLIN; fds[2].revents = 0;
        fds[3].fd = sig_fd;    fds[3].events = POLLIN; fds[3].revents = 0;

        int pr = poll(fds, 4, -1);
        if (pr < 0) {
            wayland_ui_cancel_read(ui);
            if (errno == EINTR) continue;
            break;
        }

        if (fds[0].revents & POLLIN) {
            wayland_ui_read_events(ui);
            wayland_ui_dispatch_pending(ui);
        } else {
            wayland_ui_cancel_read(ui);
        }

        if (fds[0].revents & (POLLERR | POLLHUP)) {
            fprintf(stderr, "[kitsu] Conexión Wayland cerrada.\n");
            break;
        }

        if (fds[3].revents & POLLIN) {
            struct signalfd_siginfo si;
            while (read(sig_fd, &si, sizeof(si)) == (ssize_t)sizeof(si)) {
                if (si.ssi_signo == SIGHUP) {
                    lua_bridge_reload(lua);
                } else {
                    running = false;
                }
            }
        }

        if (fds[2].revents & POLLIN) {
            kitsu_queue_drain_efd(&queue);
            kitsu_event_t ev;
            while (kitsu_queue_pop(&queue, &ev)) {
                lua_bridge_on_event(lua, &ev);
            }
        }

        if (fds[1].revents & POLLIN) {
            uint64_t exp = 0;
            ssize_t r = read(tfd, &exp, sizeof(exp));
            (void)r;

            app.frame_idx ^= 1;
            app.dirty = true;

            uint64_t now = kitsu_now_ms();
            if (app.bubble_visible && app.bubble_expire_ms > 0 && now >= app.bubble_expire_ms) {
                app.bubble_visible = false;
                app.bubble_text[0] = '\0';
                app.bubble_expire_ms = 0;
            }
            lua_bridge_on_tick(lua, now);
        }

        if (app.dirty && wayland_ui_is_configured(ui)) {
            wayland_ui_present(ui, sprites, app.state, app.frame_idx, app.bubble_visible, app.bubble_text);
            app.dirty = false;
        }
    }

    lua_bridge_destroy(lua);
    rag_llm_stop(rag_llm);
    sensor_premid_stop(premid);
    sensor_mpris_stop(mpris);
    close(tfd);
    close(sig_fd);
    wayland_ui_destroy(ui);
    free(sprites);
    kitsu_queue_destroy(&queue);
    curl_global_cleanup();

    fprintf(stderr, "[kitsu] Salida limpia.\n");
    return 0;
}
