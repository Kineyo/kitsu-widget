/*
 * qwen_mmap_guard.c - Lightweight POSIX mmap/madvise guard for embedded llama.cpp
 * Ensures read-only GGUF file mappings release cold page-table entries back to
 * the OS kernel so total process RSS remains within the configured RAM budget.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/mman.h>
#if defined(__GLIBC__)
#include <malloc.h>
#endif

static _Atomic int g_guard_running = 1;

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

static void reclaim_cold_gguf_pages(void) {
    double budget_mb = 1600.0;
    const char *env_b = getenv("KITSU_RAM_BUDGET_MB");
    if (env_b && env_b[0]) {
        double v = strtod(env_b, NULL);
        if (v >= 256.0) budget_mb = v;
    }
    if (current_rss_mb() < budget_mb) {
        return;
    }

    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return;

    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        /* Only evict clean read-only shared file mappings (.gguf) when exceeding RSS budget */
        if (strstr(line, ".gguf") && strstr(line, "r--s")) {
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
    while (atomic_load(&g_guard_running)) {
        for (int i = 0; i < 15 && atomic_load(&g_guard_running); i++) {
            sleep(1);
        }
        if (!atomic_load(&g_guard_running)) break;
        reclaim_cold_gguf_pages();
    }
    return NULL;
}

__attribute__((constructor))
static void qwen_mmap_guard_init(void) {
    pthread_t th;
    if (pthread_create(&th, NULL, guard_worker, NULL) == 0) {
        pthread_detach(th);
    }
}

__attribute__((destructor))
static void qwen_mmap_guard_fini(void) {
    atomic_store(&g_guard_running, 0);
}
