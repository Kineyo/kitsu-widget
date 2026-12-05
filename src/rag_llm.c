#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "kitsu.h"

#include <ctype.h>
#include <curl/curl.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

#define RAG_CACHE_CAP   64
#define RAG_EXCERPT_MAX 600
#define RAG_TTL_SEC     86400

typedef struct {
    char key[256];
    char value[RAG_EXCERPT_MAX + 1];
    time_t ts;
} rag_cache_entry_t;

struct rag_llm {
    kitsu_queue_t *queue;
    pthread_t thread;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    bool running;
    _Atomic bool stop_requested;
    bool has_pending;
    kitsu_ai_job_t pending;

    pid_t llama_pid;
    char base_dir[512];
    char cache_dir[512];

    rag_cache_entry_t cache[RAG_CACHE_CAP];
    size_t cache_next;
    char disk_cache_path[544];
};

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} curl_buf_t;

static int curl_progress_cb(void *clientp, curl_off_t dltotal, curl_off_t dlnow,
                            curl_off_t ultotal, curl_off_t ulnow) {
    (void)dltotal; (void)dlnow; (void)ultotal; (void)ulnow;
    const rag_llm_t *r = clientp;
    if (r && atomic_load(&r->stop_requested)) {
        return 1;
    }
    return 0;
}

static size_t curl_write_cb(void *ptr, size_t size, size_t nmemb, void *userdata) {
    size_t total = size * nmemb;
    curl_buf_t *b = userdata;
    if (b->len + total + 1 > b->cap) {
        size_t avail = (b->cap > b->len + 1) ? (b->cap - b->len - 1) : 0;
        if (avail == 0) return total; /* discard excess safely */
        total = avail;
    }
    memcpy(b->data + b->len, ptr, total);
    b->len += total;
    b->data[b->len] = '\0';
    return size * nmemb;
}

static bool curl_http_get(const rag_llm_t *r, const char *url, long timeout_ms, char *out, size_t out_cap) {
    if (!url || !out || out_cap == 0) return false;
    out[0] = '\0';

    CURL *curl = curl_easy_init();
    if (!curl) return false;

    curl_buf_t buf = { .data = out, .len = 0, .cap = out_cap };
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buf);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "kitsu-widget/3.0 (Linux; Pure-C)");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 3L);
#if defined(LIBCURL_VERSION_NUM) && LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, timeout_ms);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 1200L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    if (r) {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curl_progress_cb);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, (void *)r);
    }

    CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(curl);

    return (rc == CURLE_OK && code >= 200 && code < 300 && buf.len > 0);
}

static bool curl_http_post_json(
    const rag_llm_t *r,
    const char *url,
    const char *json_body,
    long timeout_ms,
    char *out,
    size_t out_cap,
    CURLcode *out_rc,
    long *out_http_code
) {
    if (out_rc) *out_rc = CURLE_FAILED_INIT;
    if (out_http_code) *out_http_code = 0;
    if (!url || !json_body || !out || out_cap == 0) return false;
    out[0] = '\0';

    CURL *curl = curl_easy_init();
    if (!curl) return false;

    struct curl_slist *hdrs = NULL;
    hdrs = curl_slist_append(hdrs, "Content-Type: application/json");

    curl_buf_t buf = { .data = out, .len = 0, .cap = out_cap };
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdrs);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json_body);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buf);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, timeout_ms);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 1000L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    if (r) {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curl_progress_cb);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, (void *)r);
    }

    CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(hdrs);
    curl_easy_cleanup(curl);

    if (out_rc) *out_rc = rc;
    if (out_http_code) *out_http_code = code;

    return (rc == CURLE_OK && code >= 200 && code < 300 && buf.len > 0);
}

static void normalize_cache_key(const char *kind, const char *title, const char *subtitle, char *out, size_t cap) {
    char raw[600];
    snprintf(raw, sizeof(raw), "%s|%s|%s", kind ? kind : "", title ? title : "", subtitle ? subtitle : "");
    size_t di = 0;
    for (size_t i = 0; raw[i] != '\0' && di + 1 < cap; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        out[di++] = (char)tolower(c);
    }
    out[di] = '\0';
}

static void sanitize_tsv_value(const char *src, char *dst, size_t cap) {
    size_t di = 0;
    for (size_t i = 0; src && src[i] != '\0' && di + 1 < cap; i++) {
        char c = src[i];
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        dst[di++] = c;
    }
    dst[di] = '\0';
}

static void ensure_dir_recursive(const char *dir_path) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", dir_path);
    for (char *p = tmp + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0700);
}

