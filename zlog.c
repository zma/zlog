/*
 * zlog - a lightweight, low-latency in-memory C logging library
 * https://github.com/zma/zlog
 * Released under The Unlicense (public domain)
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "zlog-config.h"
#include "zlog.h"

/* -------------------------------------------------------------- */
/* Publicly visible legacy state */

FILE *zlog_fout = NULL;
const char *zlog_file_log_name = NULL;

#ifndef ZLOG_DISABLE_LOG

/* -------------------------------------------------------------- */
/* Internal state (omitted completely when ZLOG_DISABLE_LOG is set) */

static char *_zlog_file_log_name_owned = NULL;
static char _zlog_buffer[ZLOG_BUFFER_SIZE][ZLOG_BUFFER_STR_MAX_LEN];
static size_t _zlog_buffer_size = 0;

/*
 * Lock ordering invariant: always acquire _zlog_lifecycle_mutex BEFORE
 * _zlog_buffer_mutex. Hot-path logging functions and the background flush
 * thread only ever acquire _zlog_buffer_mutex.
 */
static pthread_mutex_t _zlog_lifecycle_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t _zlog_buffer_mutex = PTHREAD_MUTEX_INITIALIZER;

static pthread_cond_t _zlog_flush_cond;
static pthread_once_t _zlog_cond_once = PTHREAD_ONCE_INIT;
static int _zlog_cond_use_monotonic = 0;

static pthread_t _zlog_flush_thread;
static int _zlog_flush_thread_running = 0;
static int _zlog_flush_thread_stop = 0;
static int _zlog_flush_interval_sec = ZLOG_FLUSH_INTERVAL_SEC;

/* -------------------------------------------------------------- */

static void _zlog_init_cond_once(void)
{
#if defined(_POSIX_CLOCK_SELECTION) && (_POSIX_CLOCK_SELECTION > 0) && !defined(__APPLE__)
    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr) == 0) {
        if (pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0 &&
            pthread_cond_init(&_zlog_flush_cond, &attr) == 0) {
            _zlog_cond_use_monotonic = 1;
            pthread_condattr_destroy(&attr);
            return;
        }
        pthread_condattr_destroy(&attr);
    }
#endif
    pthread_cond_init(&_zlog_flush_cond, NULL);
    _zlog_cond_use_monotonic = 0;
}

static inline void _zlog_buffer_lock(void)
{
    pthread_mutex_lock(&_zlog_buffer_mutex);
}

static inline void _zlog_buffer_unlock(void)
{
    pthread_mutex_unlock(&_zlog_buffer_mutex);
}

static void _zlog_strerror(int errnum, char *buf, size_t buflen)
{
    if (buflen == 0) {
        return;
    }
    buf[0] = '\0';
#if defined(__GLIBC__) && defined(_GNU_SOURCE)
    {
        const char *msg = strerror_r(errnum, buf, buflen);
        if (msg && msg != buf) {
            snprintf(buf, buflen, "%s", msg);
        }
    }
#else
    if (strerror_r(errnum, buf, buflen) != 0) {
        snprintf(buf, buflen, "Unknown error %d", errnum);
    }
#endif
    buf[buflen - 1] = '\0';
}

/* Error reporting */
static inline void print_error(const char *function_name, const char *error_msg)
{
    fprintf(stderr, "Error in function %s: %s\n", function_name, error_msg);
}

static void _zlog_flush_buffer(void)
{
    size_t i;

    if (!zlog_fout) {
        _zlog_buffer_size = 0;
        return;
    }

    for (i = 0; i < _zlog_buffer_size; i++) {
        if (fputs(_zlog_buffer[i], zlog_fout) == EOF) {
            break;
        }
    }
    (void)fflush(zlog_fout);
    _zlog_buffer_size = 0;
}

static void _zlog_close_output_locked(void)
{
    if (zlog_fout != NULL && zlog_fout != stdout && zlog_fout != stderr) {
        fclose(zlog_fout);
    }
    zlog_fout = NULL;

    if (_zlog_file_log_name_owned != NULL) {
        free(_zlog_file_log_name_owned);
        _zlog_file_log_name_owned = NULL;
    }
    zlog_file_log_name = NULL;
}

/*
 * Acquire the next buffer slot under lock.
 * First call zlog_get_buffer(), write to the returned slot,
 * then call zlog_finish_buffer().
 *
 * zlog_get_buffer() may flush the buffer when full, requiring I/O.
 */
