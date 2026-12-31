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

"""BamboUI benchmark suites.

Runs the deterministic scene app (examples/bench_scene) and collects:
  startup  first frame + phases (BAMBOO_BENCH snapshot)
  frame    per-frame build/layout/paint/present (BAMBOO_BENCH_FRAMES trace)
  hover    input->present and hover->present latencies with xdotool sweeps
  memory   RSS / PSS / RssAnon / peak per scene, leak slope over time
  idle     frames presented while idle (must be 0), CPU%, RSS drift
  scaling  node count -> frame cost, one dimension at a time
  gpu      draw calls, glyphs, images, atlas uploads, pipelines
  build    libbamboo.so size and dynamic dependency count

Usage:
  python3 tools/bambobench.py --suite all --out build/bench/suites --charts
"""
from __future__ import annotations

import argparse
import json
import math
import os
import platform
import re
import shutil
import signal
import statistics
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_BIN = ROOT / "build" / "bamboo_bench_scene"
ALT_BIN = ROOT / "build_new" / "bamboo_bench_scene"


def find_bin(explicit):
    if explicit:
        p = Path(explicit).expanduser().resolve()
        if p.exists():
            return p
        raise SystemExit(f"bench binary not found: {p}")
    for p in (DEFAULT_BIN, ALT_BIN):
        if p.exists():
            return p
    raise SystemExit("bench binary not found; build bamboo_bench_scene or pass --bin")


def proc_status(pid):
    out = {}
    try:
        for line in Path(f"/proc/{pid}/status").read_text().splitlines():
            if ":" not in line:
                continue
            key, val = line.split(":", 1)
            m = re.match(r"\s*(\d+)\s*kB", val)
            if m:
                out[key.strip()] = int(m.group(1))
    except OSError:
        pass
    return out


def proc_smaps(pid):
    out = {}
    try:
        for line in Path(f"/proc/{pid}/smaps_rollup").read_text().splitlines():
            if ":" not in line:
                continue
            key, val = line.split(":", 1)
            m = re.match(r"\s*(\d+)\s*kB", val)
            if m:
                out[key.strip()] = int(m.group(1))
    except OSError:
        pass
    return out


def cpu_seconds(pid):
    try:
        stat = Path(f"/proc/{pid}/stat").read_text()
        fields = stat[stat.rfind(")") + 2:].split()
        ticks = int(fields[11]) + int(fields[12])
        return ticks / os.sysconf("SC_CLK_TCK")
    except (OSError, ValueError, IndexError):
        return 0.0


def mem_sample(pid):
    st = proc_status(pid)
    sm = proc_smaps(pid)
    return {
        "rss_kb": st.get("VmRSS", 0),
        "peak_kb": st.get("VmHWM", 0),
        "rss_anon_kb": st.get("RssAnon", 0),
        "rss_file_kb": st.get("RssFile", 0),
        "pss_kb": sm.get("Pss", 0),
        "uss_kb": sm.get("Private_Clean", 0) + sm.get("Private_Dirty", 0),
        "swap_kb": st.get("VmSwap", 0),
    }


def terminate(p, grace=2.0):
    if p.poll() is not None:
        return
    try:
        os.killpg(os.getpgid(p.pid), signal.SIGTERM)
    except OSError:
        pass
    try:
        p.wait(timeout=grace)
    except subprocess.TimeoutExpired:
        try:
            os.killpg(os.getpgid(p.pid), signal.SIGKILL)
        except OSError:
            pass
        try:
            p.wait(timeout=grace)
        except subprocess.TimeoutExpired:
            pass


def read_jsonl(path):
    rows = []
    try:
        for line in path.read_text().splitlines():
            line = line.strip()
            if not line:
                continue
            try:
                rows.append(json.loads(line))
            except json.JSONDecodeError:
                pass
    except OSError:
        pass
    return rows


