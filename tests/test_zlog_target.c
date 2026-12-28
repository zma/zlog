#include "zlog.h"

int main(void)
{
    zlog_init_stdout();
    zlogf(ZLOG_INFO_LOG_MSG, "zlog target smoke test\n");
    zlogf_time(ZLOG_DEBUG_LOG_MSG, "zlog debug smoke test\n");
    zlog_flush_buffer();
    zlog_finish();
    return 0;
}
