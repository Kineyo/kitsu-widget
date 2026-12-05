/*
 * qwen_mmap_guard.c - Lightweight POSIX mmap/madvise guard for embedded llama.cpp
 * Ensures read-only GGUF file mappings release cold page-table entries back to
 * the OS kernel so total process RSS remains within the configured RAM budget.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/mman.h>
#if defined(__GLIBC__)
#include <malloc.h>
#endif

static pthread_mutex_t g_guard_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_guard_cv = PTHREAD_COND_INITIALIZER;
static pthread_t       g_guard_thread;
static int             g_guard_started = 0;
static int             g_guard_stop = 0;
static double          g_budget_mb = 1600.0;

static double current_rss_mb(void) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return 0.0;
    char line[256];
    double kb = 0.0;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "VmRSS:", 6) == 0) {
            kb = strtod(line + 6, NULL);
            break;
        }
    }
    fclose(f);
    return kb / 1024.0;
}

static int line_has_gguf_suffix(const char *line) {
    const char *p = strstr(line, ".gguf");
    while (p) {
        char next = p[5];
        if (next == '\0' || next == '\n' || next == '\r' || next == ' ' || next == '\t') {
            return 1;
        }
        p = strstr(p + 5, ".gguf");
    }
    return 0;
}

static void reclaim_cold_gguf_pages(void) {
    if (current_rss_mb() < g_budget_mb) {
        return;
    }

    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return;

    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        /* Only evict clean read-only shared file mappings (.gguf) when exceeding RSS budget */
        if (line_has_gguf_suffix(line) && strstr(line, " r--s ")) {
            unsigned long start = 0, end = 0;
            if (sscanf(line, "%lx-%lx", &start, &end) == 2 && end > start) {
                size_t len = end - start;
                const size_t hot_prefix = 8 * 1024 * 1024; /* keep 8 MB header/vocab hot */
                if (len > hot_prefix) {
                    madvise((void *)(start + hot_prefix), len - hot_prefix, MADV_DONTNEED);
                }
            }
        }
    }
    fclose(f);
#if defined(__GLIBC__)
    malloc_trim(0);
#endif
}

static void *guard_worker(void *arg) {
    (void)arg;
    pthread_mutex_lock(&g_guard_mu);
    while (!g_guard_stop) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 15;
        int rc = pthread_cond_timedwait(&g_guard_cv, &g_guard_mu, &ts);
        if (g_guard_stop) break;
        if (rc == ETIMEDOUT) {
            pthread_mutex_unlock(&g_guard_mu);
            reclaim_cold_gguf_pages();
            pthread_mutex_lock(&g_guard_mu);
        }
    }
    pthread_mutex_unlock(&g_guard_mu);
    return NULL;
}

__attribute__((constructor))
static void qwen_mmap_guard_init(void) {
    const char *env_b = getenv("KITSU_RAM_BUDGET_MB");
    if (env_b && env_b[0]) {
        double v = strtod(env_b, NULL);
        if (v >= 256.0) g_budget_mb = v;
    }
    g_guard_stop = 0;
    if (pthread_create(&g_guard_thread, NULL, guard_worker, NULL) == 0) {
        g_guard_started = 1;
    }
}

__attribute__((destructor))
static void qwen_mmap_guard_fini(void) {
    if (!g_guard_started) return;
    pthread_mutex_lock(&g_guard_mu);
    g_guard_stop = 1;
    pthread_cond_broadcast(&g_guard_cv);
    pthread_mutex_unlock(&g_guard_mu);
    pthread_join(g_guard_thread, NULL);
    g_guard_started = 0;
}
