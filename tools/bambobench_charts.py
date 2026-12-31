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

"""Render flat BamboUI benchmark charts (PIL, no shadows, no glow).

Palette: BamboUI dark background, light green accent.
  bg      #0B0B0B      panel   #151515      line    #262626
  text    #F5F5F5      muted   #9E9E9E      green   #68D391
  green2  #A7F3D0      green3  #2F855A      dim     #3A3A3A

Usage:
  python3 tools/bambobench_charts.py --results build/bench/suites/results.json \
      --out build/bench/suites
"""
import argparse
import json
import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

BG = (11, 11, 11)
PANEL = (21, 21, 21)
LINE = (38, 38, 38)
TEXT = (245, 245, 245)
MUTED = (158, 158, 158)
GREEN = (104, 211, 145)
GREEN2 = (167, 243, 208)
GREEN3 = (47, 133, 90)
DIM = (58, 58, 58)

FONT_DIR = Path("/usr/share/fonts/truetype/dejavu")
FONT_REG = FONT_DIR / "DejaVuSans.ttf"
FONT_BOLD = FONT_DIR / "DejaVuSans-Bold.ttf"


def font(size, bold=False):
    return ImageFont.truetype(str(FONT_BOLD if bold else FONT_REG), size)


def panel(draw, box, fill=PANEL):
    draw.rectangle(box, fill=fill, outline=LINE, width=1)


def txt(draw, xy, s, size=14, color=TEXT, bold=False, anchor=None):
    draw.text(xy, str(s), font=font(size, bold), fill=color, anchor=anchor)


def header(draw, box, title, subtitle=""):
    x0, y0 = box[0], box[1]
    txt(draw, (x0, y0), title, 22, TEXT, True)
    if subtitle:
        txt(draw, (x0, y0 + 30), subtitle, 12, MUTED)


def axis_y(draw, box, vmax, label, unit="ms"):
    x0, y0, x1, y1 = box
    steps = 4
    for i in range(steps + 1):
        v = vmax * i / steps
        y = y1 - (y1 - y0) * i / steps
        draw.line((x0, y, x1, y), fill=LINE, width=1)
        txt(draw, (x0 - 8, y), ("%.1f" % v) if v < 100 else ("%.0f" % v),
            11, MUTED, anchor="rm")
    txt(draw, (x0 - 46, y0 - 18), label, 11, MUTED)
    txt(draw, (x1, y0 - 18), unit, 11, MUTED, anchor="ra")


def legend(draw, x, y, items, size=12):
    cx = x
    for label, color in items:
        draw.rectangle((cx, y + 3, cx + 12, y + 15), fill=color)
        txt(draw, (cx + 18, y + 1), label, size, MUTED)
        cx += 18 + 8 * len(label) + 24


def nice_max(v, step):
    return max(step, math.ceil(v / step) * step)


def fmt_ms(v):
    if v >= 100:
        return "%.0f" % v
    if v >= 10:
        return "%.1f" % v
    return "%.2f" % v


def startup_chart(draw, box, data):
    x0, y0, x1, y1 = box
    header(draw, (x0, y0), "Arranque · primer frame", "mediana de 5 corridas · fases en ms")
    scenes = [s for s in data if data[s].get("total_ms")]
    if not scenes:
        return
    top = y0 + 70
    legend(draw, x0, top - 26, [("build", GREEN), ("layout", GREEN2),
                                ("draw", GREEN3), ("otras (GPU/texto)", DIM)])
    vmax = max(data[s]["total_ms"] for s in scenes) * 1.1
    left = x0 + 120
    right = x1 - 110
    for i, scene in enumerate(scenes):
        d = data[scene]
        y = top + i * 46
        total = d["total_ms"]
        w = (right - left) * total / vmax
        x = left
        segs = [(d["build_ms"], GREEN), (d["layout_ms"], GREEN2), (d["draw_ms"], GREEN3)]
        other = max(0.0, total - sum(v for v, _ in segs))
        segs.append((other, DIM))
        for value, color in segs:
            sw = (right - left) * value / vmax
            if sw > 0:
                draw.rectangle((x, y, x + sw, y + 24), fill=color)
            x += sw
        txt(draw, (left - 12, y + 12), scene, 13, TEXT, anchor="rm")
        txt(draw, (x + 10, y + 12), fmt_ms(total) + " ms", 12, GREEN, True, anchor="lm")
    txt(draw, (x0, y1 - 18), "La fase 'otras' incluye GPU, texto y componentes.",
        11, MUTED)


