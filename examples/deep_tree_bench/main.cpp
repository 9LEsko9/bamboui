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

// BamboUI · deterministic deep-tree stress benchmark scene.
//
// Same scene as the egui, iced, Rune, GPUI and Freya deep_tree_bench examples:
// 1080x760 window, seed 0x5EED1234, a 12-level recursive flex tree with
// 255 internal containers and 32 animated leaves (383 tree elements); fixed
// layout, 4 leaf texts rotate per tick, all 32 progress bars advance and the
// frame pill changes. BENCH_ANIM=0 runs static; BENCH_ANIM=1 (default) ticks
// at 60 Hz through retained bindings (per-group leaf signals); the manual
// paint-only path is opt-in with BENCH_UPDATE_MODE=paint_only.

#include <bamboo/bamboo.hpp>

#include <chrono>
#include "view.hpp"

using namespace bamboo;

WindowOptions bamboo_app_window() {
    WindowOptions options;
    options.title = "BamboUI Deep Tree Benchmark";
    options.width = 1080;
    options.height = 760;
    return options;
}

Theme bamboo_app_theme() {
    Theme t = Theme::dark();
    t.bg = rgb(0x0B1018);
    t.surface = rgb(0x111A24);
    t.surface_alt = rgb(0x1C2836);
    t.fg = rgb(0xE8F1FA);
    t.fg_muted = rgb(0x8FA3B8);
    t.border = rgb(0x1E2C3B);
    t.primary = rgb(0x60A5FA);
    t.primary_fg = rgb(0x0B1018);
    return t;
}

int main() {
    deep_tree_bench_example::mark_start(std::chrono::steady_clock::now());
    return App::run(bamboo_app_window(), bamboo_app_theme(),
                    deep_tree_bench_example::build);
}
