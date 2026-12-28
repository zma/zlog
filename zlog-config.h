#ifndef ZLOG_CONFIG_H_
#define ZLOG_CONFIG_H_

/* Define ZLOG_DISABLE_LOG to compile out all logging and buffer allocation. */
/* #define ZLOG_DISABLE_LOG 1 */

#ifndef ZLOG_BUFFER_STR_MAX_LEN
#define ZLOG_BUFFER_STR_MAX_LEN 512
#endif

/*
 * Number of buffered log lines kept in memory before an automatic flush.
 * Default: 16384 entries (~8 MiB with 512-byte lines).
 * Override at compile time via -DZLOG_BUFFER_SIZE=... or CMake options.
 */
#ifndef ZLOG_BUFFER_SIZE
#define ZLOG_BUFFER_SIZE (1U << 14)
#endif

/* ZLOG_BUFFER_TIME_STR_MAX_LEN must be strictly less than ZLOG_BUFFER_STR_MAX_LEN */
#ifndef ZLOG_BUFFER_TIME_STR_MAX_LEN
#define ZLOG_BUFFER_TIME_STR_MAX_LEN 64
#endif

/* Only for debugging; enabling this flushes on every log entry and slows down logging. */
/* #define ZLOG_FORCE_FLUSH_BUFFER */

#ifndef ZLOG_FLUSH_INTERVAL_SEC
#define ZLOG_FLUSH_INTERVAL_SEC 180
#endif

#ifndef ZLOG_SLEEP_TIME_SEC
#define ZLOG_SLEEP_TIME_SEC 10
#endif

/*
 * Flush threshold used by the background flush thread (80% of ZLOG_BUFFER_SIZE).
 * Computed with overflow-safe integer arithmetic.
 */
#ifndef ZLOG_BUFFER_FLUSH_SIZE
#define ZLOG_BUFFER_FLUSH_SIZE ((ZLOG_BUFFER_SIZE) - ((ZLOG_BUFFER_SIZE) / 5))
#endif

/* Compile-time configuration validation */
#if ZLOG_BUFFER_STR_MAX_LEN <= 1
#error "ZLOG_BUFFER_STR_MAX_LEN must be greater than 1"
#endif

#if ZLOG_BUFFER_SIZE <= 0
#error "ZLOG_BUFFER_SIZE must be greater than 0"
#endif

#if ZLOG_BUFFER_FLUSH_SIZE < 0
#error "ZLOG_BUFFER_FLUSH_SIZE must be greater than or equal to 0"
#endif

#if ZLOG_BUFFER_TIME_STR_MAX_LEN <= 1 || ZLOG_BUFFER_TIME_STR_MAX_LEN >= ZLOG_BUFFER_STR_MAX_LEN
#error "ZLOG_BUFFER_TIME_STR_MAX_LEN must be > 1 and < ZLOG_BUFFER_STR_MAX_LEN"
#endif

#if ZLOG_FLUSH_INTERVAL_SEC <= 0
#error "ZLOG_FLUSH_INTERVAL_SEC must be greater than 0"
#endif

#if ZLOG_SLEEP_TIME_SEC <= 0
#error "ZLOG_SLEEP_TIME_SEC must be greater than 0"
#endif

#endif /* ZLOG_CONFIG_H_ */
