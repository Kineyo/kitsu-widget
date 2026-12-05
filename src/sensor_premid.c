#include "kitsu.h"

#include <arpa/inet.h>
#include <ctype.h>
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
    char auth_token[256];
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

static bool parse_strict_content_length(const char *s, size_t *out) {
    if (!s || !s[0] || !out) return false;
    size_t val = 0;
    for (const char *p = s; *p != '\0'; p++) {
        if (*p < '0' || *p > '9') return false;
        unsigned digit = (unsigned)(*p - '0');
        if (val > (SIZE_MAX - digit) / 10) return false;
        val = val * 10 + digit;
    }
    *out = val;
    return true;
}

static bool header_contains_token_ci(const char *val, const char *tok) {
    if (!val || !tok || !tok[0]) return false;
    size_t tlen = strlen(tok);
    const char *p = val;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
        const char *start = p;
        while (*p != '\0' && *p != ',' && *p != ';') p++;
        const char *end = p;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
        if ((size_t)(end - start) == tlen && strncasecmp(start, tok, tlen) == 0) {
            return true;
        }
        while (*p != '\0' && *p != ',') p++;
    }
    return false;
}

static bool decode_chunked_body(const char *src, size_t src_len, char *dst, size_t dst_cap, bool *complete) {
    if (complete) *complete = false;
    if (!src || !dst || dst_cap == 0) return false;
    dst[0] = '\0';

    size_t si = 0;
    size_t di = 0;
    while (si < src_len) {
        const char *line = src + si;
        const char *crlf = NULL;
        for (size_t k = si; k + 1 < src_len; k++) {
            if (src[k] == '\r' && src[k + 1] == '\n') {
                crlf = src + k;
                break;
            }
        }
        if (!crlf) return true; /* incomplete chunk header, need more data */

        size_t chunk_len = 0;
        bool has_hex = false;
        for (const char *p = line; p < crlf && *p != ';'; p++) {
            char c = *p;
            unsigned d;
            if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') d = 10u + (unsigned)(c - 'a');
            else if (c >= 'A' && c <= 'F') d = 10u + (unsigned)(c - 'A');
            else if (c == ' ' || c == '\t') continue;
            else return false;
            has_hex = true;
            if (chunk_len > (4096u - d) / 16u) return false;
            chunk_len = chunk_len * 16u + d;
        }
        if (!has_hex) return false;

        si = (size_t)(crlf - src) + 2;
        if (chunk_len == 0) {
            if (si + 2 <= src_len) {
                dst[di] = '\0';
                if (complete) *complete = true;
            }
            return true;
        }
        if (si + chunk_len + 2 > src_len) {
            return true; /* incomplete chunk payload */
        }
        size_t copy_n = chunk_len;
        if (di + copy_n >= dst_cap) copy_n = dst_cap - di - 1;
        if (copy_n > 0) {
            memcpy(dst + di, src + si, copy_n);
            di += copy_n;
        }
        si += chunk_len;
        if (src[si] != '\r' || src[si + 1] != '\n') return false;
        si += 2;
    }
    dst[di] = '\0';
    return true;
}

static bool match_request_route(const char *buf, const char *hdr_end, const char *method, const char *path) {
    size_t mlen = strlen(method);
    size_t plen = strlen(path);
    const char *eol = strstr(buf, "\r\n");
    if (!eol || eol > hdr_end) return false;
    size_t line_len = (size_t)(eol - buf);
    if (line_len < mlen + 1 + plen + 1) return false;
    if (strncmp(buf, method, mlen) != 0 || buf[mlen] != ' ') return false;
    const char *target = buf + mlen + 1;
    if (strncmp(target, path, plen) != 0) return false;
    char next = target[plen];
    return (next == ' ' || next == '?');
}

