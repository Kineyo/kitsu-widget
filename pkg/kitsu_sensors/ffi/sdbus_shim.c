#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <systemd/sd-bus.h>

typedef struct {
    sd_bus *bus;
    int needs_rescan;
} kitsu_sdbus_ctx_t;

typedef struct {
    int32_t changed;
    int64_t position_us;
    int64_t length_us;
    char status[32];
    char title[256];
    char artist[256];
    char album[256];
    char player[64];
    char bus_name[128];
    char art_url[256];
} kitsu_mpris_state_t;

static int contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle || !needle[0]) return 0;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p != '\0'; p++) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

static int matches_source_filter(const char *player, const char *bus_name, const char *filter) {
    if (!filter || !filter[0] || strcmp(filter, "auto") == 0) return 1;
    if (strcmp(filter, "spotify") == 0) {
        return contains_ci(player, "spotify") || contains_ci(bus_name, "spotify");
    }
    if (strcmp(filter, "ytmusic") == 0) {
        return contains_ci(player, "youtube") || contains_ci(bus_name, "youtube") ||
               contains_ci(player, "chromium") || contains_ci(bus_name, "chromium") ||
               contains_ci(player, "chrome") || contains_ci(bus_name, "chrome") ||
               contains_ci(player, "firefox") || contains_ci(bus_name, "firefox");
    }
    return 1;
}

static int on_props_changed(sd_bus_message *msg, void *userdata, sd_bus_error *ret_err) {
    (void)ret_err;
    kitsu_sdbus_ctx_t *ctx = (kitsu_sdbus_ctx_t *)userdata;
    const char *iface = NULL;
    if (sd_bus_message_read_basic(msg, 's', &iface) >= 0 && iface &&
        strcmp(iface, "org.mpris.MediaPlayer2.Player") == 0) {
        ctx->needs_rescan = 1;
    }
    return 0;
}

static int on_name_owner_changed(sd_bus_message *msg, void *userdata, sd_bus_error *ret_err) {
    (void)ret_err;
    kitsu_sdbus_ctx_t *ctx = (kitsu_sdbus_ctx_t *)userdata;
    const char *name = NULL, *old_o = NULL, *new_o = NULL;
    if (sd_bus_message_read(msg, "sss", &name, &old_o, &new_o) >= 0 && name &&
        strncmp(name, "org.mpris.MediaPlayer2.", 23) == 0) {
        ctx->needs_rescan = 1;
    }
    return 0;
}

uint64_t kitsu_sdbus_open(void) {
    sd_bus *bus = NULL;
    if (sd_bus_open_user(&bus) < 0 || !bus) return 0;
    sd_bus_set_method_call_timeout(bus, 1000000ULL);
    kitsu_sdbus_ctx_t *ctx = (kitsu_sdbus_ctx_t *)calloc(1, sizeof(kitsu_sdbus_ctx_t));
    if (!ctx) {
        sd_bus_unref(bus);
        return 0;
    }
    ctx->bus = bus;
    ctx->needs_rescan = 1;
    sd_bus_add_match(
        bus, NULL,
        "type='signal',interface='org.freedesktop.DBus.Properties',"
        "member='PropertiesChanged',path='/org/mpris/MediaPlayer2'",
        on_props_changed, ctx
    );
    sd_bus_add_match(
        bus, NULL,
        "type='signal',interface='org.freedesktop.DBus',"
        "member='NameOwnerChanged',path='/org/freedesktop/DBus',"
        "arg0namespace='org.mpris.MediaPlayer2'",
        on_name_owner_changed, ctx
    );
    return (uint64_t)(uintptr_t)ctx;
}

void kitsu_sdbus_close(uint64_t handle) {
    if (!handle) return;
    kitsu_sdbus_ctx_t *ctx = (kitsu_sdbus_ctx_t *)(uintptr_t)handle;
    if (ctx->bus) sd_bus_unref(ctx->bus);
    free(ctx);
}