static void cache_insert_entry(rag_llm_t *r, const char *key, const char *val, time_t ts) {
    for (size_t i = 0; i < RAG_CACHE_CAP; i++) {
        if (r->cache[i].key[0] != '\0' && strcmp(r->cache[i].key, key) == 0) {
            sanitize_tsv_value(val, r->cache[i].value, sizeof(r->cache[i].value));
            r->cache[i].ts = ts;
            return;
        }
    }
    rag_cache_entry_t *e = &r->cache[r->cache_next];
    snprintf(e->key, sizeof(e->key), "%s", key);
    sanitize_tsv_value(val, e->value, sizeof(e->value));
    e->ts = ts;
    r->cache_next = (r->cache_next + 1) % RAG_CACHE_CAP;
}

static void save_disk_cache_compact(rag_llm_t *r) {
    if (!r->disk_cache_path[0]) return;
    char tmp_path[560];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", r->disk_cache_path);
    FILE *f = fopen(tmp_path, "w");
    if (!f) return;

    time_t now = time(NULL);
    for (size_t i = 0; i < RAG_CACHE_CAP; i++) {
        if (r->cache[i].key[0] != '\0' &&
            r->cache[i].value[0] != '\0' &&
            (now - r->cache[i].ts) <= RAG_TTL_SEC) {
            fprintf(f, "%lld\t%s\t%s\n", (long long)r->cache[i].ts, r->cache[i].key, r->cache[i].value);
        }
    }
    if (fclose(f) != 0 || rename(tmp_path, r->disk_cache_path) != 0) {
        remove(tmp_path);
    }
}

static void load_disk_cache_file(rag_llm_t *r, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return;

    time_t now = time(NULL);
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        char *t1 = strchr(line, '\t');
        if (!t1) continue;
        *t1 = '\0';
        char *t2 = strchr(t1 + 1, '\t');
        if (!t2) continue;
        *t2 = '\0';
        time_t ts = (time_t)strtoll(line, NULL, 10);
        if (now - ts > RAG_TTL_SEC) continue;

        char *val = t2 + 1;
        size_t vlen = strlen(val);
        while (vlen > 0 && (val[vlen - 1] == '\n' || val[vlen - 1] == '\r')) val[--vlen] = '\0';
        utf8_sanitize_inplace(val, RAG_EXCERPT_MAX);

        cache_insert_entry(r, t1 + 1, val, ts);
    }
    fclose(f);
}

static void load_disk_cache(rag_llm_t *r) {
    const char *xdg = getenv("XDG_CACHE_HOME");
    const char *home = getenv("HOME");
    if (xdg && xdg[0]) {
        snprintf(r->cache_dir, sizeof(r->cache_dir), "%s/kitsu", xdg);
    } else if (home && home[0]) {
        snprintf(r->cache_dir, sizeof(r->cache_dir), "%s/.cache/kitsu", home);
    } else {
        return;
    }
    ensure_dir_recursive(r->cache_dir);
    snprintf(r->disk_cache_path, sizeof(r->disk_cache_path), "%.510s/rag_cache.tsv", r->cache_dir);

    FILE *check = fopen(r->disk_cache_path, "r");
    if (check) {
        fclose(check);
        load_disk_cache_file(r, r->disk_cache_path);
    } else if (home && home[0]) {
        char legacy[544];
        snprintf(legacy, sizeof(legacy), "%s/.cache/kitsu-widget/rag_cache.tsv", home);
        load_disk_cache_file(r, legacy);
    }
}

static bool cache_lookup(rag_llm_t *r, const char *key, char *out, size_t cap) {
    time_t now = time(NULL);
    for (size_t i = 0; i < RAG_CACHE_CAP; i++) {
        if (r->cache[i].key[0] != '\0' &&
            strcmp(r->cache[i].key, key) == 0 &&
            (now - r->cache[i].ts) <= RAG_TTL_SEC) {
            snprintf(out, cap, "%s", r->cache[i].value);
            return true;
        }
    }
    return false;
}

static void cache_store(rag_llm_t *r, const char *key, const char *val) {
    if (!key[0] || !val[0]) return;
    time_t now = time(NULL);
    cache_insert_entry(r, key, val, now);
    save_disk_cache_compact(r);
}