def frame_chart(draw, box, data):
    x0, y0, x1, y1 = box
    header(draw, (x0, y0), "Frame completo · rebuild + layout + paint", "estrés continuo · BAMBOO_PARTIAL=0 · percentiles en ms")
    scenes = [s for s in data if data[s].get("n")]
    if not scenes:
        return
    top = y0 + 86
    legend(draw, x0, top - 26, [("p50", GREEN), ("p95", GREEN2), ("p99", GREEN3)])
    vmax = nice_max(max(data[s]["p99"] for s in scenes) * 1.15, 5)
    left = x0 + 110
    right = x1 - 20
    axis_y(draw, (left, top, right, y1 - 30), vmax, "ms")
    group_w = (right - left) / len(scenes)
    bw = min(26, group_w / 5)
    for i, scene in enumerate(scenes):
        d = data[scene]
        cx = left + group_w * (i + 0.5)
        for j, key in enumerate(("p50", "p95", "p99")):
            v = d[key]
            h = (y1 - 30 - top) * v / vmax
            bx = cx - 1.5 * bw + j * bw
            draw.rectangle((bx, y1 - 30 - h, bx + bw - 2, y1 - 30), fill=[GREEN, GREEN2, GREEN3][j])
            if j == 0:
                txt(draw, (bx + bw / 2, y1 - 34 - h), fmt_ms(v), 10, TEXT, anchor="mb")
        txt(draw, (cx, y1 - 12), scene, 11, MUTED, anchor="mm")
    for budget, color, label in ((16.67, (200, 120, 120), "16.7 ms · 60 fps"),
                                 (8.33, (140, 90, 90), "8.3 ms · 120 fps")):
        y = y1 - 30 - (y1 - 30 - top) * budget / vmax
        draw.line((left, y, right, y), fill=color, width=1)
        txt(draw, (right - 4, y - 4), label, 10, color, anchor="rb")


def memory_chart(draw, box, data):
    x0, y0, x1, y1 = box
    header(draw, (x0, y0), "Memoria · RSS / PSS / USS / heap", "MB por escena · RSS-PSS-USS incluyen la .so; RssAnon es el heap real")
    scenes = [s for s in data if data[s].get("rss_kb")]
    if not scenes:
        return
    top = y0 + 86
    legend(draw, x0, top - 26, [("RSS", GREEN), ("PSS", GREEN2), ("USS", GREEN3),
                                ("RssAnon", TEXT)])
    vmax = nice_max(max(data[s]["rss_kb"] for s in scenes) / 1024.0 * 1.15, 25)
    left = x0 + 110
    right = x1 - 20
    axis_y(draw, (left, top, right, y1 - 30), vmax, "MB", "MB")
    group_w = (right - left) / len(scenes)
    bw = min(30, group_w / 4)
    for i, scene in enumerate(scenes):
        d = data[scene]
        cx = left + group_w * (i + 0.5)
        for j, key in enumerate(("rss_kb", "pss_kb", "uss_kb", "rss_anon_kb")):
            v = d[key] / 1024.0
            h = (y1 - 30 - top) * v / vmax
            bx = cx - 2.0 * bw + j * bw
            draw.rectangle((bx, y1 - 30 - h, bx + bw - 2, y1 - 30),
                           fill=[GREEN, GREEN2, GREEN3, TEXT][j])
            if j == 0:
                txt(draw, (bx + bw / 2, y1 - 34 - h), "%.0f" % v, 10, TEXT, anchor="mb")
        txt(draw, (cx, y1 - 12), scene, 11, MUTED, anchor="mm")


