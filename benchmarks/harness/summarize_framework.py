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

"""Print a compact human summary of a bench_framework.py result JSON."""
from __future__ import annotations

import argparse
import json
import statistics
from pathlib import Path


def fmt_num(v, digits=1):
    return f"{v:.{digits}f}" if isinstance(v, (int, float)) else str(v)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("results", type=Path)
    ap.add_argument("--app", help="limit to one app label")
    args = ap.parse_args()
    data = json.loads(args.results.read_text())
    meta = data.get("metadata", {})
    apps = [a for a in data.get("startup", {}) if not args.app or a == args.app]
    print("file:", args.results)
    for k in ("timestamp", "framework", "scene", "display", "bamboui_commit",
              "loadavg_start", "loadavg_end"):
        if k in meta:
            print(f"{k}: {meta[k]}")
    for k, v in meta.items():
        if k.endswith("_commit") and k != "bamboui_commit":
            print(f"{k}: {v}")
    if "binary_sizes_kb" in meta:
        print("binary sizes (kB):", meta["binary_sizes_kb"])
    print()

    for app in apps:
        runs = data.get("startup", {}).get(app, [])
        if runs:
            vis = [r["spawn_to_visible_ms"] for r in runs]
            fr = [r["first_render_us"] / 1000.0 for r in runs if r.get("first_render_us")]
            cpu = [r["startup_cpu_s_until_visible"] for r in runs]
            print(f"== {app} ==")
            print(f"startup visible ms: median {fmt_num(statistics.median(vis))} "
                  f"range {fmt_num(min(vis))}-{fmt_num(max(vis))} (n={len(vis)})")
            if fr:
                print(f"first render ms: median {fmt_num(statistics.median(fr))} "
                      f"range {fmt_num(min(fr))}-{fmt_num(max(fr))}")
            print(f"startup cpu s: median {fmt_num(statistics.median(cpu), 2)}")
        for mode in ("idle", "animated"):
            for run in ("run1", "run2"):
                r = data.get(mode, {}).get(app, {}).get(run)
                if not r:
                    continue
                mem = r["mem_end_kb"]["status_mem_kb"]
                pss = r["mem_end_kb"]["smaps_rollup_kb"]
                print(f"{mode} {run}: cpu {fmt_num(r['cpu_percent_of_one_core'], 2)}% "
                      f"rss {mem.get('VmRSS', 0)} kB pss {pss.get('Pss', 0)} kB "
                      f"threads {r['threads']}")
        trace = data.get("trace", {}).get(app)
        if trace:
            vals = trace["samples_cpu_percent_of_one_core"]
            print(f"trace cpu %: median {fmt_num(statistics.median(vals), 2)} "
                  f"range {fmt_num(min(vals), 2)}-{fmt_num(max(vals), 2)}")
        print()


if __name__ == "__main__":
    main()
