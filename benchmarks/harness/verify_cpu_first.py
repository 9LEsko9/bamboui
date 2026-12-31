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

"""Verify the CPU-first handover: first content is real and matches GPU.

Launches a BamboUI benchmark binary on X11, waits for the mapped window,
captures the first frame containing real scene content, waits for the WebGPU
handover, captures again, and compares both snapshots. An empty/blank or
white/black mapped window fails the content check. Requires Pillow + numpy.
"""
from __future__ import annotations

import argparse
import ctypes
import json
import os
import time
from pathlib import Path

import bench_framework as B

try:
    import numpy as np
    from PIL import Image
except Exception as exc:  # pragma: no cover
    raise SystemExit(f"verify_cpu_first needs Pillow and numpy: {exc}")


def grab(display, win, w, h):
    ptr = B.X11.XGetImage(display, win, 0, 0, w, h, B.ALL_PLANES, B.Z_PIXMAP)
    if not ptr:
        return None
    try:
        img = ctypes.cast(ptr, ctypes.POINTER(B.XImage)).contents
        bpl = int(img.bytes_per_line)
        data = ctypes.string_at(img.data, bpl * h)
    finally:
        B.X11.XDestroyImage(ptr)
    arr = np.frombuffer(data, dtype=np.uint8).reshape(h, bpl)[:, : w * 4].reshape(h, w, 4)
    return arr[:, :, [2, 1, 0]].copy()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--exe", type=Path, required=True)
    ap.add_argument("--title", default="BamboUI Random Benchmark")
    ap.add_argument("--scene", default="random")
    ap.add_argument("--display", default=os.environ.get("DISPLAY", ":1"))
    ap.add_argument("--env", action="append", default=[], metavar="K=V")
    ap.add_argument("--out-dir", type=Path, default=Path("/tmp/bamboo_cpu_first"))
    args = ap.parse_args()

    B.DISPLAY_STR = args.display
    B.DISPLAY_B = args.display.encode()
    display = B.X11.XOpenDisplay(B.DISPLAY_B)
    if not display:
        raise SystemExit("cannot open display")
    env = {"BENCH_ANIM": "0"}
    for item in args.env:
        k, v = item.split("=", 1)
        env[k] = v
    args.out_dir.mkdir(parents=True, exist_ok=True)
    logpath = args.out_dir / f"cpu_first_{args.scene}.log"
    B.wait_old_window_gone(display, args.title)
    p, t0, log = B.launch(str(args.exe.resolve()), env, logpath)
    map_deadline = time.perf_counter() + 15.0
    wins = []
    t_map = None
    while time.perf_counter() < map_deadline:
        wins = B.window_visible(display, args.title)
        if wins:
            t_map = time.perf_counter()
            break
        time.sleep(0.001)
    if not wins:
        B.stop(p, log)
        raise SystemExit("window never mapped")
    client = next((w for w in wins if w[1] == 1080), wins[0])
    first_img = None
    first_stats = None
    t_content = None
    deadline = time.perf_counter() + 10.0
    while time.perf_counter() < deadline and first_img is None:
        stats = B.window_image_stats(display, client[0], client[1], client[2])
        if B.is_real_content(stats):
            img = grab(display, client[0], client[2], client[3])
            if img is not None:
                first_img = img
                first_stats = stats
                t_content = time.perf_counter()
                break
        time.sleep(0.001)
    if first_img is None:
        B.stop(p, log)
        raise SystemExit("window mapped but never showed real content")
    Image.fromarray(first_img, "RGB").save(args.out_dir / f"first_{args.scene}.png")
    for _ in range(20):
        stats = B.window_image_stats(display, client[0], client[1], client[2])
        if B.is_real_content(stats):
            break
        time.sleep(0.005)
    time.sleep(0.6)
    final_img = grab(display, client[0], client[2], client[3])
    Image.fromarray(final_img, "RGB").save(args.out_dir / f"final_{args.scene}.png")
    log_text = logpath.read_text(errors="replace") if logpath.exists() else ""
    B.stop(p, log)
    diff = np.abs(first_img.astype(np.int16) - final_img.astype(np.int16))
    result = {
        "scene": args.scene,
        "spawn_to_mapped_ms": round((t_map - t0) * 1000.0, 3),
        "spawn_to_first_content_ms": round((t_content - t0) * 1000.0, 3),
        "first_content_stats": first_stats,
        "first_vs_final_mean_abs_diff": round(float(diff.mean()), 4),
        "first_vs_final_max_diff": int(diff.max()),
        "first_vs_final_fraction_pixels_over_8": round(
            float((diff.max(axis=2) > 8).mean()), 5),
        "startup_lines": [line for line in log_text.splitlines() if "Startup:" in line],
    }
    (args.out_dir / f"cpu_first_{args.scene}.json").write_text(
        json.dumps(result, indent=2))
    print(json.dumps(result, indent=2))
    if result["first_vs_final_mean_abs_diff"] > 1.0 or result["first_vs_final_max_diff"] > 16:
        raise SystemExit("first content diverges from the WebGPU handover frame")


if __name__ == "__main__":
    main()
