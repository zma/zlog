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
    char path[256];
    FILE *fp;
    long sz;

    snprintf(path, sizeof(path), "/tmp/zlog_test_disabled_%ld.log", (long)getpid());
    unlink(path);

    zlog_init(path);
    TEST_ASSERT(zlog_get_log_file_name() == NULL);

    zlogf(ZLOG_INFO_LOG_MSG, "should not be logged\n");
    zlogf_time(ZLOG_INFO_LOG_MSG, "should not be logged\n");
    zlog(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "should not be logged\n");
    zlog_time(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "should not be logged\n");
    zlog_flush_buffer();
    zlog_finish();

    fp = fopen(path, "rb");
    TEST_ASSERT(fp != NULL);
    TEST_ASSERT(fseek(fp, 0, SEEK_END) == 0);
    sz = ftell(fp);
    TEST_ASSERT(sz == 0);
    fclose(fp);
    unlink(path);

    printf("All zlog disabled-mode tests passed!\n");
    return 0;
}
