#!/usr/bin/env python3
"""
generate_report.py - Generate a standalone HTML performance report for zlog
from bench_zlog JSON output. Zero external dependencies (Python 3 stdlib only).
"""

import argparse
import datetime
import html
import json
import os
import platform
import subprocess
import sys


def run_cmd(cmd):
    try:
        out = subprocess.check_output(cmd, stderr=subprocess.DEVNULL, text=True)
        return out.strip()
    except Exception:
        return ""


def collect_system_info(compiler_override=None, build_type="Release"):
    system = platform.system()
    arch = platform.machine()
    os_name = f"{system} {platform.release()}"
    cpu = platform.processor() or arch
    cores = os.cpu_count() or 1
    mem_gb = "Unknown"

    if system == "Darwin":
        prod = run_cmd(["sw_vers", "-productName"])
        ver = run_cmd(["sw_vers", "-productVersion"])
        build = run_cmd(["sw_vers", "-buildVersion"])
        if prod and ver:
            os_name = f"{prod} {ver}" + (f" ({build})" if build else "")
        brand = run_cmd(["sysctl", "-n", "machdep.cpu.brand_string"])
        if brand:
            cpu = brand
        mem_bytes = run_cmd(["sysctl", "-n", "hw.memsize"])
        if mem_bytes.isdigit():
            mem_gb = f"{int(mem_bytes) // (1024 ** 3)} GB"
    elif system == "Linux":
        pretty = run_cmd(["sh", "-c", ". /etc/os-release 2>/dev/null && printf '%s' \"$PRETTY_NAME\""])
        if pretty:
            os_name = pretty
        model = run_cmd(["sh", "-c", "grep -m1 'model name' /proc/cpuinfo | cut -d: -f2"])
        if model:
            cpu = model.strip()
        mem_kb = run_cmd(["sh", "-c", "awk '/MemTotal/ {print $2}' /proc/meminfo"])
        if mem_kb.isdigit():
            mem_gb = f"{round(int(mem_kb) / (1024 ** 2))} GB"

    compiler = compiler_override or run_cmd(["cc", "--version"]).splitlines()[0] if run_cmd(["cc", "--version"]) else "Unknown"
    git_sha = run_cmd(["git", "rev-parse", "--short", "HEAD"]) or "N/A"
    date_str = datetime.datetime.now().strftime("%Y-%m-%d %H:%M")

    return {
        "os": os_name,
        "arch": arch,
        "cpu": cpu,
        "cores": cores,
        "memory": mem_gb,
        "compiler": compiler,
        "build_type": build_type,
        "git_sha": git_sha,
        "generated_at": date_str,
    }


def fmt_ops(val):
    if val >= 1_000_000:
        return f"{val / 1_000_000:.2f}M"
    if val >= 1_000:
        return f"{val / 1_000:.1f}K"
    return f"{val:.0f}"


def fmt_ns(val):
    if val >= 1_000_000:
        return f"{val / 1_000_000:.2f} ms"
    if val >= 1_000:
        return f"{val / 1_000:.2f} µs"
    return f"{val:.0f} ns"


def fmt_int(val):
    return f"{int(val):,}"


def svg_hbar_chart(items, value_key, label_fn, unit_label, color_fn=None, width=780):
    """Render a clean horizontal bar chart as inline SVG."""
    if not items:
        return ""
    max_val = max(item[value_key] for item in items) or 1.0
    row_h = 40
    top_pad = 16
    bottom_pad = 24
    left_pad = 240
    right_pad = 135
    bar_max_w = width - left_pad - right_pad
    height = top_pad + len(items) * row_h + bottom_pad

    lines = [
        f'<svg class="chart-svg" viewBox="0 0 {width} {height}" width="100%" role="img" aria-label="{html.escape(unit_label)}">',
    ]

    # Subtle vertical gridlines (0%, 25%, 50%, 75%, 100%)
    for frac in (0.0, 0.25, 0.5, 0.75, 1.0):
        x = left_pad + bar_max_w * frac
        lines.append(
            f'  <line x1="{x:.1f}" y1="{top_pad - 6}" x2="{x:.1f}" y2="{height - bottom_pad}" '
            f'stroke="var(--border)" stroke-dasharray="3,3" stroke-width="1" />'
        )
        tick_val = max_val * frac
        lines.append(
            f'  <text x="{x:.1f}" y="{height - 6}" text-anchor="middle" fill="var(--fg-muted)" font-size="11">'
            f'{html.escape(label_fn(tick_val))}</text>'
        )

    for idx, item in enumerate(items):
        y = top_pad + idx * row_h
        val = item[value_key]
        bar_w = max(2.0, (val / max_val) * bar_max_w)
        fill = color_fn(item, idx) if color_fn else "var(--chart-1)"
        name = html.escape(item["name"])
        val_txt = html.escape(label_fn(val))

        lines.append(
            f'  <text x="{left_pad - 12}" y="{y + 20}" text-anchor="end" fill="var(--fg)" font-size="12.5" font-weight="500">{name}</text>'
        )
        lines.append(
            f'  <rect x="{left_pad}" y="{y + 6}" width="{bar_w:.1f}" height="22" rx="4" fill="{fill}" />'
        )
        lines.append(
            f'  <text x="{left_pad + bar_w + 8:.1f}" y="{y + 21}" text-anchor="start" fill="var(--fg)" font-size="12" font-weight="600">{val_txt}</text>'
        )

    lines.append("</svg>")
    return "\n".join(lines)


