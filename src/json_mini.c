#include "kitsu.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

uint64_t kitsu_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

const char *kitsu_state_name(kitsu_state_t st) {
    switch (st) {
    case STATE_IDLE:          return "idle";
    case STATE_MUSIC:         return "music";
    case STATE_VIDEO:         return "video";
    case STATE_CODING:        return "coding";
    case STATE_MUSIC_CODING:  return "music_coding";
    case STATE_COLLAB_LAPTOP: return "collab_laptop";
    case STATE_COLLAB_PHONE:  return "collab_phone";
    case STATE_COLLAB_BOOK:   return "collab_book";
    case STATE_DRAGGED:       return "dragged";
    case STATE_FALLING:       return "falling";
    case STATE_WALKING:       return "walking";
    case STATE_TALKING:       return "talking";
    default:                  return "idle";
    }
}

kitsu_state_t kitsu_state_from_name(const char *name) {
    if (!name) return STATE_IDLE;
    if (strcmp(name, "idle") == 0 || strcmp(name, "idle_static") == 0) return STATE_IDLE;
    if (strcmp(name, "music") == 0)         return STATE_MUSIC;
    if (strcmp(name, "video") == 0)         return STATE_VIDEO;
    if (strcmp(name, "coding") == 0)        return STATE_CODING;
    if (strcmp(name, "music_coding") == 0)  return STATE_MUSIC_CODING;
    if (strcmp(name, "collab_laptop") == 0) return STATE_COLLAB_LAPTOP;
    if (strcmp(name, "collab_phone") == 0)  return STATE_COLLAB_PHONE;
    if (strcmp(name, "collab_book") == 0)   return STATE_COLLAB_BOOK;
    if (strcmp(name, "dragged") == 0)       return STATE_DRAGGED;
    if (strcmp(name, "falling") == 0)       return STATE_FALLING;
    if (strcmp(name, "walking") == 0)       return STATE_WALKING;
    if (strcmp(name, "talking") == 0 || strcmp(name, "chatting") == 0) return STATE_TALKING;
    return STATE_IDLE;
}

const char *kitsu_mode_name(kitsu_mode_t mode) {
    return (mode == MODE_ASSISTANT) ? "assistant" : "widget";
}

kitsu_mode_t kitsu_mode_from_name(const char *name) {
    if (!name || !name[0]) return MODE_WIDGET;
    if (strcasecmp(name, "assistant") == 0 ||
        strcasecmp(name, "asistente") == 0 ||
        strcasecmp(name, "png") == 0 ||
        strcasecmp(name, "mascot") == 0) {
        return MODE_ASSISTANT;
    }
    return MODE_WIDGET;
}

int kitsu_queue_init(kitsu_queue_t *q) {
    memset(q, 0, sizeof(*q));
    q->efd = -1;
    if (pthread_mutex_init(&q->mu, NULL) != 0) {
        return -1;
    }
    q->efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (q->efd < 0) {
        pthread_mutex_destroy(&q->mu);
        return -1;
    }
    return 0;
}

void kitsu_queue_destroy(kitsu_queue_t *q) {
    if (q->efd >= 0) {
        close(q->efd);
        q->efd = -1;
    }
    pthread_mutex_destroy(&q->mu);
}

bool kitsu_queue_push(kitsu_queue_t *q, const kitsu_event_t *ev) {
    if (!q || !ev) return false;
    bool pushed = false;
    int efd = -1;
    pthread_mutex_lock(&q->mu);
    if (q->count < KITSU_QUEUE_CAP) {
        q->items[q->tail] = *ev;
        q->tail = (q->tail + 1) % KITSU_QUEUE_CAP;
        q->count++;
        pushed = true;
        efd = q->efd;
    }
    pthread_mutex_unlock(&q->mu);

    if (pushed && efd >= 0) {
        uint64_t one = 1;
        ssize_t w = write(efd, &one, sizeof(one));
        (void)w;
    }
    return pushed;
}

