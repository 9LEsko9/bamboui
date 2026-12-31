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

"""Identical-scene resource benchmark: BamboUI vs egui / iced / Rune / GPUI / Freya.

Measures startup, idle/animated CPU and memory, and a 12 s CPU trace on an
X11 display. The comparison apps live under benchmarks/competitors/<framework>
and are built against their upstream framework checkouts.

Example:
  python3 benchmarks/harness/bench_framework.py \
      --framework iced --scene random --framework-repo ../iced
"""
from __future__ import annotations

import argparse
import ctypes
import datetime
import json
import os
import re
import signal
import statistics
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DISPLAY_STR = os.environ.get("DISPLAY", ":1")
DISPLAY_B = DISPLAY_STR.encode()
LOG_DIR = ROOT / "build" / "bench" / "frameworks" / "logs"

X11 = ctypes.CDLL("libX11.so.6")
X11.XOpenDisplay.restype = ctypes.c_void_p
X11.XOpenDisplay.argtypes = [ctypes.c_char_p]
X11.XDefaultRootWindow.restype = ctypes.c_ulong
X11.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
X11.XFetchName.restype = ctypes.c_int
X11.XFetchName.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(ctypes.c_char_p)]
X11.XFree.argtypes = [ctypes.c_void_p]
X11.XQueryTree.restype = ctypes.c_int
X11.XQueryTree.argtypes = [
    ctypes.c_void_p,
    ctypes.c_ulong,
    ctypes.POINTER(ctypes.c_ulong),
    ctypes.POINTER(ctypes.c_ulong),
    ctypes.POINTER(ctypes.POINTER(ctypes.c_ulong)),
    ctypes.POINTER(ctypes.c_uint),
]
X11.XGetWindowAttributes.restype = ctypes.c_int


class XWindowAttributes(ctypes.Structure):
    _fields_ = [
        ("x", ctypes.c_int), ("y", ctypes.c_int),
        ("width", ctypes.c_int), ("height", ctypes.c_int),
        ("border_width", ctypes.c_int), ("depth", ctypes.c_int),
        ("visual", ctypes.c_void_p), ("root", ctypes.c_ulong),
        ("class_", ctypes.c_int), ("bit_gravity", ctypes.c_int),
        ("win_gravity", ctypes.c_int), ("backing_store", ctypes.c_int),
        ("backing_planes", ctypes.c_ulong), ("backing_pixel", ctypes.c_ulong),
        ("save_under", ctypes.c_int), ("colormap", ctypes.c_ulong),
        ("map_installed", ctypes.c_int), ("map_state", ctypes.c_int),
        ("all_event_masks", ctypes.c_long), ("your_event_mask", ctypes.c_long),
        ("do_not_propagate_mask", ctypes.c_long), ("override_redirect", ctypes.c_int),
        ("screen", ctypes.c_void_p),
    ]


X11.XGetWindowAttributes.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(XWindowAttributes)]
X11.XRaiseWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
X11.XSetInputFocus.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_ulong]
X11.XFlush.argtypes = [ctypes.c_void_p]
X11.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]
XErrorHandler = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p)
X11.XSetErrorHandler.restype = ctypes.c_void_p
X11.XSetErrorHandler.argtypes = [XErrorHandler]


def _ignore_x_error(_display, _event):
    return 0


_X_ERROR_HANDLER = XErrorHandler(_ignore_x_error)
X11.XSetErrorHandler(_X_ERROR_HANDLER)

FW_TITLES = {
    "egui": "egui",
    "iced": "iced",
    "rune": "Rune",
    "gpui": "GPUI",
    "freya": "Freya",
}


def framework_title(framework: str, scene: str) -> str:
    suffix = "Random Benchmark" if scene == "random" else "Deep Tree Benchmark"
    return f"{FW_TITLES[framework]} {suffix}"


