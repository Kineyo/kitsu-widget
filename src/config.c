#include "kitsu.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int clamp_int(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void ensure_parent_dir(const char *file_path) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", file_path);
    for (char *p = tmp + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
}

void kitsu_config_default(kitsu_config_t *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->mode = MODE_ASSISTANT;
    cfg->assistant_dir[0] = '\0';
    cfg->assistant_fps = KITSU_ASSISTANT_DEFAULT_FPS;
    cfg->assistant_max_h = 220;
}

void kitsu_config_resolve_path(char *out, size_t cap) {
    if (!out || cap == 0) return;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0]) {
        snprintf(out, cap, "%s/kitsu-widget/config.json", xdg);
        return;
    }
    const char *home = getenv("HOME");
    if (home && home[0]) {
        snprintf(out, cap, "%s/.config/kitsu-widget/config.json", home);
        return;
    }
    snprintf(out, cap, ".kitsu-widget.json");
}

static void resolve_fallback_config_path(char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0]) {
        snprintf(out, cap, "%s/kitsu/config.json", xdg);
        return;
    }
    const char *home = getenv("HOME");
    if (home && home[0]) {
        snprintf(out, cap, "%s/.config/kitsu/config.json", home);
        return;
    }
}

bool kitsu_config_load(kitsu_config_t *cfg) {
    if (!cfg) return false;
    kitsu_config_default(cfg);

    char path[512];
    kitsu_config_resolve_path(path, sizeof(path));

    FILE *f = fopen(path, "rb");
    if (!f) {
        char fb_path[512];
        resolve_fallback_config_path(fb_path, sizeof(fb_path));
        if (fb_path[0]) {
            f = fopen(fb_path, "rb");
        }
    }
    if (!f) return false;

    char buf[8192];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';

    char mode_str[64];
    if ((json_extract_string(buf, "mode", mode_str, sizeof(mode_str)) && mode_str[0] != '\0') ||
        (json_extract_string(buf, "display_mode", mode_str, sizeof(mode_str)) && mode_str[0] != '\0')) {
        cfg->mode = kitsu_mode_from_name(mode_str);
    }

    char dir_str[512];
    if (json_extract_string(buf, "assistant_dir", dir_str, sizeof(dir_str))) {
        snprintf(cfg->assistant_dir, sizeof(cfg->assistant_dir), "%s", dir_str);
    }

    int fps = 0;
    if (json_extract_int(buf, "assistant_fps", &fps)) {
        cfg->assistant_fps = clamp_int(fps, 5, 60);
    }

    int max_h = 0;
    if (json_extract_int(buf, "assistant_max_h", &max_h)) {
        cfg->assistant_max_h = clamp_int(max_h, 96, 260);
    }

    return true;
}

bool kitsu_config_save(const kitsu_config_t *cfg) {
    if (!cfg) return false;

    char path[512];
    kitsu_config_resolve_path(path, sizeof(path));
    ensure_parent_dir(path);

    char tmp_path[576];
    snprintf(tmp_path, sizeof(tmp_path), "%s.%ld.tmp", path, (long)getpid());

    char esc_dir[1024];
    json_escape(cfg->assistant_dir, esc_dir, sizeof(esc_dir));

    FILE *f = fopen(tmp_path, "wb");
    if (!f) {
        fprintf(stderr, "[kitsu-cfg] WARN: No se pudo escribir %s (%s)\n", tmp_path, strerror(errno));
        return false;
    }

    int fps = clamp_int(cfg->assistant_fps, 5, 60);
    int max_h = clamp_int(cfg->assistant_max_h, 96, 260);

    int wrote = fprintf(
        f,
        "{\n"
        "  \"mode\": \"%s\",\n"
        "  \"assistant_dir\": \"%s\",\n"
        "  \"assistant_fps\": %d,\n"
        "  \"assistant_max_h\": %d\n"
        "}\n",
        kitsu_mode_name(cfg->mode),
        esc_dir,
        fps,
        max_h
    );

    bool write_err = (wrote < 0) || (ferror(f) != 0);
    if (fclose(f) != 0 || write_err) {
        remove(tmp_path);
        return false;
    }
    if (rename(tmp_path, path) != 0) {
        remove(tmp_path);
        return false;
    }
    return true;
}