static inline char *zlog_get_buffer(void)
{
    _zlog_buffer_lock();
    if (_zlog_buffer_size >= ZLOG_BUFFER_SIZE) {
        _zlog_flush_buffer();
    }

    return _zlog_buffer[_zlog_buffer_size++];
}

static inline void zlog_finish_buffer(void)
{
#ifdef ZLOG_FORCE_FLUSH_BUFFER
    _zlog_flush_buffer();
#endif
    _zlog_buffer_unlock();
}

static void _zlog_get_time(char *timebuf, size_t timebuf_len, long *usec_out)
{
    struct timespec ts;
    struct tm tm_buf;

    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        ts.tv_sec = 0;
        ts.tv_nsec = 0;
    }
    *usec_out = ts.tv_nsec / 1000L;

    if (localtime_r(&ts.tv_sec, &tm_buf) != NULL) {
        snprintf(timebuf, timebuf_len, "%02d:%02d:%02d",
                 tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec);
    } else {
        snprintf(timebuf, timebuf_len, "00:00:00");
    }
}

static void _zlog_append_vfmt(char *buffer, size_t offset, char const *fmt, va_list va)
    ZLOG_PRINTF_ATTR(3, 0);

static void _zlog_append_vfmt(char *buffer, size_t offset, char const *fmt, va_list va)
{
    if (offset < ZLOG_BUFFER_STR_MAX_LEN - 1) {
        int written = vsnprintf(buffer + offset, ZLOG_BUFFER_STR_MAX_LEN - offset, fmt, va);
        if (written < 0) {
            buffer[offset] = '\0';
        }
    }
    buffer[ZLOG_BUFFER_STR_MAX_LEN - 1] = '\0';
}

static size_t _zlog_prefix_offset(char *buffer, int prefix_len)
{
    if (prefix_len < 0) {
        buffer[0] = '\0';
        return 0;
    }
    if ((size_t)prefix_len >= ZLOG_BUFFER_STR_MAX_LEN) {
        return ZLOG_BUFFER_STR_MAX_LEN - 1;
    }
    return (size_t)prefix_len;
}

static void *zlog_buffer_flush_thread(void *arg)
{
    struct timespec last_flush_ts;
    struct timespec now_ts;
    struct timespec wait_ts;
    clockid_t wait_clock;
    int interval;
    int sleep_time_sec;
    int wait_rc;

    (void)arg;

    wait_clock = _zlog_cond_use_monotonic ? CLOCK_MONOTONIC : CLOCK_REALTIME;

    if (clock_gettime(CLOCK_MONOTONIC, &last_flush_ts) != 0) {
        last_flush_ts.tv_sec = 0;
        last_flush_ts.tv_nsec = 0;
    }

    _zlog_buffer_lock();
    while (!_zlog_flush_thread_stop) {
        interval = _zlog_flush_interval_sec;
        sleep_time_sec = (ZLOG_SLEEP_TIME_SEC > interval) ? interval : ZLOG_SLEEP_TIME_SEC;
        if (sleep_time_sec < 1) {
            sleep_time_sec = 1;
        }

        if (clock_gettime(wait_clock, &wait_ts) == 0) {
            wait_ts.tv_sec += sleep_time_sec;
            wait_rc = pthread_cond_timedwait(&_zlog_flush_cond, &_zlog_buffer_mutex, &wait_ts);
            if (wait_rc != 0 && wait_rc != ETIMEDOUT && wait_rc != EINTR) {
                _zlog_buffer_unlock();
                sleep((unsigned int)sleep_time_sec);
                _zlog_buffer_lock();
            }
        } else {
            _zlog_buffer_unlock();
            sleep((unsigned int)sleep_time_sec);
            _zlog_buffer_lock();
        }

        if (_zlog_flush_thread_stop) {
            break;
        }

        if (clock_gettime(CLOCK_MONOTONIC, &now_ts) == 0 &&
            (now_ts.tv_sec - last_flush_ts.tv_sec) >= _zlog_flush_interval_sec) {
            _zlog_flush_buffer();
            last_flush_ts = now_ts;
        } else if (_zlog_buffer_size >= (size_t)ZLOG_BUFFER_FLUSH_SIZE) {
            _zlog_flush_buffer();
            if (clock_gettime(CLOCK_MONOTONIC, &now_ts) == 0) {
                last_flush_ts = now_ts;
            }
        }
    }
    _zlog_buffer_unlock();

    return NULL;
}

#endif /* !ZLOG_DISABLE_LOG */

/* -------------------------------------------------------------- */