static void parse_metadata(sd_bus_message *msg, kitsu_mpris_state_t *out) {
    if (sd_bus_message_enter_container(msg, 'a', "{sv}") < 0) return;
    while (sd_bus_message_enter_container(msg, 'e', "sv") > 0) {
        const char *key = NULL;
        if (sd_bus_message_read_basic(msg, 's', &key) >= 0 && key) {
            if (strcmp(key, "xesam:title") == 0) {
                if (sd_bus_message_enter_container(msg, 'v', "s") >= 0) {
                    const char *val = NULL;
                    if (sd_bus_message_read_basic(msg, 's', &val) >= 0 && val) {
                        snprintf(out->title, sizeof(out->title), "%s", val);
                    }
                    sd_bus_message_exit_container(msg);
                } else sd_bus_message_skip(msg, "v");
            } else if (strcmp(key, "xesam:album") == 0) {
                if (sd_bus_message_enter_container(msg, 'v', "s") >= 0) {
                    const char *val = NULL;
                    if (sd_bus_message_read_basic(msg, 's', &val) >= 0 && val) {
                        snprintf(out->album, sizeof(out->album), "%s", val);
                    }
                    sd_bus_message_exit_container(msg);
                } else sd_bus_message_skip(msg, "v");
            } else if (strcmp(key, "mpris:artUrl") == 0) {
                if (sd_bus_message_enter_container(msg, 'v', "s") >= 0) {
                    const char *val = NULL;
                    if (sd_bus_message_read_basic(msg, 's', &val) >= 0 && val) {
                        snprintf(out->art_url, sizeof(out->art_url), "%s", val);
                    }
                    sd_bus_message_exit_container(msg);
                } else sd_bus_message_skip(msg, "v");
            } else if (strcmp(key, "mpris:length") == 0) {
                char type = 0;
                const char *sig = NULL;
                if (sd_bus_message_peek_type(msg, &type, &sig) >= 0 && type == 'v' && sig) {
                    if (strcmp(sig, "x") == 0 && sd_bus_message_enter_container(msg, 'v', "x") >= 0) {
                        int64_t v = 0;
                        if (sd_bus_message_read_basic(msg, 'x', &v) >= 0) out->length_us = v;
                        sd_bus_message_exit_container(msg);
                    } else if (strcmp(sig, "t") == 0 && sd_bus_message_enter_container(msg, 'v', "t") >= 0) {
                        uint64_t v = 0;
                        if (sd_bus_message_read_basic(msg, 't', &v) >= 0) out->length_us = (int64_t)v;
                        sd_bus_message_exit_container(msg);
                    } else {
                        sd_bus_message_skip(msg, "v");
                    }
                } else sd_bus_message_skip(msg, "v");
            } else if (strcmp(key, "xesam:artist") == 0) {
                char type = 0;
                const char *sig = NULL;
                if (sd_bus_message_peek_type(msg, &type, &sig) >= 0 && type == 'v' && sig) {
                    if (strcmp(sig, "as") == 0 && sd_bus_message_enter_container(msg, 'v', "as") >= 0) {
                        if (sd_bus_message_enter_container(msg, 'a', "s") >= 0) {
                            const char *a0 = NULL;
                            size_t pos = 0;
                            out->artist[0] = '\0';
                            while (sd_bus_message_read_basic(msg, 's', &a0) > 0) {
                                if (a0 && a0[0]) {
                                    if (pos > 0 && pos + 2 < sizeof(out->artist)) {
                                        out->artist[pos++] = ',';
                                        out->artist[pos++] = ' ';
                                    }
                                    size_t n = strlen(a0);
                                    if (pos + n >= sizeof(out->artist)) n = sizeof(out->artist) - pos - 1;
                                    memcpy(out->artist + pos, a0, n);
                                    pos += n;
                                    out->artist[pos] = '\0';
                                }
                            }
                            sd_bus_message_exit_container(msg);
                        }
                        sd_bus_message_exit_container(msg);
                    } else if (strcmp(sig, "s") == 0 && sd_bus_message_enter_container(msg, 'v', "s") >= 0) {
                        const char *val = NULL;
                        if (sd_bus_message_read_basic(msg, 's', &val) >= 0 && val) {
                            snprintf(out->artist, sizeof(out->artist), "%s", val);
                        }
                        sd_bus_message_exit_container(msg);
                    } else sd_bus_message_skip(msg, "v");
                } else sd_bus_message_skip(msg, "v");
            } else {
                sd_bus_message_skip(msg, "v");
            }
        } else {
            sd_bus_message_skip(msg, "v");
        }
        sd_bus_message_exit_container(msg);
    }
    sd_bus_message_exit_container(msg);
}