def bamboo_title(scene: str) -> str:
    return "BamboUI Random Benchmark" if scene == "random" else "BamboUI Deep Tree Benchmark"


def default_bamboo_exe(scene: str) -> Path:
    name = "bamboo_random_bench_example" if scene == "random" else "bamboo_deep_tree_bench_example"
    return ROOT / "build" / name


def default_framework_exe(repo: Path, framework: str, scene: str) -> Path:
    binary = "random_bench" if scene == "random" else "deep_tree_bench"
    if framework in ("gpui", "freya"):
        return repo / "target" / "release" / "examples" / binary
    return repo / "target" / "release" / f"{framework}_{binary}"


def find_windows(display, title):
    """Return list of (window id, width, height, map_state) with matching WM_NAME."""
    root = X11.XDefaultRootWindow(display)
    found = []
    stack = [root]
    seen = set()
    while stack:
        win = stack.pop()
        if win in seen:
            continue
        seen.add(win)
        name = ctypes.c_char_p()
        if X11.XFetchName(display, win, ctypes.byref(name)) and name.value:
            try:
                text = name.value.decode("utf-8", "replace")
            finally:
                X11.XFree(name)
            if title in text:
                attrs = XWindowAttributes()
                if X11.XGetWindowAttributes(display, win, ctypes.byref(attrs)):
                    found.append((win, attrs.width, attrs.height, attrs.map_state))
        root_ret = ctypes.c_ulong()
        parent_ret = ctypes.c_ulong()
        children = ctypes.POINTER(ctypes.c_ulong)()
        nchildren = ctypes.c_uint()
        ok = X11.XQueryTree(display, win, ctypes.byref(root_ret), ctypes.byref(parent_ret),
                            ctypes.byref(children), ctypes.byref(nchildren))
        if ok:
            for i in range(nchildren.value):
                stack.append(children[i])
        if children:
            X11.XFree(children)
    return found


def window_visible(display, title):
    return [w for w in find_windows(display, title) if w[3] == 2]  # IsViewable


def focus_client(display, title):
    try:
        wins = window_visible(display, title)
        client = next((w for w in wins if w[1] == 1080), wins[0] if wins else None)
        if client:
            X11.XRaiseWindow(display, client[0])
            X11.XSetInputFocus(display, client[0], 1, 0)
            X11.XFlush(display)
    except Exception:
        pass


def read_status(pid):
    out = {}
    for line in Path(f"/proc/{pid}/status").read_text().splitlines():
        m = re.match(r"^([A-Za-z0-9_()]+):\s+(.+)$", line.strip())
        if m:
            out[m.group(1)] = m.group(2)
    return out


def cpu_ticks(pid):
    parts = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
    utime = int(parts[11])
    stime = int(parts[12])
    return utime + stime, utime, stime


def read_smaps(pid):
    out = {}
    for line in Path(f"/proc/{pid}/smaps_rollup").read_text().splitlines():
        m = re.match(r"^([A-Za-z0-9_()]+):\s+(\d+)\s+kB$", line.strip())
        if m:
            out[m.group(1)] = int(m.group(2))
    return out


def read_statm(pid):
    vals = [int(x) for x in Path(f"/proc/{pid}/statm").read_text().split()]
    page = os.sysconf("SC_PAGE_SIZE")
    keys = ["size", "resident", "shared", "text", "lib", "data", "dt"]
    return {k: v * page // 1024 for k, v in zip(keys, vals)}


def collect_memory(pid):
    status = read_status(pid)
    mem = {}
    for k, v in status.items():
        m = re.match(r"^(\d+)\s+kB$", v)
        if m:
            mem[k] = int(m.group(1))
    return {
        "status_mem_kb": mem,
        "smaps_rollup_kb": read_smaps(pid),
        "statm_kb": read_statm(pid),
        "threads": int(status.get("Threads", "0")),
    }


def launch(exe, env_extra, logfile):
    env = os.environ.copy()
    env.update(env_extra)
    env["DISPLAY"] = DISPLAY_STR
    log = open(logfile, "wb")
    t0 = time.perf_counter()
    p = subprocess.Popen([exe], env=env, stdout=log, stderr=subprocess.STDOUT,
                         cwd=str(Path(exe).parent))
    return p, t0, log


def stop(proc, log):
    if proc.poll() is None:
        proc.send_signal(signal.SIGTERM)
        try:
            proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=2)
    log.close()


