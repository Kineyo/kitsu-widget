#include "kitsu.h"

#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

struct sensor_mpris {
    kitsu_queue_t *queue;
    pthread_t thread;
    int stop_efd;
    _Atomic bool running;
    bool needs_rescan;
    char last_status[32];
    char last_title[256];
    char last_artist[256];
    char last_album[256];
    char last_player[64];
    char last_bus_name[128];
};

static bool contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle || !needle[0]) return false;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p != '\0'; p++) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

static void emit_mpris_if_changed(
    sensor_mpris_t *m,
    const char *status,
    const char *title,
    const char *artist,
    const char *album,
    const char *player,
    const char *bus_name
) {
    if (!status) status = "Stopped";
    if (!title) title = "";
    if (!artist) artist = "";
    if (!album) album = "";
    if (!player) player = "";
    if (!bus_name) bus_name = "";

    if (strcmp(m->last_status, status) == 0 &&
        strcmp(m->last_title, title) == 0 &&
        strcmp(m->last_artist, artist) == 0 &&
        strcmp(m->last_album, album) == 0 &&
        strcmp(m->last_player, player) == 0 &&
        strcmp(m->last_bus_name, bus_name) == 0) {
        return;
    }

    snprintf(m->last_status, sizeof(m->last_status), "%s", status);
    snprintf(m->last_title, sizeof(m->last_title), "%s", title);
    snprintf(m->last_artist, sizeof(m->last_artist), "%s", artist);
    snprintf(m->last_album, sizeof(m->last_album), "%s", album);
    snprintf(m->last_player, sizeof(m->last_player), "%s", player);
    snprintf(m->last_bus_name, sizeof(m->last_bus_name), "%s", bus_name);

    kitsu_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = EVT_MPRIS;
    snprintf(ev.data.mpris.status, sizeof(ev.data.mpris.status), "%s", status);
    snprintf(ev.data.mpris.title, sizeof(ev.data.mpris.title), "%s", title);
    snprintf(ev.data.mpris.artist, sizeof(ev.data.mpris.artist), "%s", artist);
    snprintf(ev.data.mpris.album, sizeof(ev.data.mpris.album), "%s", album);
    snprintf(ev.data.mpris.player, sizeof(ev.data.mpris.player), "%s", player);
    snprintf(ev.data.mpris.bus_name, sizeof(ev.data.mpris.bus_name), "%s", bus_name);
    kitsu_queue_push(m->queue, &ev);
}