def hover_chart(draw, box, data, frames_path):
    x0, y0, x1, y1 = box
    summary = data.get("hover", {})
    stats = summary.get("hover", {})
    header(draw, (x0, y0), "Hover · latencia input→paint", "barrido real con xdotool · ms")
    if not stats or not stats.get("n"):
        txt(draw, (x0, y0 + 80), "sin datos", 13, MUTED)
        return
    top = y0 + 92
    base = y1 - 44
    p50, p95, p99, mx = stats["p50"], stats["p95"], stats["p99"], stats["max"]
    cap = nice_max(max(p99 * 1.25, 0.5), 0.5)
    legend(draw, x0, top - 26, [("p50", GREEN), ("p95", GREEN2), ("p99", GREEN3),
                                ("max (cola)", DIM)])

    bars_x0 = x0 + 34
    bars_x1 = x0 + (x1 - x0) * 0.52
    axis_h = base - top
    for i in range(5):
        v = cap * i / 4
        y = base - axis_h * i / 4
        draw.line((bars_x0, y, bars_x1, y), fill=LINE, width=1)
        txt(draw, (bars_x0 - 8, y), fmt_ms(v), 10, MUTED, anchor="rm")
    txt(draw, (bars_x0 - 34, top - 16), "ms", 10, MUTED)

    values = [p50, p95, p99, mx]
    colors = [GREEN, GREEN2, GREEN3, DIM]
    labels = ["p50", "p95", "p99", "max"]
    step = (bars_x1 - bars_x0) / len(values)
    bw = min(54, step * 0.62)
    for i, (label, v, color) in enumerate(zip(labels, values, colors)):
        cx = bars_x0 + step * (i + 0.5)
        clipped = v > cap
        h = axis_h * min(v, cap) / cap
        draw.rectangle((cx - bw / 2, base - h, cx + bw / 2, base), fill=color)
        if clipped:
            draw.polygon([(cx - 6, base - h - 2), (cx + 6, base - h - 2),
                          (cx, base - h - 12)], fill=color)
            txt(draw, (cx, base - h - 18), fmt_ms(v), 11, TEXT, anchor="mb")
        else:
            txt(draw, (cx, base - h - 6), fmt_ms(v), 11, TEXT, anchor="mb")
        txt(draw, (cx, base + 6), label, 10, MUTED, anchor="mt")

    samples = []
    try:
        for line in Path(frames_path).read_text().splitlines():
            row = json.loads(line)
            v = row.get("hover_ms", -1)
            if v is not None and v >= 0:
                samples.append(float(v))
    except Exception:
        pass
    gx0 = x0 + (x1 - x0) * 0.62
    gy0, gx1, gy1 = top, x1 - 18, base
    draw.rectangle((gx0, gy0, gx1, gy1), outline=LINE, width=1)
    for i in range(5):
        v = cap * i / 4
        x = gx0 + (gx1 - gx0) * i / 4
        draw.line((x, gy0, x, gy1), fill=LINE, width=1)
        txt(draw, (x, gy1 + 6), fmt_ms(v), 9, MUTED, anchor="mt")
    txt(draw, ((gx0 + gx1) / 2, gy1 + 22), "ms", 10, MUTED, anchor="mt")
    txt(draw, (gx0 - 6, gy0), "100%", 9, MUTED, anchor="rm")
    txt(draw, (gx0 - 6, gy1), "0%", 9, MUTED, anchor="rm")
    if len(samples) > 4:
        samples.sort()
        n = len(samples)
        pts = []
        for i, v in enumerate(samples):
            px = gx0 + (gx1 - gx0) * min(v / cap, 1.0)
            py = gy1 - (gy1 - gy0) * (i + 1) / n
            pts.append((px, py))
        draw.line(pts, fill=GREEN, width=2)
        over = sum(1 for v in samples if v > cap)
        if over:
            txt(draw, (gx1 - 4, gy0 + 4), "%d en cola > %.1f ms" % (over, cap),
                9, MUTED, anchor="ra")
    txt(draw, (x0, y1 - 20),
        "%d eventos · %d frames · p50 %.2f · p99 %.2f · max %.2f ms" %
        (summary.get("hover_events", 0), summary.get("frames", 0), p50, p99, mx),
        10, MUTED)