def svg_mt_grouped_chart(mt_zlogf, mt_time, width=780, height=290):
    """Render a grouped vertical bar chart comparing zlogf vs zlogf_time across thread counts."""
    if not mt_zlogf:
        return ""
    all_vals = [r["ops_per_sec"] for r in mt_zlogf] + [r["ops_per_sec"] for r in mt_time]
    max_val = max(all_vals) or 1.0

    top_pad = 36
    bottom_pad = 44
    left_pad = 72
    right_pad = 24
    plot_w = width - left_pad - right_pad
    plot_h = height - top_pad - bottom_pad
    n_groups = len(mt_zlogf)
    group_w = plot_w / max(1, n_groups)
    bar_w = min(46.0, group_w * 0.30)
    gap = 8.0

    lines = [
        f'<svg class="chart-svg" viewBox="0 0 {width} {height}" width="100%" role="img" aria-label="Multi-threaded throughput scaling">',
        # Legend
        f'  <rect x="{left_pad}" y="8" width="12" height="12" rx="2" fill="var(--chart-1)" />',
        f'  <text x="{left_pad + 18}" y="18" fill="var(--fg)" font-size="12" font-weight="500">zlogf (no timestamp)</text>',
        f'  <rect x="{left_pad + 175}" y="8" width="12" height="12" rx="2" fill="var(--chart-2)" />',
        f'  <text x="{left_pad + 193}" y="18" fill="var(--fg)" font-size="12" font-weight="500">zlogf_time (with localtime_r)</text>',
    ]

    # Horizontal gridlines
    for i in range(5):
        frac = i / 4.0
        y = top_pad + plot_h * (1.0 - frac)
        val = max_val * frac
        lines.append(
            f'  <line x1="{left_pad}" y1="{y:.1f}" x2="{width - right_pad}" y2="{y:.1f}" '
            f'stroke="var(--border)" stroke-dasharray="3,3" stroke-width="1" />'
        )
        lines.append(
            f'  <text x="{left_pad - 10}" y="{y + 4:.1f}" text-anchor="end" fill="var(--fg-muted)" font-size="11">'
            f'{fmt_ops(val)}</text>'
        )

    for idx in range(n_groups):
        cx = left_pad + group_w * (idx + 0.5)
        r1 = mt_zlogf[idx]
        r2 = mt_time[idx] if idx < len(mt_time) else None

        h1 = (r1["ops_per_sec"] / max_val) * plot_h
        x1 = cx - bar_w - gap / 2.0
        y1 = top_pad + plot_h - h1
        lines.append(f'  <rect x="{x1:.1f}" y="{y1:.1f}" width="{bar_w:.1f}" height="{max(2.0, h1):.1f}" rx="4" fill="var(--chart-1)" />')
        lines.append(f'  <text x="{x1 + bar_w / 2:.1f}" y="{y1 - 6:.1f}" text-anchor="middle" fill="var(--fg)" font-size="11" font-weight="600">{fmt_ops(r1["ops_per_sec"])}</text>')

        if r2:
            h2 = (r2["ops_per_sec"] / max_val) * plot_h
            x2 = cx + gap / 2.0
            y2 = top_pad + plot_h - h2
            lines.append(f'  <rect x="{x2:.1f}" y="{y2:.1f}" width="{bar_w:.1f}" height="{max(2.0, h2):.1f}" rx="4" fill="var(--chart-2)" />')
            lines.append(f'  <text x="{x2 + bar_w / 2:.1f}" y="{y2 - 6:.1f}" text-anchor="middle" fill="var(--fg)" font-size="11" font-weight="600">{fmt_ops(r2["ops_per_sec"])}</text>')

        t_lbl = f'{r1["threads"]} Thread' + ("s" if r1["threads"] != 1 else "")
        lines.append(f'  <text x="{cx:.1f}" y="{height - 14}" text-anchor="middle" fill="var(--fg)" font-size="12" font-weight="600">{t_lbl}</text>')

    lines.append("</svg>")
    return "\n".join(lines)