bool kitsu_queue_push_priority(kitsu_queue_t *q, const kitsu_event_t *ev) {
    if (!q || !ev) return false;
    int efd = -1;
    pthread_mutex_lock(&q->mu);
    if (q->count < KITSU_QUEUE_CAP) {
        q->items[q->tail] = *ev;
        q->tail = (q->tail + 1) % KITSU_QUEUE_CAP;
        q->count++;
    } else {
        /* Evict oldest non-EVT_AI_RESULT event so AI results are never dropped */
        size_t evict_off = KITSU_QUEUE_CAP;
        for (size_t i = 0; i < q->count; i++) {
            size_t idx = (q->head + i) % KITSU_QUEUE_CAP;
            if (q->items[idx].type != EVT_AI_RESULT) {
                evict_off = i;
                break;
            }
        }
        if (evict_off < q->count) {
            for (size_t i = evict_off; i + 1 < q->count; i++) {
                size_t dst = (q->head + i) % KITSU_QUEUE_CAP;
                size_t src = (q->head + i + 1) % KITSU_QUEUE_CAP;
                q->items[dst] = q->items[src];
            }
            size_t last = (q->head + q->count - 1) % KITSU_QUEUE_CAP;
            q->items[last] = *ev;
        } else {
            /* All slots are EVT_AI_RESULT: overwrite oldest */
            q->head = (q->head + 1) % KITSU_QUEUE_CAP;
            q->items[q->tail] = *ev;
            q->tail = (q->tail + 1) % KITSU_QUEUE_CAP;
        }
    }
    efd = q->efd;
    pthread_mutex_unlock(&q->mu);

    if (efd >= 0) {
        uint64_t one = 1;
        ssize_t w = write(efd, &one, sizeof(one));
        (void)w;
    }
    return true;
}

bool kitsu_queue_pop(kitsu_queue_t *q, kitsu_event_t *out) {
    if (!q || !out) return false;
    bool ok = false;
    pthread_mutex_lock(&q->mu);
    if (q->count > 0) {
        *out = q->items[q->head];
        q->head = (q->head + 1) % KITSU_QUEUE_CAP;
        q->count--;
        ok = true;
    }
    pthread_mutex_unlock(&q->mu);
    return ok;
}

void kitsu_queue_drain_efd(kitsu_queue_t *q) {
    if (!q) return;
    pthread_mutex_lock(&q->mu);
    int efd = q->efd;
    pthread_mutex_unlock(&q->mu);
    if (efd < 0) return;
    uint64_t val = 0;
    ssize_t r = read(efd, &val, sizeof(val));
    (void)r;
}

void utf8_sanitize_inplace(char *s, size_t max_bytes) {
    if (!s) return;
    if (max_bytes == 0) {
        s[0] = '\0';
        return;
    }
    size_t len = strlen(s);
    size_t limit = (max_bytes < len) ? max_bytes : len;
    size_t ri = 0;
    size_t wi = 0;

    while (ri < limit) {
        unsigned char b0 = (unsigned char)s[ri];
        if (b0 < 0x80) {
            s[wi++] = (char)b0;
            ri++;
        } else if (b0 >= 0xC2 && b0 <= 0xDF) {
            if (ri + 1 >= limit) {
                /* Truncated trailing 2-byte UTF-8 sequence */
                break;
            }
            unsigned char b1 = (unsigned char)s[ri + 1];
            if ((b1 & 0xC0) == 0x80) {
                s[wi++] = (char)b0;
                s[wi++] = (char)b1;
                ri += 2;
            } else {
                ri++;
            }
        } else if (b0 >= 0xE0 && b0 <= 0xEF) {
            if (ri + 2 >= limit) {
                /* If remaining bytes are continuation bytes, it's a truncated trailing char */
                bool tail_cont = true;
                for (size_t k = ri + 1; k < limit; k++) {
                    if (((unsigned char)s[k] & 0xC0) != 0x80) {
                        tail_cont = false;
                        break;
                    }
                }
                if (tail_cont) break;
                ri++;
                continue;
            }
            unsigned char b1 = (unsigned char)s[ri + 1];
            unsigned char b2 = (unsigned char)s[ri + 2];
            bool ok = ((b2 & 0xC0) == 0x80);
            if (b0 == 0xE0) ok = ok && (b1 >= 0xA0 && b1 <= 0xBF);
            else if (b0 == 0xED) ok = ok && (b1 >= 0x80 && b1 <= 0x9F);
            else ok = ok && ((b1 & 0xC0) == 0x80);
            if (ok) {
                s[wi++] = (char)b0;
                s[wi++] = (char)b1;
                s[wi++] = (char)b2;
                ri += 3;
            } else {
                ri++;
            }
        } else if (b0 >= 0xF0 && b0 <= 0xF4) {
            if (ri + 3 >= limit) {
                bool tail_cont = true;
                for (size_t k = ri + 1; k < limit; k++) {
                    if (((unsigned char)s[k] & 0xC0) != 0x80) {
                        tail_cont = false;
                        break;
                    }
                }
                if (tail_cont) break;
                ri++;
                continue;
            }
            unsigned char b1 = (unsigned char)s[ri + 1];
            unsigned char b2 = (unsigned char)s[ri + 2];
            unsigned char b3 = (unsigned char)s[ri + 3];
            bool ok = ((b2 & 0xC0) == 0x80) && ((b3 & 0xC0) == 0x80);
            if (b0 == 0xF0) ok = ok && (b1 >= 0x90 && b1 <= 0xBF);
            else if (b0 == 0xF4) ok = ok && (b1 >= 0x80 && b1 <= 0x8F);
            else ok = ok && ((b1 & 0xC0) == 0x80);
            if (ok) {
                s[wi++] = (char)b0;
                s[wi++] = (char)b1;
                s[wi++] = (char)b2;
                s[wi++] = (char)b3;
                ri += 4;
            } else {
                ri++;
            }
        } else {
            /* Invalid interior byte (stray continuation, overlong lead, or >0xF4) */
            ri++;
        }
    }
    s[wi] = '\0';
}