static void clean_media_query(const char *src, char *dst, size_t cap) {
    snprintf(dst, cap, "%s", src ? src : "");
    /* Strip bracketed or parenthetical noise like (Official Video) or [HD] */
    char *p = strchr(dst, '(');
    if (p && p > dst + 2) *p = '\0';
    p = strchr(dst, '[');
    if (p && p > dst + 2) *p = '\0';
    /* Strip common episode/platform suffixes */
    const char *cuts[] = {
        " - YouTube", " — YouTube", " | Netflix", " - Crunchyroll",
        " - Google Colab", " - Colaboratory", " Capítulo", " Capitulo",
        " Episodio", " Episode", " Temporada", " Season"
    };
    for (size_t i = 0; i < sizeof(cuts) / sizeof(cuts[0]); i++) {
        char *c = strstr(dst, cuts[i]);
        if (c && c > dst + 2) *c = '\0';
    }
    size_t len = strlen(dst);
    while (len > 0 && (dst[len - 1] == ' ' || dst[len - 1] == '-' || dst[len - 1] == '|')) {
        dst[--len] = '\0';
    }
}

static void fetch_rag_context(rag_llm_t *r, const kitsu_ai_job_t *job, char *out, size_t out_cap) {
    out[0] = '\0';

    char ckey[256];
    normalize_cache_key(job->kind, job->title, job->subtitle, ckey, sizeof(ckey));
    if (cache_lookup(r, ckey, out, out_cap)) {
        return;
    }

    char *resp = malloc(65536);
    if (!resp) return;

    uint64_t t0 = kitsu_now_ms();
    char clean_title[256];
    clean_media_query(job->title, clean_title, sizeof(clean_title));
    if (clean_title[0] == '\0') snprintf(clean_title, sizeof(clean_title), "%s", job->title);

    if (strcmp(job->kind, "music") == 0) {
        char enc_track[512], enc_artist[512], url[1280];
        url_encode(clean_title, enc_track, sizeof(enc_track));
        url_encode(job->subtitle, enc_artist, sizeof(enc_artist));

        bool got = false;
        if (job->subtitle[0] != '\0') {
            snprintf(url, sizeof(url),
                     "https://lrclib.net/api/get?artist_name=%s&track_name=%s",
                     enc_artist, enc_track);
            got = curl_http_get(r, url, 2500L, resp, 65536);
        }
        if (!got && (kitsu_now_ms() - t0) < 1500ULL) {
            char combined[512], enc_q[1024];
            if (job->subtitle[0]) snprintf(combined, sizeof(combined), "%s %s", job->subtitle, clean_title);
            else snprintf(combined, sizeof(combined), "%s", clean_title);
            url_encode(combined, enc_q, sizeof(enc_q));
            snprintf(url, sizeof(url), "https://lrclib.net/api/search?q=%s", enc_q);
            long rem = 2500L - (long)(kitsu_now_ms() - t0);
            if (rem < 500L) rem = 500L;
            got = curl_http_get(r, url, rem, resp, 65536);
        }
        if (got) {
            char *lyrics_buf = malloc(16384);
            if (lyrics_buf) {
                if (json_extract_string(resp, "plainLyrics", lyrics_buf, 16384) && lyrics_buf[0]) {
                    lrc_strip_timestamps(lyrics_buf, out, out_cap, 9);
                } else if (json_extract_string(resp, "syncedLyrics", lyrics_buf, 16384) && lyrics_buf[0]) {
                    lrc_strip_timestamps(lyrics_buf, out, out_cap, 9);
                }
                free(lyrics_buf);
            }
        }
    } else if (strcmp(job->kind, "series") == 0 ||
               strcmp(job->kind, "anime") == 0 ||
               strcmp(job->kind, "video") == 0) {
        char enc_q[512], url[1024];
        url_encode(clean_title, enc_q, sizeof(enc_q));
        snprintf(url, sizeof(url), "https://api.tvmaze.com/singlesearch/shows?q=%s", enc_q);
        if (curl_http_get(r, url, 2500L, resp, 65536)) {
            char raw_sum[2048];
            if (json_extract_string(resp, "summary", raw_sum, sizeof(raw_sum))) {
                strip_html_tags(raw_sum, out, out_cap);
            }
        }
        if (out[0] == '\0' && (kitsu_now_ms() - t0) < 1400ULL) {
            snprintf(url, sizeof(url), "https://es.wikipedia.org/api/rest_v1/page/summary/%s", enc_q);
            long rem = 2500L - (long)(kitsu_now_ms() - t0);
            if (rem < 500L) rem = 500L;
            if (curl_http_get(r, url, rem, resp, 65536)) {
                json_extract_string(resp, "extract", out, out_cap);
            }
        }
    } else {
        /* colab / code / web */
        char enc_q[512], url[1024];
        url_encode(clean_title, enc_q, sizeof(enc_q));
        const char *custom_base = getenv("KITSU_WEB_RAG_URL");
        if (custom_base && custom_base[0]) {
            snprintf(url, sizeof(url), "%s%s", custom_base, enc_q);
        } else {
            snprintf(url, sizeof(url),
                     "https://api.duckduckgo.com/?q=%s&format=json&no_html=1&skip_disambig=1",
                     enc_q);
        }
        if (curl_http_get(r, url, 2500L, resp, 65536)) {
            if (!json_extract_string(resp, "AbstractText", out, out_cap) || out[0] == '\0') {
                if (!json_extract_string(resp, "extract", out, out_cap) || out[0] == '\0') {
                    json_extract_string(resp, "Text", out, out_cap);
                }
            }
        }
        if (out[0] == '\0' && (!custom_base || !custom_base[0]) && (kitsu_now_ms() - t0) < 1400ULL) {
            snprintf(url, sizeof(url), "https://es.wikipedia.org/api/rest_v1/page/summary/%s", enc_q);
            long rem = 2500L - (long)(kitsu_now_ms() - t0);
            if (rem < 500L) rem = 500L;
            if (curl_http_get(r, url, rem, resp, 65536)) {
                json_extract_string(resp, "extract", out, out_cap);
            }
        }
    }

    free(resp);
    utf8_sanitize_inplace(out, (out_cap > 0 && RAG_EXCERPT_MAX < out_cap) ? RAG_EXCERPT_MAX : (out_cap > 0 ? out_cap - 1 : 0));
    if (out[0] != '\0') {
        cache_store(r, ckey, out);
    }
}