def scaling_chart(draw, box, data):
    x0, y0, x1, y1 = box
    header(draw, (x0, y0), "Escalado · coste por nodo", "p50 del frame con rebuild continuo")
    entries = data.get("scaling", [])
    if not entries:
        return
    scenes = []
    for e in entries:
        if e["scene"] not in scenes:
            scenes.append(e["scene"])
    colors = [GREEN, GREEN2, GREEN3]
    top = y0 + 86
    left = x0 + 110
    right = x1 - 20
    bottom = y1 - 40
    vmax = max(e["p50_ms"] for e in entries) * 1.15
    nmax = nice_max(max(e["nodes"] for e in entries), 2000)
    axis_y(draw, (left, top, right, bottom), vmax, "ms")
    for i in range(5):
        v = nmax * i / 4
        x = left + (right - left) * i / 4
        draw.line((x, top, x, bottom), fill=LINE, width=1)
        label = ("%.1fk" % (v / 1000.0)) if v >= 1000 else ("%d" % v)
        txt(draw, (x, bottom + 6), label, 10, MUTED, anchor="mt")
    txt(draw, (right, bottom + 20), "nodos", 10, MUTED, anchor="rm")
    for si, scene in enumerate(scenes):
        pts = [(left + (right - left) * e["nodes"] / nmax,
                bottom - (bottom - top) * e["p50_ms"] / vmax)
               for e in entries if e["scene"] == scene]
        pts.sort()
        color = colors[si % len(colors)]
        if len(pts) > 1:
            draw.line(pts, fill=color, width=2)
        for (px, py), e in zip(pts, sorted([e for e in entries if e["scene"] == scene],
                                           key=lambda e: e["nodes"])):
            draw.ellipse((px - 4, py - 4, px + 4, py + 4), fill=color)
            txt(draw, (px + 6, py - 6), fmt_ms(e["p50_ms"]), 9, MUTED)
        if pts:
            txt(draw, (pts[-1][0] + 8, pts[-1][1] + 8), scene, 11, color, True)
    legend(draw, x0, top - 26, [(s, colors[i % len(colors)]) for i, s in enumerate(scenes)])


def gpu_build_chart(draw, box, data, build):
    x0, y0, x1, y1 = box
    header(draw, (x0, y0), "GPU y build", "primer frame por escena · tamaño de libbamboo.so")
    gpu = data.get("gpu", {})
    scenes = [s for s in gpu]
    if scenes:
        top = y0 + 76
        left = x0 + 110
        right = x1 - 20
        vmax = max(gpu[s]["draw_calls"] for s in scenes) * 1.2 or 1
        txt(draw, (x0, top - 18), "draw calls", 11, MUTED)
        bw = min(28, (right - left) / len(scenes) / 2)
        for i, scene in enumerate(scenes):
            cx = left + (right - left) * (i + 0.5) / len(scenes)
            v = gpu[scene]["draw_calls"]
            h = 120 * v / vmax
            draw.rectangle((cx - bw / 2, top + 120 - h, cx + bw / 2, top + 120), fill=GREEN)
            txt(draw, (cx, top + 124), scene, 10, MUTED, anchor="mt")
            txt(draw, (cx, top + 116 - h), str(v), 10, TEXT, anchor="mb")
    gy = y0 + 210
    lib_mb = build.get("lib_bytes", 0) / 1024 / 1024 if build else 0
    txt(draw, (x0, gy), "libbamboo.so", 12, MUTED)
    txt(draw, (x0, gy + 20), "%.1f MB" % lib_mb, 26, GREEN, True)
    txt(draw, (x0 + 200, gy), "deps dinámicas", 12, MUTED)
    txt(draw, (x0 + 200, gy + 20), str(build.get("dynamic_deps", 0)), 26, TEXT, True)
    txt(draw, (x0 + 360, gy), "binario bench", 12, MUTED)
    txt(draw, (x0 + 360, gy + 20), "%.0f KB" % (build.get("binary_bytes", 0) / 1024), 26, TEXT, True)