size_t json_escape(const char *src, char *dst, size_t dst_cap) {
    if (!dst || dst_cap == 0) return 0;
    if (!src) {
        dst[0] = '\0';
        return 0;
    }
    size_t di = 0;
    for (size_t si = 0; src[si] != '\0' && di + 1 < dst_cap; si++) {
        unsigned char c = (unsigned char)src[si];
        if (c == '"' || c == '\\') {
            if (di + 2 >= dst_cap) break;
            dst[di++] = '\\';
            dst[di++] = (char)c;
        } else if (c == '\n') {
            if (di + 2 >= dst_cap) break;
            dst[di++] = '\\';
            dst[di++] = 'n';
        } else if (c == '\r') {
            if (di + 2 >= dst_cap) break;
            dst[di++] = '\\';
            dst[di++] = 'r';
        } else if (c == '\t') {
            if (di + 2 >= dst_cap) break;
            dst[di++] = '\\';
            dst[di++] = 't';
        } else if (c < 0x20) {
            if (di + 6 >= dst_cap) break;
            snprintf(dst + di, dst_cap - di, "\\u%04x", (unsigned)c);
            di += 6;
        } else {
            dst[di++] = (char)c;
        }
    }
    dst[di] = '\0';
    utf8_sanitize_inplace(dst, dst_cap - 1);
    return strlen(dst);
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static size_t append_utf8(uint32_t cp, char *out, size_t cap, size_t pos) {
    if (cp < 0x80) {
        if (pos + 1 < cap) out[pos++] = (char)cp;
    } else if (cp < 0x800) {
        if (pos + 2 < cap) {
            out[pos++] = (char)(0xC0 | (cp >> 6));
            out[pos++] = (char)(0x80 | (cp & 0x3F));
        }
    } else if (cp < 0x10000) {
        if (pos + 3 < cap) {
            out[pos++] = (char)(0xE0 | (cp >> 12));
            out[pos++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            out[pos++] = (char)(0x80 | (cp & 0x3F));
        }
    } else if (cp <= 0x10FFFF) {
        if (pos + 4 < cap) {
            out[pos++] = (char)(0xF0 | (cp >> 18));
            out[pos++] = (char)(0x80 | ((cp >> 12) & 0x3F));
            out[pos++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            out[pos++] = (char)(0x80 | (cp & 0x3F));
        }
    }
    return pos;
}

static const char *decode_json_string_at(const char *p, char *out, size_t out_cap) {
    /* p points right after opening '"' */
    size_t di = 0;
    while (*p != '\0') {
        if (*p == '"') {
            out[di] = '\0';
            if (out_cap > 0) utf8_sanitize_inplace(out, out_cap - 1);
            return p + 1;
        }
        if (*p == '\\') {
            p++;
            if (*p == '\0') break;
            switch (*p) {
            case '"':  if (di + 1 < out_cap) out[di++] = '"'; p++; break;
            case '\\': if (di + 1 < out_cap) out[di++] = '\\'; p++; break;
            case '/':  if (di + 1 < out_cap) out[di++] = '/'; p++; break;
            case 'b':  if (di + 1 < out_cap) out[di++] = '\b'; p++; break;
            case 'f':  if (di + 1 < out_cap) out[di++] = '\f'; p++; break;
            case 'n':  if (di + 1 < out_cap) out[di++] = '\n'; p++; break;
            case 'r':  if (di + 1 < out_cap) out[di++] = '\r'; p++; break;
            case 't':  if (di + 1 < out_cap) out[di++] = '\t'; p++; break;
            case 'u': {
                p++;
                int h0 = hex_val(p[0]), h1 = p[0] ? hex_val(p[1]) : -1;
                int h2 = (p[0] && p[1]) ? hex_val(p[2]) : -1;
                int h3 = (p[0] && p[1] && p[2]) ? hex_val(p[3]) : -1;
                if (h0 >= 0 && h1 >= 0 && h2 >= 0 && h3 >= 0) {
                    uint32_t cp = (uint32_t)((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
                    p += 4;
                    if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
                        int l0 = hex_val(p[2]), l1 = p[2] ? hex_val(p[3]) : -1;
                        int l2 = (p[2] && p[3]) ? hex_val(p[4]) : -1;
                        int l3 = (p[2] && p[3] && p[4]) ? hex_val(p[5]) : -1;
                        if (l0 >= 0 && l1 >= 0 && l2 >= 0 && l3 >= 0) {
                            uint32_t lo = (uint32_t)((l0 << 12) | (l1 << 8) | (l2 << 4) | l3);
                            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                                p += 6;
                            }
                        }
                    }
                    di = append_utf8(cp, out, out_cap, di);
                }
                break;
            }
            default:
                if (di + 1 < out_cap) out[di++] = *p;
                p++;
                break;
            }
        } else {
            if (di + 1 < out_cap) out[di++] = *p;
            p++;
        }
    }
    out[di] = '\0';
    if (out_cap > 0) utf8_sanitize_inplace(out, out_cap - 1);
    return p;
}

static const char *skip_json_string(const char *p) {
    /* p points right after opening '"' */
    while (*p != '\0') {
        if (*p == '\\') {
            p++;
            if (*p == '\0') break;
            p++;
        } else if (*p == '"') {
            return p + 1;
        } else {
            p++;
        }
    }
    return p;
}

static const char *find_json_key(const char *json, const char *key) {
    if (!json || !key) return NULL;
    size_t klen = strlen(key);
    const char *p = json;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    bool is_root_obj = (*p == '{');
    bool is_root_container = (*p == '{' || *p == '[');
    int depth = 0;
    bool entered_root = false;
    const char *fallback = NULL;

    while (*p != '\0') {
        if (*p == '{' || *p == '[') {
            depth++;
            entered_root = true;
            p++;
        } else if (*p == '}' || *p == ']') {
            if (depth > 0) depth--;
            p++;
            if (is_root_container && entered_root && depth == 0) {
                break;
            }
        } else if (*p == '"') {
            const char *start = p + 1;
            const char *end = skip_json_string(start);
            /* Match exact key if properly terminated and no escapes inside */
            if (end > start && *(end - 1) == '"' &&
                (size_t)(end - 1 - start) == klen &&
                strncmp(start, key, klen) == 0) {
                const char *q = end;
                while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n') q++;
                if (*q == ':') {
                    q++;
                    while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n') q++;
                    if (!is_root_obj || depth == 1) {
                        return q;
                    }
                    if (!fallback) fallback = q;
                }
            }
            p = end;
        } else {
            p++;
        }
    }
    return fallback;
}

bool json_extract_string(const char *json, const char *key, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return false;
    out[0] = '\0';
    const char *val = find_json_key(json, key);
    if (!val || *val != '"') return false;
    decode_json_string_at(val + 1, out, out_cap);
    return true;
}

bool json_extract_int(const char *json, const char *key, int *out) {
    if (!out) return false;
    const char *val = find_json_key(json, key);
    if (!val) return false;
    if (*val != '-' && !isdigit((unsigned char)*val)) return false;
    if (*val == '-' && !isdigit((unsigned char)val[1])) return false;
    errno = 0;
    char *end = NULL;
    long parsed = strtol(val, &end, 10);
    if (errno != 0 || end == val || parsed < INT_MIN || parsed > INT_MAX) return false;
    if (*end != '\0' && *end != ',' && *end != '}' && *end != ']' &&
        *end != ' ' && *end != '\t' && *end != '\r' && *end != '\n') {
        return false;
    }
    *out = (int)parsed;
    return true;
}

static void clean_llm_reply(char *s) {
    /* Strip <think>...</think> pairs; handle unclosed <think> and orphan </think> */
    char *t_start = strstr(s, "<think>");
    while (t_start) {
        char *t_end = strstr(t_start + 7, "</think>");
        if (t_end) {
            t_end += 8;
            while (*t_end == ' ' || *t_end == '\n' || *t_end == '\r' || *t_end == '\t') t_end++;
            memmove(t_start, t_end, strlen(t_end) + 1);
            t_start = strstr(s, "<think>");
        } else {
            /* Check if meaningful text exists before the unclosed <think> */
            bool has_prefix = false;
            for (const char *q = s; q < t_start; q++) {
                if (*q != ' ' && *q != '\n' && *q != '\r' && *q != '\t') {
                    has_prefix = true;
                    break;
                }
            }
            if (has_prefix) {
                *t_start = '\0';
            } else {
                /* Avoid wiping entire output: strip only the <think> tag */
                char *after = t_start + 7;
                while (*after == ' ' || *after == '\n' || *after == '\r' || *after == '\t') after++;
                memmove(t_start, after, strlen(after) + 1);
            }
            break;
        }
    }

    /* Handle orphan </think> when opening <think> was absent (e.g. injected by template) */
    char *orphan_end = strstr(s, "</think>");
    if (orphan_end) {
        char *last_end = orphan_end;
        char *next_end = strstr(last_end + 8, "</think>");
        while (next_end) {
            last_end = next_end;
            next_end = strstr(last_end + 8, "</think>");
        }
        char *after = last_end + 8;
        while (*after == ' ' || *after == '\n' || *after == '\r' || *after == '\t') after++;
        if (*after != '\0') {
            memmove(s, after, strlen(after) + 1);
        } else {
            /* Nothing after </think>: remove just the tag so valid prefix isn't wiped */
            memmove(last_end, last_end + 8, strlen(last_end + 8) + 1);
        }
    }

    /* Collapse newlines/tabs to spaces */
    for (size_t i = 0; s[i] != '\0'; i++) {
        if (s[i] == '\n' || s[i] == '\r' || s[i] == '\t') s[i] = ' ';
    }

    /* Trim leading spaces and quotes */
    size_t len = strlen(s);
    size_t start = 0;
    while (start < len && (s[start] == ' ' || s[start] == '"' || s[start] == '\'')) start++;
    if (start > 0) memmove(s, s + start, len - start + 1);

    len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '"' || s[len - 1] == '\'')) {
        s[--len] = '\0';
    }
}

bool json_extract_nested_content(const char *json, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return false;
    out[0] = '\0';
    if (!json) return false;

    const char *choices = find_json_key(json, "choices");
    const char *search_from = choices ? choices : json;
    const char *message = find_json_key(search_from, "message");
    if (message) {
        if (json_extract_string(message, "content", out, out_cap)) {
            clean_llm_reply(out);
            if (out[0] != '\0') return true;
        }
        if (json_extract_string(message, "reasoning_content", out, out_cap)) {
            clean_llm_reply(out);
            if (out[0] != '\0') return true;
        }
        out[0] = '\0';
        return false;
    }
    if (json_extract_string(search_from, "content", out, out_cap)) {
        clean_llm_reply(out);
        return out[0] != '\0';
    }
    return false;
}

size_t url_encode(const char *src, char *dst, size_t dst_cap) {
    static const char hex[] = "0123456789ABCDEF";
    if (!dst || dst_cap == 0) return 0;
    if (!src) {
        dst[0] = '\0';
        return 0;
    }
    size_t di = 0;
    for (size_t si = 0; src[si] != '\0' && di + 1 < dst_cap; si++) {
        unsigned char c = (unsigned char)src[si];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            dst[di++] = (char)c;
        } else if (c == ' ') {
            if (di + 3 >= dst_cap) break;
            dst[di++] = '%';
            dst[di++] = '2';
            dst[di++] = '0';
        } else {
            if (di + 3 >= dst_cap) break;
            dst[di++] = '%';
            dst[di++] = hex[(c >> 4) & 0x0F];
            dst[di++] = hex[c & 0x0F];
        }
    }
    dst[di] = '\0';
    return di;
}

