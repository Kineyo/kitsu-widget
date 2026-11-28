#include "kitsu.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

struct sensor_premid {
    kitsu_queue_t *queue;
    int listen_fd;
    int stop_efd;
    int port;
    _Atomic bool running;
    pthread_t thread;
};

static bool extract_http_header(const char *buf, const char *hdr_end, const char *name, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return false;
    out[0] = '\0';
    size_t nlen = strlen(name);
    const char *p = buf;
    while (p && p < hdr_end) {
        const char *eol = strstr(p, "\r\n");
        if (!eol || eol > hdr_end) break;
        size_t line_len = (size_t)(eol - p);
        if (line_len > nlen + 1 && strncasecmp(p, name, nlen) == 0 && p[nlen] == ':') {
            const char *val = p + nlen + 1;
            while (val < eol && (*val == ' ' || *val == '\t')) val++;
            size_t vlen = (size_t)(eol - val);
            while (vlen > 0 && (val[vlen - 1] == ' ' || val[vlen - 1] == '\t')) vlen--;
            if (vlen >= out_cap) vlen = out_cap - 1;
            memcpy(out, val, vlen);
            out[vlen] = '\0';
            return true;
        }
        p = eol + 2;
    }
    return false;
}

static bool is_allowed_origin(const char *origin) {
    if (!origin || origin[0] == '\0') return false;
    static const char *const exact_origins[] = {
        "https://music.youtube.com",
        "https://www.youtube.com",
        "https://colab.research.google.com",
        "https://www.netflix.com",
        "https://www.crunchyroll.com",
        "https://www.primevideo.com",
        "https://www.disneyplus.com",
        "https://www.twitch.tv",
        "https://github.com",
        NULL
    };
    for (int i = 0; exact_origins[i] != NULL; i++) {
        if (strcmp(origin, exact_origins[i]) == 0) return true;
    }
    if (strncmp(origin, "http://127.0.0.1", 16) == 0 ||
        strncmp(origin, "http://localhost", 16) == 0) {
        const char *rest = origin + 16;
        if (*rest == '\0') return true;
        if (*rest == ':') {
            rest++;
            if (*rest == '\0') return false;
            while (*rest >= '0' && *rest <= '9') rest++;
            return *rest == '\0';
        }
        return false;
    }
    if (strncmp(origin, "https://", 8) == 0) {
        const char *host = origin + 8;
        size_t hlen = strlen(host);
        if (strcmp(host, "animeflv.net") == 0) return true;
        if (hlen > 13 && strcmp(host + hlen - 13, ".animeflv.net") == 0) return true;
    }
    return false;
}

static void send_http_reply(int fd, const char *status, const char *allowed_origin, const char *body) {
    char resp[1280];
    char cors_hdrs[384] = "";
    if (allowed_origin && allowed_origin[0] != '\0') {
        snprintf(
            cors_hdrs, sizeof(cors_hdrs),
            "Access-Control-Allow-Origin: %s\r\n"
            "Vary: Origin\r\n"
            "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
            "Access-Control-Allow-Headers: Content-Type, X-Kitsu-Token\r\n"
            "Access-Control-Allow-Private-Network: true\r\n",
            allowed_origin
        );
    }
    int n = snprintf(
        resp, sizeof(resp),
        "HTTP/1.1 %s\r\n"
        "Content-Type: application/json\r\n"
        "%s"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n%s",
        status, cors_hdrs, strlen(body), body
    );
    if (n > 0) {
        size_t send_len = ((size_t)n < sizeof(resp)) ? (size_t)n : (sizeof(resp) - 1);
        ssize_t w = send(fd, resp, send_len, MSG_NOSIGNAL);
        (void)w;
    }
}