def wait_title(display, title, timeout=15.0):
    deadline = time.perf_counter() + timeout
    while time.perf_counter() < deadline:
        wins = window_visible(display, title)
        if wins:
            return wins, time.perf_counter()
        time.sleep(0.002)
    return [], time.perf_counter()


def wait_old_window_gone(display, title, timeout=2.0):
    deadline = time.perf_counter() + timeout
    while window_visible(display, title) and time.perf_counter() < deadline:
        time.sleep(0.02)


def startup_run(display, label, exe, title, run_idx, env_extra):
    wait_old_window_gone(display, title)
    LOG_DIR.mkdir(parents=True, exist_ok=True)
    logpath = LOG_DIR / f"{label}_startup_{run_idx}.log"
    p, t0, log = launch(exe, {"BENCH_ANIM": "0", **env_extra}, logpath)
    wins, t_visible = wait_title(display, title)
    visible_ms = (t_visible - t0) * 1000.0
    ticks_ready, _, _ = cpu_ticks(p.pid) if wins else (0, 0, 0)
    deadline = time.perf_counter() + 5.0
    text = ""
    first_us = None
    while time.perf_counter() < deadline:
        text = logpath.read_text(errors="replace") if logpath.exists() else ""
        m = re.search(r"FIRST_RENDER_US\s+(\d+)", text)
        if m:
            first_us = int(m.group(1))
            break
        time.sleep(0.002)
    backend_log = next(
        (line for line in text.splitlines()
         if "Selected:" in line or "BENCH_BACKEND" in line), None)
    stop(p, log)
    return {
        "run": run_idx,
        "spawn_to_visible_ms": round(visible_ms, 3),
        "first_render_us": first_us,
        "startup_cpu_s_until_visible": round(ticks_ready / os.sysconf("SC_CLK_TCK"), 4),
        "windows": [list(w) for w in wins],
        "backend_log": backend_log,
    }


def measure_mode(display, label, exe, title, animate, run_name, env_extra,
                 settle=3.0, sample=5.0):
    wait_old_window_gone(display, title)
    LOG_DIR.mkdir(parents=True, exist_ok=True)
    logpath = LOG_DIR / f"{label}_{run_name}.log"
    p, t0, log = launch(exe, {"BENCH_ANIM": "1" if animate else "0", **env_extra}, logpath)
    wins, t_visible = wait_title(display, title)
    if not wins:
        stop(p, log)
        raise RuntimeError(f"{label}: window did not appear")
    focus_client(display, title)
    time.sleep(settle)
    ticks0, ut0, st0 = cpu_ticks(p.pid)
    mem0 = collect_memory(p.pid)
    sample_t0 = time.perf_counter()
    time.sleep(sample)
    sample_t1 = time.perf_counter()
    ticks1, ut1, st1 = cpu_ticks(p.pid)
    mem1 = collect_memory(p.pid)
    clk = os.sysconf("SC_CLK_TCK")
    cpu_s = (ticks1 - ticks0) / clk
    elapsed = max(1e-6, sample_t1 - sample_t0)
    cpu_pct = 100.0 * cpu_s / elapsed
    total_cpu_s = ticks1 / clk
    result = {
        "label": label,
        "run": run_name,
        "mode": "anim" if animate else "idle",
        "pid": p.pid,
        "spawn_to_visible_ms": round((t_visible - t0) * 1000.0, 3),
        "total_cpu_seconds_since_launch": round(total_cpu_s, 4),
        "sample_seconds": round(elapsed, 4),
        "cpu_seconds_over_sample": round(cpu_s, 4),
        "cpu_percent_of_one_core": round(cpu_pct, 2),
        "threads": mem1["threads"],
        "mem_settle_kb": mem0,
        "mem_end_kb": mem1,
    }
    stop(p, log)
    return result