def render_table_rows(rows):
    out = []
    for r in rows:
        out.append(
            "<tr>"
            f"<td><code>{html.escape(r['name'])}</code></td>"
            f"<td class=\"num\">{r['threads']}</td>"
            f"<td class=\"num\"><strong>{fmt_ops(r['ops_per_sec'])}</strong></td>"
            f"<td class=\"num\">{r['mb_per_sec']:.1f} MB/s</td>"
            f"<td class=\"num\">{fmt_ns(r['mean_ns'])}</td>"
            f"<td class=\"num\">{fmt_ns(r['p50_ns'])}</td>"
            f"<td class=\"num\">{fmt_ns(r['p95_ns'])}</td>"
            f"<td class=\"num\">{fmt_ns(r['p99_ns'])}</td>"
            f"<td class=\"num\">{fmt_ns(r['p999_ns'])}</td>"
            "</tr>"
        )
    return "\n            ".join(out)


def aggregate_runs(datasets):
    """Average numeric benchmark metrics across one or more JSON datasets."""
    if len(datasets) == 1:
        return datasets[0]

    float_fields = ("elapsed_sec", "ops_per_sec", "mb_per_sec", "mean_ns")
    int_fields = ("operations", "total_bytes", "min_ns", "p50_ns", "p90_ns", "p95_ns", "p99_ns", "p999_ns", "max_ns")

    base = datasets[0]
    lookup = []
    for ds in datasets:
        m = {}
        for r in ds["results"]:
            key = (r["category"], r["name"], r["threads"])
            m[key] = r
        lookup.append(m)

    averaged_results = []
    for r in base["results"]:
        key = (r["category"], r["name"], r["threads"])
        matched = []
        for idx, m in enumerate(lookup):
            if key not in m:
                raise ValueError(f"Run {idx + 1} is missing benchmark entry: {key}")
            matched.append(m[key])

        avg_entry = {
            "category": r["category"],
            "name": r["name"],
            "threads": r["threads"],
        }
        n = len(matched)
        for field in float_fields:
            avg_entry[field] = sum(item[field] for item in matched) / n
        for field in int_fields:
            avg_entry[field] = int(round(sum(item[field] for item in matched) / n))
        averaged_results.append(avg_entry)

    return {
        "config": base["config"],
        "results": averaged_results,
    }


