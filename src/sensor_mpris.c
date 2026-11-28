#include "kitsu.h"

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
    char last_status[32];
    char last_title[256];
    char last_artist[256];
};

static void emit_mpris_if_changed(
    sensor_mpris_t *m,
    const char *status,
    const char *title,
    const char *artist,
    const char *album,
    const char *player
) {
    if (!status) status = "Stopped";
    if (!title) title = "";
    if (!artist) artist = "";
    if (!album) album = "";
    if (!player) player = "MPRIS";

    if (strcmp(m->last_status, status) == 0 &&
        strcmp(m->last_title, title) == 0 &&
        strcmp(m->last_artist, artist) == 0) {
        return;
    }

    snprintf(m->last_status, sizeof(m->last_status), "%s", status);
    snprintf(m->last_title, sizeof(m->last_title), "%s", title);
    snprintf(m->last_artist, sizeof(m->last_artist), "%s", artist);

    kitsu_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = EVT_MPRIS;
    snprintf(ev.data.mpris.status, sizeof(ev.data.mpris.status), "%s", status);
    snprintf(ev.data.mpris.title, sizeof(ev.data.mpris.title), "%s", title);
    snprintf(ev.data.mpris.artist, sizeof(ev.data.mpris.artist), "%s", artist);
    snprintf(ev.data.mpris.album, sizeof(ev.data.mpris.album), "%s", album);
    snprintf(ev.data.mpris.player, sizeof(ev.data.mpris.player), "%s", player);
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
                    if (sd_bus_message_read_basic(msg, 's', &val) >= 0 && val) {
                        snprintf(title, title_cap, "%s", val);
                    }
                    sd_bus_message_exit_container(msg);
                } else {
                    sd_bus_message_skip(msg, "v");
                }
            } else if (strcmp(key, "xesam:album") == 0) {
                if (sd_bus_message_enter_container(msg, 'v', "s") >= 0) {
                    const char *val = NULL;
                    if (sd_bus_message_read_basic(msg, 's', &val) >= 0 && val) {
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
                                artist[0] = '\0';
                                while (sd_bus_message_read_basic(msg, 's', &a0) > 0) {
                                    if (a0 && a0[0]) {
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
                            if (sd_bus_message_read_basic(msg, 's', &val) >= 0 && val) {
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
    char *player, size_t player_cap
) {
    status[0] = '\0';
    title[0] = '\0';
    artist[0] = '\0';
    album[0] = '\0';
    snprintf(player, player_cap, "%s", dest);

    sd_bus_message *id_reply = NULL;
    if (sd_bus_call_method(
            bus, dest, "/org/mpris/MediaPlayer2",
            "org.freedesktop.DBus.Properties", "Get",
            NULL, &id_reply, "ss",
            "org.mpris.MediaPlayer2", "Identity") >= 0 && id_reply) {
        if (sd_bus_message_enter_container(id_reply, 'v', "s") >= 0) {
            const char *id = NULL;
            if (sd_bus_message_read_basic(id_reply, 's', &id) >= 0 && id && id[0]) {
                snprintf(player, player_cap, "%s", id);
            }
            sd_bus_message_exit_container(id_reply);
        }
        sd_bus_message_unref(id_reply);
    }

    sd_bus_message *reply = NULL;
    int r = sd_bus_call_method(
        bus, dest, "/org/mpris/MediaPlayer2",
        "org.freedesktop.DBus.Properties", "GetAll",
        NULL, &reply, "s", "org.mpris.MediaPlayer2.Player"
    );
    if (r < 0 || !reply) return false;

    if (sd_bus_message_enter_container(reply, 'a', "{sv}") >= 0) {
        while (sd_bus_message_enter_container(reply, 'e', "sv") > 0) {
            const char *key = NULL;
            if (sd_bus_message_read_basic(reply, 's', &key) >= 0 && key) {
                if (strcmp(key, "PlaybackStatus") == 0) {
                    if (sd_bus_message_enter_container(reply, 'v', "s") >= 0) {
                        const char *st = NULL;
                        if (sd_bus_message_read_basic(reply, 's', &st) >= 0 && st) {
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
    if (r < 0 || !reply) return;

    char best_status[32] = "Stopped";
    char best_title[256] = "";
    char best_artist[256] = "";
    char best_album[256] = "";
    char best_player[64] = "";
    bool found_playing = false;
    bool found_any = false;

    if (sd_bus_message_enter_container(reply, 'a', "s") >= 0) {
        const char *name = NULL;
        while (sd_bus_message_read_basic(reply, 's', &name) > 0) {
            if (!name || strncmp(name, "org.mpris.MediaPlayer2.", 23) != 0) continue;
            if (strstr(name, "kdeconnect") || strstr(name, "playerctld")) continue;

            char st[32], t[256], a[256], al[256], pl[64];
            if (query_player_props(bus, name, st, sizeof(st), t, sizeof(t), a, sizeof(a), al, sizeof(al), pl, sizeof(pl))) {
                bool is_play = (strcmp(st, "Playing") == 0);
                if (!found_any || (is_play && !found_playing)) {
                    snprintf(best_status, sizeof(best_status), "%s", st);
                    snprintf(best_title, sizeof(best_title), "%s", t);
                    snprintf(best_artist, sizeof(best_artist), "%s", a);
                    snprintf(best_album, sizeof(best_album), "%s", al);
                    snprintf(best_player, sizeof(best_player), "%s", pl);
                    found_any = true;
                    if (is_play) found_playing = true;
                }
            }
        }
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);

    if (found_any) {
        emit_mpris_if_changed(m, best_status, best_title, best_artist, best_album, best_player);
    } else if (strcmp(m->last_status, "Stopped") != 0 && m->last_status[0] != '\0') {
        emit_mpris_if_changed(m, "Stopped", "", "", "", "");
    }
}

static int on_properties_changed(sd_bus_message *msg, void *userdata, sd_bus_error *ret_err) {
    (void)ret_err;
    sensor_mpris_t *m = userdata;
    const char *iface = NULL;
    if (sd_bus_message_read_basic(msg, 's', &iface) < 0 || !iface) return 0;
    if (strcmp(iface, "org.mpris.MediaPlayer2.Player") != 0) return 0;

    const char *sender = sd_bus_message_get_sender(msg);
    sd_bus *bus = sd_bus_message_get_bus(msg);
    if (sender && bus) {
        char st[32], t[256], a[256], al[256], pl[64];
        if (query_player_props(bus, sender, st, sizeof(st), t, sizeof(t), a, sizeof(a), al, sizeof(al), pl, sizeof(pl))) {
            emit_mpris_if_changed(m, st, t, a, al, pl);
            return 0;
        }
    }
    if (bus) scan_active_players(m, bus);
    return 0;
}

static int on_name_owner_changed(sd_bus_message *msg, void *userdata, sd_bus_error *ret_err) {
    (void)ret_err;
    sensor_mpris_t *m = userdata;
    const char *name = NULL, *old_o = NULL, *new_o = NULL;
    if (sd_bus_message_read(msg, "sss", &name, &old_o, &new_o) < 0 || !name) return 0;
    if (strncmp(name, "org.mpris.MediaPlayer2.", 23) != 0) return 0;
    sd_bus *bus = sd_bus_message_get_bus(msg);
    if (bus) scan_active_players(m, bus);
    return 0;
}

static void *mpris_thread_main(void *arg) {
    sensor_mpris_t *m = arg;
    sd_bus *bus = NULL;
    if (sd_bus_open_user(&bus) < 0 || !bus) {
        fprintf(stderr, "[kitsu-mpris] WARN: No se pudo abrir D-Bus de sesión\n");
        return NULL;
    }

    sd_bus_add_match(
        bus, NULL,
        "type='signal',interface='org.freedesktop.DBus.Properties',"
        "member='PropertiesChanged',path='/org/mpris/MediaPlayer2'",
        on_properties_changed, m
    );
    sd_bus_add_match(
        bus, NULL,
        "type='signal',interface='org.freedesktop.DBus',"
        "member='NameOwnerChanged',path='/org/freedesktop/DBus'",
        on_name_owner_changed, m
    );

    /* Initial one-shot check if music is already playing */
    scan_active_players(m, bus);
    fprintf(stderr, "[kitsu-mpris] Suscrito a PropertiesChanged en /org/mpris/MediaPlayer2 (event-driven)\n");

    while (atomic_load(&m->running)) {
        int r;
        while ((r = sd_bus_process(bus, NULL)) > 0) {
            if (!atomic_load(&m->running)) break;
        }
        if (r < 0 || !atomic_load(&m->running)) break;

        int bus_fd = sd_bus_get_fd(bus);
        int events = sd_bus_get_events(bus);
        uint64_t timeout_us = 0;
        sd_bus_get_timeout(bus, &timeout_us);

        int timeout_ms = -1;
        if (timeout_us != UINT64_MAX) {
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
        if (pr < 0) continue;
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