static bool is_allowed_origin(const char *origin) {
    if (!origin || origin[0] == '\0') return false;
    static const char *const exact_origins[] = {
        "https://music.youtube.com",
        "https://www.youtube.com",
        "https://youtube.com",
        "https://m.youtube.com",
        "https://colab.research.google.com",
        "https://colab.sandbox.google.com",
        "https://colab.google",
        "https://www.netflix.com",
        "https://netflix.com",
        "https://www.crunchyroll.com",
        "https://crunchyroll.com",
        "https://www.primevideo.com",
        "https://primevideo.com",
        "https://www.disneyplus.com",
        "https://disneyplus.com",
        "https://play.max.com",
        "https://www.hbomax.com",
        "https://www.twitch.tv",
        "https://twitch.tv",
        "https://vimeo.com",
        "https://www.vimeo.com",
        "https://kick.com",
        "https://open.spotify.com",
        "https://www.kaggle.com",
        "https://kaggle.com",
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
    char resp[1536];
    char cors_hdrs[512] = "";
    if (allowed_origin && allowed_origin[0] != '\0') {
        int cn = snprintf(
            cors_hdrs, sizeof(cors_hdrs),
            "Access-Control-Allow-Origin: %s\r\n"
            "Vary: Origin\r\n"
            "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
            "Access-Control-Allow-Headers: Content-Type, X-Kitsu-Token\r\n"
            "Access-Control-Allow-Private-Network: true\r\n",
            allowed_origin
        );
        if (cn < 0 || (size_t)cn >= sizeof(cors_hdrs)) {
            cors_hdrs[0] = '\0';
        }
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
    if (n > 0 && (size_t)n < sizeof(resp)) {
        ssize_t w = send(fd, resp, (size_t)n, MSG_NOSIGNAL);
        (void)w;
    }
}

static void handle_client(sensor_premid_t *p, int cfd) {
    struct timeval tv = { .tv_sec = 0, .tv_usec = 350000 };
    setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    char buf[8192];
    char decoded_body[4097];
    size_t used = 0;
    const char *hdr_end = NULL;
    size_t content_len = 0;
    bool has_content_len = false;
    bool is_chunked = false;
    bool bad_length = false;
    bool payload_too_large = false;
    bool chunked_complete = false;
    uint64_t deadline_ms = kitsu_now_ms() + 350ULL;

    while (used + 1 < sizeof(buf) && atomic_load(&p->running)) {
        uint64_t now_ms = kitsu_now_ms();
        if (now_ms >= deadline_ms) break;
        int wait_ms = (int)(deadline_ms - now_ms);

        struct pollfd pfds[2];
        pfds[0].fd = cfd;
        pfds[0].events = POLLIN;
        pfds[0].revents = 0;
        pfds[1].fd = p->stop_efd;
        pfds[1].events = POLLIN;
        pfds[1].revents = 0;

        int pr = poll(pfds, 2, wait_ms);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0 || (pfds[1].revents & POLLIN)) break;

        ssize_t r = recv(cfd, buf + used, sizeof(buf) - 1 - used, 0);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (r == 0) break;

        /* Reject embedded NUL bytes to keep string parsing sound */
        if (memchr(buf + used, '\0', (size_t)r) != NULL) {
            send_http_reply(cfd, "400 Bad Request", NULL, "{\"ok\":false,\"error\":\"invalid payload\"}");
            close(cfd);
            return;
        }

        used += (size_t)r;
        buf[used] = '\0';

        if (!hdr_end) {
            hdr_end = strstr(buf, "\r\n\r\n");
            if (hdr_end) {
                char te_buf[128] = "";
                if (extract_http_header(buf, hdr_end, "Transfer-Encoding", te_buf, sizeof(te_buf)) &&
                    header_contains_token_ci(te_buf, "chunked")) {
                    is_chunked = true;
                }

                char cl_buf[32] = "";
                if (extract_http_header(buf, hdr_end, "Content-Length", cl_buf, sizeof(cl_buf))) {
                    if (!parse_strict_content_length(cl_buf, &content_len)) {
                        bad_length = true;
                        break;
                    }
                    if (content_len > 4096) {
                        payload_too_large = true;
                        break;
                    }
                    has_content_len = true;
                }
            }
        }

        if (hdr_end) {
            size_t hdr_bytes = (size_t)(hdr_end + 4 - buf);
            if (is_chunked) {
                if (!decode_chunked_body(buf + hdr_bytes, used - hdr_bytes,
                                         decoded_body, sizeof(decoded_body), &chunked_complete)) {
                    bad_length = true;
                    break;
                }
                if (chunked_complete) break;
            } else if (!has_content_len || used >= hdr_bytes + content_len) {
                break;
            }
        }
    }

    if (bad_length) {
        send_http_reply(cfd, "400 Bad Request", NULL, "{\"ok\":false,\"error\":\"invalid content-length\"}");
        close(cfd);
        return;
    }
    if (payload_too_large) {
        send_http_reply(cfd, "413 Payload Too Large", NULL, "{\"ok\":false,\"error\":\"payload too large\"}");
        close(cfd);
        return;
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

    if (match_request_route(buf, hdr_end, "GET", "/health")) {
        send_http_reply(cfd, "200 OK", cors_origin, "{\"status\":\"ok\",\"service\":\"kitsu-premid\"}");
        close(cfd);
        return;
    }

    if (match_request_route(buf, hdr_end, "POST", "/event")) {
        if (p->auth_token[0] != '\0') {
            char hdr_tok[256] = "";
            if (!extract_http_header(buf, hdr_end, "X-Kitsu-Token", hdr_tok, sizeof(hdr_tok)) ||
                strcmp(hdr_tok, p->auth_token) != 0) {
                send_http_reply(cfd, "403 Forbidden", cors_origin, "{\"ok\":false,\"error\":\"invalid token\"}");
                close(cfd);
                return;
            }
        }

        const char *body = NULL;
        if (is_chunked) {
            if (!chunked_complete) {
                send_http_reply(cfd, "400 Bad Request", cors_origin, "{\"ok\":false,\"error\":\"incomplete chunked body\"}");
                close(cfd);
                return;
            }
            body = decoded_body;
        } else {
            size_t hdr_bytes = (size_t)(hdr_end + 4 - buf);
            if (has_content_len && hdr_bytes + content_len < sizeof(buf)) {
                buf[hdr_bytes + content_len] = '\0';
            }
            body = hdr_end + 4;
        }

        kitsu_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = EVT_PREMID;
        json_extract_string(body, "activity", ev.data.premid.activity, sizeof(ev.data.premid.activity));
        json_extract_string(body, "title", ev.data.premid.title, sizeof(ev.data.premid.title));
        json_extract_string(body, "subtitle", ev.data.premid.subtitle, sizeof(ev.data.premid.subtitle));
        json_extract_string(body, "url", ev.data.premid.url, sizeof(ev.data.premid.url));
        json_extract_string(body, "app", ev.data.premid.app, sizeof(ev.data.premid.app));

        bool is_clear_event = (strcasecmp(ev.data.premid.activity, "idle") == 0 ||
                               strcasecmp(ev.data.premid.activity, "paused") == 0);
        if (ev.data.premid.title[0] != '\0' || is_clear_event) {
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
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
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
    const char *env_tok = getenv("KITSU_PREMID_TOKEN");
    if (env_tok && env_tok[0] != '\0') {
        snprintf(p->auth_token, sizeof(p->auth_token), "%s", env_tok);
    }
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