void zlog_init(char const *log_file)
{
#ifdef ZLOG_DISABLE_LOG
    (void)log_file;
    return;
#else
    int fd;
    int flags;
    FILE *fp;
    char *name_copy;
    char errbuf[128];

    if (!log_file || log_file[0] == '\0') {
        print_error(__func__, "log_file must be a non-empty path");
        return;
    }

    name_copy = strdup(log_file);
    if (!name_copy) {
        _zlog_strerror(errno, errbuf, sizeof(errbuf));
        print_error(__func__, errbuf);
        return;
    }

    flags = O_WRONLY | O_CREAT | O_APPEND;
#ifdef O_CLOEXEC
    flags |= O_CLOEXEC;
#endif
    fd = open(log_file, flags, 0644);
    if (fd < 0) {
        _zlog_strerror(errno, errbuf, sizeof(errbuf));
        print_error(__func__, errbuf);
        free(name_copy);
        return;
    }
#ifndef O_CLOEXEC
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif

    fp = fdopen(fd, "a");
    if (!fp) {
        _zlog_strerror(errno, errbuf, sizeof(errbuf));
        print_error(__func__, errbuf);
        close(fd);
        free(name_copy);
        return;
    }

    _zlog_buffer_lock();
    _zlog_flush_buffer();
    _zlog_close_output_locked();
    zlog_fout = fp;
    _zlog_file_log_name_owned = name_copy;
    zlog_file_log_name = name_copy;
    _zlog_buffer_unlock();
#endif
}

void zlog_init_stdout(void)
{
#ifdef ZLOG_DISABLE_LOG
    return;
#else
    _zlog_buffer_lock();
    _zlog_flush_buffer();
    _zlog_close_output_locked();
    zlog_fout = stdout;
    _zlog_buffer_unlock();
#endif
}

void zlog_init_stderr(void)
{
#ifdef ZLOG_DISABLE_LOG
    return;
#else
    _zlog_buffer_lock();
    _zlog_flush_buffer();
    _zlog_close_output_locked();
    zlog_fout = stderr;
    _zlog_buffer_unlock();
#endif
}

void zlog_init_flush_thread(void)
{
    zlog_init_flush_thread_with_interval(ZLOG_FLUSH_INTERVAL_SEC);
}

void zlog_init_flush_thread_with_interval(int interval_sec)
{
#ifdef ZLOG_DISABLE_LOG
    (void)interval_sec;
    return;
#else
    int rc;
    int created = 0;
    char errbuf[128];

    if (interval_sec <= 0) {
        print_error(__func__, "interval_sec must be greater than 0");
        return;
    }

    pthread_once(&_zlog_cond_once, _zlog_init_cond_once);

    pthread_mutex_lock(&_zlog_lifecycle_mutex);
    _zlog_buffer_lock();
    if (_zlog_flush_thread_running) {
        _zlog_flush_interval_sec = interval_sec;
        pthread_cond_signal(&_zlog_flush_cond);
        _zlog_buffer_unlock();
        pthread_mutex_unlock(&_zlog_lifecycle_mutex);
        return;
    }

    _zlog_flush_interval_sec = interval_sec;
    _zlog_flush_thread_stop = 0;

    rc = pthread_create(&_zlog_flush_thread, NULL, zlog_buffer_flush_thread, NULL);
    if (rc != 0) {
        _zlog_buffer_unlock();
        pthread_mutex_unlock(&_zlog_lifecycle_mutex);
        _zlog_strerror(rc, errbuf, sizeof(errbuf));
        print_error(__func__, errbuf);
        return;
    }

    _zlog_flush_thread_running = 1;
    created = 1;
    _zlog_buffer_unlock();
    pthread_mutex_unlock(&_zlog_lifecycle_mutex);

    if (created) {
        zlogf_time(ZLOG_LOG_LEVEL, "Flush thread is created.\n");
    }
#endif
}

void zlog_flush_buffer(void)
{
#ifdef ZLOG_DISABLE_LOG
    return;
#else
    _zlog_buffer_lock();
    _zlog_flush_buffer();
    _zlog_buffer_unlock();
#endif
}