static void parse_metadata_dict(
    sd_bus_message *msg,
    char *title, size_t title_cap,
    char *artist, size_t artist_cap,
    char *album, size_t album_cap
) {
    if (sd_bus_message_enter_container(msg, 'a', "{sv}") < 0) return;
    while (sd_bus_message_enter_container(msg, 'e', "sv") > 0) {
        const char *key = NULL;
        if (sd_bus_message_read_basic(msg, 's', &key) >= 0 && key) {
            if (strcmp(key, "xesam:title") == 0) {
                if (sd_bus_message_enter_container(msg, 'v', "s") >= 0) {
                    const char *val = NULL;
                    if (sd_bus_message_read_basic(msg, 's', &val) >= 0 && val && title_cap > 0) {
                        snprintf(title, title_cap, "%s", val);
                    }
                    sd_bus_message_exit_container(msg);
                } else {
                    sd_bus_message_skip(msg, "v");
                }
            } else if (strcmp(key, "xesam:album") == 0) {
                if (sd_bus_message_enter_container(msg, 'v', "s") >= 0) {
                    const char *val = NULL;
                    if (sd_bus_message_read_basic(msg, 's', &val) >= 0 && val && album_cap > 0) {
                        snprintf(album, album_cap, "%s", val);
                    }
                    sd_bus_message_exit_container(msg);
                } else {
                    sd_bus_message_skip(msg, "v");
                }
            } else if (strcmp(key, "xesam:artist") == 0) {
                const char *sig = NULL;
                char type = 0;
                if (sd_bus_message_peek_type(msg, &type, &sig) >= 0 && type == 'v' && sig) {
                    if (strcmp(sig, "as") == 0) {
                        if (sd_bus_message_enter_container(msg, 'v', "as") >= 0) {
                            if (sd_bus_message_enter_container(msg, 'a', "s") >= 0) {
                                const char *a0 = NULL;
                                size_t pos = 0;
                                if (artist_cap > 0) artist[0] = '\0';
                                while (sd_bus_message_read_basic(msg, 's', &a0) > 0) {
                                    if (a0 && a0[0] && artist_cap > 1) {
                                        if (pos > 0 && pos + 2 < artist_cap) {
                                            artist[pos++] = ',';
                                            artist[pos++] = ' ';
                                        }
                                        size_t n = strlen(a0);
                                        if (pos + n >= artist_cap) n = artist_cap - pos - 1;
                                        memcpy(artist + pos, a0, n);
                                        pos += n;
                                        artist[pos] = '\0';
                                    }
                                }
                                sd_bus_message_exit_container(msg);
                            }
                            sd_bus_message_exit_container(msg);
                        }
                    } else if (strcmp(sig, "s") == 0) {
                        if (sd_bus_message_enter_container(msg, 'v', "s") >= 0) {
                            const char *val = NULL;
                            if (sd_bus_message_read_basic(msg, 's', &val) >= 0 && val && artist_cap > 0) {
                                snprintf(artist, artist_cap, "%s", val);
                            }
                            sd_bus_message_exit_container(msg);
                        }
                    } else {
                        sd_bus_message_skip(msg, "v");
                    }
                } else {
                    sd_bus_message_skip(msg, "v");
                }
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

static bool query_player_props(
    sd_bus *bus, const char *dest,
    char *status, size_t status_cap,
    char *title, size_t title_cap,
    char *artist, size_t artist_cap,
    char *album, size_t album_cap,
    char *player, size_t player_cap,
    char *bus_name, size_t bus_name_cap
) {
    const char *suffix = (strncmp(dest, "org.mpris.MediaPlayer2.", 23) == 0) ? (dest + 23) : dest;
    char desktop_entry[64] = "";

    if (status_cap > 0) status[0] = '\0';
    if (title_cap > 0) title[0] = '\0';
    if (artist_cap > 0) artist[0] = '\0';
    if (album_cap > 0) album[0] = '\0';
    if (player_cap > 0) snprintf(player, player_cap, "%s", suffix);
    if (bus_name_cap > 0) snprintf(bus_name, bus_name_cap, "%s", suffix);

    sd_bus_message *root_reply = NULL;
    int rr = sd_bus_call_method(
        bus, dest, "/org/mpris/MediaPlayer2",
        "org.freedesktop.DBus.Properties", "GetAll",
        NULL, &root_reply, "s", "org.mpris.MediaPlayer2"
    );
    if (rr >= 0 && root_reply) {
        if (sd_bus_message_enter_container(root_reply, 'a', "{sv}") >= 0) {
            while (sd_bus_message_enter_container(root_reply, 'e', "sv") > 0) {
                const char *key = NULL;
                if (sd_bus_message_read_basic(root_reply, 's', &key) >= 0 && key) {
                    if (strcmp(key, "Identity") == 0) {
                        if (sd_bus_message_enter_container(root_reply, 'v', "s") >= 0) {
                            const char *id = NULL;
                            if (sd_bus_message_read_basic(root_reply, 's', &id) >= 0 && id && id[0] && player_cap > 0) {
                                snprintf(player, player_cap, "%s", id);
                            }
                            sd_bus_message_exit_container(root_reply);
                        } else {
                            sd_bus_message_skip(root_reply, "v");
                        }
                    } else if (strcmp(key, "DesktopEntry") == 0) {
                        if (sd_bus_message_enter_container(root_reply, 'v', "s") >= 0) {
                            const char *de = NULL;
                            if (sd_bus_message_read_basic(root_reply, 's', &de) >= 0 && de && de[0]) {
                                snprintf(desktop_entry, sizeof(desktop_entry), "%s", de);
                            }
                            sd_bus_message_exit_container(root_reply);
                        } else {
                            sd_bus_message_skip(root_reply, "v");
                        }
                    } else {
                        sd_bus_message_skip(root_reply, "v");
                    }
                } else {
                    sd_bus_message_skip(root_reply, "v");
                }
                sd_bus_message_exit_container(root_reply);
            }
            sd_bus_message_exit_container(root_reply);
        }
    }
    if (root_reply) sd_bus_message_unref(root_reply);

    if (desktop_entry[0] != '\0' && bus_name_cap > 0 && !contains_ci(suffix, desktop_entry)) {
        snprintf(bus_name, bus_name_cap, "%s/%s", suffix, desktop_entry);
    }

    sd_bus_message *reply = NULL;
    int r = sd_bus_call_method(
        bus, dest, "/org/mpris/MediaPlayer2",
        "org.freedesktop.DBus.Properties", "GetAll",
        NULL, &reply, "s", "org.mpris.MediaPlayer2.Player"
    );
    if (r < 0 || !reply) {
        if (reply) sd_bus_message_unref(reply);
        return false;
    }

    if (sd_bus_message_enter_container(reply, 'a', "{sv}") >= 0) {
        while (sd_bus_message_enter_container(reply, 'e', "sv") > 0) {
            const char *key = NULL;
            if (sd_bus_message_read_basic(reply, 's', &key) >= 0 && key) {
                if (strcmp(key, "PlaybackStatus") == 0) {
                    if (sd_bus_message_enter_container(reply, 'v', "s") >= 0) {
                        const char *st = NULL;
                        if (sd_bus_message_read_basic(reply, 's', &st) >= 0 && st && status_cap > 0) {
                            snprintf(status, status_cap, "%s", st);
                        }
                        sd_bus_message_exit_container(reply);
                    } else {
                        sd_bus_message_skip(reply, "v");
                    }
                } else if (strcmp(key, "Metadata") == 0) {
                    if (sd_bus_message_enter_container(reply, 'v', "a{sv}") >= 0) {
                        parse_metadata_dict(reply, title, title_cap, artist, artist_cap, album, album_cap);
                        sd_bus_message_exit_container(reply);
                    } else {
                        sd_bus_message_skip(reply, "v");
                    }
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
    return status[0] != '\0';
}

static void scan_active_players(sensor_mpris_t *m, sd_bus *bus) {
    sd_bus_message *reply = NULL;
    int r = sd_bus_call_method(
        bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
        "org.freedesktop.DBus", "ListNames",
        NULL, &reply, ""
    );
    if (r < 0 || !reply) {
        if (reply) sd_bus_message_unref(reply);
        return;
    }

    char best_status[32] = "Stopped";
    char best_title[256] = "";
    char best_artist[256] = "";
    char best_album[256] = "";
    char best_player[64] = "";
    char best_bus_name[128] = "";
    bool found_playing = false;
    bool found_any = false;

    if (sd_bus_message_enter_container(reply, 'a', "s") >= 0) {
        const char *name = NULL;
        while (sd_bus_message_read_basic(reply, 's', &name) > 0) {
            if (!name || strncmp(name, "org.mpris.MediaPlayer2.", 23) != 0) continue;
            if (contains_ci(name, "kdeconnect") || contains_ci(name, "playerctld")) continue;

            char st[32], t[256], a[256], al[256], pl[64], bn[128];
            if (query_player_props(
                    bus, name,
                    st, sizeof(st),
                    t, sizeof(t),
                    a, sizeof(a),
                    al, sizeof(al),
                    pl, sizeof(pl),
                    bn, sizeof(bn))) {
                bool is_play = (strcmp(st, "Playing") == 0);
                bool better_play = is_play && (!found_playing || (best_title[0] == '\0' && t[0] != '\0'));
                if (!found_any || better_play) {
                    snprintf(best_status, sizeof(best_status), "%s", st);
                    snprintf(best_title, sizeof(best_title), "%s", t);
                    snprintf(best_artist, sizeof(best_artist), "%s", a);
                    snprintf(best_album, sizeof(best_album), "%s", al);
                    snprintf(best_player, sizeof(best_player), "%s", pl);
                    snprintf(best_bus_name, sizeof(best_bus_name), "%s", bn);
                    found_any = true;
                    if (is_play) found_playing = true;
                }
            }
        }
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);

    if (found_any) {
        emit_mpris_if_changed(m, best_status, best_title, best_artist, best_album, best_player, best_bus_name);
    } else if (strcmp(m->last_status, "Stopped") != 0 && m->last_status[0] != '\0') {
        emit_mpris_if_changed(m, "Stopped", "", "", "", "", "");
    }
}

static int on_properties_changed(sd_bus_message *msg, void *userdata, sd_bus_error *ret_err) {
    (void)ret_err;
    sensor_mpris_t *m = userdata;
    const char *iface = NULL;
    if (sd_bus_message_read_basic(msg, 's', &iface) < 0 || !iface) return 0;
    if (strcmp(iface, "org.mpris.MediaPlayer2.Player") != 0) return 0;

    m->needs_rescan = true;
    return 0;
}

static int on_name_owner_changed(sd_bus_message *msg, void *userdata, sd_bus_error *ret_err) {
    (void)ret_err;
    sensor_mpris_t *m = userdata;
    const char *name = NULL, *old_o = NULL, *new_o = NULL;
    if (sd_bus_message_read(msg, "sss", &name, &old_o, &new_o) < 0 || !name) return 0;
    if (strncmp(name, "org.mpris.MediaPlayer2.", 23) != 0) return 0;

    m->needs_rescan = true;
    return 0;
}

static void *mpris_thread_main(void *arg) {
    sensor_mpris_t *m = arg;
    sd_bus *bus = NULL;
    if (sd_bus_open_user(&bus) < 0 || !bus) {
        fprintf(stderr, "[kitsu-mpris] WARN: No se pudo abrir D-Bus de sesión\n");
        return NULL;
    }

    /* Cap synchronous method calls to 1s so unresponsive players never stall shutdown or updates */
    sd_bus_set_method_call_timeout(bus, 1000000ULL);

    sd_bus_add_match(
        bus, NULL,
        "type='signal',interface='org.freedesktop.DBus.Properties',"
        "member='PropertiesChanged',path='/org/mpris/MediaPlayer2'",
        on_properties_changed, m
    );
    sd_bus_add_match(
        bus, NULL,
        "type='signal',interface='org.freedesktop.DBus',"
        "member='NameOwnerChanged',path='/org/freedesktop/DBus',"
        "arg0namespace='org.mpris.MediaPlayer2'",
        on_name_owner_changed, m
    );

    /* Initial one-shot check if media is already playing */
    scan_active_players(m, bus);
    fprintf(stderr, "[kitsu-mpris] Suscrito a PropertiesChanged en /org/mpris/MediaPlayer2 (event-driven)\n");

    while (atomic_load(&m->running)) {
        int r;
        while ((r = sd_bus_process(bus, NULL)) > 0) {
            if (!atomic_load(&m->running)) break;
        }
        if (r < 0 || !atomic_load(&m->running)) break;

        if (m->needs_rescan) {
            m->needs_rescan = false;
            scan_active_players(m, bus);
            if (!atomic_load(&m->running)) break;
            continue;
        }

        int bus_fd = sd_bus_get_fd(bus);
        int events = sd_bus_get_events(bus);
        if (bus_fd < 0 || events < 0) break;

        uint64_t timeout_us = UINT64_MAX;
        int tr = sd_bus_get_timeout(bus, &timeout_us);

        int timeout_ms = -1;
        if (tr >= 0 && timeout_us != UINT64_MAX) {
            uint64_t now_us = kitsu_now_ms() * 1000ULL;
            if (timeout_us <= now_us) timeout_ms = 0;
            else {
                uint64_t diff_ms = (timeout_us - now_us) / 1000ULL;
                timeout_ms = (diff_ms > 30000ULL) ? 30000 : (int)diff_ms;
            }
        }

        struct pollfd fds[2];
        fds[0].fd = bus_fd;
        fds[0].events = (short)events;
        fds[0].revents = 0;
        fds[1].fd = m->stop_efd;
        fds[1].events = POLLIN;
        fds[1].revents = 0;

        int pr = poll(fds, 2, timeout_ms);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (fds[1].revents & POLLIN) break;
    }

    sd_bus_unref(bus);
    return NULL;
}

sensor_mpris_t *sensor_mpris_start(kitsu_queue_t *q) {
    sensor_mpris_t *m = calloc(1, sizeof(*m));
    if (!m) return NULL;
    m->queue = q;
    m->stop_efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (m->stop_efd < 0) {
        free(m);
        return NULL;
    }
    atomic_store(&m->running, true);
    if (pthread_create(&m->thread, NULL, mpris_thread_main, m) != 0) {
        close(m->stop_efd);
        free(m);
        return NULL;
    }
    return m;
}

void sensor_mpris_stop(sensor_mpris_t *m) {
    if (!m) return;
    atomic_store(&m->running, false);
    uint64_t one = 1;
    ssize_t w = write(m->stop_efd, &one, sizeof(one));
    (void)w;
    pthread_join(m->thread, NULL);
    close(m->stop_efd);
    free(m);
}