def measure_trace(display, label, exe, title, env_extra, settle=3.0, samples=12, interval=1.0):
    wait_old_window_gone(display, title)
    LOG_DIR.mkdir(parents=True, exist_ok=True)
    logpath = LOG_DIR / f"{label}_trace.log"
    p, t0, log = launch(exe, {"BENCH_ANIM": "1", **env_extra}, logpath)
    wins, t_visible = wait_title(display, title)
    if not wins:
        stop(p, log)
        raise RuntimeError(f"{label}: window did not appear")
    focus_client(display, title)
    time.sleep(settle)
    clk = os.sysconf("SC_CLK_TCK")
    values = []
    seconds = []
    prev_ticks, _, _ = cpu_ticks(p.pid)
    prev_t = time.perf_counter()
    for _ in range(samples):
        time.sleep(interval)
        t = time.perf_counter()
        ticks, _, _ = cpu_ticks(p.pid)
        cpu_s = (ticks - prev_ticks) / clk
        elapsed = max(1e-6, t - prev_t)
        pct = 100.0 * cpu_s / elapsed
        values.append(round(pct, 2))
        seconds.append(round(cpu_s, 4))
        prev_ticks, prev_t = ticks, t
    mem = collect_memory(p.pid)
    result = {
        "label": label,
        "pid": p.pid,
        "spawn_to_visible_ms": round((t_visible - t0) * 1000.0, 3),
        "interval_seconds": interval,
        "samples_cpu_percent_of_one_core": values,
        "samples_cpu_seconds": seconds,
        "threads": mem["threads"],
        "mem_end_kb": mem,
    }
    stop(p, log)
    return result


def file_size_kb(path):
    return round(os.stat(path).st_size / 1024.0, 1)


def capture(cmd):
    try:
        return subprocess.run(cmd, capture_output=True, text=True).stdout.strip()
    except OSError:
        return ""


def parse_env(values):
    out = {}
    for item in values or []:
        if "=" not in item:
            raise SystemExit(f"expected KEY=VALUE, got: {item}")
        k, v = item.split("=", 1)
        out[k] = v
    return out


def add_common_args(ap):
    ap.add_argument("--framework", required=True, choices=sorted(FW_TITLES))
    ap.add_argument("--scene", choices=["random", "deep"], default="random")
    ap.add_argument("--framework-repo", type=Path,
                    help="upstream framework checkout (default: sibling directory)")
    ap.add_argument("--bamboo-exe", type=Path, help="BamboUI benchmark binary")
    ap.add_argument("--framework-exe", type=Path, help="framework benchmark binary")
    ap.add_argument("--display", default=os.environ.get("DISPLAY", ":1"))
    ap.add_argument("--out", type=Path, help="output JSON path")
    ap.add_argument("--log-dir", type=Path, help="directory for process logs")
    ap.add_argument("--bamboo-env", action="append", default=[], metavar="KEY=VALUE")
    ap.add_argument("--framework-env", action="append", default=[], metavar="KEY=VALUE")