void strip_html_tags(const char *src, char *dst, size_t dst_cap) {
    if (!dst || dst_cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t di = 0;
    bool in_tag = false;
    for (size_t si = 0; src[si] != '\0' && di + 1 < dst_cap; si++) {
        char c = src[si];
        if (c == '<') {
            in_tag = true;
            continue;
        }
        if (c == '>') {
            in_tag = false;
            if (di > 0 && dst[di - 1] != ' ') dst[di++] = ' ';
            continue;
        }
        if (in_tag) continue;

        if (c == '&') {
            if (strncmp(src + si, "&amp;", 5) == 0)       { dst[di++] = '&'; si += 4; continue; }
            if (strncmp(src + si, "&quot;", 6) == 0)      { dst[di++] = '"'; si += 5; continue; }
            if (strncmp(src + si, "&#39;", 5) == 0)       { dst[di++] = '\''; si += 4; continue; }
            if (strncmp(src + si, "&lt;", 4) == 0)        { dst[di++] = '<'; si += 3; continue; }
            if (strncmp(src + si, "&gt;", 4) == 0)        { dst[di++] = '>'; si += 3; continue; }
            if (strncmp(src + si, "&nbsp;", 6) == 0)      { dst[di++] = ' '; si += 5; continue; }
        }
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c == ' ' && (di == 0 || dst[di - 1] == ' ')) continue;
        dst[di++] = c;
    }
    while (di > 0 && dst[di - 1] == ' ') di--;
    dst[di] = '\0';
    utf8_sanitize_inplace(dst, dst_cap - 1);
}

