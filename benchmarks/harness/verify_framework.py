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

"""Idle static check + animated frame-capture verification for BamboUI vs a framework.

Runs each binary on the X11 display: verifies that an idle window keeps the
same pixels and does not burn CPU, captures animated frames, and optionally
parses BENCH_FPS samples when --fps-seconds > 0.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import statistics
import subprocess
import time
from pathlib import Path

import capture_win
import bench_framework as B


def live_display():
    return B.X11.XOpenDisplay(B.DISPLAY_B)


def capture_to(win, png_path, art_dir):
    xwd_path = str(png_path) + ".xwd"
    t0 = time.perf_counter()
    subprocess.run(["xwd", "-silent", "-id", hex(win), "-out", xwd_path],
                   check=True, env={**os.environ, "DISPLAY": B.DISPLAY_STR})
    t1 = time.perf_counter()
    capture_win.xwd_to_png(xwd_path, png_path)
    try:
        os.unlink(xwd_path)
    except OSError:
        pass
    return (t0 + t1) / 2.0, t1 - t0


def client_win(display, title):
    wins = B.window_visible(display, title)
    if not wins:
        raise RuntimeError("no window for " + title)
    return next((w[0] for w in wins if w[1] == 1080), wins[0][0])


def idle_check(display, label, exe, title, env_extra, art_dir):
    B.wait_old_window_gone(display, title)
    B.LOG_DIR.mkdir(parents=True, exist_ok=True)
    logpath = B.LOG_DIR / f"{label}_idle.log"
    p, t0, log = B.launch(exe, {"BENCH_ANIM": "0", **env_extra}, logpath)
    wins, _ = B.wait_title(display, title)
    if not wins:
        B.stop(p, log)
        raise RuntimeError("idle window missing")
    B.focus_client(display, title)
    time.sleep(3.0)
    win = client_win(display, title)
    start_png = art_dir / f"idle_{label}_start.png"
    capture_to(win, start_png, art_dir)
    clk = os.sysconf("SC_CLK_TCK")
    prev_ticks, _, _ = B.cpu_ticks(p.pid)
    prev_t = time.perf_counter()
    samples = []
    for _ in range(12):
        time.sleep(1.0)
        t = time.perf_counter()
        ticks, _, _ = B.cpu_ticks(p.pid)
        cpu_s = (ticks - prev_ticks) / clk
        elapsed = t - prev_t
        samples.append(round(100.0 * cpu_s / elapsed, 2))
        prev_ticks, prev_t = ticks, t
    end_png = art_dir / f"idle_{label}_end.png"
    capture_to(win, end_png, art_dir)
    mem = B.collect_memory(p.pid)
    B.stop(p, log)
    h1 = hashlib.sha256(start_png.read_bytes()).hexdigest()
    h2 = hashlib.sha256(end_png.read_bytes()).hexdigest()
    return {
        "idle_cpu_samples_percent": samples,
        "idle_cpu_median": sorted(samples)[len(samples) // 2],
        "screenshots_identical": h1 == h2,
        "screenshot_sha256_start": h1,
        "screenshot_sha256_end": h2,
        "threads": mem["threads"],
        "mem_end_kb": mem,
    }


def animated_captures(display, label, exe, title, env_extra, art_dir):
    B.wait_old_window_gone(display, title)
    logpath = B.LOG_DIR / f"{label}_anim.log"
    p, t0, log = B.launch(exe, {"BENCH_ANIM": "1", **env_extra}, logpath)
    wins, _ = B.wait_title(display, title)
    if not wins:
        B.stop(p, log)
        raise RuntimeError("anim window missing")
    B.focus_client(display, title)
    time.sleep(2.0)
    win = client_win(display, title)
    caps = []
    for i in range(3):
        png = art_dir / f"fps_{label}_{i}.png"
        t_mid, dur = capture_to(win, png, art_dir)
        caps.append({"idx": i, "t": t_mid, "xwd_duration": dur, "png": str(png)})
        if i < 2:
            time.sleep(0.95)
    B.stop(p, log)
    return caps


def fps_check(display, label, exe, title, env_extra, seconds):
    B.wait_old_window_gone(display, title)
    logpath = B.LOG_DIR / f"{label}_fpsrun.log"
    p, t0, log = B.launch(exe, {"BENCH_ANIM": "1", "BENCH_FPS": "1", **env_extra}, logpath)
    wins, _ = B.wait_title(display, title)
    if not wins:
        B.stop(p, log)
        raise RuntimeError(f"{label}: window missing for fps check")
    B.focus_client(display, title)
    time.sleep(seconds)
    B.stop(p, log)
    text = logpath.read_text(errors="replace") if logpath.exists() else ""
    vals = [float(m.group(1)) for m in re.finditer(r"BENCH_FPS\s+([0-9.]+)", text)]
    steady = vals[1:] if len(vals) > 1 else vals
    return {
        "samples_fps": vals,
        "steady_samples_fps": steady,
        "median_fps": round(statistics.median(steady), 2) if steady else None,
        "min_fps": round(min(steady), 2) if steady else None,
        "max_fps": round(max(steady), 2) if steady else None,
        "duration_seconds": seconds,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    B.add_common_args(ap)
    ap.add_argument("--fps-seconds", type=float, default=6.0,
                    help="seconds for the BENCH_FPS sample (0 disables it)")
    ap.add_argument("--artifacts-dir", type=Path)
    args = ap.parse_args()
    framework_repo, bamboo_exe, framework_exe, out, bamboo_env, framework_env = B.resolve_common(args)
    out = args.out.resolve() if args.out else out.with_name(
        f"{args.framework}_{args.scene}_verify.json")
    art_dir = (args.artifacts_dir or out.parent /
               f"{args.framework}_{args.scene}_verify_artifacts").resolve()
    art_dir.mkdir(parents=True, exist_ok=True)

    display = live_display()
    if not display:
        raise SystemExit("cannot open display")
    apps = [
        ("bamboui", str(bamboo_exe), B.bamboo_title(args.scene), bamboo_env),
        (args.framework, str(framework_exe), B.framework_title(args.framework, args.scene),
         framework_env),
    ]
    for _, exe, _, _ in apps:
        if not Path(exe).exists():
            raise SystemExit(f"missing binary: {exe}")

    result = {"idle": {}, "animated": {}}
    for label, exe, title, env_extra in apps:
        print("idle", label, flush=True)
        result["idle"][label] = idle_check(display, label, exe, title, env_extra, art_dir)
        print(json.dumps({k: v for k, v in result["idle"][label].items() if k != "mem_end_kb"}),
              flush=True)
    for label, exe, title, env_extra in apps:
        print("animated", label, flush=True)
        result["animated"][label] = animated_captures(display, label, exe, title, env_extra, art_dir)
        print(result["animated"][label], flush=True)
    if args.fps_seconds > 0:
        result["fps"] = {}
        for label, exe, title, env_extra in apps:
            print("fps", label, flush=True)
            result["fps"][label] = fps_check(display, label, exe, title, env_extra,
                                             args.fps_seconds)
            print(result["fps"][label], flush=True)
    out.write_text(json.dumps(result, indent=2))
    print("wrote", out)


if __name__ == "__main__":
    main()