def generate_html(data, sysinfo, run_count=1):
    cfg = data["config"]
    results = data["results"]

    by_cat = {}
    for r in results:
        by_cat.setdefault(r["category"], []).append(r)

    api_rows = by_cat.get("api_variants", [])
    baseline_rows = by_cat.get("baselines", [])
    payload_rows = by_cat.get("payload_sizes", [])
    mt_zlogf = by_cat.get("mt_zlogf", [])
    mt_time = by_cat.get("mt_zlogf_time", [])
    flush_rows = by_cat.get("flush", [])

    # Extract KPIs
    zlogf_file = next((r for r in api_rows if r["name"] == "zlogf (INFO)"), None)
    zlogf_time_file = next((r for r in api_rows if r["name"].startswith("zlogf_time")), None)
    filtered_dbg = next((r for r in api_rows if "filtered DEBUG" in r["name"]), None)
    in_mem = next((r for r in baseline_rows if "in-memory" in r["name"]), None)
    sync_fprintf = next((r for r in baseline_rows if "fflush" in r["name"]), None)
    stdio_fprintf = next((r for r in baseline_rows if "stdio buffered" in r["name"]), None)
    flush_stat = flush_rows[0] if flush_rows else None

    speedup_vs_sync = (zlogf_file["ops_per_sec"] / sync_fprintf["ops_per_sec"]) if (zlogf_file and sync_fprintf and sync_fprintf["ops_per_sec"] > 0) else 0.0
    hot_path_ops = in_mem["ops_per_sec"] if in_mem else (zlogf_file["ops_per_sec"] if zlogf_file else 0.0)
    hot_path_p50 = in_mem["p50_ns"] if in_mem else (zlogf_file["p50_ns"] if zlogf_file else 0)
    steady_ops = zlogf_file["ops_per_sec"] if zlogf_file else 0.0
    steady_mb = zlogf_file["mb_per_sec"] if zlogf_file else 0.0
    dbg_p50 = filtered_dbg["p50_ns"] if filtered_dbg else 0
    dbg_mean = filtered_dbg["mean_ns"] if filtered_dbg else 0.0
    dbg_ops = filtered_dbg["ops_per_sec"] if filtered_dbg else 0.0
    dbg_display = fmt_ns(dbg_p50) if dbg_p50 > 0 else f"~{dbg_mean:.0f} ns"
    time_overhead_ns = (zlogf_time_file["p50_ns"] - zlogf_file["p50_ns"]) if (zlogf_time_file and zlogf_file) else 0

    buf_mb = (cfg["zlog_buffer_size"] * cfg["zlog_buffer_str_max_len"]) / (1024 * 1024)

    # Charts
    api_active = [r for r in api_rows if "filtered DEBUG" not in r["name"]]
    api_chart = svg_hbar_chart(
        api_active,
        "ops_per_sec",
        lambda v: f"{fmt_ops(v)} ops/s",
        "API variant throughput (ops/s)",
        color_fn=lambda item, idx: ["var(--chart-1)", "var(--chart-2)", "var(--chart-3)", "var(--chart-4)"][idx % 4],
    )

    baseline_chart_items = []
    if in_mem:
        baseline_chart_items.append(in_mem)
    for r in baseline_rows:
        if r is not in_mem and "fflush" not in r["name"]:
            baseline_chart_items.append(r)
    if zlogf_file:
        zlogf_copy = dict(zlogf_file)
        zlogf_copy["name"] = "zlogf (buffered -> file)"
        baseline_chart_items.insert(2 if len(baseline_chart_items) >= 2 else len(baseline_chart_items), zlogf_copy)
    if sync_fprintf:
        baseline_chart_items.append(sync_fprintf)

    baseline_chart = svg_hbar_chart(
        baseline_chart_items,
        "ops_per_sec",
        lambda v: f"{fmt_ops(v)} ops/s",
        "Buffering modes and baseline throughput",
        color_fn=lambda item, idx: "var(--chart-muted)" if "fprintf" in item["name"] else "var(--chart-1)",
    )

    payload_chart = svg_hbar_chart(
        payload_rows,
        "mb_per_sec",
        lambda v: f"{v:.1f} MB/s",
        "Payload size write bandwidth (MB/s)",
        color_fn=lambda item, idx: "var(--chart-2)",
    )

    mt_chart = svg_mt_grouped_chart(mt_zlogf, mt_time)

    # Flush section HTML
    flush_html = ""
    if flush_stat:
        entries_per_flush = cfg["zlog_buffer_size"] - 1
        avg_mb_per_flush = (flush_stat["total_bytes"] / flush_stat["operations"]) / (1024 * 1024) if flush_stat["operations"] else 0.0
        flush_html = f"""
      <section id="flush">
        <h2>Full-Buffer Batch Flush Performance</h2>
        <p>
          Measures explicit <code>zlog_flush_buffer()</code> calls after filling the in-memory ring with
          <strong>{fmt_int(entries_per_flush)} entries</strong> (~{avg_mb_per_flush:.2f} MiB of formatted text per flush)
          across {fmt_int(flush_stat['operations'])} trials to disk.
        </p>
        <div class="kpi-grid">
          <div class="kpi-card">
            <div class="kpi-label">Mean Flush Time</div>
            <div class="kpi-value">{flush_stat['mean_ns'] / 1e6:.2f} ms</div>
            <div class="kpi-sub">per {fmt_int(entries_per_flush)} lines</div>
          </div>
          <div class="kpi-card">
            <div class="kpi-label">Median (p50) Flush</div>
            <div class="kpi-value">{flush_stat['p50_ns'] / 1e6:.2f} ms</div>
            <div class="kpi-sub">p95: {flush_stat['p95_ns'] / 1e6:.2f} ms &middot; max: {flush_stat['max_ns'] / 1e6:.2f} ms</div>
          </div>
          <div class="kpi-card">
            <div class="kpi-label">Flush Write Bandwidth</div>
            <div class="kpi-value">{flush_stat['mb_per_sec']:.0f} MB/s</div>
            <div class="kpi-sub">batched <code>fputs</code> + <code>fflush</code></div>
          </div>
        </div>
      </section>
"""

    mt_all_rows = mt_zlogf + mt_time

    return f"""<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>zlog — Performance Benchmark Report</title>
  <style>
    :root {{
      --bg: #ffffff;
      --bg-subtle: #f6f8fa;
      --fg: #1f2328;
      --fg-muted: #59636e;
      --border: #d1d9e0;
      --accent: #0969da;
      --code-bg: #f0f3f6;
      --badge-bg: #ddf4ff;
      --badge-fg: #0550ae;
      --chart-1: #0969da;
      --chart-2: #1a7f37;
      --chart-3: #9a6700;
      --chart-4: #8250df;
      --chart-muted: #6e7781;
      --callout-bg: #f0f7ff;
      --callout-border: #54aeff;
    }}
    @media (prefers-color-scheme: dark) {{
      :root {{
        --bg: #0d1117;
        --bg-subtle: #161b22;
        --fg: #e6edf3;
        --fg-muted: #8b949e;
        --border: #30363d;
        --accent: #58a6ff;
        --code-bg: #1f242c;
        --badge-bg: #12263f;
        --badge-fg: #79c0ff;
        --chart-1: #58a6ff;
        --chart-2: #3fb950;
        --chart-3: #d29922;
        --chart-4: #bc8cff;
        --chart-muted: #6e7681;
        --callout-bg: #122031;
        --callout-border: #388bfd;
      }}
    }}
    * {{ box-sizing: border-box; }}
    body {{
      margin: 0;
      font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif;
      line-height: 1.6;
      color: var(--fg);
      background: var(--bg);
    }}
    .layout {{
      display: grid;
      grid-template-columns: 260px minmax(0, 1fr);
      min-height: 100vh;
    }}
    nav {{
      position: sticky;
      top: 0;
      height: 100vh;
      overflow-y: auto;
      padding: 1.5rem 1.25rem;
      background: var(--bg-subtle);
      border-right: 1px solid var(--border);
    }}
    nav h1 {{
      margin: 0 0 0.25rem;
      font-size: 1.25rem;
    }}
    nav .subtitle {{
      margin: 0 0 1.25rem;
      font-size: 0.85rem;
      color: var(--fg-muted);
    }}
    nav .nav-group {{
      margin: 1rem 0 0.35rem;
      font-size: 0.72rem;
      font-weight: 700;
      text-transform: uppercase;
      letter-spacing: 0.06em;
      color: var(--fg-muted);
    }}
    nav a {{
      display: block;
      padding: 0.2rem 0;
      color: var(--fg);
      text-decoration: none;
      font-size: 0.9rem;
    }}
    nav a:hover {{ color: var(--accent); }}
    main {{
      max-width: 960px;
      padding: 2rem 2.5rem 4rem;
    }}
    h2 {{
      margin-top: 2.5rem;
      padding-bottom: 0.4rem;
      border-bottom: 1px solid var(--border);
    }}
    h3 {{
      margin-top: 1.5rem;
      margin-bottom: 0.5rem;
    }}
    a {{ color: var(--accent); }}
    code {{
      font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
      font-size: 0.86em;
      background: var(--code-bg);
      padding: 0.15em 0.35em;
      border-radius: 4px;
    }}
    pre {{
      background: var(--bg-subtle);
      border: 1px solid var(--border);
      border-radius: 6px;
      padding: 0.9rem 1.1rem;
      overflow-x: auto;
    }}
    pre code {{
      background: none;
      padding: 0;
      font-size: 0.86rem;
    }}
    .badges {{
      display: flex;
      flex-wrap: wrap;
      gap: 0.5rem;
      margin: 0.75rem 0 1.25rem;
    }}
    .badge {{
      display: inline-block;
      padding: 0.2rem 0.6rem;
      border-radius: 999px;
      font-size: 0.78rem;
      font-weight: 600;
      background: var(--badge-bg);
      color: var(--badge-fg);
    }}
    .kpi-grid {{
      display: grid;
      grid-template-columns: repeat(auto-fit, minmax(190px, 1fr));
      gap: 0.9rem;
      margin: 1.25rem 0;
    }}
    .kpi-card {{
      padding: 1rem 1.1rem;
      border: 1px solid var(--border);
      border-radius: 8px;
      background: var(--bg-subtle);
    }}
    .kpi-label {{
      font-size: 0.78rem;
      font-weight: 600;
      text-transform: uppercase;
      letter-spacing: 0.04em;
      color: var(--fg-muted);
    }}
    .kpi-value {{
      font-size: 1.65rem;
      font-weight: 700;
      color: var(--fg);
      margin: 0.2rem 0;
      line-height: 1.2;
    }}
    .kpi-sub {{
      font-size: 0.82rem;
      color: var(--fg-muted);
    }}
    .chart-box {{
      padding: 1rem 1.15rem;
      margin: 1rem 0 1.25rem;
      border: 1px solid var(--border);
      border-radius: 8px;
      background: var(--bg);
      overflow-x: auto;
    }}
    .chart-svg {{
      display: block;
      max-width: 100%;
      height: auto;
    }}
    .table-wrap {{
      overflow-x: auto;
      margin: 1rem 0;
    }}
    table {{
      width: 100%;
      border-collapse: collapse;
      font-size: 0.88rem;
    }}
    th, td {{
      text-align: left;
      padding: 0.5rem 0.65rem;
      border: 1px solid var(--border);
      vertical-align: top;
      white-space: nowrap;
    }}
    th {{ background: var(--bg-subtle); font-weight: 600; }}
    td.num, th.num {{ text-align: right; font-variant-numeric: tabular-nums; }}
    .env-grid {{
      display: grid;
      grid-template-columns: repeat(auto-fit, minmax(220px, 1fr));
      gap: 0.5rem 1.5rem;
      padding: 1rem 1.15rem;
      border: 1px solid var(--border);
      border-radius: 8px;
      background: var(--bg-subtle);
      font-size: 0.88rem;
    }}
    .env-item strong {{
      color: var(--fg-muted);
      font-weight: 600;
      display: inline-block;
      min-width: 92px;
    }}
    .callout {{
      padding: 0.9rem 1.15rem;
      margin: 1rem 0;
      border-left: 4px solid var(--callout-border);
      border-radius: 0 6px 6px 0;
      background: var(--callout-bg);
      font-size: 0.92rem;
    }}
    footer {{
      margin-top: 3rem;
      padding-top: 1rem;
      border-top: 1px solid var(--border);
      color: var(--fg-muted);
      font-size: 0.85rem;
    }}
    @media (max-width: 820px) {{
      .layout {{ grid-template-columns: 1fr; }}
      nav {{ position: static; height: auto; border-right: none; border-bottom: 1px solid var(--border); }}
      main {{ padding: 1.5rem 1.25rem 3rem; }}
    }}
  </style>
</head>
<body>
  <div class="layout">
    <nav aria-label="Benchmark Navigation">
      <h1>zlog</h1>
      <p class="subtitle">Performance Benchmark Report</p>

      <div class="nav-group">Overview</div>
      <a href="#summary">Executive Summary</a>
      <a href="#environment">Test Environment</a>

      <div class="nav-group">Benchmarks</div>
      <a href="#api-variants">API Variants</a>
      <a href="#baselines">Buffering vs. Stdio</a>
      <a href="#payload-sizes">Payload Size Scaling</a>
      <a href="#multithreading">Multi-Threaded Scaling</a>
      <a href="#flush">Batch Flush Performance</a>

      <div class="nav-group">Analysis</div>
      <a href="#takeaways">Key Takeaways &amp; Tuning</a>
      <a href="#reproduce">How to Reproduce</a>

      <div class="nav-group">Documentation</div>
      <a href="index.html">&larr; API Documentation</a>
    </nav>

    <main>
      <section id="summary">
        <h1>zlog Performance Benchmark Report</h1>
        <div class="badges">
          <span class="badge">{html.escape(sysinfo['os'])}</span>
          <span class="badge">{html.escape(sysinfo['cpu'])} ({sysinfo['cores']} cores)</span>
          <span class="badge">{html.escape(sysinfo['build_type'])} build</span>
          <span class="badge">{'Avg of ' + str(run_count) + ' runs' if run_count > 1 else '1 run'}</span>
          <span class="badge">Buffer: {fmt_int(cfg['zlog_buffer_size'])} &times; {cfg['zlog_buffer_str_max_len']} B ({buf_mb:.1f} MiB)</span>
        </div>
        <p>
          Empirical latency and throughput measurements for <strong>zlog</strong> running on
          <strong>{html.escape(sysinfo['cpu'])}</strong> ({html.escape(sysinfo['os'])}){f', averaged across <strong>{run_count} consecutive runs</strong>' if run_count > 1 else ''}.
          Every benchmark measures both aggregate throughput (ops/sec and MB/sec) and full per-call latency percentiles
          (p50, p95, p99, p99.9) using high-resolution monotonic timers (<code>mach_absolute_time()</code> on macOS,
          <code>CLOCK_MONOTONIC</code> on Linux/POSIX).
        </p>

        <div class="kpi-grid">
          <div class="kpi-card">
            <div class="kpi-label">Steady-State zlogf</div>
            <div class="kpi-value">{fmt_ops(steady_ops)} ops/s</div>
            <div class="kpi-sub">{steady_mb:.1f} MB/s sustained to file</div>
          </div>
          <div class="kpi-card">
            <div class="kpi-label">In-Memory Hot Path</div>
            <div class="kpi-value">{fmt_ns(hot_path_p50)}</div>
            <div class="kpi-sub">p50 latency ({fmt_ops(hot_path_ops)} ops/s)</div>
          </div>
          <div class="kpi-card">
            <div class="kpi-label">vs. Sync fprintf+fflush</div>
            <div class="kpi-value">{speedup_vs_sync:.1f}&times; faster</div>
            <div class="kpi-sub">batched in-memory vs. unbuffered I/O</div>
          </div>
          <div class="kpi-card">
            <div class="kpi-label">Filtered DEBUG No-Op</div>
            <div class="kpi-value">{dbg_display}</div>
            <div class="kpi-sub">{fmt_ops(dbg_ops)} ops/s when below log level</div>
          </div>
        </div>
      </section>

      <section id="environment">
        <h2>Test Environment &amp; Configuration</h2>
        <div class="env-grid">
          <div class="env-item"><strong>OS:</strong> {html.escape(sysinfo['os'])}</div>
          <div class="env-item"><strong>Architecture:</strong> {html.escape(sysinfo['arch'])}</div>
          <div class="env-item"><strong>CPU:</strong> {html.escape(sysinfo['cpu'])}</div>
          <div class="env-item"><strong>Cores / RAM:</strong> {sysinfo['cores']} cores / {html.escape(sysinfo['memory'])}</div>
          <div class="env-item"><strong>Compiler:</strong> {html.escape(sysinfo['compiler'])}</div>
          <div class="env-item"><strong>Build Type:</strong> {html.escape(sysinfo['build_type'])}</div>
          <div class="env-item"><strong>Git Commit:</strong> <code>{html.escape(sysinfo['git_sha'])}</code></div>
          <div class="env-item"><strong>Generated:</strong> {html.escape(sysinfo['generated_at'])}</div>
          <div class="env-item"><strong>Buffer Size:</strong> <code>{cfg['zlog_buffer_size']}</code> entries</div>
          <div class="env-item"><strong>Max Line Len:</strong> <code>{cfg['zlog_buffer_str_max_len']}</code> bytes</div>
          <div class="env-item"><strong>Log Level:</strong> <code>{cfg['zlog_log_level']}</code> (INFO)</div>
          <div class="env-item"><strong>Iterations:</strong> {fmt_int(cfg['iterations'])} (+{fmt_int(cfg['warmup'])} warmup)</div>
          <div class="env-item"><strong>Runs:</strong> {f'{run_count} (averaged)' if run_count > 1 else '1'}</div>
        </div>
      </section>

      <section id="api-variants">
        <h2>1. API Variants (Single-Threaded, Buffered to File)</h2>
        <p>
          Compares all four public logging functions writing realistic structured request logs (~52&ndash;95 bytes per entry)
          to a disk file, plus the fast-path cost of a filtered <code>ZLOG_DEBUG_LOG_MSG</code> call in an INFO build.
        </p>
        <div class="chart-box">
          {api_chart}
        </div>
        <div class="table-wrap">
          <table>
            <thead>
              <tr>
                <th>Benchmark</th>
                <th class="num">Threads</th>
                <th class="num">Throughput</th>
                <th class="num">Bandwidth</th>
                <th class="num">Mean</th>
                <th class="num">p50</th>
                <th class="num">p95</th>
                <th class="num">p99</th>
                <th class="num">p99.9</th>
              </tr>
            </thead>
            <tbody>
              {render_table_rows(api_rows)}
            </tbody>
          </table>
        </div>
      </section>

      <section id="baselines">
        <h2>2. Buffering Modes vs. Stdio Baselines</h2>
        <p>
          Contrasts <code>zlogf</code> in three operating modes (pure in-memory hot path fitting within <code>ZLOG_BUFFER_SIZE</code>,
          steady-state to <code>/dev/null</code>, and steady-state to a real file) against standard C <code>fprintf</code>
          (both stdio-buffered and synchronous <code>fprintf + fflush</code>).
        </p>
        <div class="chart-box">
          {baseline_chart}
        </div>
        <div class="table-wrap">
          <table>
            <thead>
              <tr>
                <th>Benchmark</th>
                <th class="num">Threads</th>
                <th class="num">Throughput</th>
                <th class="num">Bandwidth</th>
                <th class="num">Mean</th>
                <th class="num">p50</th>
                <th class="num">p95</th>
                <th class="num">p99</th>
                <th class="num">p99.9</th>
              </tr>
            </thead>
            <tbody>
              {render_table_rows(baseline_rows)}
            </tbody>
          </table>
        </div>
        <div class="callout">
          <strong>Note on stdio buffered <code>fprintf</code> vs. <code>zlog</code>:</strong>
          Single-threaded <code>fprintf</code> without <code>fflush</code> uses glibc/libSystem's internal 4 KiB stream buffer and
          does not acquire a global ring lock or copy into a fixed-size application ring, whereas <code>zlog</code> guarantees bounded
          line truncation, thread-safe batching across threads, configurable periodic background flushing, and
          <strong>{speedup_vs_sync:.1f}&times; higher throughput</strong> than synchronous <code>fprintf + fflush</code>.
        </div>
      </section>

      <section id="payload-sizes">
        <h2>3. Payload Size Scaling</h2>
        <p>
          Measures how <code>zlogf</code> scales from compact 32-byte messages up to 384-byte payloads and oversized 640-byte
          inputs that exercise <code>zlog</code>'s safe truncation at <code>ZLOG_BUFFER_STR_MAX_LEN - 1</code> ({cfg['zlog_buffer_str_max_len'] - 1} bytes).
        </p>
        <div class="chart-box">
          {payload_chart}
        </div>
        <div class="table-wrap">
          <table>
            <thead>
              <tr>
                <th>Payload Size</th>
                <th class="num">Threads</th>
                <th class="num">Throughput</th>
                <th class="num">Bandwidth</th>
                <th class="num">Mean</th>
                <th class="num">p50</th>
                <th class="num">p95</th>
                <th class="num">p99</th>
                <th class="num">p99.9</th>
              </tr>
            </thead>
            <tbody>
              {render_table_rows(payload_rows)}
            </tbody>
          </table>
        </div>
      </section>

      <section id="multithreading">
        <h2>4. Multi-Threaded Contention Scaling</h2>
        <p>
          Evaluates concurrent logging across 1, 2, 4, and 8 threads synchronized at a start barrier.
          Because <code>zlog</code> serializes buffer writes under a single <code>pthread_mutex_t</code>,
          this benchmark quantifies lock contention under saturated concurrent logging.
        </p>
        <div class="chart-box">
          {mt_chart}
        </div>
        <div class="table-wrap">
          <table>
            <thead>
              <tr>
                <th>Benchmark</th>
                <th class="num">Threads</th>
                <th class="num">Throughput</th>
                <th class="num">Bandwidth</th>
                <th class="num">Mean</th>
                <th class="num">p50</th>
                <th class="num">p95</th>
                <th class="num">p99</th>
                <th class="num">p99.9</th>
              </tr>
            </thead>
            <tbody>
              {render_table_rows(mt_all_rows)}
            </tbody>
          </table>
        </div>
      </section>

      {flush_html}

      <section id="takeaways">
        <h2>Key Takeaways &amp; Performance Tuning</h2>
        <ul>
          <li>
            <strong>Sub-microsecond hot path:</strong> In-memory logging via <code>zlogf</code> achieves a median latency of
            <strong>{fmt_ns(hot_path_p50)}</strong>, delivering <strong>{speedup_vs_sync:.1f}&times;</strong> the throughput of
            synchronous <code>fprintf + fflush</code>.
          </li>
          <li>
            <strong>Timestamp formatting cost:</strong> Adding microsecond timestamps (<code>zlogf_time</code> / <code>zlog_time</code>)
            adds ~<strong>{fmt_ns(max(0, time_overhead_ns))}</strong> at p50 due to <code>clock_gettime()</code> +
            <code>localtime_r()</code>. Note that <code>zlog</code> computes the timestamp <em>before</em> acquiring the buffer mutex,
            which reduces lock hold time under multi-threaded load.
          </li>
          <li>
            <strong>Zero-cost release filtering:</strong> Filtered <code>ZLOG_DEBUG_LOG_MSG</code> calls return in
            <strong>{dbg_display}</strong> ({fmt_ops(dbg_ops)} ops/s) without locking or formatting. For absolute zero overhead,
            compile with <code>-DZLOG_DISABLE_LOG=1</code>.
          </li>
          <li>
            <strong>Tail latency and buffer sizing:</strong> p50&ndash;p99 latencies stay in the nanosecond-to-low-microsecond range,
            while the 1-in-{fmt_int(cfg['zlog_buffer_size'])} call that fills the buffer triggers a synchronous batch flush.
            Increase <code>ZLOG_BUFFER_SIZE</code> or enable the background flush thread (<code>zlog_init_flush_thread_with_interval()</code>)
            to keep the buffer below 80% capacity and avoid hot-path flushes.
          </li>
          <li>
            <strong>Multi-threaded behavior:</strong> Because all threads contend on a single buffer mutex, aggregate throughput
            peaks at 1&ndash;2 threads for tight logging loops. In real applications where logging is a small fraction of work,
            the ~{fmt_ns(hot_path_p50)} critical section supports high concurrency cleanly.
          </li>
        </ul>
      </section>

      <section id="reproduce">
        <h2>How to Reproduce</h2>
        <pre><code># Build in Release mode with CMake
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target zlog_bench

# Run the benchmark suite and save structured JSON
./build/zlog_bench --json build/bench_results.json

# Regenerate this HTML performance report
python3 benchmarks/generate_report.py \\
  --input build/bench_results.json \\
  --output docs/benchmarks.html</code></pre>
        <p>Or run a quick local pass via Make:</p>
        <pre><code>make bench</code></pre>
      </section>

      <footer>
        zlog &mdash; Public Domain (<a href="https://github.com/zma/zlog">github.com/zma/zlog</a>)
        &middot; Report generated {html.escape(sysinfo['generated_at'])}
      </footer>
    </main>
  </div>
</body>
</html>
"""