static void handle_client(sensor_premid_t *p, int cfd) {
    struct timeval tv = { .tv_sec = 0, .tv_usec = 500000 };
    setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    char buf[8192];
    size_t used = 0;
    const char *hdr_end = NULL;
    size_t content_len = 0;

    while (used + 1 < sizeof(buf)) {
        ssize_t r = recv(cfd, buf + used, sizeof(buf) - 1 - used, 0);
        if (r <= 0) break;
        used += (size_t)r;
        buf[used] = '\0';

        if (!hdr_end) {
            hdr_end = strstr(buf, "\r\n\r\n");
            if (hdr_end) {
                char cl_buf[32] = "";
                if (extract_http_header(buf, hdr_end, "Content-Length", cl_buf, sizeof(cl_buf))) {
                    content_len = (size_t)strtoul(cl_buf, NULL, 10);
                    if (content_len > 4096) content_len = 4096;
                }
                size_t hdr_bytes = (size_t)(hdr_end + 4 - buf);
                if (used >= hdr_bytes + content_len) break;
            }
        } else {
            size_t hdr_bytes = (size_t)(hdr_end + 4 - buf);
            if (used >= hdr_bytes + content_len) break;
        }
    }

    if (used == 0 || !hdr_end) {
        close(cfd);
        return;
    }

    char origin[256] = "";
    bool has_origin = extract_http_header(buf, hdr_end, "Origin", origin, sizeof(origin));
    const char *cors_origin = NULL;
    if (has_origin) {
        if (!is_allowed_origin(origin)) {
            send_http_reply(cfd, "403 Forbidden", NULL, "{\"ok\":false,\"error\":\"forbidden origin\"}");
            close(cfd);
            return;
        }
        cors_origin = origin;
    }

    if (strncmp(buf, "OPTIONS ", 8) == 0) {
        send_http_reply(cfd, "204 No Content", cors_origin, "");
        close(cfd);
        return;
    }

    if (strncmp(buf, "GET /health", 11) == 0) {
        send_http_reply(cfd, "200 OK", cors_origin, "{\"status\":\"ok\",\"service\":\"kitsu-premid\"}");
        close(cfd);
        return;
    }

    if (strncmp(buf, "POST ", 5) == 0) {
        const char *req_tok = getenv("KITSU_PREMID_TOKEN");
        if (req_tok && req_tok[0] != '\0') {
            char hdr_tok[256] = "";
            if (!extract_http_header(buf, hdr_end, "X-Kitsu-Token", hdr_tok, sizeof(hdr_tok)) ||
                strcmp(hdr_tok, req_tok) != 0) {
                send_http_reply(cfd, "403 Forbidden", cors_origin, "{\"ok\":false,\"error\":\"invalid token\"}");
                close(cfd);
                return;
            }
        }

        const char *body = hdr_end + 4;
        kitsu_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = EVT_PREMID;
        json_extract_string(body, "activity", ev.data.premid.activity, sizeof(ev.data.premid.activity));
        json_extract_string(body, "title", ev.data.premid.title, sizeof(ev.data.premid.title));
        json_extract_string(body, "subtitle", ev.data.premid.subtitle, sizeof(ev.data.premid.subtitle));
        json_extract_string(body, "url", ev.data.premid.url, sizeof(ev.data.premid.url));
        json_extract_string(body, "app", ev.data.premid.app, sizeof(ev.data.premid.app));

        if (ev.data.premid.title[0] != '\0') {
            if (ev.data.premid.activity[0] == '\0') {
                snprintf(ev.data.premid.activity, sizeof(ev.data.premid.activity), "web");
            }
            kitsu_queue_push(p->queue, &ev);
            send_http_reply(cfd, "200 OK", cors_origin, "{\"ok\":true}");
        } else {
            send_http_reply(cfd, "400 Bad Request", cors_origin, "{\"ok\":false,\"error\":\"missing title\"}");
        }
        close(cfd);
        return;
    }

    send_http_reply(cfd, "404 Not Found", cors_origin, "{\"ok\":false}");
    close(cfd);
}

static void *premid_thread_main(void *arg) {
    sensor_premid_t *p = arg;
    fprintf(stderr, "[kitsu-premid] Socket HTTP JSON escuchando en http://127.0.0.1:%d/event\n", p->port);

    while (atomic_load(&p->running)) {
        struct pollfd fds[2];
        fds[0].fd = p->listen_fd;
        fds[0].events = POLLIN;
        fds[0].revents = 0;
        fds[1].fd = p->stop_efd;
        fds[1].events = POLLIN;
        fds[1].revents = 0;

        int pr = poll(fds, 2, -1);
        if (pr < 0) continue;
        if (fds[1].revents & POLLIN) break;

        if (fds[0].revents & POLLIN) {
            int cfd = accept4(p->listen_fd, NULL, NULL, SOCK_CLOEXEC);
            if (cfd >= 0) {
                handle_client(p, cfd);
            }
        }
    }
    return NULL;
}

sensor_premid_t *sensor_premid_start(kitsu_queue_t *q, int port) {
    if (port <= 0) port = KITSU_PREMID_DEFAULT_PORT;

    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return NULL;

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        fprintf(stderr, "[kitsu-premid] WARN: No se pudo enlazar 127.0.0.1:%d (%s)\n", port, strerror(errno));
        close(fd);
        return NULL;
    }
    if (listen(fd, 8) != 0) {
        close(fd);
        return NULL;
    }

    sensor_premid_t *p = calloc(1, sizeof(*p));
    if (!p) {
        close(fd);
        return NULL;
    }
    p->queue = q;
    p->listen_fd = fd;
    p->port = port;
    p->stop_efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (p->stop_efd < 0) {
        close(fd);
        free(p);
        return NULL;
    }
    atomic_store(&p->running, true);

    if (pthread_create(&p->thread, NULL, premid_thread_main, p) != 0) {
        close(p->stop_efd);
        close(fd);
        free(p);
        return NULL;
    }
    return p;
}

void sensor_premid_stop(sensor_premid_t *p) {
    if (!p) return;
    atomic_store(&p->running, false);
    uint64_t one = 1;
    ssize_t w = write(p->stop_efd, &one, sizeof(one));
    (void)w;
    pthread_join(p->thread, NULL);
    close(p->stop_efd);
    close(p->listen_fd);
    free(p);
}