def resolve_common(args):
    global DISPLAY_STR, DISPLAY_B, LOG_DIR
    DISPLAY_STR = args.display
    DISPLAY_B = DISPLAY_STR.encode()
    framework_repo = (args.framework_repo or (ROOT.parent / args.framework)).resolve()
    bamboo_exe = (args.bamboo_exe or default_bamboo_exe(args.scene)).resolve()
    framework_exe = (args.framework_exe or
                     default_framework_exe(framework_repo, args.framework, args.scene)).resolve()
    out = (args.out or (ROOT / "build" / "bench" / "frameworks" /
                        f"{args.framework}_{args.scene}_results.json")).resolve()
    LOG_DIR = (args.log_dir or (out.parent / "logs" /
                                f"{args.framework}_{args.scene}")).resolve()
    bamboo_env = parse_env(args.bamboo_env)
    framework_env = parse_env(args.framework_env)
    return framework_repo, bamboo_exe, framework_exe, out, bamboo_env, framework_env


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    add_common_args(ap)
    ap.add_argument("--startup-runs", type=int, default=int(os.environ.get("STARTUP_RUNS", "5")))
    args = ap.parse_args()
    framework_repo, bamboo_exe, framework_exe, out, bamboo_env, framework_env = resolve_common(args)

    display = X11.XOpenDisplay(DISPLAY_B)
    if not display:
        raise SystemExit(f"cannot open display {DISPLAY_STR}")
    for exe in (bamboo_exe, framework_exe):
        if not Path(exe).exists():
            raise SystemExit(f"missing binary: {exe}")

    apps = [
        ("bamboui", str(bamboo_exe), bamboo_title(args.scene), bamboo_env),
        (args.framework, str(framework_exe), framework_title(args.framework, args.scene),
         framework_env),
    ]
    lib_path = ROOT / "build" / "libbamboo.so"
    results = {
        "metadata": {
            "timestamp": datetime.datetime.now().isoformat(timespec="seconds"),
            "loadavg_start": list(os.getloadavg()),
            "framework": args.framework,
            "scene": args.scene,
            "display": DISPLAY_STR,
            "bamboui_commit": capture(["git", "-C", str(ROOT), "rev-parse", "HEAD"]),
            f"{args.framework}_commit": capture(
                ["git", "-C", str(framework_repo), "rev-parse", "HEAD"]),
            "rustc_version": capture(["rustc", "--version"]),
            "cargo_version": capture(["cargo", "--version"]),
            "gcc_version": capture(["gcc", "--version"]).splitlines()[0] if capture(["gcc", "--version"]) else "",
            "binary_sizes_kb": {
                "bamboui_exe": file_size_kb(bamboo_exe),
                "bamboui_libbamboo_so": file_size_kb(lib_path) if lib_path.exists() else None,
                f"{args.framework}_exe": file_size_kb(framework_exe),
            },
        },
        "startup": {},
        "idle": {},
        "animated": {},
        "trace": {},
    }
    for label, exe, title, env_extra in apps:
        print(f"== startup {label} ==", flush=True)
        runs = []
        for i in range(args.startup_runs):
            r = startup_run(display, label, exe, title, i, env_extra)
            print(r, flush=True)
            runs.append(r)
        results["startup"][label] = runs

    for mode_name, animate in [("idle", False), ("animated", True)]:
        for run_name in ("run1", "run2"):
            for label, exe, title, env_extra in apps:
                print(f"== {mode_name} {label} {run_name} ==", flush=True)
                r = measure_mode(display, label, exe, title, animate, run_name, env_extra)
                results[mode_name].setdefault(label, {})[run_name] = r
                print(f"{label} {run_name} cpu={r['cpu_percent_of_one_core']}% "
                      f"rss={r['mem_end_kb']['status_mem_kb']['VmRSS']}kB "
                      f"pss={r['mem_end_kb']['smaps_rollup_kb']['Pss']}kB "
                      f"threads={r['threads']}", flush=True)

    for label, exe, title, env_extra in apps:
        print(f"== trace {label} ==", flush=True)
        r = measure_trace(display, label, exe, title, env_extra)
        results["trace"][label] = r
        print(f"{label} trace={r['samples_cpu_percent_of_one_core']} "
              f"threads={r['threads']}", flush=True)

    results["metadata"]["loadavg_end"] = list(os.getloadavg())
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(results, indent=2))
    print("wrote", out)


if __name__ == "__main__":
    main()