def main():
    parser = argparse.ArgumentParser(description="Generate standalone HTML performance report for zlog.")
    parser.add_argument("--input", "-i", nargs="+", required=True, help="Path(s) to JSON output produced by zlog_bench (averaged if multiple)")
    parser.add_argument("--output", "-o", required=True, help="Output HTML file path (e.g., docs/benchmarks.html)")
    parser.add_argument("--build-type", default="Release", help="Build type label (default: Release)")
    parser.add_argument("--compiler", default=None, help="Override compiler version string")
    args = parser.parse_args()

    datasets = []
    for path in args.input:
        with open(path, "r", encoding="utf-8") as f:
            datasets.append(json.load(f))

    data = aggregate_runs(datasets)
    run_count = len(datasets)

    sysinfo = collect_system_info(compiler_override=args.compiler, build_type=args.build_type)
    html_out = generate_html(data, sysinfo, run_count=run_count)

    out_dir = os.path.dirname(os.path.abspath(args.output))
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
    with open(args.output, "w", encoding="utf-8") as f:
        f.write(html_out)

    print(f"Performance report generated ({run_count} run{'s' if run_count != 1 else ''}): {args.output}")
    print(f"{'Benchmark':<34} {'T':>2} {'Throughput':>14} {'Bandwidth':>11} {'Mean':>9} {'p50':>9} {'p95':>9} {'p99':>9} {'p99.9':>9}")
    for r in data["results"]:
        print(
            f"{r['name']:<34} {r['threads']:>2} "
            f"{fmt_ops(r['ops_per_sec']) + ' ops/s':>14} "
            f"{r['mb_per_sec']:>6.1f} MB/s "
            f"{fmt_ns(r['mean_ns']):>9} "
            f"{fmt_ns(r['p50_ns']):>9} "
            f"{fmt_ns(r['p95_ns']):>9} "
            f"{fmt_ns(r['p99_ns']):>9} "
            f"{fmt_ns(r['p999_ns']):>9}"
        )


if __name__ == "__main__":
    main()
