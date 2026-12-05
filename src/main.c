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
    kitsu_mode_t mode;
    kitsu_state_t state;
    int frame_idx;
    uint64_t anim_start_ms;
    bool bubble_visible;
    char bubble_text[512];
    uint64_t bubble_expire_ms;
    bool dirty;
    /* Touch/hold lift, gravity fall & walk-back physics */
    bool is_lifted;
    bool release_pending;
    uint64_t lift_start_ms;
    float lift_y;
    bool is_falling;
    uint64_t fall_start_ms;
    uint64_t fall_dur_ms;
    int fall_from_bottom;
    float fall_from_lift_y;
    bool is_walking;
    uint64_t walk_start_ms;
    uint64_t walk_dur_ms;
    int walk_from_right;
    bool physics_fast_timer;
    bool fps_cli_override;
    char base_dir[PATH_MAX];
    kitsu_config_t cfg;
    kitsu_queue_t *queue;
    kitsu_assets_t *assets;
    wayland_ui_t *ui;
    lua_bridge_t *lua;
    rag_llm_t *rag_llm;
    int tfd;
} app_ctx_t;

static bool parse_long_strict(const char *s, long min_v, long max_v, long *out) {
    if (!s || !s[0] || !out) return false;
    errno = 0;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0') return false;
    if (v < min_v || v > max_v) return false;
    *out = v;
    return true;
}

static uint64_t compute_fall_duration_ms(int from_bottom) {
    int drop_dist = abs(from_bottom - 20);
    uint64_t dur = 550ULL + (uint64_t)drop_dist;
    if (dur < 550ULL) dur = 550ULL;
    if (dur > 900ULL) dur = 900ULL;
    return dur;
}

static void mode_metrics(const app_ctx_t *app, kitsu_mode_t mode, int *out_w, int *out_h, int *out_ms) {
    if (mode == MODE_ASSISTANT) {
        int fps = KITSU_ASSISTANT_DEFAULT_FPS;
        if (app) {
            if (!app->fps_cli_override && app->assets &&
                app->assets->assistant_anim_fps >= 5 && app->assets->assistant_anim_fps <= 60) {
                fps = app->assets->assistant_anim_fps;
            } else if (app->cfg.assistant_fps >= 5 && app->cfg.assistant_fps <= 60) {
                fps = app->cfg.assistant_fps;
            }
        }
        *out_w = KITSU_ASSISTANT_SURFACE_W;
        *out_h = KITSU_ASSISTANT_SURFACE_H;
        *out_ms = 1000 / fps;
    } else {
        *out_w = KITSU_WIDGET_SURFACE_W;
        *out_h = KITSU_WIDGET_SURFACE_H;
        *out_ms = KITSU_WIDGET_FRAME_MS;
    }
}

static void configure_timer(int tfd, int interval_ms) {
    if (tfd < 0) return;
    if (interval_ms < 16) interval_ms = 16;
    long sec = interval_ms / 1000;
    long nsec = (long)(interval_ms % 1000) * 1000000L;
    struct itimerspec its = {
        .it_interval = { .tv_sec = sec, .tv_nsec = nsec },
        .it_value    = { .tv_sec = sec, .tv_nsec = nsec },
    };
    timerfd_settime(tfd, 0, &its, NULL);
}

