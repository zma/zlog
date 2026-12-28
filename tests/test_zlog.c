#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "zlog-config.h"
#include "zlog.h"

#define TEST_ASSERT(cond)                                                          \
    do {                                                                           \
        if (!(cond)) {                                                             \
            fprintf(stderr, "Assertion failed: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            abort();                                                               \
        }                                                                          \
    } while (0)

static char *read_entire_file(const char *path)
{
    FILE *fp = fopen(path, "rb");
    long sz;
    char *buf;
    size_t nread;

    TEST_ASSERT(fp != NULL);
    TEST_ASSERT(fseek(fp, 0, SEEK_END) == 0);
    sz = ftell(fp);
    TEST_ASSERT(sz >= 0);
    rewind(fp);

    buf = (char *)malloc((size_t)sz + 1);
    TEST_ASSERT(buf != NULL);
    nread = fread(buf, 1, (size_t)sz, fp);
    buf[nread] = '\0';
    fclose(fp);
    return buf;
}

static void make_temp_path(char *buf, size_t len, const char *tag)
{
    int fd;

    snprintf(buf, len, "/tmp/zlog_test_%s_XXXXXX", tag);
    fd = mkstemp(buf);
    TEST_ASSERT(fd >= 0);
    close(fd);
}

static void test_basic_file_logging(void)
{
    char path[256];
    char *content;

    make_temp_path(path, sizeof(path), "basic");
    zlog_init(path);
    TEST_ASSERT(zlog_get_log_file_name() != NULL);
    TEST_ASSERT(strcmp(zlog_get_log_file_name(), path) == 0);

    zlogf(ZLOG_INFO_LOG_MSG, "hello %s %d\n", "zlog", 42);
    zlogf(ZLOG_DEBUG_LOG_MSG, "debug-entry-marker\n");
    zlogf_time(ZLOG_INFO_LOG_MSG, "timed-entry\n");
    zlog(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "loc-entry\n");
    zlog_time(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "loc-timed-entry\n");

    zlog_finish();
    TEST_ASSERT(zlog_get_log_file_name() == NULL);

    content = read_entire_file(path);
    TEST_ASSERT(strstr(content, "hello zlog 42\n") != NULL);
    TEST_ASSERT(strstr(content, "timed-entry\n") != NULL);
    TEST_ASSERT(strstr(content, "loc-entry\n") != NULL);
    TEST_ASSERT(strstr(content, "loc-timed-entry\n") != NULL);
#ifdef DEBUG
    TEST_ASSERT(strstr(content, "debug-entry-marker\n") != NULL);
#else
    TEST_ASSERT(strstr(content, "debug-entry-marker\n") == NULL);
#endif

    free(content);
    unlink(path);
}

static void test_buffer_overflow_safety(void)
{
    char path[256];
    char long_msg[ZLOG_BUFFER_STR_MAX_LEN * 3];
    char long_file[ZLOG_BUFFER_STR_MAX_LEN * 2];
    char *content;
    int i;

    make_temp_path(path, sizeof(path), "overflow");
    memset(long_msg, 'A', sizeof(long_msg) - 1);
    long_msg[sizeof(long_msg) - 1] = '\0';
    memset(long_file, 'F', sizeof(long_file) - 1);
    long_file[sizeof(long_file) - 1] = '\0';

    zlog_init(path);

    /* Exceed ZLOG_BUFFER_STR_MAX_LEN in every logging function and trigger
     * multiple buffer flushes when ZLOG_BUFFER_SIZE is small. */
    for (i = 0; i < 64; i++) {
        zlogf(ZLOG_INFO_LOG_MSG, "%s\n", long_msg);
        zlogf_time(ZLOG_INFO_LOG_MSG, "%s\n", long_msg);
        zlog(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "%s\n", long_msg);
        zlog_time(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "%s\n", long_msg);
        zlog(ZLOG_INFO_LOG_MSG, long_file, i, "%s\n", long_msg);
        zlog_time(ZLOG_INFO_LOG_MSG, long_file, i, "%s\n", long_msg);
    }
    zlogf(ZLOG_INFO_LOG_MSG, "SENTINEL_AFTER_OVERLONG\n");
    zlog_finish();

    content = read_entire_file(path);
    TEST_ASSERT(strstr(content, "SENTINEL_AFTER_OVERLONG\n") != NULL);
    free(content);
    unlink(path);
}

static void test_null_and_invalid_inputs(void)
{
    char path[256];
    char *content;
    void (*volatile zlogf_ptr)(int, char const *, ...) = zlogf;
    void (*volatile zlogf_time_ptr)(int, char const *, ...) = zlogf_time;
    void (*volatile zlog_ptr)(int, char const *, int, char const *, ...) = zlog;
    void (*volatile zlog_time_ptr)(int, char const *, int, char const *, ...) = zlog_time;

    /* Logging when uninitialized should not crash */
    zlog_finish();
    zlogf(ZLOG_INFO_LOG_MSG, "before init\n");
    zlog_flush_buffer();

    /* Invalid init arguments should not crash */
    zlog_init(NULL);
    TEST_ASSERT(zlog_get_log_file_name() == NULL);
    zlog_init("");
    TEST_ASSERT(zlog_get_log_file_name() == NULL);
    zlog_init("/nonexistent_zlog_dir_xyz/file.log");
    TEST_ASSERT(zlog_get_log_file_name() == NULL);

    /* Invalid flush intervals should not hang or crash */
    zlog_init_flush_thread_with_interval(0);
    zlog_init_flush_thread_with_interval(-5);

    make_temp_path(path, sizeof(path), "nulls");
    zlog_init(path);

    /* NULL format strings and NULL filenames should be handled safely */
    zlogf_ptr(ZLOG_INFO_LOG_MSG, NULL);
    zlogf_time_ptr(ZLOG_INFO_LOG_MSG, NULL);
    zlog_ptr(ZLOG_INFO_LOG_MSG, NULL, 10, NULL);
    zlog_time_ptr(ZLOG_INFO_LOG_MSG, NULL, 10, NULL);
    zlog(ZLOG_INFO_LOG_MSG, NULL, 123, "null-filename-ok\n");
    zlog_time(ZLOG_INFO_LOG_MSG, NULL, 456, "null-filename-time-ok\n");

    zlog_finish();

    content = read_entire_file(path);
    TEST_ASSERT(strstr(content, "[@(unknown):123] null-filename-ok\n") != NULL);
    TEST_ASSERT(strstr(content, "[@(unknown):456] null-filename-time-ok\n") != NULL);
    free(content);
    unlink(path);
}

static void test_stdout_stderr_not_closed(void)
{
    zlog_init_stdout();
    zlogf(ZLOG_INFO_LOG_MSG, "stdout check\n");
    zlog_finish();

    /* stdout must remain open and usable after zlog_finish() */
    TEST_ASSERT(fputs("", stdout) != EOF);
    TEST_ASSERT(fflush(stdout) == 0);

    zlog_init_stderr();
    zlogf(ZLOG_INFO_LOG_MSG, "stderr check\n");
    zlog_finish();

    /* stderr must remain open and usable after zlog_finish() */
    TEST_ASSERT(fputs("", stderr) != EOF);
    TEST_ASSERT(fflush(stderr) == 0);
}

static void test_reinit_no_leak(void)
{
    char path1[256];
    char path2[256];
    char *content1;
    char *content2;

    make_temp_path(path1, sizeof(path1), "reinit1");
    make_temp_path(path2, sizeof(path2), "reinit2");

    zlog_init(path1);
    zlogf(ZLOG_INFO_LOG_MSG, "first-file-entry\n");
    zlog_init(path2);
    TEST_ASSERT(strcmp(zlog_get_log_file_name(), path2) == 0);
    zlogf(ZLOG_INFO_LOG_MSG, "second-file-entry\n");
    zlog_finish();

    content1 = read_entire_file(path1);
    content2 = read_entire_file(path2);
    TEST_ASSERT(strstr(content1, "first-file-entry\n") != NULL);
    TEST_ASSERT(strstr(content2, "second-file-entry\n") != NULL);

    free(content1);
    free(content2);
    unlink(path1);
    unlink(path2);
}

struct worker_args {
    int thread_id;
    int iterations;
};

static void *mt_worker(void *arg)
{
    struct worker_args *wa = (struct worker_args *)arg;
    int i;

    for (i = 0; i < wa->iterations; i++) {
        zlogf_time(ZLOG_INFO_LOG_MSG, "t=%d i=%d\n", wa->thread_id, i);
        zlog_time(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "t=%d i=%d\n", wa->thread_id, i);
        if ((i % 25) == 0) {
            zlog_flush_buffer();
        }
    }
    return NULL;
}

static void test_multithreaded_and_flush_thread(void)
{
    enum { NUM_THREADS = 4, ITERS = 100 };
    pthread_t threads[NUM_THREADS];
    struct worker_args args[NUM_THREADS];
    char path[256];
    char *content;
    int i;

    make_temp_path(path, sizeof(path), "mt");
    zlog_init(path);
    zlog_init_flush_thread_with_interval(1);
    /* Calling again should update interval without spawning a duplicate thread */
    zlog_init_flush_thread_with_interval(2);

    for (i = 0; i < NUM_THREADS; i++) {
        args[i].thread_id = i;
        args[i].iterations = ITERS;
        TEST_ASSERT(pthread_create(&threads[i], NULL, mt_worker, &args[i]) == 0);
    }

    for (i = 0; i < NUM_THREADS; i++) {
        TEST_ASSERT(pthread_join(threads[i], NULL) == 0);
    }

    /* zlog_finish must wake up and join the flush thread immediately without UAF */
    zlog_finish();

    content = read_entire_file(path);
    TEST_ASSERT(strstr(content, "t=0 i=0\n") != NULL);
    TEST_ASSERT(strstr(content, "t=3 i=99\n") != NULL);
    free(content);
    unlink(path);
}

static void *lifecycle_racer(void *arg)
{
    int i;
    int id = *(int *)arg;

    for (i = 0; i < 20; i++) {
        if ((id & 1) == 0) {
            zlog_init_flush_thread_with_interval(1);
        } else {
            zlog_finish();
        }
    }
    return NULL;
}

static void test_concurrent_lifecycle(void)
{
    enum { NUM_RACERS = 4 };
    pthread_t threads[NUM_RACERS];
    int ids[NUM_RACERS];
    int i;

    zlog_init_stdout();
    for (i = 0; i < NUM_RACERS; i++) {
        ids[i] = i;
        TEST_ASSERT(pthread_create(&threads[i], NULL, lifecycle_racer, &ids[i]) == 0);
    }
    for (i = 0; i < NUM_RACERS; i++) {
        TEST_ASSERT(pthread_join(threads[i], NULL) == 0);
    }
    zlog_finish();
}

int main(void)
{
    test_basic_file_logging();
    test_buffer_overflow_safety();
    test_null_and_invalid_inputs();
    test_stdout_stderr_not_closed();
    test_reinit_no_leak();
    test_multithreaded_and_flush_thread();
    test_concurrent_lifecycle();

    printf("All zlog tests passed!\n");
    return 0;
}
