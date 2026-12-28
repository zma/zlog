/*
 * zlog usage example
 * https://github.com/zma/zlog
 */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "zlog.h"

int main(int argc, char *argv[])
{
    int i;

    /* Log to stdout */
    zlog_init_stdout();

    /* Or log to a file:
     * zlog_init("/tmp/zlog.log");
     */

    /* Optional: create a background thread that flushes buffered logs periodically.
     * Otherwise, logs are flushed automatically when the buffer fills up,
     * or explicitly via zlog_flush_buffer() / zlog_finish(). */
    zlog_init_flush_thread_with_interval(2);

    /* With timestamp */
    zlogf_time(ZLOG_DEBUG_LOG_MSG, "zlog is initialized (debug)\n");
    zlogf_time(ZLOG_INFO_LOG_MSG, "zlog is initialized (info)\n");

    /* Without timestamp */
    zlogf(ZLOG_INFO_LOG_MSG, "Command line:\n");
    for (i = 0; i < argc; i++) {
        zlogf(ZLOG_INFO_LOG_MSG, "argv[%d]: %s\n", i, argv[i]);
        zlogf(ZLOG_DEBUG_LOG_MSG, "(DEBUG) argv[%d]: %s\n", i, argv[i]);
    }
    zlogf(ZLOG_INFO_LOG_MSG, "\n");

    zlogf_time(ZLOG_INFO_LOG_MSG, "Flushing buffer explicitly.\n");
    zlog_flush_buffer();

    /* With source file, line number, and timestamp */
    zlog_time(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "Log with file and line (timestamped).\n");
    zlog_time(ZLOG_DEBUG_LOG_MSG, ZLOG_LOC, "(DEBUG) Log with file and line (timestamped).\n");

    /* With source file and line number, without timestamp */
    zlog(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "Log with file and line (no timestamp).\n");

    /* Wait briefly to demonstrate background flush thread */
    printf("Waiting 3 seconds for background flush thread...\n");
    sleep(3);

    zlogf_time(ZLOG_INFO_LOG_MSG, "Finished using zlog.\n");

    /* Stop flush thread, flush all remaining logs, and release resources */
    zlog_finish();

    return 0;
}