static void build_user_prompt_with_rag(const char *tmpl, const char *rag, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    if (!tmpl) {
        out[0] = '\0';
        return;
    }
    const char *placeholder = strstr(tmpl, "{{RAG}}");
    const char *rag_val = (rag && rag[0]) ? rag : "sin contexto adicional";
    if (!placeholder) {
        size_t tlen = strlen(tmpl);
        if (tlen >= out_cap) tlen = out_cap - 1;
        memcpy(out, tmpl, tlen);
        out[tlen] = '\0';
        return;
    }
    const char *suffix = placeholder + 7;
    size_t prefix_len = (size_t)(placeholder - tmpl);
    size_t suffix_len = strlen(suffix);
    size_t rag_len = strlen(rag_val);
    size_t avail = out_cap - 1;

    if (prefix_len > avail) prefix_len = avail;
    avail -= prefix_len;

    if (suffix_len > avail) suffix_len = avail;
    avail -= suffix_len;

    if (rag_len > avail) rag_len = avail;

    size_t pos = 0;
    if (prefix_len > 0) {
        memcpy(out + pos, tmpl, prefix_len);
        pos += prefix_len;
    }
    if (rag_len > 0) {
        memcpy(out + pos, rag_val, rag_len);
        pos += rag_len;
    }
    if (suffix_len > 0) {
        memcpy(out + pos, suffix, suffix_len);
        pos += suffix_len;
    }
    out[pos] = '\0';
}

static bool file_is_executable(const char *p) {
    if (!p || !p[0]) return false;
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode) && access(p, X_OK) == 0;
}

static bool file_is_valid_gguf(const char *p) {
    if (!p || !p[0]) return false;
    struct stat st;
    if (stat(p, &st) != 0 || !S_ISREG(st.st_mode)) return false;
    if (st.st_size < (off_t)(10LL * 1024LL * 1024LL)) return false;
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    char magic[4] = {0};
    ssize_t n = read(fd, magic, sizeof(magic));
    close(fd);
    return (n == 4 && memcmp(magic, "GGUF", 4) == 0);
}

static void parse_local_llm_host_port(
    const char *url,
    char *host_out, size_t host_cap,
    char *port_out, size_t port_cap
) {
    snprintf(host_out, host_cap, "127.0.0.1");
    snprintf(port_out, port_cap, "9931");
    if (!url || !url[0]) return;

    const char *default_port = "80";
    if (strncmp(url, "https://", 8) == 0) {
        default_port = "443";
    }

    const char *hp = strstr(url, "://");
    hp = hp ? (hp + 3) : url;
    const char *slash = strchr(hp, '/');
    size_t span = slash ? (size_t)(slash - hp) : strlen(hp);
    if (span == 0 || span >= host_cap) return;

    const char *colon = memchr(hp, ':', span);
    if (colon) {
        size_t hlen = (size_t)(colon - hp);
        if (hlen > 0 && hlen < host_cap) {
            memcpy(host_out, hp, hlen);
            host_out[hlen] = '\0';
        }
        char *endp = NULL;
        long p = strtol(colon + 1, &endp, 10);
        if (endp != colon + 1 && p > 0 && p < 65536) {
            snprintf(port_out, port_cap, "%ld", p);
        } else {
            snprintf(port_out, port_cap, "%s", default_port);
        }
    } else {
        memcpy(host_out, hp, span);
        host_out[span] = '\0';
        snprintf(port_out, port_cap, "%s", default_port);
    }
}