static kitsu_mode_t apply_mode(app_ctx_t *app, kitsu_mode_t new_mode, bool persist, bool notify_lua) {
    bool changed = (app->mode != new_mode);
    app->mode = new_mode;
    app->anim_start_ms = kitsu_now_ms();
    app->dirty = true;

    if (persist) {
        app->cfg.mode = new_mode;
        kitsu_config_save(&app->cfg);
    }

    int w = 0, h = 0, ms = 0;
    mode_metrics(app, new_mode, &w, &h, &ms);
    if (app->ui) {
        wayland_ui_resize(app->ui, w, h);
    }
    if (app->tfd >= 0) {
        app->physics_fast_timer = false;
        configure_timer(app->tfd, ms);
    }

    if (changed) {
        fprintf(stderr, "[kitsu] Modo activo: %s (%dx%d @ %dms)\n",
                kitsu_mode_name(new_mode), w, h, ms);
        if (notify_lua && app->lua) {
            lua_bridge_on_mode_change(app->lua, new_mode);
        }
    }
    return app->mode;
}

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
    if (!app || !job) return;
    if (!app->rag_llm) {
        if (app->queue) {
            kitsu_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = EVT_AI_RESULT;
            ev.data.ai.job_id = job->job_id;
            ev.data.ai.ok = false;
            snprintf(ev.data.ai.error, sizeof(ev.data.ai.error), "%s", "motor LLM no inicializado");
            kitsu_queue_push_priority(app->queue, &ev);
        }
        return;
    }
    rag_llm_submit(app->rag_llm, job);
}

static kitsu_mode_t host_get_mode(void *ctx) {
    app_ctx_t *app = ctx;
    return app->mode;
}

static kitsu_mode_t host_set_mode(void *ctx, kitsu_mode_t mode, bool persist) {
    app_ctx_t *app = ctx;
    return apply_mode(app, mode, persist, true);
}

