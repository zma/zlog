/*
 * bench_zlog.c - Performance benchmarking suite for zlog
 * https://github.com/zma/zlog
 * Released under The Unlicense (public domain)
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef __APPLE__
#include <mach/mach_time.h>
#endif

#include "zlog-config.h"
#include "zlog.h"

/* -------------------------------------------------------------------------- */
/* Portable barrier (macOS lacks pthread_barrier_t)                           */
/* -------------------------------------------------------------------------- */

typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    unsigned int threshold;
    unsigned int count;
    unsigned int generation;
} bench_barrier_t;

static void bench_barrier_init(bench_barrier_t *b, unsigned int count)
{
    pthread_mutex_init(&b->mutex, NULL);
    pthread_cond_init(&b->cond, NULL);
    b->threshold = count;
    b->count = 0;
    b->generation = 0;
}

static void bench_barrier_wait(bench_barrier_t *b)
{
    unsigned int gen;

    pthread_mutex_lock(&b->mutex);
    gen = b->generation;
    b->count++;
    if (b->count >= b->threshold) {
        b->generation++;
        b->count = 0;
        pthread_cond_broadcast(&b->cond);
    } else {
        while (gen == b->generation) {
            pthread_cond_wait(&b->cond, &b->mutex);
        }
    }
    pthread_mutex_unlock(&b->mutex);
}

static void bench_barrier_destroy(bench_barrier_t *b)
{
    pthread_cond_destroy(&b->cond);
    pthread_mutex_destroy(&b->mutex);
}

/* -------------------------------------------------------------------------- */
/* Timing & statistics helpers                                                */
/* -------------------------------------------------------------------------- */

static inline uint64_t now_ns(void)
{
#ifdef __APPLE__
    static mach_timebase_info_data_t tb = {0, 0};
    uint64_t ticks;
    if (tb.denom == 0) {
        mach_timebase_info(&tb);
    }
    ticks = mach_absolute_time();
    return (ticks / tb.denom) * tb.numer + ((ticks % tb.denom) * tb.numer) / tb.denom;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
#endif
}

static int cmp_u64(const void *a, const void *b)
{
    uint64_t va = *(const uint64_t *)a;
    uint64_t vb = *(const uint64_t *)b;
    if (va < vb) {
        return -1;
    }
    if (va > vb) {
        return 1;
    }
    return 0;
}

static uint64_t percentile_sorted(const uint64_t *sorted, size_t n, double p)
{
    size_t idx;
    if (n == 0) {
        return 0;
    }
    idx = (size_t)((p / 100.0) * (double)(n - 1) + 0.5);
    if (idx >= n) {
        idx = n - 1;
    }
    return sorted[idx];
}

typedef struct {
    char category[64];
    char name[96];
    int threads;
    uint64_t operations;
    uint64_t total_bytes;
    double elapsed_sec;
    double ops_per_sec;
    double mb_per_sec;
    double mean_ns;
    uint64_t min_ns;
    uint64_t p50_ns;
    uint64_t p90_ns;
    uint64_t p95_ns;
    uint64_t p99_ns;
    uint64_t p999_ns;
    uint64_t max_ns;
} bench_result_t;

#define MAX_RESULTS 64
static bench_result_t g_results[MAX_RESULTS];
static size_t g_result_count = 0;