static bool probe_llama_health(const rag_llm_t *r, const char *host, const char *port) {
    char url[256], buf[256];
    snprintf(url, sizeof(url), "http://%s:%s/health", host, port);
    return curl_http_get(r, url, 450L, buf, sizeof(buf));
}

static void close_fds_from(int min_fd, int max_fd_fallback) {
#ifdef SYS_close_range
    if (syscall(SYS_close_range, (unsigned int)min_fd, ~0U, 0U) == 0) {
        return;
    }
#endif
    for (int fd = min_fd; fd < max_fd_fallback; fd++) {
        close(fd);
    }
}

static bool parse_env_int_range(const char *val, long min_v, long max_v, long *out) {
    if (!val || !val[0] || !out) return false;
    errno = 0;
    char *end = NULL;
    long v = strtol(val, &end, 10);
    if (errno != 0 || end == val || *end != '\0') return false;
    if (v < min_v || v > max_v) return false;
    *out = v;
    return true;
}

static void ensure_local_llama_server(rag_llm_t *r) {
    if (atomic_load(&r->stop_requested)) return;
    const char *no_auto = getenv("KITSU_NO_AUTO_LLAMA");
    if (no_auto && no_auto[0] == '1') return;

    const char *llm_url = getenv("KITSU_LLM_URL");
    char host_str[128], port_str[16];
    parse_local_llm_host_port(llm_url, host_str, sizeof(host_str), port_str, sizeof(port_str));

    if (llm_url && llm_url[0]) {
        if (strcmp(host_str, "127.0.0.1") != 0 && strcmp(host_str, "localhost") != 0) {
            return;
        }
        long expected_port = 9931;
        parse_env_int_range(getenv("KITSU_LLAMA_PORT"), 1, 65535, &expected_port);
        char expected_port_str[16];
        snprintf(expected_port_str, sizeof(expected_port_str), "%ld", expected_port);
        if (strcmp(port_str, expected_port_str) != 0) {
            /* Do not auto-spawn llama-server on foreign local ports (e.g. Ollama 11434) */
            return;
        }
    }

    if (r->llama_pid > 0) {
        int st = 0;
        pid_t wr = waitpid(r->llama_pid, &st, WNOHANG);
        if (wr == 0) {
            if (probe_llama_health(r, host_str, port_str)) {
                return;
            }
            for (int i = 0; i < 15 && !atomic_load(&r->stop_requested); i++) {
                if (waitpid(r->llama_pid, &st, WNOHANG) != 0) {
                    r->llama_pid = -1;
                    break;
                }
                if (probe_llama_health(r, host_str, port_str)) {
                    return;
                }
                struct timespec ts = { .tv_sec = 0, .tv_nsec = 200000000L };
                nanosleep(&ts, NULL);
            }
            if (r->llama_pid > 0) {
                return;
            }
        } else {
            r->llama_pid = -1;
        }
    }

    if (probe_llama_health(r, host_str, port_str)) {
        return;
    }

    char bin_path[640] = "";
    const char *env_bin = getenv("KITSU_LLAMA_BIN");
    char local_bin[640];
    snprintf(local_bin, sizeof(local_bin), "%s/bin/llama-server", r->base_dir);
    const char *bin_cands[4] = {
        env_bin,
        local_bin,
        "/opt/kitsu/bin/llama-server",
        "/usr/local/bin/llama-server"
    };

    for (int i = 0; i < 4; i++) {
        if (file_is_executable(bin_cands[i])) {
            snprintf(bin_path, sizeof(bin_path), "%s", bin_cands[i]);
            break;
        }
    }
    if (!bin_path[0]) {
        fprintf(stderr, "[kitsu-rag-llm] WARN: llama-server no encontrado en %s/bin/llama-server\n", r->base_dir);
        return;
    }

    char user_models_dir[512] = "";
    const char *xdg_data = getenv("XDG_DATA_HOME");
    const char *home_dir = getenv("HOME");
    if (xdg_data && xdg_data[0]) {
        snprintf(user_models_dir, sizeof(user_models_dir), "%s/kitsu/models", xdg_data);
    } else if (home_dir && home_dir[0]) {
        snprintf(user_models_dir, sizeof(user_models_dir), "%s/.local/share/kitsu/models", home_dir);
    }

    char model_path[640] = "";
    const char *env_model = getenv("KITSU_LLAMA_MODEL");
    char local_lfm3[640], local_lfm25[640], local_lfm2[640];
    char user_lfm3[640] = "", user_lfm25[640] = "", user_lfm2[640] = "";
    snprintf(local_lfm3, sizeof(local_lfm3), "%s/models/LFM3-1.7B-Q4_K_M.gguf", r->base_dir);
    snprintf(local_lfm25, sizeof(local_lfm25), "%s/models/LFM2.5-1.2B-Instruct-Q4_K_M.gguf", r->base_dir);
    snprintf(local_lfm2, sizeof(local_lfm2), "%s/models/LFM2-700M-Q4_K_M.gguf", r->base_dir);
    if (user_models_dir[0]) {
        snprintf(user_lfm3, sizeof(user_lfm3), "%s/LFM3-1.7B-Q4_K_M.gguf", user_models_dir);
        snprintf(user_lfm25, sizeof(user_lfm25), "%s/LFM2.5-1.2B-Instruct-Q4_K_M.gguf", user_models_dir);
        snprintf(user_lfm2, sizeof(user_lfm2), "%s/LFM2-700M-Q4_K_M.gguf", user_models_dir);
    }
    const char *model_cands[10] = {
        env_model,
        local_lfm3,
        "/opt/kitsu/models/LFM3-1.7B-Q4_K_M.gguf",
        user_lfm3[0] ? user_lfm3 : NULL,
        local_lfm25,
        "/opt/kitsu/models/LFM2.5-1.2B-Instruct-Q4_K_M.gguf",
        user_lfm25[0] ? user_lfm25 : NULL,
        local_lfm2,
        "/opt/kitsu/models/LFM2-700M-Q4_K_M.gguf",
        user_lfm2[0] ? user_lfm2 : NULL
    };
    for (int i = 0; i < 10; i++) {
        if (file_is_valid_gguf(model_cands[i])) {
            snprintf(model_path, sizeof(model_path), "%s", model_cands[i]);
            break;
        }
    }
    if (!model_path[0]) {
        fprintf(stderr, "[kitsu-rag-llm] WARN: Modelo GGUF valido (>=10MB) no encontrado en %s/models/ ni %s\n",
                r->base_dir, user_models_dir[0] ? user_models_dir : "~/.local/share/kitsu/models");
        return;
    }

    long threads_l = 3;
    if (parse_env_int_range(getenv("KITSU_LLAMA_THREADS"), 1, 64, &threads_l)) {
        if (threads_l > 3) threads_l = 3;
    }
    int threads = (int)threads_l;
    char thr_str[16];
    snprintf(thr_str, sizeof(thr_str), "%d", threads);

    long ctx_l = 2048;
    parse_env_int_range(getenv("KITSU_LLAMA_CTX"), 256, 8192, &ctx_l);
    char ctx_str[32];
    snprintf(ctx_str, sizeof(ctx_str), "%ld", ctx_l);

    char log_path[560] = "";
    if (r->cache_dir[0]) {
        ensure_dir_recursive(r->cache_dir);
        snprintf(log_path, sizeof(log_path), "%.510s/llama-server.log", r->cache_dir);
    }
    long max_fd_long = sysconf(_SC_OPEN_MAX);
    int max_fd = (max_fd_long > 3 && max_fd_long < 4096) ? (int)max_fd_long : 4096;

    const char *old_ld = getenv("LD_LIBRARY_PATH");
    char ld_env[2048];
    if (old_ld && old_ld[0]) {
        snprintf(ld_env, sizeof(ld_env), "LD_LIBRARY_PATH=%s/lib/native:/opt/kitsu/lib/native:%s", r->base_dir, old_ld);
    } else {
        snprintf(ld_env, sizeof(ld_env), "LD_LIBRARY_PATH=%s/lib/native:/opt/kitsu/lib/native", r->base_dir);
    }

    size_t env_cnt = 0;
    if (environ) {
        while (environ[env_cnt] != NULL) env_cnt++;
    }
    char **envp = calloc(env_cnt + 2, sizeof(char *));
    if (!envp) return;
    size_t ei = 0;
    if (environ) {
        for (size_t i = 0; environ[i] != NULL; i++) {
            if (strncmp(environ[i], "LD_LIBRARY_PATH=", 16) == 0) continue;
            envp[ei++] = environ[i];
        }
    }
    envp[ei++] = ld_env;
    envp[ei] = NULL;

    char *const argv_child[] = {
        bin_path,
        "-m", model_path,
        "--host", host_str,
        "--port", port_str,
        "-c", ctx_str,
        "-t", thr_str,
        "-tb", thr_str,
        "-b", "256",
        "-ub", "128",
        "-np", "1",
        "--reasoning", "off",
        "--reasoning-budget", "0",
        "--no-reasoning-preserve",
        "--no-warmup",
        NULL
    };

    pid_t parent_pid = getpid();
    pid_t pid = fork();
    if (pid == 0) {
        sigset_t empty;
        sigemptyset(&empty);
        sigprocmask(SIG_SETMASK, &empty, NULL);
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() != parent_pid) {
            _exit(1);
        }
        setpriority(PRIO_PROCESS, 0, 15);

        int logfd = log_path[0]
            ? open(log_path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600)
            : open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (logfd >= 0) {
            dup2(logfd, STDOUT_FILENO);
            dup2(logfd, STDERR_FILENO);
            if (logfd > STDERR_FILENO) close(logfd);
        }
        close_fds_from(3, max_fd);

        execve(bin_path, argv_child, envp);
        _exit(127);
    }
    free(envp);
    if (pid > 0) {
        r->llama_pid = pid;
        fprintf(stderr,
                "[kitsu-rag-llm] llama-server iniciado (pid=%d, model=%s, ctx=%s, threads=%d, nice=15)\n",
                (int)pid, model_path, ctx_str, threads);
        for (int i = 0; i < 100 && !atomic_load(&r->stop_requested); i++) {
            int st = 0;
            if (waitpid(r->llama_pid, &st, WNOHANG) != 0) {
                fprintf(stderr,
                        "[kitsu-rag-llm] WARN: llama-server termino prematuramente (status=%d, log=%s)\n",
                        st, log_path[0] ? log_path : "/dev/null");
                r->llama_pid = -1;
                break;
            }
            if (probe_llama_health(r, host_str, port_str)) break;
            struct timespec ts = { .tv_sec = 0, .tv_nsec = 200000000L };
            nanosleep(&ts, NULL);
        }
    }
}

