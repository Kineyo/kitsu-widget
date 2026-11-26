#include "kitsu.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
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
    bool running;
    pthread_t thread;
};

static void send_http_reply(int fd, const char *status, const char *body) {
    char resp[1024];
    int n = snprintf(
        resp, sizeof(resp),
        "HTTP/1.1 %s\r\n"
        "Content-Type: application/json\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type\r\n"
        "Access-Control-Allow-Private-Network: true\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n%s",
        status, strlen(body), body
    );
    if (n > 0) {
        ssize_t w = send(fd, resp, (size_t)n, MSG_NOSIGNAL);
        (void)w;
    }
}

static void handle_client(sensor_premid_t *p, int cfd) {
    struct timeval tv = { .tv_sec = 2, .tv_usec = 0 };
    setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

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
                /* Check Content-Length case-insensitively */
                for (const char *q = buf; q < hdr_end; q++) {
                    if (strncasecmp(q, "Content-Length:", 15) == 0) {
                        content_len = (size_t)strtoul(q + 15, NULL, 10);
                        if (content_len > 4096) content_len = 4096;
                        break;
                    }
                }
                size_t hdr_bytes = (size_t)(hdr_end + 4 - buf);
                if (used >= hdr_bytes + content_len) break;
            }
        } else {
            size_t hdr_bytes = (size_t)(hdr_end + 4 - buf);
            if (used >= hdr_bytes + content_len) break;
        }
    }

    if (used == 0) {
        close(cfd);
        return;
    }

    if (strncmp(buf, "OPTIONS ", 8) == 0) {
        send_http_reply(cfd, "204 No Content", "");
        close(cfd);
        return;
    }

    if (strncmp(buf, "GET /health", 11) == 0) {
        send_http_reply(cfd, "200 OK", "{\"status\":\"ok\",\"service\":\"kitsu-premid\"}");
        close(cfd);
        return;
    }

    if (strncmp(buf, "POST ", 5) == 0 && hdr_end) {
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
            send_http_reply(cfd, "200 OK", "{\"ok\":true}");
        } else {
            send_http_reply(cfd, "400 Bad Request", "{\"ok\":false,\"error\":\"missing title\"}");
        }
        close(cfd);
        return;
    }

    send_http_reply(cfd, "404 Not Found", "{\"ok\":false}");
    close(cfd);
}

static void *premid_thread_main(void *arg) {
    sensor_premid_t *p = arg;
    fprintf(stderr, "[kitsu-premid] Socket HTTP JSON escuchando en http://127.0.0.1:%d/event\n", p->port);

    while (p->running) {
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
            int cfd = accept(p->listen_fd, NULL, NULL);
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
    p->running = true;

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
    p->running = false;
    uint64_t one = 1;
    ssize_t w = write(p->stop_efd, &one, sizeof(one));
    (void)w;
    pthread_join(p->thread, NULL);
    close(p->stop_efd);
    close(p->listen_fd);
    free(p);
}
