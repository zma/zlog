/*
 * zlog - a lightweight, low-latency in-memory C logging library
 * https://github.com/zma/zlog
 * Released under The Unlicense (public domain)
 */

#ifndef ZLOG_H_
#define ZLOG_H_

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Helper macro expanding to current source file and line number for zlog()/zlog_time(). */
#define ZLOG_LOC __FILE__, __LINE__

/** Log message severity levels. */
#define ZLOG_DEBUG_LOG_MSG 1
#define ZLOG_INFO_LOG_MSG 0

#ifndef ZLOG_LOG_LEVEL
#ifdef DEBUG
#define ZLOG_LOG_LEVEL 1
#else
#define ZLOG_LOG_LEVEL 0
#endif
#endif

#if defined(__GNUC__) || defined(__clang__)
#define ZLOG_PRINTF_ATTR(fmt_idx, arg_idx) __attribute__((format(printf, fmt_idx, arg_idx)))
#else
#define ZLOG_PRINTF_ATTR(fmt_idx, arg_idx)
#endif

/** Active output stream (managed by zlog_init* and zlog_finish). */
extern FILE *zlog_fout;

/** Active log file path if initialized with zlog_init(), otherwise NULL. */
extern const char *zlog_file_log_name;

/* Start API */

/**
 * Initialize zlog to append logs to a file.
 *
 * @param log_file Non-empty path to the destination log file.
 */
void zlog_init(char const *log_file);

/** Initialize zlog to write logs to stdout. */
void zlog_init_stdout(void);

/** Initialize zlog to write logs to stderr. */
void zlog_init_stderr(void);

/**
 * Start the background flush thread using the default ZLOG_FLUSH_INTERVAL_SEC interval.
 */
void zlog_init_flush_thread(void);

/**
 * Start the background flush thread with a custom flush interval in seconds.
 * If the flush thread is already running, updates its flush interval.
 *
 * @param interval_sec Flush interval in seconds (must be > 0).
 */
void zlog_init_flush_thread_with_interval(int interval_sec);

/**
 * Stop the background flush thread (if running), flush all remaining buffered
 * entries, close the log file (if not stdout/stderr), and free internal resources.
 */
void zlog_finish(void);

/** Explicitly flush all buffered log entries to the active output stream. */
void zlog_flush_buffer(void);

/**
 * Log a printf-formatted message.
 *
 * @param msg_level Message level (ZLOG_INFO_LOG_MSG or ZLOG_DEBUG_LOG_MSG).
 * @param fmt       printf-style format string.
 */
void zlogf(int msg_level, char const *fmt, ...) ZLOG_PRINTF_ATTR(2, 3);

/**
 * Log a printf-formatted message prefixed with a local timestamp ([HH:MM:SS.uuuuuus]).
 *
 * @param msg_level Message level (ZLOG_INFO_LOG_MSG or ZLOG_DEBUG_LOG_MSG).
 * @param fmt       printf-style format string.
 */
void zlogf_time(int msg_level, char const *fmt, ...) ZLOG_PRINTF_ATTR(2, 3);

/**
 * Log a printf-formatted message prefixed with source filename and line ([@file:line]).
 * Use ZLOG_LOC to pass __FILE__ and __LINE__.
 *
 * @param msg_level Message level (ZLOG_INFO_LOG_MSG or ZLOG_DEBUG_LOG_MSG).
 * @param filename  Source filename (or NULL).
 * @param line      Source line number.
 * @param fmt       printf-style format string.
 */
void zlog(int msg_level, char const *filename, int line, char const *fmt, ...) ZLOG_PRINTF_ATTR(4, 5);

/**
 * Log a printf-formatted message prefixed with timestamp, filename, and line.
 * Use ZLOG_LOC to pass __FILE__ and __LINE__.
 *
 * @param msg_level Message level (ZLOG_INFO_LOG_MSG or ZLOG_DEBUG_LOG_MSG).
 * @param filename  Source filename (or NULL).
 * @param line      Source line number.
 * @param fmt       printf-style format string.
 */
void zlog_time(int msg_level, char const *filename, int line, char const *fmt, ...) ZLOG_PRINTF_ATTR(4, 5);

/**
 * Return the path passed to zlog_init(), or NULL if logging to stdout/stderr,
 * uninitialized, finished, or compiled with ZLOG_DISABLE_LOG.
 *
 * The returned pointer borrows internal storage and remains valid only until
 * the next call to zlog_init* or zlog_finish().
 */
const char *zlog_get_log_file_name(void);

/* End API */

#ifdef __cplusplus
}
#endif

#endif /* ZLOG_H_ */