static void host_reload_assets(void *ctx) {
    app_ctx_t *app = ctx;
    if (!app->assets) return;
    assets_destroy(app->assets);
    assets_load_all(app->assets, app->base_dir, &app->cfg);
    app->dirty = true;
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

static void print_usage(const char *prog) {
    printf(
        "Uso: %s [opciones]\n"
        "\n"
        "Opciones:\n"
        "  -m, --mode <widget|assistant>   Selecciona modo compacto (widget) o personaje PNG animado (assistant)\n"
        "      --assistant-dir <ruta>      Directorio con secuencias PNG / spritesheets del asistente\n"
        "      --fps <5..60>               FPS de animacion en modo assistant (por defecto 20)\n"
        "  -h, --help                      Muestra esta ayuda\n"
        "\n"
        "Variables de entorno:\n"
        "  KITSU_MODE=widget|assistant     Modo inicial (si no se pasa --mode)\n"
        "  KITSU_ASSISTANT_DIR=<ruta>      Ruta prioritaria de assets PNG del asistente\n"
        "\n"
        "Control en ejecucion:\n"
        "  Clic central en el personaje    Alterna entre modo widget y modo assistant (persiste en config.json)\n"
        "  kill -USR1 <pid>                Alterna entre modo widget y modo assistant en caliente\n"
        "  kill -HUP <pid>                 Recarga assets PNG y lua/brain.lua en caliente\n",
        prog ? prog : "kitsu-widget"
    );
}

int main(int argc, char **argv) {
    bool has_cli_mode = false;
    kitsu_mode_t cli_mode = MODE_WIDGET;
    const char *cli_dir = NULL;
    int cli_fps = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (strcmp(arg, "--mode") == 0 || strcmp(arg, "-m") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "[kitsu] ERROR: %s requiere un valor (widget|assistant)\n", arg);
                return 2;
            }
            cli_mode = kitsu_mode_from_name(argv[++i]);
            has_cli_mode = true;
        } else if (strncmp(arg, "--mode=", 7) == 0) {
            cli_mode = kitsu_mode_from_name(arg + 7);
            has_cli_mode = true;
        } else if (strcmp(arg, "--assistant-dir") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "[kitsu] ERROR: --assistant-dir requiere una ruta\n");
                return 2;
            }
            cli_dir = argv[++i];
        } else if (strncmp(arg, "--assistant-dir=", 16) == 0) {
            cli_dir = arg + 16;
        } else if (strcmp(arg, "--fps") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "[kitsu] ERROR: --fps requiere un entero\n");
                return 2;
            }
            long parsed_fps = 0;
            if (!parse_long_strict(argv[++i], 1, 240, &parsed_fps)) {
                fprintf(stderr, "[kitsu] ERROR: --fps invalido '%s'\n", argv[i]);
                return 2;
            }
            cli_fps = (int)parsed_fps;
        } else if (strncmp(arg, "--fps=", 6) == 0) {
            long parsed_fps = 0;
            if (!parse_long_strict(arg + 6, 1, 240, &parsed_fps)) {
                fprintf(stderr, "[kitsu] ERROR: --fps invalido '%s'\n", arg + 6);
                return 2;
            }
            cli_fps = (int)parsed_fps;
        } else {
            fprintf(stderr, "[kitsu] WARN: Opcion desconocida '%s' (usa --help)\n", arg);
        }
    }

    /* Block SIGINT/SIGTERM/SIGHUP/SIGUSR1 before spawning worker threads so signalfd owns them */
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    sigaddset(&mask, SIGHUP);
    sigaddset(&mask, SIGUSR1);
    sigprocmask(SIG_BLOCK, &mask, NULL);

    int sig_fd = signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC);
    if (sig_fd < 0) {
        perror("signalfd");
        return 1;
    }

    curl_global_init(CURL_GLOBAL_DEFAULT);

    app_ctx_t app;
    memset(&app, 0, sizeof(app));
    app.tfd = -1;
    app.state = STATE_IDLE;
    app.dirty = true;
    resolve_base_dir(app.base_dir, sizeof(app.base_dir));

    kitsu_config_load(&app.cfg);
    const char *env_mode = getenv("KITSU_MODE");
    if (env_mode && env_mode[0]) {
        app.cfg.mode = kitsu_mode_from_name(env_mode);
    }
    const char *env_adir = getenv("KITSU_ASSISTANT_DIR");
    if (env_adir && env_adir[0]) {
        snprintf(app.cfg.assistant_dir, sizeof(app.cfg.assistant_dir), "%s", env_adir);
    }
    if (cli_dir && cli_dir[0]) {
        snprintf(app.cfg.assistant_dir, sizeof(app.cfg.assistant_dir), "%s", cli_dir);
    }
    if (cli_fps > 0) {
        if (cli_fps < 5) cli_fps = 5;
        if (cli_fps > 60) cli_fps = 60;
        app.cfg.assistant_fps = cli_fps;
        app.fps_cli_override = true;
    }
    app.mode = has_cli_mode ? cli_mode : app.cfg.mode;

    kitsu_queue_t queue;
    if (kitsu_queue_init(&queue) != 0) {
        fprintf(stderr, "[kitsu] ERROR: No se pudo crear eventfd\n");
        curl_global_cleanup();
        close(sig_fd);
        return 1;
    }
    app.queue = &queue;

    kitsu_assets_t *assets = calloc(1, sizeof(*assets));
    if (!assets) {
        kitsu_queue_destroy(&queue);
        curl_global_cleanup();
        close(sig_fd);
        return 1;
    }
    assets_load_all(assets, app.base_dir, &app.cfg);
    app.assets = assets;
    fprintf(stderr, "[kitsu] Widget frames precargados en RAM (%zu KB)\n",
            sizeof(assets->widget) / 1024);

    int init_w = 0, init_h = 0, init_ms = 0;
    mode_metrics(&app, app.mode, &init_w, &init_h, &init_ms);

    wayland_ui_t *ui = wayland_ui_init(&queue, init_w, init_h);
    if (!ui) {
        assets_destroy(assets);
        free(assets);
        kitsu_queue_destroy(&queue);
        curl_global_cleanup();
        close(sig_fd);
        return 1;
    }
    app.ui = ui;

    int tfd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (tfd < 0) {
        perror("timerfd_create");
        wayland_ui_destroy(ui);
        assets_destroy(assets);
        free(assets);
        kitsu_queue_destroy(&queue);
        curl_global_cleanup();
        close(sig_fd);
        return 1;
    }
    app.tfd = tfd;
    configure_timer(tfd, init_ms);

    int premid_port = KITSU_PREMID_DEFAULT_PORT;
    const char *env_port = getenv("KITSU_PREMID_PORT");
    if (env_port && env_port[0]) {
        long parsed_port = 0;
        if (parse_long_strict(env_port, 1, 65535, &parsed_port)) {
            premid_port = (int)parsed_port;
        } else {
            fprintf(stderr, "[kitsu] WARN: KITSU_PREMID_PORT invalido '%s', usando %d\n",
                    env_port, KITSU_PREMID_DEFAULT_PORT);
        }
    }

    sensor_mpris_t *mpris = sensor_mpris_start(&queue);
    sensor_premid_t *premid = sensor_premid_start(&queue, premid_port);
    rag_llm_t *rag_llm = rag_llm_start(&queue, app.base_dir);
    app.rag_llm = rag_llm;
    app.anim_start_ms = kitsu_now_ms();

    lua_host_api_t host_api = {
        .set_state = host_set_state,
        .say = host_say,
        .hide_bubble = host_hide_bubble,
        .request_ai = host_request_ai,
        .get_mode = host_get_mode,
        .set_mode = host_set_mode,
        .reload_assets = host_reload_assets,
    };

    char brain_path[PATH_MAX + 32];
    const char *env_brain = getenv("KITSU_BRAIN_LUA");
    if (env_brain && env_brain[0]) {
        snprintf(brain_path, sizeof(brain_path), "%s", env_brain);
    } else {
        snprintf(brain_path, sizeof(brain_path), "%s/lua/brain.lua", app.base_dir);
    }

    lua_bridge_t *lua = lua_bridge_init(brain_path, &host_api, &app);
    app.lua = lua;
    lua_bridge_on_init(lua);

    fprintf(stderr, "[kitsu] Modo inicial: %s (%dx%d @ %dms)\n",
            kitsu_mode_name(app.mode), init_w, init_h, init_ms);

    /* Initial frame draw */
    if (wayland_ui_is_configured(ui)) {
        if (wayland_ui_present(
                ui, app.assets, app.mode, app.state, app.frame_idx, 0,
                app.bubble_visible, app.lift_y, app.bubble_visible, app.bubble_text)) {
            app.dirty = false;
        }
    }

    int wl_fd = wayland_ui_fd(ui);
    bool running = true;
    uint64_t last_lua_tick_ms = 0;
    uint64_t last_widget_flip_ms = 0;

    while (running) {
        if (wayland_ui_is_closed(ui)) {
            fprintf(stderr, "[kitsu] Superficie layer-shell cerrada por el compositor.\n");
            break;
        }
        bool wl_fatal = false;
        while (wayland_ui_prepare_read(ui) != 0) {
            if (wayland_ui_dispatch_pending(ui) < 0) {
                fprintf(stderr, "[kitsu] Error despachando eventos Wayland (%s).\n", strerror(errno));
                wl_fatal = true;
                break;
            }
        }
        if (wl_fatal) break;

        bool wl_need_pollout = false;
        if (wayland_ui_flush(ui) < 0) {
            if (errno == EAGAIN) {
                wl_need_pollout = true;
            } else {
                wayland_ui_cancel_read(ui);
                fprintf(stderr, "[kitsu] Error enviando eventos Wayland (%s).\n", strerror(errno));
                break;
            }
        }

        struct pollfd fds[4];
        fds[0].fd = wl_fd;     fds[0].events = POLLIN | (wl_need_pollout ? POLLOUT : 0); fds[0].revents = 0;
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
            if (wayland_ui_read_events(ui) < 0) {
                if (errno != EAGAIN && errno != EINTR) {
                    fprintf(stderr, "[kitsu] Error leyendo eventos Wayland (%s).\n", strerror(errno));
                    break;
                }
            }
            if (wayland_ui_dispatch_pending(ui) < 0) {
                fprintf(stderr, "[kitsu] Error despachando eventos Wayland (%s).\n", strerror(errno));
                break;
            }
        } else {
            wayland_ui_cancel_read(ui);
        }

        if (fds[0].revents & POLLOUT) {
            if (wayland_ui_flush(ui) < 0 && errno != EAGAIN) {
                fprintf(stderr, "[kitsu] Error en flush Wayland (%s).\n", strerror(errno));
                break;
            }
        }

        if (fds[0].revents & (POLLERR | POLLHUP)) {
            fprintf(stderr, "[kitsu] Conexión Wayland cerrada.\n");
            break;
        }

        if (fds[3].revents & POLLIN) {
            struct signalfd_siginfo si;
            while (read(sig_fd, &si, sizeof(si)) == (ssize_t)sizeof(si)) {
                if (si.ssi_signo == SIGHUP) {
                    host_reload_assets(&app);
                    lua_bridge_reload(lua);
                } else if (si.ssi_signo == SIGUSR1) {
                    kitsu_mode_t toggled = (app.mode == MODE_ASSISTANT) ? MODE_WIDGET : MODE_ASSISTANT;
                    apply_mode(&app, toggled, true, true);
                } else {
                    running = false;
                }
            }
        }

        if (fds[2].revents & POLLIN) {
            kitsu_queue_drain_efd(&queue);
            kitsu_event_t ev;
            while (kitsu_queue_pop(&queue, &ev)) {
                if (ev.type == EVT_CLICK && ev.data.click.button == 1 && !ev.data.click.on_bubble) {
                    uint64_t now = kitsu_now_ms();
                    if (ev.data.click.pressed) {
                        app.is_falling = false;
                        app.is_walking = false;
                        app.is_lifted = true;
                        app.release_pending = false;
                        app.lift_start_ms = now;
                        if (app.mode == MODE_WIDGET && !app.physics_fast_timer) {
                            app.physics_fast_timer = true;
                            configure_timer(app.tfd, 50);
                        }
                        app.dirty = true;
                    } else if (app.is_lifted) {
                        if (now - app.lift_start_ms < 220ULL) {
                            app.release_pending = true;
                        } else {
                            int mr = 16, mb = 20;
                            wayland_ui_get_margins(ui, &mr, &mb);
                            app.is_lifted = false;
                            app.release_pending = false;
                            app.is_falling = true;
                            app.fall_start_ms = now;
                            app.fall_dur_ms = compute_fall_duration_ms(mb);
                            app.fall_from_bottom = mb;
                            app.fall_from_lift_y = app.lift_y;
                            app.dirty = true;
                        }
                    }
                }
                lua_bridge_on_event(lua, &ev);
            }
        }

        if (fds[1].revents & POLLIN) {
            uint64_t exp = 0;
            ssize_t r = read(tfd, &exp, sizeof(exp));
            (void)r;

            uint64_t now = kitsu_now_ms();
            if (app.mode == MODE_WIDGET) {
                if (last_widget_flip_ms == 0 || (now - last_widget_flip_ms) >= (uint64_t)KITSU_WIDGET_FRAME_MS) {
                    last_widget_flip_ms = now;
                    app.frame_idx ^= 1;
                }
            }
            app.dirty = true;

            if (app.is_lifted) {
                float p = (float)(now - app.lift_start_ms) / 140.0f;
                if (p > 1.0f) p = 1.0f;
                app.lift_y = -42.0f * (1.0f - (1.0f - p) * (1.0f - p));
                if (app.release_pending && (now - app.lift_start_ms >= 220ULL)) {
                    int mr = 16, mb = 20;
                    wayland_ui_get_margins(ui, &mr, &mb);
                    app.is_lifted = false;
                    app.release_pending = false;
                    app.is_falling = true;
                    app.fall_start_ms = now;
                    app.fall_dur_ms = compute_fall_duration_ms(mb);
                    app.fall_from_bottom = mb;
                    app.fall_from_lift_y = app.lift_y;
                }
            } else if (app.is_falling) {
                uint64_t fdur = (app.fall_dur_ms >= 550ULL) ? app.fall_dur_ms : 550ULL;
                float t = (float)(now - app.fall_start_ms) / (float)fdur;
                if (t >= 1.0f) {
                    int mr = 16, mb = 20;
                    wayland_ui_get_margins(ui, &mr, &mb);
                    app.lift_y = 0.0f;
                    app.is_falling = false;
                    int dist = abs(mr - 16);
                    if (dist <= 2) {
                        wayland_ui_set_margins(ui, 16, 20);
                        app.is_walking = false;
                    } else {
                        wayland_ui_set_margins(ui, mr, 20);
                        app.is_walking = true;
                        app.walk_start_ms = now;
                        app.walk_from_right = mr;
                        uint64_t dur = (uint64_t)dist * 10ULL;
                        if (dur < 1000ULL) dur = 1000ULL;
                        if (dur > 5500ULL) dur = 5500ULL;
                        app.walk_dur_ms = dur;
                    }
                } else {
                    float g = t * t;
                    int mr = 16, mb = 20;
                    wayland_ui_get_margins(ui, &mr, &mb);
                    int new_b = app.fall_from_bottom + (int)((20 - app.fall_from_bottom) * g);
                    if (new_b != mb) wayland_ui_set_margins(ui, mr, new_b);
                    app.lift_y = app.fall_from_lift_y * (1.0f - g);
                }
            } else if (app.is_walking) {
                float t = (float)(now - app.walk_start_ms) / (float)app.walk_dur_ms;
                if (t >= 1.0f) {
                    wayland_ui_set_margins(ui, 16, 20);
                    app.is_walking = false;
                } else {
                    int new_r = app.walk_from_right + (int)((16 - app.walk_from_right) * t);
                    wayland_ui_set_margins(ui, new_r, 20);
                }
            }

            if (app.bubble_visible && app.bubble_expire_ms > 0 && now >= app.bubble_expire_ms) {
                app.bubble_visible = false;
                app.bubble_text[0] = '\0';
                app.bubble_expire_ms = 0;
            }

            if (app.mode == MODE_WIDGET && app.physics_fast_timer &&
                !app.is_lifted && !app.is_falling && !app.is_walking) {
                app.physics_fast_timer = false;
                configure_timer(app.tfd, KITSU_WIDGET_FRAME_MS);
            }

            if (app.mode == MODE_WIDGET && !app.physics_fast_timer) {
                last_lua_tick_ms = now;
                lua_bridge_on_tick(lua, now);
            } else if (last_lua_tick_ms == 0 || (now - last_lua_tick_ms) >= 250ULL) {
                last_lua_tick_ms = now;
                lua_bridge_on_tick(lua, now);
            }
        }

        if (app.dirty && wayland_ui_is_configured(ui)) {
            uint64_t anim_time_ms = kitsu_now_ms() - app.anim_start_ms;
            kitsu_state_t eff_state = app.state;
            if (app.is_lifted) eff_state = STATE_DRAGGED;
            else if (app.is_falling) eff_state = STATE_FALLING;
            else if (app.is_walking) eff_state = STATE_WALKING;
            bool eff_talking = app.bubble_visible && !app.is_lifted && !app.is_falling && !app.is_walking;
            if (wayland_ui_present(
                    ui, app.assets, app.mode, eff_state, app.frame_idx,
                    anim_time_ms, eff_talking, app.lift_y, app.bubble_visible, app.bubble_text)) {
                app.dirty = false;
            }
        }
    }

    lua_bridge_destroy(lua);
    rag_llm_stop(rag_llm);
    sensor_premid_stop(premid);
    sensor_mpris_stop(mpris);
    close(tfd);
    close(sig_fd);
    wayland_ui_destroy(ui);
    assets_destroy(assets);
    free(assets);
    kitsu_queue_destroy(&queue);
    curl_global_cleanup();

    fprintf(stderr, "[kitsu] Salida limpia.\n");
    return 0;
}