static void record_result(const char *category,
                          const char *name,
                          int threads,
                          uint64_t operations,
                          uint64_t total_bytes,
                          uint64_t wall_ns,
                          uint64_t *samples,
                          size_t sample_count)
{
    bench_result_t *r;
    double sum_ns = 0.0;
    size_t i;

    if (g_result_count >= MAX_RESULTS) {
        return;
    }
    r = &g_results[g_result_count++];
    memset(r, 0, sizeof(*r));

    snprintf(r->category, sizeof(r->category), "%s", category);
    snprintf(r->name, sizeof(r->name), "%s", name);
    r->threads = threads;
    r->operations = operations;
    r->total_bytes = total_bytes;
    r->elapsed_sec = (double)wall_ns / 1e9;
    r->ops_per_sec = (r->elapsed_sec > 0.0) ? ((double)operations / r->elapsed_sec) : 0.0;
    r->mb_per_sec = (r->elapsed_sec > 0.0) ? (((double)total_bytes / (1024.0 * 1024.0)) / r->elapsed_sec) : 0.0;

    if (samples && sample_count > 0) {
        for (i = 0; i < sample_count; i++) {
            sum_ns += (double)samples[i];
        }
        qsort(samples, sample_count, sizeof(uint64_t), cmp_u64);
        r->mean_ns = sum_ns / (double)sample_count;
        r->min_ns = samples[0];
        r->p50_ns = percentile_sorted(samples, sample_count, 50.0);
        r->p90_ns = percentile_sorted(samples, sample_count, 90.0);
        r->p95_ns = percentile_sorted(samples, sample_count, 95.0);
        r->p99_ns = percentile_sorted(samples, sample_count, 99.0);
        r->p999_ns = percentile_sorted(samples, sample_count, 99.9);
        r->max_ns = samples[sample_count - 1];
    } else if (operations > 0) {
        r->mean_ns = (double)wall_ns / (double)operations;
    }
}

static uint64_t get_file_size(const char *path)
{
    struct stat st;
    if (stat(path, &st) == 0 && st.st_size >= 0) {
        return (uint64_t)st.st_size;
    }
    return 0;
}

static void make_temp_file(char *buf, size_t len, const char *tag)
{
    int fd;
    snprintf(buf, len, "/tmp/zlog_bench_%s_XXXXXX", tag);
    fd = mkstemp(buf);
    if (fd < 0) {
        fprintf(stderr, "Failed to create temp file: %s\n", strerror(errno));
        exit(1);
    }
    close(fd);
}

static void print_result_row(const bench_result_t *r)
{
    printf("%-34s %2dT  %11.0f ops/s  %7.1f MB/s  p50=%6" PRIu64 "ns  p95=%6" PRIu64 "ns  p99=%7" PRIu64 "ns  p99.9=%8" PRIu64 "ns\n",
           r->name,
           r->threads,
           r->ops_per_sec,
           r->mb_per_sec,
           r->p50_ns,
           r->p95_ns,
           r->p99_ns,
           r->p999_ns);
}

/* -------------------------------------------------------------------------- */
/* Benchmark 1: API Variant Microbenchmarks (single-threaded, buffered file)  */
/* -------------------------------------------------------------------------- */

typedef enum {
    API_ZLOGF = 0,
    API_ZLOG_LOC,
    API_ZLOGF_TIME,
    API_ZLOG_TIME,
    API_FILTERED_DEBUG
} api_variant_t;