static void *rag_llm_worker(void *arg) {
    rag_llm_t *r = arg;
    const char *llm_url = getenv("KITSU_LLM_URL");
    if (!llm_url || !llm_url[0]) llm_url = KITSU_LLAMA_DEFAULT_URL;

    ensure_local_llama_server(r);

    while (true) {
        kitsu_ai_job_t job;
        pthread_mutex_lock(&r->mu);
        while (r->running && !r->has_pending) {
            pthread_cond_wait(&r->cv, &r->mu);
        }
        if (!r->running) {
            pthread_mutex_unlock(&r->mu);
            break;
        }
        job = r->pending;
        r->has_pending = false;
        pthread_mutex_unlock(&r->mu);

        ensure_local_llama_server(r);
        if (atomic_load(&r->stop_requested)) break;

        uint64_t t_start = kitsu_now_ms();

        char rag_excerpt[RAG_EXCERPT_MAX + 1];
        fetch_rag_context(r, &job, rag_excerpt, sizeof(rag_excerpt));
        bool rag_used = (rag_excerpt[0] != '\0');
        if (atomic_load(&r->stop_requested)) break;

        char sys_clean[512];
        snprintf(sys_clean, sizeof(sys_clean), "%s", job.system_prompt);
        utf8_sanitize_inplace(sys_clean, sizeof(sys_clean) - 1);

        char final_user[2048];
        build_user_prompt_with_rag(job.user_prompt, rag_excerpt, final_user, sizeof(final_user));
        utf8_sanitize_inplace(final_user, sizeof(final_user) - 1);

        char esc_sys[1024], esc_usr[4096], payload[6144];
        json_escape(sys_clean, esc_sys, sizeof(esc_sys));
        json_escape(final_user, esc_usr, sizeof(esc_usr));

        snprintf(
            payload, sizeof(payload),
            "{\"messages\":["
            "{\"role\":\"system\",\"content\":\"%s\"},"
            "{\"role\":\"user\",\"content\":\"%s\"}"
            "],\"max_tokens\":50,\"temperature\":0.2,\"top_k\":50,\"repeat_penalty\":1.1,"
            "\"cache_prompt\":true,\"stream\":false,"
            "\"chat_template_kwargs\":{\"enable_thinking\":false}}",
            esc_sys, esc_usr
        );

        char *llm_resp = malloc(32768);
        kitsu_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = EVT_AI_RESULT;
        ev.data.ai.job_id = job.job_id;
        ev.data.ai.rag_used = rag_used;

        CURLcode curl_rc = CURLE_FAILED_INIT;
        long http_code = 0;
        if (llm_resp && curl_http_post_json(r, llm_url, payload, 20000L, llm_resp, 32768, &curl_rc, &http_code)) {
            if (json_extract_nested_content(llm_resp, ev.data.ai.text, sizeof(ev.data.ai.text))) {
                ev.data.ai.ok = true;
            } else {
                ev.data.ai.ok = false;
                snprintf(ev.data.ai.error, sizeof(ev.data.ai.error), "respuesta JSON vacia de llama-server");
                fprintf(stderr, "[kitsu-rag-llm] WARN: JSON sin contenido job=%d body=%.200s\n",
                        job.job_id, llm_resp);
            }
        } else {
            ev.data.ai.ok = false;
            if (!llm_resp) {
                snprintf(ev.data.ai.error, sizeof(ev.data.ai.error), "sin memoria para respuesta LLM");
            } else if (curl_rc == CURLE_OK && http_code > 0) {
                snprintf(ev.data.ai.error, sizeof(ev.data.ai.error), "llama-server HTTP %ld", http_code);
            } else {
                snprintf(ev.data.ai.error, sizeof(ev.data.ai.error), "llama-server error curl=%d (%s)",
                         (int)curl_rc, curl_easy_strerror(curl_rc));
            }
            fprintf(stderr,
                    "[kitsu-rag-llm] HTTP error job=%d curl=%d (%s) http=%ld body=%.200s\n",
                    job.job_id, (int)curl_rc, curl_easy_strerror(curl_rc), http_code,
                    llm_resp ? llm_resp : "");
        }
        free(llm_resp);

        ev.data.ai.latency_ms = (int)(kitsu_now_ms() - t_start);
        fprintf(stderr,
                "[kitsu-rag-llm] job=%d kind=%s rag=%d ok=%d latency=%dms\n",
                job.job_id, job.kind, rag_used ? 1 : 0, ev.data.ai.ok ? 1 : 0, ev.data.ai.latency_ms);
        kitsu_queue_push_priority(r->queue, &ev);
    }
    return NULL;
}