def pct(values, p):
    if not values:
        return 0.0
    if len(values) == 1:
        return float(values[0])
    ordered = sorted(values)
    k = (len(ordered) - 1) * p
    lo = int(math.floor(k))
    hi = int(math.ceil(k))
    if lo == hi:
        return float(ordered[lo])
    return float(ordered[lo] + (ordered[hi] - ordered[lo]) * (k - lo))


def summarize(values, budget_ms):
    if not values:
        return {"n": 0, "p50": 0.0, "p95": 0.0, "p99": 0.0, "max": 0.0,
                "mean": 0.0, "overruns": 0, "overrun_pct": 0.0}
    over = sum(1 for v in values if v > budget_ms)
    return {
        "n": len(values),
        "p50": round(pct(values, 0.50), 3),
        "p95": round(pct(values, 0.95), 3),
        "p99": round(pct(values, 0.99), 3),
        "max": round(max(values), 3),
        "mean": round(statistics.fmean(values), 3),
        "overruns": over,
        "overrun_pct": round(100.0 * over / len(values), 1),
    }


class Bench:
    def __init__(self, binary, out, quick):
        self.binary = binary
        self.out = out
        self.quick = quick
        self.results = {"meta": self.meta(), "startup": {}, "frame": {},
                        "hover": {}, "memory": {}, "idle": {}, "leak": {},
                        "scaling": [], "gpu": {}, "build": {}}

    def meta(self):
        cpu = "unknown"
        try:
            for line in Path("/proc/cpuinfo").read_text().splitlines():
                if line.startswith("model name"):
                    cpu = line.split(":", 1)[1].strip()
                    break
        except OSError:
            pass
        gpu = "unknown"
        try:
            gpu = subprocess.run(["sh", "-c", "lspci 2>/dev/null | grep -Ei 'vga|3d' | head -n1"],
                                 capture_output=True, text=True, timeout=5).stdout.strip() or gpu
        except Exception:
            pass
        return {
            "date": time.strftime("%Y-%m-%dT%H:%M:%S"),
            "host": platform.node(),
            "kernel": platform.release(),
            "cpu": cpu,
            "gpu": gpu,
            "display": os.environ.get("DISPLAY", ""),
            "binary": str(self.binary),
            "quick": self.quick,
        }

    def run(self, scene, count=None, seconds=4.0, width=1280, height=800,
            rebuild=False, startup=True, wait_startup=12.0):
        frames_path = self.out / f"frames_{scene}_{count or 0}.jsonl"
        startup_path = self.out / f"startup_{scene}_{count or 0}.jsonl"
        for p in (frames_path, startup_path):
            p.unlink(missing_ok=True)
        env = os.environ.copy()
        env.update({
            "BAMBOO_SCENE": scene,
            "BAMBOO_BENCH": "1",
            "BAMBOO_BENCH_OUT": str(startup_path),
            "BAMBOO_BENCH_FRAMES": str(frames_path),
            "BAMBOO_SCENE_W": str(width),
            "BAMBOO_SCENE_H": str(height),
        })
        if count is not None:
            env["BAMBOO_SCENE_COUNT"] = str(count)
        if rebuild:
            env["BAMBOO_STRESS_REPAINT"] = "1"
            env["BAMBOO_PARTIAL"] = "0"  # full paint: worst-case frame
        p = subprocess.Popen([str(self.binary)], env=env, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, start_new_session=True)
        startup_row = None
        if startup:
            deadline = time.time() + wait_startup
            while time.time() < deadline and p.poll() is None:
                rows = read_jsonl(startup_path)
                if rows:
                    startup_row = rows[0]
                    break
                time.sleep(0.05)
        time.sleep(seconds)
        mem = mem_sample(p.pid)
        terminate(p)
        return startup_row, read_jsonl(frames_path), mem

    def suite_startup(self, scenes, runs):
        for scene in scenes:
            totals, builds, layouts, draws, nodes, rss = [], [], [], [], [], []
            for _ in range(runs):
                snap, _, _ = self.run(scene, seconds=0.2)
                if not snap:
                    continue
                totals.append(snap["total_ms"])
                builds.append(snap["build_ms"])
                layouts.append(snap["layout_ms"])
                draws.append(snap["draw_ms"])
                nodes.append(snap["nodes"])
                rss.append(snap["peak_rss_kb"])
            if not totals:
                continue
            self.results["startup"][scene] = {
                "runs": len(totals),
                "total_ms": round(statistics.median(totals), 2),
                "total_p95_ms": round(pct(totals, 0.95), 2),
                "build_ms": round(statistics.median(builds), 2),
                "layout_ms": round(statistics.median(layouts), 2),
                "draw_ms": round(statistics.median(draws), 2),
                "nodes": int(statistics.median(nodes)),
                "peak_rss_kb": int(statistics.median(rss)),
            }
            s = self.results["startup"][scene]
            print(f"  startup {scene:10s} {s['total_ms']:8.2f} ms  nodes={s['nodes']}")

    def suite_frame(self, cases, seconds):
        for scene, count, rebuild in cases:
            _, frames, mem = self.run(scene, count=count, seconds=seconds, rebuild=rebuild)
            vals = [f["total_ms"] for f in frames if f.get("total_ms", 0) > 0]
            if not vals:
                continue
            summary = summarize(vals, 1000.0 / 60.0)
            summary.update({
                "build_ms": summarize([f["build_ms"] for f in frames], 1000.0 / 60.0),
                "layout_ms": summarize([f["layout_ms"] for f in frames], 1000.0 / 60.0),
                "paint_ms": summarize([f["paint_ms"] for f in frames], 1000.0 / 60.0),
                "present_ms": summarize([f["present_ms"] for f in frames], 1000.0 / 60.0),
                "overruns_120": sum(1 for v in vals if v > 1000.0 / 120.0),
                "rss_kb": mem["rss_kb"],
                "nodes": int(pct([f.get("nodes", 0) for f in frames], 0.5)),
                "draws": int(pct([f.get("draws", 0) for f in frames], 0.5)),
            })
            self.results["frame"][scene] = summary
            print(f"  frame   {scene:10s} p50={summary['p50']:7.2f} p95={summary['p95']:7.2f} "
                  f"p99={summary['p99']:7.2f} ms n={summary['n']}")

    def suite_memory(self, scenes, seconds):
        for scene in scenes:
            snap, _, mem = self.run(scene, seconds=max(2.0, seconds))
            if not mem["rss_kb"]:
                continue
            self.results["memory"][scene] = {
                "rss_kb": mem["rss_kb"],
                "pss_kb": mem["pss_kb"],
                "uss_kb": mem["uss_kb"],
                "rss_anon_kb": mem["rss_anon_kb"],
                "peak_kb": mem["peak_kb"],
                "swap_kb": mem["swap_kb"],
                "nodes": snap["nodes"] if snap else 0,
            }
            print(f"  memory  {scene:10s} rss={mem['rss_kb']/1024:7.1f} MB  "
                  f"pss={mem['pss_kb']/1024:7.1f} MB  anon={mem['rss_anon_kb']/1024:7.1f} MB")

    def suite_idle(self, seconds):
        scene = "mixed"
        frames_path = self.out / "frames_idle.jsonl"
        startup_path = self.out / "startup_idle.jsonl"
        for p in (frames_path, startup_path):
            p.unlink(missing_ok=True)
        env = os.environ.copy()
        env.update({"BAMBOO_SCENE": scene, "BAMBOO_BENCH": "1",
                    "BAMBOO_BENCH_OUT": str(startup_path),
                    "BAMBOO_BENCH_FRAMES": str(frames_path)})
        p = subprocess.Popen([str(self.binary)], env=env, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, start_new_session=True)
        deadline = time.time() + 12
        while time.time() < deadline and not read_jsonl(startup_path) and p.poll() is None:
            time.sleep(0.05)
        time.sleep(2.0)
        base_frames = len(read_jsonl(frames_path))
        base_cpu = cpu_seconds(p.pid)
        base_mem = mem_sample(p.pid)
        t0 = time.time()
        time.sleep(seconds)
        dt = time.time() - t0
        cpu = cpu_seconds(p.pid) - base_cpu
        frames = len(read_jsonl(frames_path)) - base_frames
        mem = mem_sample(p.pid)
        terminate(p)
        self.results["idle"] = {
            "seconds": round(dt, 2),
            "frames": frames,
            "frames_per_sec": round(frames / dt, 3),
            "cpu_pct": round(100.0 * cpu / dt, 2),
            "rss_kb": mem["rss_kb"],
            "rss_delta_kb": mem["rss_kb"] - base_mem["rss_kb"],
            "pss_kb": mem["pss_kb"],
        }
        print(f"  idle    frames={frames} cpu={self.results['idle']['cpu_pct']:.2f}% "
              f"rss_delta={self.results['idle']['rss_delta_kb']/1024:+.1f} MB")

    def suite_leak(self, seconds):
        frames_path = self.out / "frames_leak.jsonl"
        startup_path = self.out / "startup_leak.jsonl"
        for p in (frames_path, startup_path):
            p.unlink(missing_ok=True)
        env = os.environ.copy()
        env.update({"BAMBOO_SCENE": "stress", "BAMBOO_BENCH": "1",
                    "BAMBOO_STRESS_REPAINT": "1", "BAMBOO_PARTIAL": "0",
                    "BAMBOO_BENCH_FRAMES": str(frames_path),
                    "BAMBOO_BENCH_OUT": str(startup_path)})
        p = subprocess.Popen([str(self.binary)], env=env, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, start_new_session=True)
        deadline = time.time() + 12
        while time.time() < deadline and not read_jsonl(startup_path) and p.poll() is None:
            time.sleep(0.05)
        time.sleep(2.0)
        samples = []
        t0 = time.time()
        while time.time() - t0 < seconds and p.poll() is None:
            mem = mem_sample(p.pid)
            samples.append({"t": round(time.time() - t0, 2),
                            "rss_kb": mem["rss_kb"], "pss_kb": mem["pss_kb"],
                            "anon_kb": mem["rss_anon_kb"]})
            time.sleep(2.0)
        terminate(p)
        if len(samples) >= 3:
            xs = [s["t"] for s in samples]
            ys = [s["anon_kb"] for s in samples]
            mx, my = statistics.fmean(xs), statistics.fmean(ys)
            denom = sum((x - mx) ** 2 for x in xs) or 1.0
            slope = sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / denom
            self.results["leak"] = {
                "seconds": round(xs[-1], 1),
                "samples": samples,
                "slope_kb_per_min": round(slope * 60.0, 2),
                "delta_kb": ys[-1] - ys[0],
            }
            print(f"  leak    {self.results['leak']['slope_kb_per_min']:+.2f} KB/min")

    def suite_scaling(self, seconds):
        cases = [("cards", 100), ("cards", 500), ("cards", 2000),
                 ("rows", 100), ("rows", 1000), ("rows", 3000),
                 ("text", 100), ("text", 500), ("text", 2000)]
        for scene, count in cases:
            snap, frames, mem = self.run(scene, count=count,
                                         seconds=max(2.0, seconds), rebuild=True)
            vals = [f["total_ms"] for f in frames if f.get("total_ms", 0) > 0]
            if not vals:
                continue
            entry = {
                "scene": scene,
                "count": count,
                "nodes": int(pct([f.get("nodes", 0) for f in frames], 0.5)),
                "p50_ms": round(pct(vals, 0.50), 3),
                "p95_ms": round(pct(vals, 0.95), 3),
                "rss_kb": mem["rss_kb"],
            }
            self.results["scaling"].append(entry)
            print(f"  scaling {scene:6s} n={count:5d} nodes={entry['nodes']:6d} "
                  f"p50={entry['p50_ms']:7.2f} ms")

    def suite_gpu(self, scenes):
        for scene in scenes:
            snap, _, _ = self.run(scene, seconds=0.2)
            if not snap:
                continue
            self.results["gpu"][scene] = {
                "draw_calls": snap.get("draw_calls", 0),
                "rects": snap.get("rects", 0),
                "glyphs": snap.get("glyphs", 0),
                "images": snap.get("images", 0),
                "gpu_bytes_uploaded": snap.get("gpu_bytes_uploaded", 0),
                "gpu_textures": snap.get("gpu_textures", 0),
                "gpu_pipelines": snap.get("gpu_pipelines", 0),
                "gpu_shader_modules": snap.get("gpu_shader_modules", 0),
                "paint_ms": snap.get("paint_ms", 0.0),
                "upload_ms": snap.get("upload_ms", 0.0),
                "present_ms": snap.get("present_ms", 0.0),
            }
            s = self.results["gpu"][scene]
            print(f"  gpu     {scene:10s} draws={s['draw_calls']} glyphs={s['glyphs']} "
                  f"up={s['gpu_bytes_uploaded']/1024:.0f} KiB")

    def suite_build(self):
        lib = ROOT / "build" / "libbamboo.so"
        if not lib.exists():
            lib = ROOT / "libbamboo.so"
        deps = []
        if lib.exists():
            try:
                deps = subprocess.run(["ldd", str(lib)], capture_output=True,
                                      text=True, timeout=20).stdout.splitlines()
            except Exception:
                pass
        self.results["build"] = {
            "lib_bytes": lib.stat().st_size if lib.exists() else 0,
            "lib_path": str(lib),
            "dynamic_deps": len([d for d in deps if "=>" in d]),
            "binary_bytes": self.binary.stat().st_size,
        }
        b = self.results["build"]
        print(f"  build   lib={b['lib_bytes']/1024/1024:.1f} MB deps={b['dynamic_deps']}")

    def run_hover(self, seconds):
        frames_path = self.out / "frames_hover.jsonl"
        startup_path = self.out / "startup_hover.jsonl"
        for p in (frames_path, startup_path):
            p.unlink(missing_ok=True)
        env = os.environ.copy()
        env.update({"BAMBOO_SCENE": "hover", "BAMBOO_SCENE_COUNT": "30",
                    "BAMBOO_BENCH": "1",
                    "BAMBOO_BENCH_OUT": str(startup_path),
                    "BAMBOO_BENCH_FRAMES": str(frames_path)})
        p = subprocess.Popen([str(self.binary)], env=env, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, start_new_session=True)
        time.sleep(2.0)
        geom = None
        try:
            wid = subprocess.run(["xdotool", "search", "--name", "BamboUI bench"],
                                 capture_output=True, text=True, timeout=5).stdout.split()
            if wid:
                out = subprocess.run(["xdotool", "getwindowgeometry", "--shell", wid[-1]],
                                     capture_output=True, text=True, timeout=5).stdout
                vals = dict(line.split("=", 1) for line in out.splitlines() if "=" in line)
                geom = {k: int(v) for k, v in vals.items()
                        if k in ("X", "Y", "WIDTH", "HEIGHT")}
        except Exception:
            geom = None
        sweeps = 4
        if geom and shutil.which("xdotool"):
            x = geom["X"] + geom["WIDTH"] // 2
            top = geom["Y"] + 60
            bottom = min(top + 30 * 28, geom["Y"] + geom["HEIGHT"] - 10)
            step = 6
            for _ in range(sweeps):
                for y in range(top, bottom, step):
                    subprocess.run(["xdotool", "mousemove", "--sync", str(x), str(y)],
                                   timeout=3, stdout=subprocess.DEVNULL)
                    time.sleep(0.03)
                for y in range(bottom, top, -step):
                    subprocess.run(["xdotool", "mousemove", "--sync", str(x), str(y)],
                                   timeout=3, stdout=subprocess.DEVNULL)
                    time.sleep(0.03)
        else:
            time.sleep(seconds)
        terminate(p)
        frames = read_jsonl(frames_path)
        hover = [f["hover_ms"] for f in frames if f.get("hover_ms", -1) >= 0]
        inp = [f["input_ms"] for f in frames
               if f.get("input_ms", -1) >= 0 and f.get("input_kind") == 0]
        self.results["hover"] = {
            "geometry": geom,
            "frames": len(frames),
            "hover_events": len(hover),
            "hover": summarize(hover, 1000.0 / 60.0),
            "move_to_present": summarize(inp, 1000.0 / 60.0),
        }
        print(f"  hover   events={len(hover)} hover p50={pct(hover,0.5):.2f} "
              f"p95={pct(hover,0.95):.2f} ms  move p50={pct(inp,0.5):.2f} ms")

    def save(self):
        self.out.mkdir(parents=True, exist_ok=True)
        (self.out / "results.json").write_text(json.dumps(self.results, indent=2))
        lines = ["# BamboUI benchmark results", "",
                 f"_{self.results['meta']['date']} · {self.results['meta']['cpu']}_", ""]
        for suite, data in self.results.items():
            if suite == "meta" or not data:
                continue
            lines.append(f"## {suite}")
            lines.append("")
            if isinstance(data, dict):
                for key, val in data.items():
                    lines.append(f"### {key}")
                    lines.append("")
                    lines.append("    " + json.dumps(val))
                    lines.append("")
            else:
                lines.append("    " + json.dumps(data))
                lines.append("")
        (self.out / "report.md").write_text("\n".join(lines))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--suite", default="all",
                    choices=["all", "startup", "frame", "hover", "memory", "idle",
                             "leak", "scaling", "gpu", "build"])
    ap.add_argument("--out", default=str(ROOT / "build" / "bench" / "suites"))
    ap.add_argument("--bin")
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--charts", action="store_true")
    args = ap.parse_args()

    binary = find_bin(args.bin)
    bench = Bench(binary, Path(args.out), args.quick)
    bench.out.mkdir(parents=True, exist_ok=True)

    q = args.quick
    scenes = ["empty", "cards", "text", "rows", "editor", "mixed", "modal", "blur"]
    frame_cases = [("mixed", None, True), ("modal", None, True), ("blur", None, True),
                   ("rows", 500, True), ("cards", 500, True), ("text", 200, True)]

    print(f"BamboBench · suite={args.suite} quick={q} bin={binary}")
    if args.suite in ("all", "startup"):
        bench.suite_startup(scenes, runs=1 if q else 5)
    if args.suite in ("all", "frame"):
        bench.suite_frame(frame_cases, seconds=2.0 if q else 6.0)
    if args.suite in ("all", "hover"):
        bench.run_hover(2.0 if q else 6.0)
    if args.suite in ("all", "memory"):
        bench.suite_memory(["empty", "cards", "text", "rows", "editor", "mixed"],
                           seconds=1.0 if q else 3.0)
    if args.suite in ("all", "idle"):
        bench.suite_idle(3.0 if q else 15.0)
    if args.suite in ("all", "leak"):
        bench.suite_leak(10.0 if q else 60.0)
    if args.suite in ("all", "scaling"):
        bench.suite_scaling(seconds=1.0 if q else 3.0)
    if args.suite in ("all", "gpu"):
        bench.suite_gpu(["empty", "cards", "text", "rows", "mixed", "blur"])
    if args.suite in ("all", "build"):
        bench.suite_build()

    bench.save()
    print(f"\nresults: {bench.out / 'results.json'}")
    if args.charts:
        charts = ROOT / "tools" / "bambobench_charts.py"
        subprocess.run([sys.executable, str(charts), "--results",
                        str(bench.out / "results.json"), "--out", str(bench.out)])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