static int query_player(sd_bus *bus, const char *dest, kitsu_mpris_state_t *out) {
    memset(out, 0, sizeof(*out));
    const char *suffix = (strncmp(dest, "org.mpris.MediaPlayer2.", 23) == 0) ? (dest + 23) : dest;
    snprintf(out->player, sizeof(out->player), "%s", suffix);
    snprintf(out->bus_name, sizeof(out->bus_name), "%s", dest);

    sd_bus_message *root_reply = NULL;
    if (sd_bus_call_method(bus, dest, "/org/mpris/MediaPlayer2",
            "org.freedesktop.DBus.Properties", "GetAll",
            NULL, &root_reply, "s", "org.mpris.MediaPlayer2") >= 0 && root_reply) {
        if (sd_bus_message_enter_container(root_reply, 'a', "{sv}") >= 0) {
            while (sd_bus_message_enter_container(root_reply, 'e', "sv") > 0) {
                const char *key = NULL;
                if (sd_bus_message_read_basic(root_reply, 's', &key) >= 0 && key && strcmp(key, "Identity") == 0) {
                    if (sd_bus_message_enter_container(root_reply, 'v', "s") >= 0) {
                        const char *id = NULL;
                        if (sd_bus_message_read_basic(root_reply, 's', &id) >= 0 && id && id[0]) {
                            snprintf(out->player, sizeof(out->player), "%s", id);
                        }
                        sd_bus_message_exit_container(root_reply);
                    } else sd_bus_message_skip(root_reply, "v");
                } else {
                    sd_bus_message_skip(root_reply, "v");
                }
                sd_bus_message_exit_container(root_reply);
            }
            sd_bus_message_exit_container(root_reply);
        }
    }
    if (root_reply) sd_bus_message_unref(root_reply);

    sd_bus_message *reply = NULL;
    if (sd_bus_call_method(bus, dest, "/org/mpris/MediaPlayer2",
            "org.freedesktop.DBus.Properties", "GetAll",
            NULL, &reply, "s", "org.mpris.MediaPlayer2.Player") < 0 || !reply) {
        if (reply) sd_bus_message_unref(reply);
        return 0;
    }
    if (sd_bus_message_enter_container(reply, 'a', "{sv}") >= 0) {
        while (sd_bus_message_enter_container(reply, 'e', "sv") > 0) {
            const char *key = NULL;
            if (sd_bus_message_read_basic(reply, 's', &key) >= 0 && key) {
                if (strcmp(key, "PlaybackStatus") == 0) {
                    if (sd_bus_message_enter_container(reply, 'v', "s") >= 0) {
                        const char *st = NULL;
                        if (sd_bus_message_read_basic(reply, 's', &st) >= 0 && st) {
                            snprintf(out->status, sizeof(out->status), "%s", st);
                        }
                        sd_bus_message_exit_container(reply);
                    } else sd_bus_message_skip(reply, "v");
                } else if (strcmp(key, "Position") == 0) {
                    if (sd_bus_message_enter_container(reply, 'v', "x") >= 0) {
                        int64_t pos = 0;
                        if (sd_bus_message_read_basic(reply, 'x', &pos) >= 0) out->position_us = pos;
                        sd_bus_message_exit_container(reply);
                    } else sd_bus_message_skip(reply, "v");
                } else if (strcmp(key, "Metadata") == 0) {
                    if (sd_bus_message_enter_container(reply, 'v', "a{sv}") >= 0) {
                        parse_metadata(reply, out);
                        sd_bus_message_exit_container(reply);
                    } else sd_bus_message_skip(reply, "v");
                } else {
                    sd_bus_message_skip(reply, "v");
                }
            } else {
                sd_bus_message_skip(reply, "v");
            }
            sd_bus_message_exit_container(reply);
        }
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);
    return out->status[0] != '\0';
}

int32_t kitsu_sdbus_poll(uint64_t handle, const char *source_filter, int32_t force_rescan, kitsu_mpris_state_t *out) {
    if (!handle || !out) return 0;
    kitsu_sdbus_ctx_t *ctx = (kitsu_sdbus_ctx_t *)(uintptr_t)handle;
    if (!ctx->bus) return 0;

    while (sd_bus_process(ctx->bus, NULL) > 0) {}

    if (!force_rescan && !ctx->needs_rescan) {
        out->changed = 0;
        return 1;
    }
    ctx->needs_rescan = 0;

    sd_bus_message *reply = NULL;
    if (sd_bus_call_method(ctx->bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
            "org.freedesktop.DBus", "ListNames", NULL, &reply, "") < 0 || !reply) {
        if (reply) sd_bus_message_unref(reply);
        return 0;
    }

    kitsu_mpris_state_t best;
    memset(&best, 0, sizeof(best));
    snprintf(best.status, sizeof(best.status), "Stopped");
    int found_any = 0;
    int found_playing = 0;

    if (sd_bus_message_enter_container(reply, 'a', "s") >= 0) {
        const char *name = NULL;
        while (sd_bus_message_read_basic(reply, 's', &name) > 0) {
            if (!name || strncmp(name, "org.mpris.MediaPlayer2.", 23) != 0) continue;
            if (contains_ci(name, "kdeconnect") || contains_ci(name, "playerctld")) continue;

            kitsu_mpris_state_t cand;
            if (query_player(ctx->bus, name, &cand)) {
                if (!matches_source_filter(cand.player, cand.bus_name, source_filter)) continue;
                int is_play = (strcmp(cand.status, "Playing") == 0);
                int better = is_play && (!found_playing || (best.title[0] == '\0' && cand.title[0] != '\0'));
                if (!found_any || better) {
                    best = cand;
                    found_any = 1;
                    if (is_play) found_playing = 1;
                }
            }
        }
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);

    *out = best;
    out->changed = 1;
    return 1;
}

int32_t kitsu_sdbus_cmd(uint64_t handle, const char *bus_name, const char *method) {
    if (!handle || !bus_name || !bus_name[0] || !method || !method[0]) return 0;
    kitsu_sdbus_ctx_t *ctx = (kitsu_sdbus_ctx_t *)(uintptr_t)handle;
    if (!ctx->bus) return 0;
    int r = sd_bus_call_method(
        ctx->bus, bus_name, "/org/mpris/MediaPlayer2",
        "org.mpris.MediaPlayer2.Player", method,
        NULL, NULL, ""
    );
    ctx->needs_rescan = 1;
    return r >= 0 ? 1 : 0;
}
