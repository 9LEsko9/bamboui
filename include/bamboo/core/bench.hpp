// Copyright 2026 BamboUI Contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace bamboo::bench {

// First-frame snapshot. Everything here is measured on the UI thread while
// the window is being opened, or accumulated by the render batches of that
// first frame. The benchmark runner consumes it as JSON.
struct Snapshot {
    // Wall-clock phases (ms). `gpu_ms` is the time the UI thread waits for
    // the GPU worker; device/surface/pipelines are worker-side and overlap
    // with `build_ms` + `layout_ms`.
    double total_ms = 0.0;
    double glfw_ms = 0.0;
    double text_ms = 0.0;
    double components_ms = 0.0;
    double build_ms = 0.0;
    double layout_ms = 0.0;
    double gpu_ms = 0.0;
    double device_ms = 0.0;
    double surface_ms = 0.0;
    double pipelines_ms = 0.0;
    double draw_ms = 0.0;
    // Breakdown of draw_ms: paint (CPU tree walk + glyph shaping), texture
    // uploads to the atlas, and surface.Present().
    double paint_ms = 0.0;
    double upload_ms = 0.0;
    double present_ms = 0.0;
    double cpu_ms = 0.0;
    // First-frame startup instrumentation (all optional extra fields; older
    // consumers ignore them).
    double gpu_wait_ms = 0.0;
    double ime_ms = 0.0;
    double show_ms = 0.0;
    double after_present_ms = 0.0;
    double entry_ms = 0.0;
    double worker_start_ms = 0.0;
    double glfw_init_ms = 0.0;
    double window_created_ms = 0.0;
    double build_end_ms = 0.0;
    double layout_end_ms = 0.0;
    double gpu_wait_begin_ms = 0.0;
    double gpu_wait_end_ms = 0.0;
    double draw_begin_ms = 0.0;
    double draw_end_ms = 0.0;
    double present_end_ms = 0.0;
    double show_begin_ms = 0.0;
    double show_end_ms = 0.0;
    double ime_start_begin_ms = 0.0;
    double ime_start_end_ms = 0.0;

    // Work performed, not wall time. Useful to explain why one app is slower
    // than another even on the same hardware.
    uint64_t nodes = 0;
    uint64_t draw_calls = 0;
    uint64_t rects = 0;
    uint64_t glyphs = 0;
    uint64_t images = 0;
    uint64_t gpu_bytes_uploaded = 0;
    uint64_t gpu_textures = 0;
    uint64_t gpu_buffers = 0;
    uint64_t gpu_pipelines = 0;
    uint64_t gpu_shader_modules = 0;
    uint64_t baked_glyph_hits = 0;

    // RSS high-water mark in kB (Linux; 0 where the platform has no /proc).
    uint64_t peak_rss_kb = 0;
};

struct Counters {
    uint64_t baked_glyph_hits = 0;
    uint64_t draw_calls = 0;
    uint64_t rects = 0;
    uint64_t glyphs = 0;
    uint64_t images = 0;
    uint64_t gpu_bytes_uploaded = 0;
    uint64_t gpu_textures = 0;
    uint64_t gpu_buffers = 0;
    uint64_t gpu_pipelines = 0;
    uint64_t gpu_shader_modules = 0;
    double paint_ms = 0.0;
    double upload_ms = 0.0;
    double present_ms = 0.0;
    // Time spent rebuilding the element tree and laying it out, so a slow
    // frame can be told apart from slow painting.
    double build_ms = 0.0;
    double layout_ms = 0.0;
    // Part of layout_ms spent measuring text, and how many measurements ran.
    double text_ms = 0.0;
    uint64_t text_calls = 0;
    // Damage snapshot + decision walk (partial frames only); the walk
    // alone (hashing signatures + building the snapshot) is split out.
    double snapshot_ms = 0.0;
    double snapshot_walk_ms = 0.0;
    // Backdrop blur: render passes issued and CPU time spent encoding them.
    double blur_ms = 0.0;
    uint64_t blur_passes = 0;
    uint64_t blur_ops = 0;
};

Counters& counters();

// Emits one JSON line when BAMBOO_BENCH=1, and appends the same line to the
// file named by BAMBOO_BENCH_OUT. Called once, on the first presented frame.
void report(const Snapshot& snapshot);

// ── Frame trace (benchmark suites) ───────────────────────────────────────
// BAMBOO_BENCH_FRAMES=<path> appends one JSON object per presented frame:
// the frame's own build/layout/paint/present times, node/draw counts, and the
// input→present latency of the event that triggered it. Zero cost when the
// variable is unset (one branch per event). Written on the UI thread only.
bool frame_log_enabled();
// 0 = pointer move, 1 = mouse button, 2 = key, 3 = wheel.
void input_event(int kind);
// Records when the hover target changes, so the frame that paints it reports
// its own hover→present latency independently from the raw move.
void hover_event();
void frame_event(double total_ms, double build_ms, double layout_ms,
                 double paint_ms, double present_ms, uint64_t nodes,
                 uint64_t draw_calls);

// Reads VmHWM from /proc/self/status. Returns 0 on non-Linux systems.
uint64_t peak_rss_kb();

// Processor time consumed by this process up to the first frame (ms).
double process_cpu_ms();

} // namespace bamboo::bench
