# zlog API Reference

`zlog` is a lightweight, thread-safe, in-memory C logging library built on standard C99 and POSIX `pthreads`.

Include the public header in your C or C++ translation unit:

```c
#include "zlog.h"
```

All public symbols are wrapped in `extern "C"` when compiled as C++.

---

## Table of Contents

1. [Log Levels & Macros](#log-levels--macros)
2. [Compile-Time Configuration](#compile-time-configuration)
3. [Lifecycle Functions](#lifecycle-functions)
4. [Logging Functions](#logging-functions)
5. [Inspection Functions](#inspection-functions)
6. [Global Symbols](#global-symbols)
7. [Output Formats](#output-formats)
8. [Thread Safety & Behavior](#thread-safety--behavior)
9. [Complete Example](#complete-example)

---

## Log Levels & Macros

| Macro | Value | Description |
| --- | --- | --- |
| `ZLOG_INFO_LOG_MSG` | `0` | Standard informational log message. Always logged unless `ZLOG_DISABLE_LOG` is defined. |
| `ZLOG_DEBUG_LOG_MSG` | `1` | Debug log message. Logged only when `ZLOG_LOG_LEVEL >= 1` (e.g. compiled with `-DDEBUG`). |
| `ZLOG_LOG_LEVEL` | `0` (default) or `1` (with `-DDEBUG`) | Active compile-time log threshold. Messages with `msg_level <= ZLOG_LOG_LEVEL` are recorded. Can be overridden with `-DZLOG_LOG_LEVEL=...`. |
| `ZLOG_LOC` | `__FILE__, __LINE__` | Convenience macro expanding to the current source file path and line number for `zlog()` and `zlog_time()`. |

---

## Compile-Time Configuration

Defined in [`zlog-config.h`](../zlog-config.h). Every macro is guarded by `#ifndef` and can be overridden via `-D<MACRO>=<VALUE>` or the matching CMake option.

| Macro | Default | Constraints | Description |
| --- | --- | --- | --- |
| `ZLOG_BUFFER_STR_MAX_LEN` | `512` | `> 1` | Maximum length in bytes of a single formatted log line (including the prefix and trailing NUL byte). Longer entries are safely truncated. |
| `ZLOG_BUFFER_SIZE` | `16384` (`1U << 14`) | `> 0` | Maximum number of log entries buffered in memory before an automatic synchronous flush (~8 MiB at default line length). |
| `ZLOG_BUFFER_TIME_STR_MAX_LEN` | `64` | `> 1` and `< ZLOG_BUFFER_STR_MAX_LEN` | Internal stack buffer size for formatting timestamps. |
| `ZLOG_FLUSH_INTERVAL_SEC` | `180` | `> 0` | Default periodic flush interval (in seconds) used by `zlog_init_flush_thread()`. |
| `ZLOG_SLEEP_TIME_SEC` | `10` | `> 0` | Maximum wake interval (in seconds) used by the background flush thread to check buffer utilization. |
| `ZLOG_BUFFER_FLUSH_SIZE` | `80%` of `ZLOG_BUFFER_SIZE` | `>= 0` | Entry count threshold at which the background flush thread flushes early. |
| `ZLOG_FORCE_FLUSH_BUFFER` | *(undefined)* | — | When defined, flushes immediately after every log call. Useful for debugging crashes; reduces throughput. |
| `ZLOG_DISABLE_LOG` | *(undefined)* | — | When defined, all `zlog` functions become no-ops (no buffer allocated, no files opened, no flush thread spawned) and `zlog_get_log_file_name()` returns `NULL`. |

---

## Lifecycle Functions

### `zlog_init`

```c
void zlog_init(char const *log_file);
```

Opens `log_file` in append mode (`O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC`, mode `0644`) and sets it as the active log destination.

- If `zlog` was already initialized, any buffered entries are flushed and the previous log file (if not `stdout`/`stderr`) is closed before switching.
- If `log_file` is `NULL`, empty, or cannot be opened, an error is printed to `stderr` and the existing output stream is left unchanged.

### `zlog_init_stdout`

```c
void zlog_init_stdout(void);
```

Flushes and closes any previously opened log file, then directs subsequent log output to `stdout`.

### `zlog_init_stderr`

```c
void zlog_init_stderr(void);
```

Flushes and closes any previously opened log file, then directs subsequent log output to `stderr`.

### `zlog_init_flush_thread`

```c
void zlog_init_flush_thread(void);
```

Starts the background flush thread with the default `ZLOG_FLUSH_INTERVAL_SEC` interval. Equivalent to `zlog_init_flush_thread_with_interval(ZLOG_FLUSH_INTERVAL_SEC)`.

### `zlog_init_flush_thread_with_interval`

```c
void zlog_init_flush_thread_with_interval(int interval_sec);
```

Starts a background thread that flushes buffered entries whenever either:
- at least `interval_sec` monotonic seconds have elapsed since the last flush, or
- the buffered entry count reaches `ZLOG_BUFFER_FLUSH_SIZE`.

Notes:
- `interval_sec` must be `> 0`; non-positive values print an error to `stderr` and are ignored.
- Calling this function while a flush thread is already running updates its interval without spawning a duplicate thread.
- The thread is cleanly signaled and joined by `zlog_finish()`.

### `zlog_flush_buffer`

```c
void zlog_flush_buffer(void);
```

Acquires the internal mutex, writes all currently buffered entries to the active output stream, calls `fflush()`, and resets the buffer count to `0`. Safe to call even if `zlog` has not been initialized (no-op).

### `zlog_finish`

```c
void zlog_finish(void);
```

Cleanly shuts down `zlog`:
1. Signals and joins the background flush thread (if running).
2. Flushes all remaining buffered log entries.
3. Closes the active output file (never closes `stdout` or `stderr`) and frees the stored log filename string.

---

## Logging Functions

All logging functions accept standard `printf`-style format strings and are annotated with `__attribute__((format(printf, ...)))` on GCC and Clang for compile-time argument checking.

If `fmt` is `NULL`, or `msg_level > ZLOG_LOG_LEVEL`, or `ZLOG_DISABLE_LOG` is defined, the call returns immediately without buffering anything.

### `zlogf`

```c
void zlogf(int msg_level, char const *fmt, ...);
```

Buffers a `printf`-formatted log entry with no automatic prefix.

### `zlogf_time`

```c
void zlogf_time(int msg_level, char const *fmt, ...);
```

Buffers a `printf`-formatted log entry prefixed with the current local wall-clock time to microsecond precision (`[HH:MM:SS.uuuuuus] `).

### `zlog`

```c
void zlog(int msg_level, char const *filename, int line, char const *fmt, ...);
```

Buffers a `printf`-formatted log entry prefixed with source file and line (`[@file:line] `). Pass `ZLOG_LOC` for `filename, line`. If `filename` is `NULL`, `(unknown)` is substituted.

### `zlog_time`

```c
void zlog_time(int msg_level, char const *filename, int line, char const *fmt, ...);
```

Buffers a `printf`-formatted log entry prefixed with both timestamp and source location (`[HH:MM:SS.uuuuuus] [@file:line] `). Pass `ZLOG_LOC` for `filename, line`.

---

## Inspection Functions

### `zlog_get_log_file_name`

```c
const char *zlog_get_log_file_name(void);
```

Returns a borrowed pointer to the log file path passed to `zlog_init()`, or `NULL` if:
- logging to `stdout` or `stderr`,
- `zlog` is uninitialized or `zlog_finish()` has been called, or
- compiled with `ZLOG_DISABLE_LOG`.

**Lifetime note**: The returned pointer remains valid only until the next `zlog_init*()` or `zlog_finish()` call. Do not dereference it concurrently with re-initialization or shutdown; copy the string if you need to retain it across lifecycle changes.

---

## Global Symbols

```c
extern FILE *zlog_fout;
extern const char *zlog_file_log_name;
```

Exposed for backward compatibility. Prefer using `zlog_init*()`, `zlog_finish()`, and `zlog_get_log_file_name()` rather than mutating these directly, as internal access is protected by the library mutex.

---

## Output Formats

| Function | Output Format |
| --- | --- |
| `zlogf` | `<message>` |
| `zlogf_time` | `[HH:MM:SS.uuuuuus] <message>` |
| `zlog` | `[@<filename>:<line>] <message>` |
| `zlog_time` | `[HH:MM:SS.uuuuuus] [@<filename>:<line>] <message>` |

Note: `zlog` does not automatically append a trailing newline (`\n`); include `\n` in your format string.

---

## Thread Safety & Behavior

- **Thread safety**: All public functions serialize access to the internal in-memory slot buffer, output stream, and flush thread state via internal `pthread_mutex_t` locks. Timestamps are formatted using thread-safe `clock_gettime()` and `localtime_r()`.
- **Bounded line length**: Each entry is strictly bounded to `ZLOG_BUFFER_STR_MAX_LEN` bytes (including prefix and NUL terminator). Messages exceeding this limit are safely truncated without overflowing adjacent buffer slots.
- **Automatic flushing**: When the buffer reaches `ZLOG_BUFFER_SIZE` entries, the next logging call automatically flushes the buffer before storing the new entry.
- **Monotonic flush intervals**: The background flush thread measures elapsed time with `CLOCK_MONOTONIC` and uses `CLOCK_MONOTONIC` for `pthread_cond_timedwait` on platforms supporting `pthread_condattr_setclock` (e.g. Linux). On platforms without monotonic condvars (such as macOS), each bounded wake interval falls back to `CLOCK_REALTIME` while elapsed interval checks still use `CLOCK_MONOTONIC`.
- **Signal and `fork()` safety**: Because `zlog` acquires `pthread_mutex_t` locks and calls stdio functions, do not call `zlog` functions from asynchronous signal handlers. If your process uses `fork()`, call `zlog_finish()` before forking or re-initialize only in the child after `exec()`.
- **Error handling**: File open, allocation, or thread creation failures report diagnostics to `stderr` using thread-safe `strerror_r()` without aborting the process.

---

## Complete Example

```c
#include <stdio.h>
#include "zlog.h"

int main(void) {
    zlog_init("/tmp/service.log");
    zlog_init_flush_thread_with_interval(10);

    const char *log_path = zlog_get_log_file_name();
    zlogf_time(ZLOG_INFO_LOG_MSG, "Logging to %s\n", log_path ? log_path : "(none)");
    zlog(ZLOG_INFO_LOG_MSG, ZLOG_LOC, "Worker pool initialized (%d threads)\n", 4);
    zlog_time(ZLOG_DEBUG_LOG_MSG, ZLOG_LOC, "Verbose trace enabled\n");

    zlog_flush_buffer();
    zlog_finish();
    return 0;
}
```