def idle_chart(draw, box, data):
    x0, y0, x1, y1 = box
    header(draw, (x0, y0), "Reposo · la aserción que más rompe", "sin input durante 15 s")
    d = data.get("idle", {})
    if not d:
        return
    tiles = [("frames presentados", str(d.get("frames", 0)), "debe ser 0", GREEN),
             ("CPU", "%.2f%%" % d.get("cpu_pct", 0.0), "promedio", GREEN2),
             ("Δ RSS", "%+.1f MB" % (d.get("rss_delta_kb", 0) / 1024.0), "deriva", GREEN3),
             ("PSS", "%.1f MB" % (d.get("pss_kb", 0) / 1024.0), "en reposo", TEXT)]
    top = y0 + 80
    for i, (label, value, sub, color) in enumerate(tiles):
        col = i % 2
        row = i // 2
        bx = x0 + col * ((x1 - x0) / 2 + 6) - (6 if col else 0)
        by = top + row * 110
        w = (x1 - x0) / 2 - 6
        panel(draw, (bx, by, bx + w, by + 96))
        txt(draw, (bx + 12, by + 10), label, 11, MUTED)
        txt(draw, (bx + 12, by + 28), value, 30, color, True)
        txt(draw, (bx + 12, by + 70), sub, 10, MUTED)
    txt(draw, (x0, y1 - 22), "frames=0 con CPU casi nula: el bucle es event-driven y no presenta nada sin cambios.", 11, MUTED)



def testing_chart(draw, box, data):
    x0, y0, x1, y1 = box
    tests = data.get("tests", {})
    apps = data.get("real_apps", {})
    header(draw, (x0, y0), "Testing real", "ctest + app de ejemplo, misma máquina")
    passed = tests.get("ctest_passed", 0)
    total = tests.get("ctest_total", 0)
    txt(draw, (x0, y0 + 72), "%d/%d" % (passed, total), 44, GREEN, True)
    txt(draw, (x0 + 130, y0 + 86), "suites ctest", 12, MUTED)
    y = y0 + 150
    txt(draw, (x0, y), "text_break", 12, MUTED)
    txt(draw, (x0 + 150, y), "%.2f s" % tests.get("text_break_s", 0), 14, TEXT, True)
    txt(draw, (x0, y + 26), "hot_reload", 12, MUTED)
    txt(draw, (x0 + 150, y + 26), "%.2f s" % tests.get("hot_reload_s", 0), 14, TEXT, True)
    app = apps.get("bamboo_text_example", {})
    if app:
        y += 66
        txt(draw, (x0, y), "bamboo_text_example · arranque", 12, MUTED)
        txt(draw, (x0, y + 22), "%.1f ms" % app.get("total_ms", 0), 26, GREEN, True)
        txt(draw, (x0 + 150, y + 22), "%d nodos" % app.get("nodes", 0), 13, TEXT)
        txt(draw, (x0 + 150, y + 42), "%.0f MB pico" % (app.get("peak_rss_kb", 0) / 1024), 12, MUTED)
    txt(draw, (x0, y1 - 22), "%d frames trazados en total" %
        data.get("meta", {}).get("measured_frames", 0), 11, MUTED)


def summary_chart(draw, box, data):
    x0, y0, x1, y1 = box
    header(draw, (x0, y0), "Método y límites", "lo que se mide y lo que no")
    lines = [
        ("8 escenas deterministas", "empty · cards · text · rows · editor · mixed · modal · blur"),
        ("frame", "rebuild + layout + paint, BAMBOO_PARTIAL=0 (peor caso)"),
        ("idle", "15 s sin input: frames presentados debe ser 0"),
        ("memoria", "/proc status + smaps_rollup: RSS, PSS, RssAnon, VmHWM"),
        ("hover", "barrido real con xdotool: evento → frame presentado"),
        ("fuga", "60 s de churn, pendiente de RssAnon en KB/min"),
    ]
    y = y0 + 76
    for head, body in lines:
        txt(draw, (x0, y), head, 12, GREEN, True)
        txt(draw, (x0 + 170, y), body, 11, MUTED)
        y += 30
    txt(draw, (x0, y + 10), "Límite: una sola máquina (i3-3240, Intel HD 2500,", 11, MUTED)
    txt(draw, (x0, y + 28), "Vulkan ANV incompleto). Los absolutos no son un objetivo;", 11, MUTED)
    txt(draw, (x0, y + 46), "sirven para comparar escenas y detectar regresiones.", 11, MUTED)