static void run_api_variant(const char *name, api_variant_t variant, size_t iters, size_t warmup)
{
    char path[256];
    uint64_t *samples;
    uint64_t wall_start;
    uint64_t wall_end;
    uint64_t bytes;
    size_t i;

    samples = (uint64_t *)malloc(iters * sizeof(uint64_t));
    if (!samples) {
        fprintf(stderr, "Out of memory allocating samples\n");
        exit(1);
    }

    make_temp_file(path, sizeof(path), "api");
    zlog_init(path);

    for (i = 0; i < warmup; i++) {
        switch (variant) {
        case API_ZLOGF:
            zlogf(ZLOG_INFO_LOG_MSG, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
            break;
        case API_ZLOG_LOC:
            zlog(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
            break;
        case API_ZLOGF_TIME:
            zlogf_time(ZLOG_INFO_LOG_MSG, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
            break;
        case API_ZLOG_TIME:
            zlog_time(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
            break;
        case API_FILTERED_DEBUG:
            zlogf(ZLOG_DEBUG_LOG_MSG, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
            break;
        }
    }
    zlog_flush_buffer();
    if (truncate(path, 0) != 0) {
        /* ignore if unsupported */
    }

    wall_start = now_ns();
    for (i = 0; i < iters; i++) {
        uint64_t t0 = now_ns();
        switch (variant) {
        case API_ZLOGF:
            zlogf(ZLOG_INFO_LOG_MSG, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
            break;
        case API_ZLOG_LOC:
            zlog(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
            break;
        case API_ZLOGF_TIME:
            zlogf_time(ZLOG_INFO_LOG_MSG, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
            break;
        case API_ZLOG_TIME:
            zlog_time(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
            break;
        case API_FILTERED_DEBUG:
            zlogf(ZLOG_DEBUG_LOG_MSG, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
            break;
        }
        samples[i] = now_ns() - t0;
    }
    zlog_finish();
    wall_end = now_ns();

    bytes = get_file_size(path);
    unlink(path);

    record_result("api_variants", name, 1, iters, bytes, wall_end - wall_start, samples, iters);
    print_result_row(&g_results[g_result_count - 1]);
    free(samples);
}

/* -------------------------------------------------------------------------- */
/* Benchmark 2: Buffering & Baseline Comparisons                              */
/* -------------------------------------------------------------------------- */

static void run_in_memory_hot_path(void)
{
    char path[256];
    size_t iters = (ZLOG_BUFFER_SIZE > 64) ? (ZLOG_BUFFER_SIZE - 64) : (ZLOG_BUFFER_SIZE / 2);
    uint64_t *samples;
    uint64_t wall_start;
    uint64_t wall_end;
    uint64_t bytes;
    size_t i;

    if (iters == 0) {
        iters = 1;
    }

    samples = (uint64_t *)malloc(iters * sizeof(uint64_t));
    if (!samples) {
        exit(1);
    }

    make_temp_file(path, sizeof(path), "hotpath");
    zlog_init(path);
    /* Warmup & reset */
    for (i = 0; i < 256 && i < iters; i++) {
        zlogf(ZLOG_INFO_LOG_MSG, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
    }
    zlog_flush_buffer();
    if (truncate(path, 0) != 0) {
    }

    /* Timed window strictly fits inside ZLOG_BUFFER_SIZE (zero disk flushes) */
    wall_start = now_ns();
    for (i = 0; i < iters; i++) {
        uint64_t t0 = now_ns();
        zlogf(ZLOG_INFO_LOG_MSG, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
        samples[i] = now_ns() - t0;
    }
    wall_end = now_ns();

    zlog_finish();
    bytes = get_file_size(path);
    unlink(path);

    record_result("baselines", "zlogf (in-memory, zero flush)", 1, iters, bytes, wall_end - wall_start, samples, iters);
    print_result_row(&g_results[g_result_count - 1]);
    free(samples);
}

static void run_zlog_devnull(size_t iters, size_t warmup)
{
    uint64_t *samples;
    uint64_t wall_start;
    uint64_t wall_end;
    size_t i;
    /* Approximate line length (~52 bytes) for MB/s estimate to /dev/null */
    const uint64_t est_line_bytes = 52;

    samples = (uint64_t *)malloc(iters * sizeof(uint64_t));
    if (!samples) {
        exit(1);
    }

    zlog_init("/dev/null");
    for (i = 0; i < warmup; i++) {
        zlogf(ZLOG_INFO_LOG_MSG, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
    }
    zlog_flush_buffer();

    wall_start = now_ns();
    for (i = 0; i < iters; i++) {
        uint64_t t0 = now_ns();
        zlogf(ZLOG_INFO_LOG_MSG, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
        samples[i] = now_ns() - t0;
    }
    zlog_finish();
    wall_end = now_ns();

    record_result("baselines", "zlogf (buffered -> /dev/null)", 1, iters, iters * est_line_bytes, wall_end - wall_start, samples, iters);
    print_result_row(&g_results[g_result_count - 1]);
    free(samples);
}

static void run_fprintf_baseline(const char *name, int do_fflush, size_t iters, size_t warmup)
{
    char path[256];
    FILE *fp;
    uint64_t *samples;
    uint64_t wall_start;
    uint64_t wall_end;
    uint64_t bytes;
    size_t i;

    samples = (uint64_t *)malloc(iters * sizeof(uint64_t));
    if (!samples) {
        exit(1);
    }

    make_temp_file(path, sizeof(path), "fprintf");
    fp = fopen(path, "a");
    if (!fp) {
        fprintf(stderr, "fopen failed: %s\n", strerror(errno));
        exit(1);
    }

    for (i = 0; i < warmup; i++) {
        fprintf(fp, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
        if (do_fflush) {
            fflush(fp);
        }
    }
    fflush(fp);
    if (truncate(path, 0) != 0) {
    }
    fseek(fp, 0, SEEK_END);

    wall_start = now_ns();
    for (i = 0; i < iters; i++) {
        uint64_t t0 = now_ns();
        fprintf(fp, "req=%zu status=200 latency_us=%zu path=/api/v1/items\n", i, i % 1000);
        if (do_fflush) {
            fflush(fp);
        }
        samples[i] = now_ns() - t0;
    }
    fflush(fp);
    fclose(fp);
    wall_end = now_ns();

    bytes = get_file_size(path);
    unlink(path);

    record_result("baselines", name, 1, iters, bytes, wall_end - wall_start, samples, iters);
    print_result_row(&g_results[g_result_count - 1]);
    free(samples);
}

/* -------------------------------------------------------------------------- */
/* Benchmark 3: Payload Size Scaling                                          */
/* -------------------------------------------------------------------------- */

static void run_payload_size(const char *name, size_t payload_len, size_t iters, size_t warmup)
{
    char path[256];
    char *payload;
    uint64_t *samples;
    uint64_t wall_start;
    uint64_t wall_end;
    uint64_t bytes;
    size_t i;

    payload = (char *)malloc(payload_len + 1);
    samples = (uint64_t *)malloc(iters * sizeof(uint64_t));
    if (!payload || !samples) {
        exit(1);
    }
    memset(payload, 'x', payload_len);
    payload[payload_len] = '\0';

    make_temp_file(path, sizeof(path), "payload");
    zlog_init(path);

    for (i = 0; i < warmup; i++) {
        zlogf(ZLOG_INFO_LOG_MSG, "id=%06zu %s\n", i, payload);
    }
    zlog_flush_buffer();
    if (truncate(path, 0) != 0) {
    }

    wall_start = now_ns();
    for (i = 0; i < iters; i++) {
        uint64_t t0 = now_ns();
        zlogf(ZLOG_INFO_LOG_MSG, "id=%06zu %s\n", i, payload);
        samples[i] = now_ns() - t0;
    }
    zlog_finish();
    wall_end = now_ns();

    bytes = get_file_size(path);
    unlink(path);

    record_result("payload_sizes", name, 1, iters, bytes, wall_end - wall_start, samples, iters);
    print_result_row(&g_results[g_result_count - 1]);
    free(payload);
    free(samples);
}

/* -------------------------------------------------------------------------- */
/* Benchmark 4: Multi-Threaded Contention Scaling                             */
/* -------------------------------------------------------------------------- */

typedef struct {
    int thread_id;
    size_t iters;
    int with_time;
    bench_barrier_t *start_barrier;
    uint64_t *samples;
} mt_worker_arg_t;

static void *mt_worker(void *arg)
{
    mt_worker_arg_t *w = (mt_worker_arg_t *)arg;
    size_t i;

    bench_barrier_wait(w->start_barrier);
    for (i = 0; i < w->iters; i++) {
        uint64_t t0 = now_ns();
        if (w->with_time) {
            zlogf_time(ZLOG_INFO_LOG_MSG, "tid=%d seq=%zu status=200 ok\n", w->thread_id, i);
        } else {
            zlogf(ZLOG_INFO_LOG_MSG, "tid=%d seq=%zu status=200 ok\n", w->thread_id, i);
        }
        w->samples[i] = now_ns() - t0;
    }
    return NULL;
}

static void run_multithreaded(const char *category, const char *label, int num_threads, size_t iters_per_thread, int with_time)
{
    char path[256];
    char full_name[96];
    pthread_t *threads;
    mt_worker_arg_t *args;
    uint64_t *all_samples;
    bench_barrier_t barrier;
    uint64_t wall_start;
    uint64_t wall_end;
    uint64_t bytes;
    size_t total_ops = (size_t)num_threads * iters_per_thread;
    int t;

    threads = (pthread_t *)malloc((size_t)num_threads * sizeof(pthread_t));
    args = (mt_worker_arg_t *)malloc((size_t)num_threads * sizeof(mt_worker_arg_t));
    all_samples = (uint64_t *)malloc(total_ops * sizeof(uint64_t));
    if (!threads || !args || !all_samples) {
        fprintf(stderr, "Out of memory in multithreaded bench\n");
        exit(1);
    }

    make_temp_file(path, sizeof(path), "mt");
    zlog_init(path);
    bench_barrier_init(&barrier, (unsigned int)(num_threads + 1));

    for (t = 0; t < num_threads; t++) {
        args[t].thread_id = t;
        args[t].iters = iters_per_thread;
        args[t].with_time = with_time;
        args[t].start_barrier = &barrier;
        args[t].samples = all_samples + ((size_t)t * iters_per_thread);
        if (pthread_create(&threads[t], NULL, mt_worker, &args[t]) != 0) {
            fprintf(stderr, "pthread_create failed\n");
            exit(1);
        }
    }

    bench_barrier_wait(&barrier);
    wall_start = now_ns();
    for (t = 0; t < num_threads; t++) {
        pthread_join(threads[t], NULL);
    }
    zlog_finish();
    wall_end = now_ns();

    bytes = get_file_size(path);
    unlink(path);
    bench_barrier_destroy(&barrier);

    snprintf(full_name, sizeof(full_name), "%s (%d thread%s)", label, num_threads, num_threads == 1 ? "" : "s");
    record_result(category, full_name, num_threads, total_ops, bytes, wall_end - wall_start, all_samples, total_ops);
    print_result_row(&g_results[g_result_count - 1]);

    free(threads);
    free(args);
    free(all_samples);
}

/* -------------------------------------------------------------------------- */
/* Benchmark 5: Explicit Full-Buffer Flush Performance                        */
/* -------------------------------------------------------------------------- */

static void run_flush_benchmark(size_t trials)
{
    char path[256];
    char payload[96];
    uint64_t *samples;
    uint64_t total_flush_ns = 0;
    uint64_t total_bytes = 0;
    size_t entries_per_trial = (ZLOG_BUFFER_SIZE > 1) ? (ZLOG_BUFFER_SIZE - 1) : 1;
    size_t t;
    size_t i;

    memset(payload, 'M', sizeof(payload) - 1);
    payload[sizeof(payload) - 1] = '\0';

    samples = (uint64_t *)malloc(trials * sizeof(uint64_t));
    if (!samples) {
        exit(1);
    }

    make_temp_file(path, sizeof(path), "flush");
    zlog_init(path);

    for (t = 0; t < trials; t++) {
        uint64_t t0;
        uint64_t dt;

        for (i = 0; i < entries_per_trial; i++) {
            zlogf(ZLOG_INFO_LOG_MSG, "batch=%02zu idx=%05zu %s\n", t, i, payload);
        }

        t0 = now_ns();
        zlog_flush_buffer();
        dt = now_ns() - t0;

        samples[t] = dt;
        total_flush_ns += dt;
    }

    zlog_finish();
    total_bytes = get_file_size(path);
    unlink(path);

    record_result("flush", "zlog_flush_buffer (full buffer)", 1, trials, total_bytes, total_flush_ns, samples, trials);
    {
        const bench_result_t *r = &g_results[g_result_count - 1];
        printf("%-34s %2dT  %9.2f ms/flush  %7.1f MB/s  p50=%6.2fms  p95=%6.2fms  max=%6.2fms\n",
               r->name,
               r->threads,
               r->mean_ns / 1e6,
               r->mb_per_sec,
               (double)r->p50_ns / 1e6,
               (double)r->p95_ns / 1e6,
               (double)r->max_ns / 1e6);
    }
    free(samples);
}

/* -------------------------------------------------------------------------- */
/* JSON output                                                                */
/* -------------------------------------------------------------------------- */

static void write_json_escaped(FILE *fp, const char *s)
{
    fputc('"', fp);
    while (*s) {
        if (*s == '"' || *s == '\\') {
            fputc('\\', fp);
            fputc(*s, fp);
        } else if (*s == '\n') {
            fputs("\\n", fp);
        } else {
            fputc(*s, fp);
        }
        s++;
    }
    fputc('"', fp);
}

static void write_json_report(const char *json_path, size_t iters, size_t warmup)
{
    FILE *fp;
    size_t i;

    if (strcmp(json_path, "-") == 0) {
        fp = stdout;
    } else {
        fp = fopen(json_path, "w");
        if (!fp) {
            fprintf(stderr, "Failed to open JSON output '%s': %s\n", json_path, strerror(errno));
            exit(1);
        }
    }

    fprintf(fp, "{\n");
    fprintf(fp, "  \"config\": {\n");
    fprintf(fp, "    \"zlog_buffer_size\": %u,\n", (unsigned int)ZLOG_BUFFER_SIZE);
    fprintf(fp, "    \"zlog_buffer_str_max_len\": %u,\n", (unsigned int)ZLOG_BUFFER_STR_MAX_LEN);
    fprintf(fp, "    \"zlog_buffer_flush_size\": %u,\n", (unsigned int)ZLOG_BUFFER_FLUSH_SIZE);
    fprintf(fp, "    \"zlog_log_level\": %d,\n", (int)ZLOG_LOG_LEVEL);
    fprintf(fp, "    \"iterations\": %zu,\n", iters);
    fprintf(fp, "    \"warmup\": %zu\n", warmup);
    fprintf(fp, "  },\n");
    fprintf(fp, "  \"results\": [\n");

    for (i = 0; i < g_result_count; i++) {
        const bench_result_t *r = &g_results[i];
        fprintf(fp, "    {\n");
        fprintf(fp, "      \"category\": ");
        write_json_escaped(fp, r->category);
        fprintf(fp, ",\n");
        fprintf(fp, "      \"name\": ");
        write_json_escaped(fp, r->name);
        fprintf(fp, ",\n");
        fprintf(fp, "      \"threads\": %d,\n", r->threads);
        fprintf(fp, "      \"operations\": %" PRIu64 ",\n", r->operations);
        fprintf(fp, "      \"total_bytes\": %" PRIu64 ",\n", r->total_bytes);
        fprintf(fp, "      \"elapsed_sec\": %.6f,\n", r->elapsed_sec);
        fprintf(fp, "      \"ops_per_sec\": %.2f,\n", r->ops_per_sec);
        fprintf(fp, "      \"mb_per_sec\": %.2f,\n", r->mb_per_sec);
        fprintf(fp, "      \"mean_ns\": %.2f,\n", r->mean_ns);
        fprintf(fp, "      \"min_ns\": %" PRIu64 ",\n", r->min_ns);
        fprintf(fp, "      \"p50_ns\": %" PRIu64 ",\n", r->p50_ns);
        fprintf(fp, "      \"p90_ns\": %" PRIu64 ",\n", r->p90_ns);
        fprintf(fp, "      \"p95_ns\": %" PRIu64 ",\n", r->p95_ns);
        fprintf(fp, "      \"p99_ns\": %" PRIu64 ",\n", r->p99_ns);
        fprintf(fp, "      \"p999_ns\": %" PRIu64 ",\n", r->p999_ns);
        fprintf(fp, "      \"max_ns\": %" PRIu64 "\n", r->max_ns);
        fprintf(fp, "    }%s\n", (i + 1 < g_result_count) ? "," : "");
    }

    fprintf(fp, "  ]\n");
    fprintf(fp, "}\n");

    if (fp != stdout) {
        fclose(fp);
    }
}

/* -------------------------------------------------------------------------- */
/* CLI entry point                                                            */
/* -------------------------------------------------------------------------- */

static void print_usage(const char *prog)
{
    printf("Usage: %s [options]\n", prog);
    printf("Options:\n");
    printf("  --iterations <N>   Operations per single-threaded benchmark (default: 200000)\n");
    printf("  --warmup <N>       Warmup operations before timing (default: 10000)\n");
    printf("  --json <path>      Write structured JSON results to <path> (or '-' for stdout)\n");
    printf("  --quick            Run a fast benchmark pass (25000 iterations)\n");
    printf("  -h, --help         Show this help message\n");
}

int main(int argc, char **argv)
{
    size_t iters = 200000;
    size_t warmup = 10000;
    size_t mt_iters = 100000;
    size_t sync_iters = 50000;
    size_t flush_trials = 20;
    const char *json_path = NULL;
    const int thread_counts[] = {1, 2, 4, 8};
    size_t tc_count = sizeof(thread_counts) / sizeof(thread_counts[0]);
    int i;
    size_t t;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iters = (size_t)strtoull(argv[++i], NULL, 10);
            if (iters < 1000) {
                iters = 1000;
            }
            mt_iters = iters / 2;
            if (mt_iters < 1000) {
                mt_iters = 1000;
            }
        } else if (strcmp(argv[i], "--warmup") == 0 && i + 1 < argc) {
            warmup = (size_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--json") == 0 && i + 1 < argc) {
            json_path = argv[++i];
        } else if (strcmp(argv[i], "--quick") == 0) {
            iters = 25000;
            warmup = 2000;
            mt_iters = 15000;
            sync_iters = 10000;
            flush_trials = 5;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    printf("==========================================================================================================\n");
    printf("zlog Performance Benchmark Suite\n");
    printf("Config: ZLOG_BUFFER_SIZE=%u  ZLOG_BUFFER_STR_MAX_LEN=%u  ZLOG_LOG_LEVEL=%d  iters=%zu  warmup=%zu\n",
           (unsigned int)ZLOG_BUFFER_SIZE,
           (unsigned int)ZLOG_BUFFER_STR_MAX_LEN,
           (int)ZLOG_LOG_LEVEL,
           iters,
           warmup);
    printf("==========================================================================================================\n\n");

    printf("[1/5] API Variants (Single-Threaded, Buffered to File)\n");
    run_api_variant("zlogf (INFO)", API_ZLOGF, iters, warmup);
    run_api_variant("zlog (INFO + ZLOG_LOC)", API_ZLOG_LOC, iters, warmup);
    run_api_variant("zlogf_time (INFO + timestamp)", API_ZLOGF_TIME, iters, warmup);
    run_api_variant("zlog_time (INFO + time + LOC)", API_ZLOG_TIME, iters, warmup);
    run_api_variant("zlogf (filtered DEBUG no-op)", API_FILTERED_DEBUG, iters, warmup);

    printf("\n[2/5] Buffering Modes & Stdio Baselines\n");
    run_in_memory_hot_path();
    run_zlog_devnull(iters, warmup);
    run_fprintf_baseline("fprintf (stdio buffered -> file)", 0, iters, warmup);
    run_fprintf_baseline("fprintf + fflush (sync -> file)", 1, sync_iters, warmup / 2);

    printf("\n[3/5] Payload Size Scaling (zlogf -> File)\n");
    run_payload_size("Short (~32 B)", 22, iters, warmup);
    run_payload_size("Medium (~128 B)", 118, iters, warmup);
    run_payload_size("Long (~384 B)", 374, iters, warmup);
    run_payload_size("Truncated (>512 B input)", 640, iters, warmup);

    printf("\n[4/5] Multi-Threaded Scaling (zlogf & zlogf_time -> File)\n");
    for (t = 0; t < tc_count; t++) {
        run_multithreaded("mt_zlogf", "zlogf", thread_counts[t], mt_iters, 0);
    }
    for (t = 0; t < tc_count; t++) {
        run_multithreaded("mt_zlogf_time", "zlogf_time", thread_counts[t], mt_iters, 1);
    }

    printf("\n[5/5] Explicit Full-Buffer Flush (%" PRIu64 " entries/flush)\n", (uint64_t)(ZLOG_BUFFER_SIZE - 1));
    run_flush_benchmark(flush_trials);

    printf("\n==========================================================================================================\n");

    if (json_path) {
        write_json_report(json_path, iters, warmup);
        if (strcmp(json_path, "-") != 0) {
            printf("JSON results written to %s\n", json_path);
        }
    }

    return 0;
}
