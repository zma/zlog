# zlog Performance Benchmark Report

Empirical latency and throughput measurements for **zlog** across **Linux (`x86_64` KVM)** and **macOS (`arm64` Apple M3)**, each averaged over 3 consecutive `Release` runs. Every benchmark records aggregate throughput (`ops/sec` and `MB/sec`) and per-call latency percentiles (`mean`, `p50`, `p95`, `p99`, `p99.9`) using high-resolution monotonic timers (`CLOCK_MONOTONIC` on Linux/POSIX, `mach_absolute_time()` on macOS).

> See also: [API Reference (Markdown)](API.md) · [API Documentation (HTML)](index.html)
>
> Jump to: [Cross-Platform Summary](#cross-platform-summary-macos-vs-linux) · [Linux (`x86_64` KVM) Report](#linux-x86_64-kvm-benchmark-report) · [macOS (Apple M3) Report](#macos-apple-m3-benchmark-report) · [Key Takeaways](#key-takeaways--performance-tuning) · [How to Reproduce](#how-to-reproduce)

---

## Cross-Platform Summary (macOS vs. Linux)

### Test Environments

| Parameter | macOS (`arm64`, Bare Metal) | Linux (`x86_64`, KVM VM) |
| --- | --- | --- |
| OS | macOS 27.3 (26C62) | Ubuntu 24.04.5 LTS (Noble Numbat) |
| Kernel | Darwin (Apple Silicon) | `Linux 6.18.65 #1-DevBox SMP PREEMPT_DYNAMIC` |
| Architecture | `arm64` | `x86_64` |
| CPU | Apple M3 | `Intel(R) Xeon(R) CPU @ 2.30GHz` |
| Cores / RAM | 8 cores / 16 GB | 4 vCPUs / 16 GB (`16,394,876 kB`) |
| Virtualization | Bare metal (`kern.hv_vmm_present = 0`) | KVM (`full`) |
| Compiler | `Apple clang version 21.0.0 (clang-2100.5.3.3)` | `cc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0` (`-O3 -DNDEBUG`) |
| C Library | `libSystem.B.dylib` | `Ubuntu GLIBC 2.39-0ubuntu8.12` |
| Timer / Resolution | `mach_absolute_time()` (`24 MHz`, ~41.67 ns) | `CLOCK_MONOTONIC` / `tsc` (`1 ns`, via vDSO) |
| `/tmp` Filesystem | Not recorded (bare-metal macOS) | `overlay` |
| Git Commit | `df98499` | `4882dfe` |

### Key Metrics Comparison (Avg of 3 Release Runs)

| Metric | macOS (Apple M3, 8C) | Linux (Xeon KVM, 4 vCPU) |
| --- | ---: | ---: |
| Steady-State `zlogf` (→ file) | **4.71M ops/s** (248.5 MB/s, 83 ns p50) | **2.46M ops/s** (129.9 MB/s, 161 ns p50) |
| In-Memory Hot Path (`zlogf`, zero flush) | **8.68M ops/s** (448.9 MB/s, 84 ns p50) | **3.50M ops/s** (181.1 MB/s, 200 ns p50) |
| `zlog (INFO + ZLOG_LOC)` | **2.97M ops/s** (360.7 MB/s, 166 ns p50) | **1.24M ops/s** (129.0 MB/s, 280 ns p50) |
| `zlogf_time (INFO + timestamp)` | **2.12M ops/s** (150.2 MB/s, 334 ns p50) | **1.26M ops/s** (89.1 MB/s, 554 ns p50) |
| Filtered `DEBUG` No-Op | **45.04M ops/s** (~10 ns mean, 0 ns p50) | **16.81M ops/s** (31 ns mean, 29 ns p50) |
| `fprintf + fflush` (sync → file) | **623.7K ops/s** (32.5 MB/s, 1.43 µs p50) | **491.8K ops/s** (25.6 MB/s, 1.78 µs p50) |
| Speedup vs. Sync `fprintf + fflush` | **7.6×** | **5.0×** |
| Multi-Threaded `zlogf` (1T / 2T / 4T / 8T) | 6.19M / 4.62M / 3.67M / 2.67M ops/s | 2.04M / 977.6K / 1.21M / 1.23M ops/s |
| Multi-Threaded `zlogf_time` (1T / 8T) | 2.35M / 830.5K ops/s | 1.01M / 829.2K ops/s |
| Full-Buffer Flush (16,383 entries / 1.80 MiB) | **2.18 ms** mean (826.4 MB/s) | **2.83 ms** mean (636.4 MB/s) |

---

## Linux (`x86_64` KVM) Benchmark Report

Empirical latency and throughput measurements for **zlog** on **`Intel(R) Xeon(R) CPU @ 2.30GHz`** (Ubuntu 24.04.5 LTS, KVM 4-vCPU guest), 3 consecutive `Release` runs (averaged).

### Executive Summary

| KPI | Result | Notes |
| --- | ---: | --- |
| Steady-State `zlogf` (→ file) | **2.46M ops/s** | 129.9 MB/s sustained with periodic buffer flushes |
| In-Memory Hot Path (`zlogf`) | **200 ns** | p50 latency (3.50M ops/s, zero disk flush) |
| vs. Sync `fprintf + fflush` | **5.0× faster** | batched in-memory buffering vs. unbuffered I/O (`7.1×` for in-memory hot path) |
| Filtered `DEBUG` No-Op | **29 ns** | 16.81M ops/s when below `ZLOG_LOG_LEVEL` |
| Full-Buffer Flush | **2.83 ms** | 636.4 MB/s batched `fputs` + `fflush` |

### Test Environment & Hardware Specifications

| Parameter | Value |
| --- | --- |
| OS | Ubuntu 24.04.5 LTS (Noble Numbat) |
| Kernel | `Linux 6.18.65 #1-DevBox SMP PREEMPT_DYNAMIC @1795419406 x86_64 GNU/Linux` (built with `gcc 16.2.0`, `GNU ld 2.46`) |
| Architecture | `x86_64` (little-endian, 46-bit physical / 48-bit virtual) |
| Virtualization | `KVM (full)` |
| CPU | `Intel(R) Xeon(R) CPU @ 2.30GHz` (family 6, model 63, stepping 0, `2299.998 MHz`, BogoMIPS `4599.99`) |
| Topology & Caches | 4 vCPUs (1 socket × 4 cores × 1 thread/core, 1 NUMA node); L1d 64 KiB (2 instances), L1i 64 KiB (2 instances), L2 512 KiB (2 instances), L3 45 MiB (1 instance) |
| Key ISA Flags | `sse4_1`, `sse4_2`, `popcnt`, `aes`, `avx`, `avx2`, `fma`, `bmi1`, `bmi2`, `erms`, `xsaveopt`, `rdtscp`, `constant_tsc`, `nonstop_tsc`, `tsc_known_freq` |
| Memory / Swap | `16,394,876 kB` (`15.6 GiB` / ~16 GB RAM) / `8.0 GiB` swap |
| Storage & `/tmp` FS | `overlay` (`98G` total, `85G` free) |
| Clocksource / Timer | `tsc` (`CLOCK_MONOTONIC` resolution: `1 ns`) |
| Compiler & Flags | `cc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0`, `Release` (`-O3 -DNDEBUG`) |
| C Library / CMake | `Ubuntu GLIBC 2.39-0ubuntu8.12`, CMake `3.28.3` |
| Binary | `ELF 64-bit LSB pie executable, x86-64` (`linux-vdso.so.1`, `libc.so.6`, `/lib64/ld-linux-x86-64.so.2`) |
| Git Commit | `4882dfe` |
| Generated | 2026-12-31 11:06 UTC |
| `ZLOG_BUFFER_SIZE` | `16384` entries (8.0 MiB at default line length) |
| `ZLOG_BUFFER_STR_MAX_LEN` | `512` bytes |
| `ZLOG_LOG_LEVEL` | `0` (INFO) |
| Iterations | 200,000 (+10,000 warmup) |
| Runs | 3 consecutive runs (averaged) |

### 1. API Variants (Single-Threaded, Buffered to File)

Compares all four public logging functions writing realistic structured request logs (~52–95 bytes per entry) to a disk file, plus the fast-path cost of a filtered `ZLOG_DEBUG_LOG_MSG` call in an INFO build.

```text
zlogf (INFO)                   ██████████████████████████████████  2.46M ops/s
zlog (INFO + ZLOG_LOC)         █████████████████░░░░░░░░░░░░░░░░░  1.24M ops/s
zlogf_time (INFO + timestamp)  █████████████████░░░░░░░░░░░░░░░░░  1.26M ops/s
zlog_time (INFO + time + LOC)  █████████████░░░░░░░░░░░░░░░░░░░░░  953.9K ops/s
```

| Benchmark | Threads | Throughput | Bandwidth | Mean | p50 | p95 | p99 | p99.9 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `zlogf (INFO)` | 1 | **2.46M ops/s** | 129.9 MB/s | 318 ns | 161 ns | 279 ns | 484 ns | 5.60 µs |
| `zlog (INFO + ZLOG_LOC)` | 1 | **1.24M ops/s** | 129.0 MB/s | 615 ns | 280 ns | 459 ns | 701 ns | 4.43 µs |
| `zlogf_time (INFO + timestamp)` | 1 | **1.26M ops/s** | 89.1 MB/s | 747 ns | 554 ns | 648 ns | 889 ns | 11.25 µs |
| `zlog_time (INFO + time + LOC)` | 1 | **953.9K ops/s** | 116.7 MB/s | 1.00 µs | 634 ns | 797 ns | 1.01 µs | 20.69 µs |
| `zlogf (filtered DEBUG no-op)` | 1 | **16.81M ops/s** | 0.0 MB/s | 31 ns | 29 ns | 30 ns | 34 ns | 49 ns |

### 2. Buffering Modes vs. Stdio Baselines

Contrasts `zlogf` across three operating modes (pure in-memory hot path fitting within `ZLOG_BUFFER_SIZE`, steady-state to `/dev/null`, and steady-state to a real file) against standard C `fprintf` (both stdio-buffered and synchronous `fprintf + fflush`).

```text
zlogf (in-memory, zero flush)     █████████████████████████████░░░░░  3.50M ops/s
zlogf (buffered -> /dev/null)     ██████████████████████████████████  4.08M ops/s
zlogf (buffered -> file)          █████████████████████░░░░░░░░░░░░░  2.46M ops/s
fprintf (stdio buffered -> file)  █████████████████████████████████░  3.95M ops/s
fprintf + fflush (sync -> file)   ████░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░  491.8K ops/s
```

| Benchmark | Threads | Throughput | Bandwidth | Mean | p50 | p95 | p99 | p99.9 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `zlogf (in-memory, zero flush)` | 1 | **3.50M ops/s** | 181.1 MB/s | 263 ns | 200 ns | 293 ns | 488 ns | 683 ns |
| `zlogf (buffered -> /dev/null)` | 1 | **4.08M ops/s** | 202.2 MB/s | 217 ns | 150 ns | 205 ns | 313 ns | 584 ns |
| `fprintf (stdio buffered -> file)` | 1 | **3.95M ops/s** | 208.2 MB/s | 218 ns | 143 ns | 172 ns | 3.92 µs | 7.13 µs |
| `fprintf + fflush (sync -> file)` | 1 | **491.8K ops/s** | 25.6 MB/s | 1.98 µs | 1.78 µs | 1.92 µs | 4.86 µs | 36.73 µs |

> **Note on stdio buffered `fprintf` vs. `zlog`:** Single-threaded `fprintf` without `fflush` uses libc's internal stream buffer and skips application-level ring locking and bounded-length formatting. `zlog` provides bounded truncation, thread-safe batching across threads, configurable periodic background flushing, and **5.0× higher throughput** than synchronous `fprintf + fflush`.

### 3. Payload Size Scaling

Measures how `zlogf` scales from compact ~32-byte messages up to ~384-byte payloads and oversized 640-byte inputs that exercise safe truncation at `ZLOG_BUFFER_STR_MAX_LEN - 1` (511 bytes).

```text
Short (~32 B)             ████████████░░░░░░░░░░░░░░░░░░░░░░  110.5 MB/s
Medium (~128 B)           ███████████████████████████████░░░  274.6 MB/s
Long (~384 B)             ███████████████████████████░░░░░░░  238.5 MB/s
Truncated (>512 B input)  ██████████████████████████████████  302.1 MB/s
```

| Benchmark | Threads | Throughput | Bandwidth | Mean | p50 | p95 | p99 | p99.9 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `Short (~32 B)` | 1 | **3.51M ops/s** | 110.5 MB/s | 253 ns | 148 ns | 209 ns | 342 ns | 563 ns |
| `Medium (~128 B)` | 1 | **2.23M ops/s** | 274.6 MB/s | 410 ns | 170 ns | 258 ns | 436 ns | 693 ns |
| `Long (~384 B)` | 1 | **649.5K ops/s** | 238.5 MB/s | 1.97 µs | 158 ns | 222 ns | 357 ns | 638 ns |
| `Truncated (>512 B input)` | 1 | **619.8K ops/s** | 302.1 MB/s | 1.47 µs | 183 ns | 221 ns | 298 ns | 877 ns |

> **Run-to-run variance note:** On the largest sustained-write tests over KVM + `overlay`, `Long (~384 B)` ranged across `345K`, `345K`, and `1.26M ops/s` (RSD `81.2%`, avg max `44.6 ms`) and `Truncated (>512 B input)` ranged across `474K`, `481K`, and `904K ops/s` (RSD `39.7%`, avg max `61.4 ms`), while steady-state `p50`–`p99.9` latencies remained tight across all three runs.

### 4. Multi-Threaded Contention Scaling

Evaluates concurrent logging across 1, 2, 4, and 8 threads synchronized at a start barrier. Because `zlog` serializes buffer writes under a single `pthread_mutex_t`, this measures lock contention under saturated concurrent logging.

```text
zlogf (1 thread)        ██████████████████████████████████  2.04M ops/s
zlogf (2 threads)       ████████████████░░░░░░░░░░░░░░░░░░  977.6K ops/s
zlogf (4 threads)       ████████████████████░░░░░░░░░░░░░░  1.21M ops/s
zlogf (8 threads)       ████████████████████░░░░░░░░░░░░░░  1.23M ops/s
zlogf_time (1 thread)   █████████████████░░░░░░░░░░░░░░░░░  1.01M ops/s
zlogf_time (2 threads)  ██████████████░░░░░░░░░░░░░░░░░░░░  864.8K ops/s
zlogf_time (4 threads)  ███████████░░░░░░░░░░░░░░░░░░░░░░░  656.8K ops/s
zlogf_time (8 threads)  ██████████████░░░░░░░░░░░░░░░░░░░░  829.2K ops/s
```

| Benchmark | Threads | Throughput | Bandwidth | Mean | p50 | p95 | p99 | p99.9 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `zlogf (1 thread)` | 1 | **2.04M ops/s** | 58.2 MB/s | 470 ns | 248 ns | 359 ns | 580 ns | 4.97 µs |
| `zlogf (2 threads)` | 2 | **977.6K ops/s** | 27.9 MB/s | 2.05 µs | 1.08 µs | 2.81 µs | 11.12 µs | 67.43 µs |
| `zlogf (4 threads)` | 4 | **1.21M ops/s** | 34.6 MB/s | 3.17 µs | 353 ns | 5.71 µs | 55.07 µs | 146.49 µs |
| `zlogf (8 threads)` | 8 | **1.23M ops/s** | 35.1 MB/s | 6.28 µs | 411 ns | 9.39 µs | 118.78 µs | 426.11 µs |
| `zlogf_time (1 thread)` | 1 | **1.01M ops/s** | 47.0 MB/s | 984 ns | 660 ns | 877 ns | 1.45 µs | 30.73 µs |
| `zlogf_time (2 threads)` | 2 | **864.8K ops/s** | 40.3 MB/s | 2.26 µs | 984 ns | 3.12 µs | 12.35 µs | 79.88 µs |
| `zlogf_time (4 threads)` | 4 | **656.8K ops/s** | 30.6 MB/s | 5.95 µs | 943 ns | 29.69 µs | 79.68 µs | 174.03 µs |
| `zlogf_time (8 threads)` | 8 | **829.2K ops/s** | 38.7 MB/s | 9.39 µs | 1.03 µs | 39.60 µs | 162.08 µs | 486.08 µs |

### 5. Explicit Full-Buffer Batch Flush Performance

Measures explicit `zlog_flush_buffer()` calls after filling the ring with **16,383 entries** (~1.80 MiB / `1,884,045` bytes of formatted text per flush) across 20 trials to disk.

| Metric | Value |
| --- | ---: |
| Min flush time | 2.58 ms |
| Mean flush time | **2.83 ms** |
| Median (p50) flush time | 2.74 ms |
| p95 flush time | 3.44 ms |
| Max flush time | 3.70 ms |
| Flush write bandwidth | **636.4 MB/s** |

### Linux Platform & Library Impact Analysis

#### 1. Execution Environment & Binary Verification

| Check | Result | Meaning |
| --- | --- | --- |
| `file build/zlog_bench` | `ELF 64-bit LSB pie executable, x86-64, version 1 (SYSV), dynamically linked, interpreter /lib64/ld-linux-x86-64.so.2, BuildID[sha1]=3951c15a41090cb3da0c5add3b4949362420e376, for GNU/Linux 3.2.0, not stripped` | Native Linux binary |
| `ldd build/zlog_bench` | `linux-vdso.so.1, libc.so.6, /lib64/ld-linux-x86-64.so.2` | Dynamically linked directly to system libc / vDSO |
| Virtualization / Topology | `KVM (full)`, `4` vCPUs | Execution environment for thread scheduling and I/O |
| Clocksource / `CLOCK_MONOTONIC` | `tsc (1 ns resolution)` | Monotonic timer backing `bench_zlog` measurements |
| `/tmp` Filesystem | `overlay` | Backing filesystem for temporary benchmark log files |

#### 2. Linux / glibc Runtime Factors That Affect Numbers

- **`CLOCK_MONOTONIC` via `linux-vdso.so.1`**: On Linux, `clock_gettime(CLOCK_MONOTONIC)` executes in userspace via vDSO backed by `tsc (1 ns resolution)`, avoiding syscall transitions and coarse timer quantization.
- **glibc `localtime_r()` & NPTL `pthread_mutex_t`**: The system C library (`ldd (Ubuntu GLIBC 2.39-0ubuntu8.12) 2.39`) uses NPTL futex-backed mutexes for `_zlog_buffer_mutex` and timezone handling inside `localtime_r()`. Under saturated tight loops with zero application work between log calls, thread handoff and wake-up latency dominate multi-threaded `p99`/`p99.9` tails.
- **CPU / vCPU oversubscription**: Because this host exposes **4 vCPUs**, the 8-thread contention runs are **2.0× oversubscribed**, amplifying scheduler preemption and tail latency (8-thread `p99`: **118.78 µs** for `zlogf`, **162.08 µs** for `zlogf_time`).
- **Temporary file backing (`overlay`)**: Benchmark files are created under `/tmp` (backed by `overlay`). Large-payload benchmarks (`Long (~384 B)` and `Truncated (>512 B input)`) write tens to hundreds of megabytes per pass, so page-cache writeback and virtualized storage latency can cause run-to-run throughput variance while steady-state `p50`–`p99.9` latencies remain tight.
- **Native monotonic condvar support**: Unlike macOS, Linux supports `pthread_condattr_setclock(CLOCK_MONOTONIC)` natively in `zlog.c` for the background flush thread (though none of the timed benchmarks start the background flush thread).

---

## macOS (Apple M3) Benchmark Report

Empirical latency and throughput measurements for **zlog** on **Apple M3** (macOS 27.3 (26C62)), 3 consecutive runs (averaged).

### Executive Summary

| KPI | Result | Notes |
| --- | ---: | --- |
| Steady-State `zlogf` (→ file) | **4.71M ops/s** | 248.5 MB/s sustained with periodic buffer flushes |
| In-Memory Hot Path (`zlogf`) | **84 ns** | p50 latency (8.68M ops/s, zero disk flush) |
| vs. Sync `fprintf + fflush` | **7.6× faster** | batched in-memory buffering vs. unbuffered I/O |
| Filtered `DEBUG` No-Op | **~10 ns** | 45.04M ops/s when below `ZLOG_LOG_LEVEL` |
| Full-Buffer Flush | **2.18 ms** | 826.4 MB/s batched `fputs` + `fflush` |

### Test Environment & Configuration

| Parameter | Value |
| --- | --- |
| OS | macOS 27.3 (26C62) |
| Architecture | `arm64` |
| CPU | Apple M3 |
| Cores / RAM | 8 cores / 16 GB |
| Compiler | `Apple clang version 21.0.0 (clang-2100.5.3.3)` |
| Build Type | `Release` |
| Git Commit | `df98499` |
| Generated | 2026-12-31 18:50 |
| `ZLOG_BUFFER_SIZE` | `16384` entries (8.0 MiB at default line length) |
| `ZLOG_BUFFER_STR_MAX_LEN` | `512` bytes |
| `ZLOG_LOG_LEVEL` | `0` (INFO) |
| Iterations | 200,000 (+10,000 warmup) |
| Runs | 3 consecutive runs (averaged) |

### 1. API Variants (Single-Threaded, Buffered to File)

Compares all four public logging functions writing realistic structured request logs (~52–95 bytes per entry) to a disk file, plus the fast-path cost of a filtered `ZLOG_DEBUG_LOG_MSG` call in an INFO build.

```text
zlogf (INFO)                   ██████████████████████████████████  4.71M ops/s
zlog (INFO + ZLOG_LOC)         █████████████████████░░░░░░░░░░░░░  2.97M ops/s
zlogf_time (INFO + timestamp)  ███████████████░░░░░░░░░░░░░░░░░░░  2.12M ops/s
zlog_time (INFO + time + LOC)  ████████████░░░░░░░░░░░░░░░░░░░░░░  1.68M ops/s
```

| Benchmark | Threads | Throughput | Bandwidth | Mean | p50 | p95 | p99 | p99.9 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `zlogf (INFO)` | 1 | **4.71M ops/s** | 248.5 MB/s | 214 ns | 83 ns | 181 ns | 222 ns | 834 ns |
| `zlog (INFO + ZLOG_LOC)` | 1 | **2.97M ops/s** | 360.7 MB/s | 323 ns | 166 ns | 167 ns | 208 ns | 306 ns |
| `zlogf_time (INFO + timestamp)` | 1 | **2.12M ops/s** | 150.2 MB/s | 458 ns | 334 ns | 375 ns | 444 ns | 500 ns |
| `zlog_time (INFO + time + LOC)` | 1 | **1.68M ops/s** | 234.6 MB/s | 580 ns | 375 ns | 417 ns | 500 ns | 694 ns |
| `zlogf (filtered DEBUG no-op)` | 1 | **45.04M ops/s** | 0.0 MB/s | 10 ns | 0 ns | 42 ns | 42 ns | 42 ns |

### 2. Buffering Modes vs. Stdio Baselines

Contrasts `zlogf` across three operating modes (pure in-memory hot path fitting within `ZLOG_BUFFER_SIZE`, steady-state to `/dev/null`, and steady-state to a real file) against standard C `fprintf` (both stdio-buffered and synchronous `fprintf + fflush`).

```text
zlogf (in-memory, zero flush)     ██████████████████████████████████  8.68M ops/s
zlogf (buffered -> /dev/null)     ██████████████████████████████░░░░  7.65M ops/s
zlogf (buffered -> file)          ██████████████████░░░░░░░░░░░░░░░░  4.71M ops/s
fprintf (stdio buffered -> file)  █████████████████████████░░░░░░░░░  6.36M ops/s
fprintf + fflush (sync -> file)   ██░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░  623.7K ops/s
```

| Benchmark | Threads | Throughput | Bandwidth | Mean | p50 | p95 | p99 | p99.9 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `zlogf (in-memory, zero flush)` | 1 | **8.68M ops/s** | 448.9 MB/s | 103 ns | 84 ns | 153 ns | 223 ns | 389 ns |
| `zlogf (buffered -> /dev/null)` | 1 | **7.65M ops/s** | 379.4 MB/s | 118 ns | 83 ns | 125 ns | 139 ns | 236 ns |
| `fprintf (stdio buffered -> file)` | 1 | **6.36M ops/s** | 335.5 MB/s | 145 ns | 83 ns | 125 ns | 3.36 µs | 4.39 µs |
| `fprintf + fflush (sync -> file)` | 1 | **623.7K ops/s** | 32.5 MB/s | 1.59 µs | 1.43 µs | 1.85 µs | 3.72 µs | 14.28 µs |

> **Note on stdio buffered `fprintf` vs. `zlog`:** Single-threaded `fprintf` without `fflush` uses libc's internal stream buffer and skips application-level ring locking and bounded-length formatting. `zlog` provides bounded truncation, thread-safe batching across threads, configurable periodic background flushing, and **7.6× higher throughput** than synchronous `fprintf + fflush`.

### 3. Payload Size Scaling

Measures how `zlogf` scales from compact ~32-byte messages up to ~384-byte payloads and oversized 640-byte inputs that exercise safe truncation at `ZLOG_BUFFER_STR_MAX_LEN - 1` (511 bytes).

```text
Short (~32 B)             ██████████░░░░░░░░░░░░░░░░░░░░░░░░  218.8 MB/s
Medium (~128 B)           ██████████████████████░░░░░░░░░░░░  505.8 MB/s
Long (~384 B)             █████████████████████████████████░  742.2 MB/s
Truncated (>512 B input)  ██████████████████████████████████  772.1 MB/s
```

| Benchmark | Threads | Throughput | Bandwidth | Mean | p50 | p95 | p99 | p99.9 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `Short (~32 B)` | 1 | **6.95M ops/s** | 218.8 MB/s | 129 ns | 83 ns | 84 ns | 139 ns | 222 ns |
| `Medium (~128 B)` | 1 | **4.11M ops/s** | 505.8 MB/s | 228 ns | 83 ns | 84 ns | 139 ns | 236 ns |
| `Long (~384 B)` | 1 | **2.02M ops/s** | 742.2 MB/s | 476 ns | 83 ns | 98 ns | 125 ns | 167 ns |
| `Truncated (>512 B input)` | 1 | **1.58M ops/s** | 772.1 MB/s | 608 ns | 83 ns | 125 ns | 125 ns | 167 ns |

### 4. Multi-Threaded Contention Scaling

Evaluates concurrent logging across 1, 2, 4, and 8 threads synchronized at a start barrier. Because `zlog` serializes buffer writes under a single `pthread_mutex_t`, this measures lock contention under saturated concurrent logging.

```text
zlogf (1 thread)        ██████████████████████████████████  6.19M ops/s
zlogf (2 threads)       █████████████████████████░░░░░░░░░  4.62M ops/s
zlogf (4 threads)       ████████████████████░░░░░░░░░░░░░░  3.67M ops/s
zlogf (8 threads)       ███████████████░░░░░░░░░░░░░░░░░░░  2.67M ops/s
zlogf_time (1 thread)   █████████████░░░░░░░░░░░░░░░░░░░░░  2.35M ops/s
zlogf_time (2 threads)  █████████░░░░░░░░░░░░░░░░░░░░░░░░░  1.68M ops/s
zlogf_time (4 threads)  ██████░░░░░░░░░░░░░░░░░░░░░░░░░░░░  1.11M ops/s
zlogf_time (8 threads)  █████░░░░░░░░░░░░░░░░░░░░░░░░░░░░░  830.5K ops/s
```

| Benchmark | Threads | Throughput | Bandwidth | Mean | p50 | p95 | p99 | p99.9 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `zlogf (1 thread)` | 1 | **6.19M ops/s** | 176.4 MB/s | 148 ns | 83 ns | 139 ns | 180 ns | 278 ns |
| `zlogf (2 threads)` | 2 | **4.62M ops/s** | 131.6 MB/s | 407 ns | 83 ns | 819 ns | 6.26 µs | 24.42 µs |
| `zlogf (4 threads)` | 4 | **3.67M ops/s** | 104.8 MB/s | 1.07 µs | 84 ns | 4.24 µs | 11.47 µs | 28.86 µs |
| `zlogf (8 threads)` | 8 | **2.67M ops/s** | 76.0 MB/s | 2.96 µs | 111 ns | 13.42 µs | 40.56 µs | 119.51 µs |
| `zlogf_time (1 thread)` | 1 | **2.35M ops/s** | 109.5 MB/s | 411 ns | 333 ns | 389 ns | 445 ns | 514 ns |
| `zlogf_time (2 threads)` | 2 | **1.68M ops/s** | 78.3 MB/s | 1.16 µs | 361 ns | 2.86 µs | 11.86 µs | 51.88 µs |
| `zlogf_time (4 threads)` | 4 | **1.11M ops/s** | 52.0 MB/s | 3.52 µs | 1.19 µs | 9.86 µs | 16.92 µs | 40.53 µs |
| `zlogf_time (8 threads)` | 8 | **830.5K ops/s** | 38.7 MB/s | 9.58 µs | 3.11 µs | 36.75 µs | 62.26 µs | 113.62 µs |

### 5. Explicit Full-Buffer Batch Flush Performance

Measures explicit `zlog_flush_buffer()` calls after filling the ring with **16,383 entries** (~1.80 MiB of formatted text per flush) across 20 trials to disk.

| Metric | Value |
| --- | ---: |
| Mean flush time | **2.18 ms** |
| Median (p50) flush time | 2.06 ms |
| p95 flush time | 2.60 ms |
| Max flush time | 2.98 ms |
| Flush write bandwidth | **826.4 MB/s** |

### macOS Platform & Library Impact Analysis

A common question when reading macOS benchmark numbers is whether **emulation** or macOS compatibility layers degrade the results.

#### 1. No CPU or VM Emulation

Verified directly on the benchmark binary and host:

| Check | Result | Meaning |
| --- | --- | --- |
| `file build/zlog_bench` | `Mach-O 64-bit executable arm64` | Native Apple Silicon binary |
| `sysctl -n sysctl.proc_translated` | `0` | **No Rosetta 2** x86_64 translation |
| `sysctl -n kern.hv_vmm_present` | `0` | Running on bare metal (no VM/hypervisor) |
| `otool -L build/zlog_bench` | `/usr/lib/libSystem.B.dylib` | Linked directly to native macOS C/pthread library |

There is **no emulation layer** translating instructions or wrapping syscalls.

#### 2. Native macOS libc / POSIX Differences That *Do* Affect Numbers (vs. Linux)

While there is no emulation, macOS's `libSystem` implements a few POSIX primitives differently than Linux/glibc, which affects specific benchmarks:

- **`localtime_r()` global lock (`zlogf_time`, `zlog_time`)**: On macOS, `localtime_r()` acquires an internal timezone lock (`lcl_mutex`) inside libc and checks timezone state more heavily than glibc. Even though `zlog` calls `localtime_r()` *outside* `_zlog_buffer_mutex`, this adds ~**250 ns** per call single-threaded and causes noticeably steeper contention in multi-threaded timestamp benchmarks (`zlogf_time` drops from 2.35M ops/s at 1T to 830.5K ops/s at 8T).
- **`pthread_mutex_t` contention (2–8 threads)**: macOS uses Mach/Darwin `ulock` unfair mutexes. Under tight saturated logging loops with zero application work between log calls, mutex handoff and scheduling jitter push 8-thread `p99` latency to **40.56 µs** (`zlogf`) and **62.26 µs** (`zlogf_time`).
- **24 MHz timer resolution (`mach_absolute_time()`)**: On Apple Silicon, `mach_absolute_time()` ticks at 24 MHz (**41.67 ns** resolution). That explains why sub-42 ns operations like the filtered `DEBUG` no-op quantize to `p50 = 0 ns`, `p95 = 42 ns` (mean ~10 ns). On ultra-fast paths (`83 ns` p50), the two `mach_absolute_time()` calls per iteration also add a small measurement overhead (~15–20 ns per timed op).

#### 3. POSIX Fallbacks With **Zero** Benchmark Impact

- **`bench_barrier_t` (portable barrier)**: macOS lacks `pthread_barrier_t`, so `bench_zlog.c` uses a mutex/condvar barrier. It runs only **once** before the timed loop starts and does not affect measured latency or throughput.
- **`CLOCK_REALTIME` condvar fallback in `zlog.c`**: macOS lacks `pthread_condattr_setclock(CLOCK_MONOTONIC)`, so `zlog` falls back to `CLOCK_REALTIME` inside the background flush thread. None of the timed benchmarks start the background flush thread, so this has **zero** effect on these results.

---

## Key Takeaways & Performance Tuning

- **Sub-microsecond hot path on both platforms**: In-memory logging via `zlogf` achieves **84 ns** p50 on bare-metal Apple M3 (**7.6×** faster than sync `fprintf + fflush` when buffered to file) and **200 ns** p50 on the 2.30 GHz KVM Linux VM (**5.0×** faster than sync `fprintf + fflush` buffered to file, **7.1×** in-memory).
- **Consistent timestamp overhead**: Adding microsecond timestamps (`zlogf_time` / `zlog_time`) adds ~**251 ns** at p50 on macOS and ~**393 ns** at p50 on Linux due to `clock_gettime()` + `localtime_r()`. Because `zlog` formats the timestamp *before* acquiring the buffer mutex, lock hold time stays minimal.
- **Near-zero-cost release filtering**: Filtered `ZLOG_DEBUG_LOG_MSG` calls return in **~10 ns** (45.04M ops/s) on macOS and **29 ns** (16.81M ops/s) on Linux without locking or formatting. For absolute zero overhead, compile with `-DZLOG_DISABLE_LOG=1`.
- **Tail latency, storage, & buffer sizing**: `p50`–`p99` stay in the nanosecond range while the 1-in-16,384 call that fills the buffer triggers a synchronous batch flush (**2.18 ms** / **826.4 MB/s** on bare-metal macOS vs. **2.83 ms** / **636.4 MB/s** on Linux KVM `overlay`). Increase `ZLOG_BUFFER_SIZE` or enable the background flush thread (`zlog_init_flush_thread_with_interval()`) to keep the buffer below 80% capacity.
- **Multi-threaded behavior**: Under saturated tight loops, all threads contend on one mutex, so aggregate throughput peaks at 1 thread on both platforms. On the 4-vCPU Linux VM, 8 threads are 2.0× oversubscribed, which widens `p99` tails (`118.78 µs` for `zlogf`, `162.08 µs` for `zlogf_time`) compared to 8-core bare-metal Apple M3 (`40.56 µs` / `62.26 µs`).

---

## How to Reproduce

```sh
# Build in Release mode with CMake
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target zlog_bench

# Run the benchmark suite 3 times sequentially
./build/zlog_bench --json build/bench_run_1.json
./build/zlog_bench --json build/bench_run_2.json
./build/zlog_bench --json build/bench_run_3.json

# Generate a single-platform Markdown report (Linux or macOS auto-detected)
python3 benchmarks/generate_report.py \
  --input build/bench_run_1.json build/bench_run_2.json build/bench_run_3.json \
  --output build/report.md \
  --build-type Release
```

Or run a quick single pass via Make:

```sh
make bench
```
