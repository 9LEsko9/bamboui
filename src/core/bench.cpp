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

#include <bamboo/core/bench.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <string>

namespace bamboo::bench {

Counters& counters() {
    static Counters s;
    return s;
}

uint64_t peak_rss_kb() {
#if defined(__linux__)
    std::FILE* f = std::fopen("/proc/self/status", "r");
    if (!f) return 0;
    char line[256];
    uint64_t kb = 0;
    while (std::fgets(line, sizeof(line), f)) {
        if (std::sscanf(line, "VmHWM: %llu kB", reinterpret_cast<unsigned long long*>(&kb)) == 1)
            break;
    }
    std::fclose(f);
    return kb;
#else
    return 0;
#endif
}

double process_cpu_ms() {
    return 1000.0 * double(std::clock()) / double(CLOCKS_PER_SEC);
}

void report(const Snapshot& s) {
    char line[2048];
    const int n = std::snprintf(
        line, sizeof(line),
        "{\"event\":\"startup\","
        "\"total_ms\":%.2f,\"glfw_ms\":%.2f,\"text_ms\":%.2f,\"components_ms\":%.2f,"
        "\"build_ms\":%.2f,\"layout_ms\":%.2f,\"gpu_ms\":%.2f,\"device_ms\":%.2f,"
        "\"surface_ms\":%.2f,\"pipelines_ms\":%.2f,\"draw_ms\":%.2f,\"cpu_ms\":%.2f,"
        "\"nodes\":%llu,\"draw_calls\":%llu,\"rects\":%llu,\"glyphs\":%llu,\"images\":%llu,"
        "\"paint_ms\":%.2f,\"upload_ms\":%.2f,\"present_ms\":%.2f,"
        "\"gpu_bytes_uploaded\":%llu,\"gpu_textures\":%llu,\"gpu_buffers\":%llu,"
        "\"gpu_pipelines\":%llu,\"gpu_shader_modules\":%llu,\"baked_glyph_hits\":%llu,\"peak_rss_kb\":%llu,"
        "\"gpu_wait_ms\":%.2f,\"ime_ms\":%.2f,\"show_ms\":%.2f,\"after_present_ms\":%.2f,"
        "\"entry_ms\":%.2f,\"worker_start_ms\":%.2f,\"glfw_init_ms\":%.2f,"
        "\"window_created_ms\":%.2f,\"build_end_ms\":%.2f,\"layout_end_ms\":%.2f,"
        "\"gpu_wait_begin_ms\":%.2f,\"gpu_wait_end_ms\":%.2f,"
        "\"draw_begin_ms\":%.2f,\"draw_end_ms\":%.2f,\"present_end_ms\":%.2f,"
        "\"show_begin_ms\":%.2f,\"show_end_ms\":%.2f,"
        "\"ime_start_begin_ms\":%.2f,\"ime_start_end_ms\":%.2f}\n",
        s.total_ms, s.glfw_ms, s.text_ms, s.components_ms, s.build_ms, s.layout_ms,
        s.gpu_ms, s.device_ms, s.surface_ms, s.pipelines_ms, s.draw_ms, s.cpu_ms,
        (unsigned long long)s.nodes, (unsigned long long)s.draw_calls,
        (unsigned long long)s.rects, (unsigned long long)s.glyphs,
        (unsigned long long)s.images, s.paint_ms, s.upload_ms, s.present_ms,
        (unsigned long long)s.gpu_bytes_uploaded,
        (unsigned long long)s.gpu_textures, (unsigned long long)s.gpu_buffers,
        (unsigned long long)s.gpu_pipelines, (unsigned long long)s.gpu_shader_modules,
        (unsigned long long)s.baked_glyph_hits, (unsigned long long)s.peak_rss_kb,
        s.gpu_wait_ms, s.ime_ms, s.show_ms, s.after_present_ms,
        s.entry_ms, s.worker_start_ms, s.glfw_init_ms, s.window_created_ms,
        s.build_end_ms, s.layout_end_ms, s.gpu_wait_begin_ms, s.gpu_wait_end_ms,
        s.draw_begin_ms, s.draw_end_ms, s.present_end_ms,
        s.show_begin_ms, s.show_end_ms, s.ime_start_begin_ms, s.ime_start_end_ms);
    if (n <= 0) return;

    const char* path = std::getenv("BAMBOO_BENCH_OUT");
    if (path && *path) {
        std::ofstream out(path, std::ios::app);
        if (out) out << line;
    }
    if (std::getenv("BAMBOO_BENCH")) std::fprintf(stderr, "%s", line);
}

// ── Frame trace ─────────────────────────────────────────────────────────────
namespace {

struct PendingEvent {
    bool active = false;
    int kind = -1;
    std::chrono::steady_clock::time_point at{};
};

PendingEvent g_pending_input;
PendingEvent g_pending_hover;
std::chrono::steady_clock::time_point g_frame_origin;
uint64_t g_frame_seq = 0;

double ms_since(const std::chrono::steady_clock::time_point& at) {
    return std::chrono::duration<double, std::milli>(
               std::chrono::steady_clock::now() - at)
        .count();
}

} // namespace

bool frame_log_enabled() {
    static const bool enabled = [] {
        const char* path = std::getenv("BAMBOO_BENCH_FRAMES");
        return path != nullptr && *path != '\0';
    }();
    return enabled;
}

void input_event(int kind) {
    if (!frame_log_enabled()) return;
    if (g_frame_origin.time_since_epoch().count() == 0) {
        g_frame_origin = std::chrono::steady_clock::now();
    }
    if (!g_pending_input.active) {
        g_pending_input.active = true;
        g_pending_input.kind = kind;
        g_pending_input.at = std::chrono::steady_clock::now();
    }
}

void hover_event() {
    if (!frame_log_enabled()) return;
    g_pending_hover.active = true;
    g_pending_hover.at = std::chrono::steady_clock::now();
}

void frame_event(double total_ms, double build_ms, double layout_ms,
                 double paint_ms, double present_ms, uint64_t nodes,
                 uint64_t draw_calls) {
    if (!frame_log_enabled()) return;
    const char* path = std::getenv("BAMBOO_BENCH_FRAMES");
    if (path == nullptr || *path == '\0') return;
    if (g_frame_origin.time_since_epoch().count() == 0) {
        g_frame_origin = std::chrono::steady_clock::now();
    }

    const double t_ms = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - g_frame_origin)
                            .count();
    double input_ms = -1.0;
    int input_kind = -1;
    if (g_pending_input.active) {
        input_ms = ms_since(g_pending_input.at);
        input_kind = g_pending_input.kind;
        g_pending_input = PendingEvent{};
    }
    double hover_ms = -1.0;
    if (g_pending_hover.active) {
        hover_ms = ms_since(g_pending_hover.at);
        g_pending_hover = PendingEvent{};
    }

    std::ofstream out(path, std::ios::app);
    if (!out) return;
    char line[512];
    std::snprintf(line, sizeof(line),
                  "{\"event\":\"frame\",\"seq\":%llu,\"t_ms\":%.3f,"
                  "\"total_ms\":%.3f,\"build_ms\":%.3f,\"layout_ms\":%.3f,"
                  "\"paint_ms\":%.3f,\"present_ms\":%.3f,\"nodes\":%llu,"
                  "\"draws\":%llu,\"input_ms\":%.3f,\"input_kind\":%d,"
                  "\"hover_ms\":%.3f}\n",
                  (unsigned long long)++g_frame_seq, t_ms, total_ms, build_ms,
                  layout_ms, paint_ms, present_ms, (unsigned long long)nodes,
                  (unsigned long long)draw_calls, input_ms, input_kind, hover_ms);
    out << line;
}

} // namespace bamboo::bench
