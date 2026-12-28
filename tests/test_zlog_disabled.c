#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "zlog.h"

#define TEST_ASSERT(cond)                                                          \
    do {                                                                           \
        if (!(cond)) {                                                             \
            fprintf(stderr, "Assertion failed: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            abort();                                                               \
        }                                                                          \
    } while (0)

int main(void)
{
    char tmpl[] = "/tmp/zlog_test_disabled_XXXXXX";
    int fd = mkstemp(tmpl);
    FILE *fp;

    TEST_ASSERT(fd >= 0);
    close(fd);
    /* Remove the file so we can verify zlog_init() does NOT recreate it */
    TEST_ASSERT(unlink(tmpl) == 0);

    zlog_init(tmpl);
    TEST_ASSERT(zlog_get_log_file_name() == NULL);

    /* Flush thread init & finish must be safe no-ops in disabled mode */
    zlog_init_flush_thread_with_interval(1);

    zlogf(ZLOG_INFO_LOG_MSG, "should not be logged\n");
    zlogf_time(ZLOG_INFO_LOG_MSG, "should not be logged\n");
    zlog(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "should not be logged\n");
    zlog_time(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "should not be logged\n");
    zlog_flush_buffer();
    zlog_finish();

    /* Verify no log file was created on disk */
    fp = fopen(tmpl, "rb");
    TEST_ASSERT(fp == NULL);

    printf("All zlog disabled-mode tests passed!\n");
    return 0;
}