rag_llm_t *rag_llm_start(kitsu_queue_t *q, const char *base_dir) {
    rag_llm_t *r = calloc(1, sizeof(*r));
    if (!r) return NULL;
    r->queue = q;
    r->running = true;
    r->llama_pid = -1;
    snprintf(r->base_dir, sizeof(r->base_dir), "%s", (base_dir && base_dir[0]) ? base_dir : ".");
    pthread_mutex_init(&r->mu, NULL);
    pthread_cond_init(&r->cv, NULL);
    load_disk_cache(r);

    if (pthread_create(&r->thread, NULL, rag_llm_worker, r) != 0) {
        pthread_cond_destroy(&r->cv);
        pthread_mutex_destroy(&r->mu);
        free(r);
        return NULL;
    }
    return r;
}

void rag_llm_submit(rag_llm_t *r, const kitsu_ai_job_t *job) {
    if (!r || !job) return;
    int superseded_id = 0;
    pthread_mutex_lock(&r->mu);
    if (r->has_pending && r->pending.job_id > 0) {
        superseded_id = r->pending.job_id;
    }
    r->pending = *job;
    r->has_pending = true;
    pthread_cond_signal(&r->cv);
    pthread_mutex_unlock(&r->mu);

    if (superseded_id > 0) {
        kitsu_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = EVT_AI_RESULT;
        ev.data.ai.job_id = superseded_id;
        ev.data.ai.ok = false;
        snprintf(ev.data.ai.error, sizeof(ev.data.ai.error), "superseded");
        kitsu_queue_push_priority(r->queue, &ev);
    }
}

void rag_llm_stop(rag_llm_t *r) {
    if (!r) return;
    atomic_store(&r->stop_requested, true);
    pthread_mutex_lock(&r->mu);
    r->running = false;
    pthread_cond_signal(&r->cv);
    pthread_mutex_unlock(&r->mu);
    pthread_join(r->thread, NULL);
    if (r->llama_pid > 0) {
        kill(r->llama_pid, SIGTERM);
        for (int i = 0; i < 40; i++) {
            int st = 0;
            if (waitpid(r->llama_pid, &st, WNOHANG) == r->llama_pid) {
                r->llama_pid = -1;
                break;
            }
            struct timespec ts = { .tv_sec = 0, .tv_nsec = 25000000L };
            nanosleep(&ts, NULL);
        }
        if (r->llama_pid > 0) {
            kill(r->llama_pid, SIGKILL);
            int st = 0;
            waitpid(r->llama_pid, &st, 0);
            r->llama_pid = -1;
        }
    }
    pthread_cond_destroy(&r->cv);
    pthread_mutex_destroy(&r->mu);
    free(r);
}
