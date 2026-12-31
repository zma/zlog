# zlog

**A lightweight, low-latency, in-memory C logging library.**

`zlog` is designed to be minimal, fast, and easy to drop into any C or C++ project. It consists of a single C source file (`zlog.c`) and two headers (`zlog.h`, `zlog-config.h`) with **zero third-party dependencies**—only standard C99 and POSIX `pthreads`.

Instead of performing disk I/O on every log call, `zlog` formats log entries into a fixed in-memory buffer and flushes them in batches when the buffer fills, periodically on a background flush thread, or explicitly when requested by your application.

---

## Highlights

- **Ultra-lightweight**: One `.c` file + two `.h` files, no external libraries, small footprint.
- **Low-latency in-memory buffering**: Avoids per-call I/O stalls on hot paths.
- **Thread-safe**: Synchronized buffer access, reentrant timestamp formatting (`localtime_r`), and clean background thread shutdown.
- **Familiar `printf` API**: Supports `printf`-style formatting with compile-time format-string checking on GCC and Clang, optional microsecond timestamps, and source `file:line` tagging (`ZLOG_LOC`).
- **Compile-time log filtering**: Strip `DEBUG` messages in release builds, or compile out logging completely with `ZLOG_DISABLE_LOG`.
- **Flexible build integration**: Ready for CMake (`FetchContent`, `add_subdirectory`, `find_package`), Make, Meson, or direct compilation.
- **Public domain**: Released under [The Unlicense](LICENSE).

---

## Quick Start

```c
#include "zlog.h"

int main(void) {
    /* Log to a file (or use zlog_init_stdout() / zlog_init_stderr()) */
    zlog_init("/tmp/app.log");

    /* Optional: flush buffered entries periodically in the background */
    zlog_init_flush_thread_with_interval(5);

    zlogf(ZLOG_INFO_LOG_MSG, "Server started on port %d\n", 8080);
    zlogf_time(ZLOG_INFO_LOG_MSG, "Request handled in %d ms\n", 3);
    zlog_time(ZLOG_DEBUG_LOG_MSG, ZLOG_LOC, "Debug details: %s\n", "ok");

    /* Stop flush thread, flush all remaining logs, and close the log file */
    zlog_finish();
    return 0;
}
```

Compile directly with any C99 compiler:

```sh
cc -std=c99 -O2 main.c zlog.c -o app -lpthread
```

To include `ZLOG_DEBUG_LOG_MSG` entries, compile with `-DDEBUG`.

---

## Documentation

- **API Reference (Markdown)**: [docs/API.md](docs/API.md)
- **API Documentation Page (HTML)**: [docs/index.html](docs/index.html) (standalone, zero-dependency HTML page ready for local viewing or GitHub Pages)
- **Performance Benchmark Report (Markdown)**: [docs/BENCHMARKS.md](docs/BENCHMARKS.md) (macOS Apple M3 and Linux x86_64 latency & throughput benchmarks with platform analysis)

---

## Building & Integration

### CMake (Recommended)

#### Build, Test, and Install

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix /usr/local
```

#### Use with `FetchContent`

```cmake
include(FetchContent)
FetchContent_Declare(
    zlog
    GIT_REPOSITORY https://github.com/zma/zlog.git
    GIT_TAG        main
)
FetchContent_MakeAvailable(zlog)

target_link_libraries(my_app PRIVATE zlog::zlog)
```

#### Use with `find_package` (after installing)

```cmake
find_package(zlog REQUIRED)
target_link_libraries(my_app PRIVATE zlog::zlog)
```

#### CMake Options

| Option | Default | Description |
| --- | --- | --- |
| `BUILD_SHARED_LIBS` | `OFF` | Build a shared library instead of a static library |
| `ZLOG_BUILD_EXAMPLES` | `ON` (top-level) | Build the `zlog_example` executable |
| `ZLOG_BUILD_TESTS` | `ON` (top-level) | Build and register the CTest unit test suite |
| `ZLOG_BUILD_BENCHMARKS` | `ON` (top-level) | Build the `zlog_bench` performance benchmark executable |
| `ZLOG_INSTALL` | `ON` (top-level) | Generate CMake install targets and `zlog.pc` |
| `ZLOG_ENABLE_DEBUG` | `OFF` | Enable `DEBUG` log messages (`-DDEBUG`) |
| `ZLOG_DISABLE_LOG` | `OFF` | Compile out all logging calls (`-DZLOG_DISABLE_LOG=1`) |
| `ZLOG_FORCE_FLUSH_BUFFER` | `OFF` | Flush after every log entry (for debugging) |
| `ZLOG_BUFFER_SIZE` | `16384` | Number of buffered log entries in memory |
| `ZLOG_BUFFER_STR_MAX_LEN` | `512` | Maximum byte length per log entry (including NUL) |
| `ZLOG_FLUSH_INTERVAL_SEC` | `180` | Default interval for `zlog_init_flush_thread()` |

### Make

```sh
make          # Build example in INFO mode (discards DEBUG messages)
make debug    # Build example in DEBUG mode (includes INFO and DEBUG)
make run      # Build and run example
make test     # Build and run unit tests
make bench    # Build and run performance benchmark suite (-O3)
make clean    # Remove build artifacts
```

### Meson

```sh
meson setup builddir
meson compile -C builddir
```

---

## Configuration

All compile-time parameters are defined in [`zlog-config.h`](zlog-config.h) with `#ifndef` guards so they can be overridden via compiler `-D` flags or CMake options without editing library sources:

- `ZLOG_BUFFER_SIZE` (default `16384` entries, ~8 MiB with 512-byte lines)
- `ZLOG_BUFFER_STR_MAX_LEN` (default `512` bytes per line)
- `ZLOG_BUFFER_TIME_STR_MAX_LEN` (default `64` bytes, must be `< ZLOG_BUFFER_STR_MAX_LEN`)
- `ZLOG_FLUSH_INTERVAL_SEC` (default `180` seconds)
- `ZLOG_SLEEP_TIME_SEC` (default `10` seconds)
- `ZLOG_BUFFER_FLUSH_SIZE` (default 80% of `ZLOG_BUFFER_SIZE`)
- `ZLOG_FORCE_FLUSH_BUFFER` (disabled by default)
- `ZLOG_DISABLE_LOG` (disabled by default)

See [docs/API.md](docs/API.md) for complete documentation of every macro and function.

---

## Benchmarks

Run the zero-dependency C benchmark suite and regenerate the Markdown report:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target zlog_bench
./build/zlog_bench --json build/bench_results.json
python3 benchmarks/generate_report.py --input build/bench_results.json --output docs/BENCHMARKS.md
```

See [docs/BENCHMARKS.md](docs/BENCHMARKS.md) for full macOS and Linux benchmark results, latency percentiles, multi-threaded scaling, stdio comparisons, and platform analysis.

---

## Security & License

- **Security Policy**: See [SECURITY.md](SECURITY.md) for vulnerability reporting instructions.
- **License**: Released into the public domain under [The Unlicense](LICENSE).

## Authors & Contributors

- Eric Ma ([https://github.com/zma](https://github.com/zma))
- RazviOverflow ([https://github.com/RazviOverflow](https://github.com/RazviOverflow))
- Contributors on [GitHub](https://github.com/zma/zlog/graphs/contributors)
