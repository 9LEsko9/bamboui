#!/usr/bin/env python3
# Copyright 2026 BamboUI Contributors
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
# SPDX-License-Identifier: Apache-2.0

"""Summarize a directory of bench_framework.py result JSONs into JSON + Markdown."""
from __future__ import annotations

import argparse
import json
import statistics
from pathlib import Path


def med(values):
    values = [v for v in values if v is not None]
    return round(statistics.median(values), 3) if values else None


def app_metrics(result, label):
    startup = result.get("startup", {}).get(label, [])
    vis = [r.get("spawn_to_mapped_ms", r.get("spawn_to_visible_ms")) for r in startup]
    content = [r.get("spawn_to_first_content_ms") for r in startup]
    first_ms = [(r["first_render_us"] / 1000.0) if r.get("first_render_us") else None
                for r in startup]
    scpu = [r.get("startup_cpu_s_until_visible") for r in startup]
    out = {
        "startup_runs": len(startup),
        "spawn_to_visible_ms_median": med(vis),
        "spawn_to_visible_ms_min": round(min(vis), 3) if vis else None,
        "spawn_to_visible_ms_max": round(max(vis), 3) if vis else None,
        "spawn_to_mapped_ms_median": med(vis),
        "spawn_to_first_content_ms_median": med(content),
        "spawn_to_first_content_ms_min": round(min(content), 3) if content else None,
        "spawn_to_first_content_ms_max": round(max(content), 3) if content else None,
        "first_render_ms_median": med(first_ms),
        "startup_cpu_s_median": med(scpu),
    }
    for mode in ("idle", "animated"):
        runs = list(result.get(mode, {}).get(label, {}).values())
        out[f"{mode}_cpu_percent_median"] = med(
            [r.get("cpu_percent_of_one_core") for r in runs])
        out[f"{mode}_rss_mb_median"] = med(
            [r.get("mem_end_kb", {}).get("status_mem_kb", {}).get("VmRSS", 0) / 1024.0
             for r in runs])
        out[f"{mode}_pss_mb_median"] = med(
            [r.get("mem_end_kb", {}).get("smaps_rollup_kb", {}).get("Pss", 0) / 1024.0
             for r in runs])
        out[f"{mode}_threads_median"] = med([r.get("threads") for r in runs])
    trace = result.get("trace", {}).get(label, {})
    out["trace_cpu_percent_median"] = med(trace.get("samples_cpu_percent_of_one_core", []))
    out["trace_cpu_percent_min"] = (
        min(trace.get("samples_cpu_percent_of_one_core", []))
        if trace.get("samples_cpu_percent_of_one_core") else None)
    out["trace_cpu_percent_max"] = (
        max(trace.get("samples_cpu_percent_of_one_core", []))
        if trace.get("samples_cpu_percent_of_one_core") else None)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("directory", type=Path)
    ap.add_argument("--out-json", type=Path)
    ap.add_argument("--out-md", type=Path)
    args = ap.parse_args()
    files = sorted(args.directory.glob("*_results.json"))
    rows = []
    for path in files:
        data = json.loads(path.read_text())
        meta = data.get("metadata", {})
        fw = meta.get("framework", path.stem.split("_")[0])
        scene = meta.get("scene", "random")
        for label in ("bamboui", fw):
            if label not in data.get("startup", {}):
                continue
            m = app_metrics(data, label)
            m.update({
                "framework": fw,
                "app": label,
                "scene": scene,
                "result_file": path.name,
                "timestamp": meta.get("timestamp"),
                "bamboui_commit": meta.get("bamboui_commit"),
                "framework_commit": meta.get(f"{fw}_commit"),
                "binary_sizes_kb": meta.get("binary_sizes_kb", {}),
            })
            rows.append(m)
    summary = {"rows": rows}
    out_json = args.out_json or (args.directory / "summary.json")
    out_md = args.out_md or (args.directory / "summary.md")
    out_json.write_text(json.dumps(summary, indent=2) + "\n")

    lines = ["# Framework benchmark summary", ""]
    for scene in sorted({r["scene"] for r in rows}):
        lines += [f"## {scene}", "",
                  "| framework | app | mapped ms | first content ms | first render ms | startup CPU s | "
                  "idle CPU % | anim CPU % | idle RSS MiB | anim RSS MiB | anim PSS MiB | "
                  "trace CPU % (median) |",
                  "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |"]
        for r in sorted([r for r in rows if r["scene"] == scene],
                        key=lambda x: (x["app"] != "bamboui", x["app"])):
            lines.append(
                "| {framework} | {app} | {spawn_to_mapped_ms_median} | "
                "{spawn_to_first_content_ms_median} | "
                "{first_render_ms_median} | {startup_cpu_s_median} | "
                "{idle_cpu_percent_median} | {animated_cpu_percent_median} | "
                "{idle_rss_mb_median} | {animated_rss_mb_median} | "
                "{animated_pss_mb_median} | {trace_cpu_percent_median} |".format(**r))
        lines.append("")
    out_md.write_text("\n".join(lines))
    print(f"wrote {out_json} and {out_md} ({len(rows)} rows)")


if __name__ == "__main__":
    main()