void lrc_strip_timestamps(const char *src, char *dst, size_t dst_cap, int max_lines) {
    if (!dst || dst_cap == 0) return;
    dst[0] = '\0';
    if (!src) return;

    int lines = 0;
    size_t di = 0;
    const char *p = src;
    while (*p != '\0' && lines < max_lines && di + 2 < dst_cap) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);

        /* Skip [mm:ss.xx] or [tag:val] prefixes */
        size_t off = 0;
        while (off < len && p[off] == '[') {
            const char *close = memchr(p + off, ']', len - off);
            if (!close) break;
            off = (size_t)(close - p) + 1;
        }
        while (off < len && (p[off] == ' ' || p[off] == '\t')) off++;
        size_t tlen = (off < len) ? (len - off) : 0;
        while (tlen > 0 && (p[off + tlen - 1] == '\r' || p[off + tlen - 1] == ' ')) tlen--;

        if (tlen > 0) {
            if (lines > 0) {
                if (di + 4 >= dst_cap) break;
                dst[di++] = ' ';
                dst[di++] = '/';
                dst[di++] = ' ';
            }
            size_t copy_n = tlen;
            if (di + copy_n >= dst_cap) copy_n = dst_cap - di - 1;
            memcpy(dst + di, p + off, copy_n);
            di += copy_n;
            lines++;
        }

        if (!eol) break;
        p = eol + 1;
    }
    dst[di] = '\0';
    utf8_sanitize_inplace(dst, dst_cap - 1);
}