void zlog_finish(void)
{
#ifdef ZLOG_DISABLE_LOG
    return;
#else
    pthread_t thr;
    int should_join = 0;

    pthread_mutex_lock(&_zlog_lifecycle_mutex);

    _zlog_buffer_lock();
    if (_zlog_flush_thread_running) {
        _zlog_flush_thread_stop = 1;
        pthread_cond_signal(&_zlog_flush_cond);
        thr = _zlog_flush_thread;
        should_join = 1;
    }
    _zlog_buffer_unlock();

    if (should_join) {
        pthread_join(thr, NULL);
    }

    _zlog_buffer_lock();
    _zlog_flush_thread_running = 0;
    _zlog_flush_thread_stop = 0;
    _zlog_flush_buffer();
    _zlog_close_output_locked();
    _zlog_buffer_unlock();

    pthread_mutex_unlock(&_zlog_lifecycle_mutex);
#endif
}

void zlogf(int msg_level, char const *fmt, ...)
{
#ifdef ZLOG_DISABLE_LOG
    (void)msg_level;
    (void)fmt;
    return;
#else
    if (!fmt) {
        return;
    }

    if (msg_level <= ZLOG_LOG_LEVEL) {
        va_list va;
        char *buffer = zlog_get_buffer();

        va_start(va, fmt);
        _zlog_append_vfmt(buffer, 0, fmt, va);
        va_end(va);

        zlog_finish_buffer();
    }
#endif
}

void zlogf_time(int msg_level, char const *fmt, ...)
{
#ifdef ZLOG_DISABLE_LOG
    (void)msg_level;
    (void)fmt;
    return;
#else
    if (!fmt) {
        return;
    }

    if (msg_level <= ZLOG_LOG_LEVEL) {
        char timebuf[ZLOG_BUFFER_TIME_STR_MAX_LEN];
        long usec;
        char *buffer;
        int prefix_len;
        size_t offset;
        va_list va;

        _zlog_get_time(timebuf, sizeof(timebuf), &usec);

        buffer = zlog_get_buffer();
        prefix_len = snprintf(buffer, ZLOG_BUFFER_STR_MAX_LEN, "[%s.%06lds] ", timebuf, usec);
        offset = _zlog_prefix_offset(buffer, prefix_len);

        va_start(va, fmt);
        _zlog_append_vfmt(buffer, offset, fmt, va);
        va_end(va);

        zlog_finish_buffer();
    }
#endif
}

void zlog_time(int msg_level, char const *filename, int line, char const *fmt, ...)
{
#ifdef ZLOG_DISABLE_LOG
    (void)msg_level;
    (void)filename;
    (void)line;
    (void)fmt;
    return;
#else
    if (!fmt) {
        return;
    }

    if (msg_level <= ZLOG_LOG_LEVEL) {
        char timebuf[ZLOG_BUFFER_TIME_STR_MAX_LEN];
        long usec;
        char *buffer;
        const char *safe_filename = filename ? filename : "(unknown)";
        int prefix_len;
        size_t offset;
        va_list va;

        _zlog_get_time(timebuf, sizeof(timebuf), &usec);

        buffer = zlog_get_buffer();
        prefix_len = snprintf(buffer, ZLOG_BUFFER_STR_MAX_LEN,
                              "[%s.%06lds] [@%s:%d] ", timebuf, usec, safe_filename, line);
        offset = _zlog_prefix_offset(buffer, prefix_len);

        va_start(va, fmt);
        _zlog_append_vfmt(buffer, offset, fmt, va);
        va_end(va);

        zlog_finish_buffer();
    }
#endif
}

void zlog(int msg_level, char const *filename, int line, char const *fmt, ...)
{
#ifdef ZLOG_DISABLE_LOG
    (void)msg_level;
    (void)filename;
    (void)line;
    (void)fmt;
    return;
#else
    if (!fmt) {
        return;
    }

    if (msg_level <= ZLOG_LOG_LEVEL) {
        char *buffer;
        const char *safe_filename = filename ? filename : "(unknown)";
        int prefix_len;
        size_t offset;
        va_list va;

        buffer = zlog_get_buffer();
        prefix_len = snprintf(buffer, ZLOG_BUFFER_STR_MAX_LEN,
                              "[@%s:%d] ", safe_filename, line);
        offset = _zlog_prefix_offset(buffer, prefix_len);

        va_start(va, fmt);
        _zlog_append_vfmt(buffer, offset, fmt, va);
        va_end(va);

        zlog_finish_buffer();
    }
#endif
}

const char *zlog_get_log_file_name(void)
{
#ifdef ZLOG_DISABLE_LOG
    return NULL;
#else
    const char *name;

    _zlog_buffer_lock();
    name = zlog_file_log_name;
    _zlog_buffer_unlock();
    return name;
#endif
}

/* End zlog utilities */