def make_individual(results, out_dir):
    meta = results.get("meta", {})
    sub = "%s · %s · %s" % (meta.get("date", ""), meta.get("cpu", ""),
                            (meta.get("vulkan") or meta.get("gpu", "")[:60]))
    specs = [
        ("01_startup.png", "Arranque", lambda d, b: startup_chart(d, b, results.get("startup", {}))),
        ("02_frame.png", "Frame", lambda d, b: frame_chart(d, b, results.get("frame", {}))),
        ("03_memory.png", "Memoria", lambda d, b: memory_chart(d, b, results.get("memory", {}))),
        ("04_hover.png", "Hover", lambda d, b: hover_chart(d, b, results, out_dir.parent / "frames_hover.jsonl")),
        ("05_scaling.png", "Escalado", lambda d, b: scaling_chart(d, b, results)),
        ("06_gpu_build.png", "GPU y build", lambda d, b: gpu_build_chart(d, b, results, results.get("build", {}))),
        ("07_idle.png", "Reposo", lambda d, b: idle_chart(d, b, results)),
        ("08_testing.png", "Testing", lambda d, b: testing_chart(d, b, results)),
    ]
    W, H = 1600, 900
    for name, title, fn in specs:
        img = Image.new("RGB", (W, H), BG)
        draw = ImageDraw.Draw(img)
        txt(draw, (48, 34), "BamboUI · " + title, 30, TEXT, True)
        txt(draw, (48, 74), sub, 12, MUTED)
        draw.line((48, 100, W - 48, 100), fill=LINE, width=1)
        fn(draw, (48, 130, W - 48, H - 48))
        txt(draw, (W - 48, H - 24), "BamboBench · tools/bambobench.py", 10, MUTED, anchor="ra")
        img.save(out_dir / name)
        print("wrote", out_dir / name)


def make_combined(results, out_dir):
    W, H = 2560, 1600
    img = Image.new("RGB", (W, H), BG)
    draw = ImageDraw.Draw(img)
    meta = results.get("meta", {})
    txt(draw, (56, 40), "BamboUI · benchmarks", 44, TEXT, True)
    txt(draw, (56, 96), "%s · %s" % (meta.get("date", ""), meta.get("cpu", "")), 15, MUTED)
    txt(draw, (56, 118), (meta.get("vulkan") or meta.get("gpu", "") or "")[:120], 13, MUTED)
    draw.line((56, 150, W - 56, 150), fill=LINE, width=1)

    margin = 48
    gap = 18
    col_w = (W - margin * 2 - gap * 2) // 3
    row_h = (H - 190 - gap * 2) // 3
    cells = [
        (0, 0, lambda d, b: startup_chart(d, b, results.get("startup", {}))),
        (1, 0, lambda d, b: frame_chart(d, b, results.get("frame", {}))),
        (2, 0, lambda d, b: memory_chart(d, b, results.get("memory", {}))),
        (0, 1, lambda d, b: hover_chart(d, b, results, out_dir.parent / "frames_hover.jsonl")),
        (1, 1, lambda d, b: scaling_chart(d, b, results)),
        (2, 1, lambda d, b: idle_chart(d, b, results)),
        (0, 2, lambda d, b: gpu_build_chart(d, b, results, results.get("build", {}))),
        (1, 2, lambda d, b: testing_chart(d, b, results)),
        (2, 2, lambda d, b: summary_chart(d, b, results)),
    ]
    for col, row, fn in cells:
        x = margin + col * (col_w + gap)
        y = 176 + row * (row_h + gap)
        panel(draw, (x, y, x + col_w, y + row_h))
        fn(draw, (x + 20, y + 14, x + col_w - 20, y + row_h - 10))
    # footer strip: build/GPU facts
    fy = H - 52
    draw.line((56, fy - 10, W - 56, fy - 10), fill=LINE, width=1)
    b = results.get("build", {})
    txt(draw, (56, fy), "libbamboo.so %.1f MB · %d deps · bench %d KB · %d escenas" %
        (b.get("lib_bytes", 0) / 1024 / 1024, b.get("dynamic_deps", 0),
         b.get("binary_bytes", 0) / 1024, len(results.get("startup", {}))), 13, MUTED)
    txt(draw, (W - 56, fy), "verde #68D391 · negro #0B0B0B · BamboBench",
        12, GREEN, anchor="ra")
    img.save(out_dir / "00_bambo_benchmarks.png")
    print("wrote", out_dir / "00_bambo_benchmarks.png")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--results", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    results = json.loads(Path(args.results).read_text())
    make_individual(results, out)
    make_combined(results, out)


if __name__ == "__main__":
    main()
