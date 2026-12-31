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

#include "view.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

using namespace bamboo;

namespace deep_tree_bench_example {
namespace {

constexpr int kDepth = 12;
constexpr int kSplitLevels = 5;
constexpr int kLeaves = 1 << kSplitLevels;
constexpr uint32_t kPalette[8] = {
    0x60A5FA, 0xF472B6, 0x34D399, 0xFBBF24,
    0xA78BFA, 0xFB7185, 0x22D3EE, 0xFB923C,
};

const Color kBg = rgb(0x0B1018);
const Color kSurface = rgb(0x111A24);
const Color kSurfaceAlt = rgb(0x1C2836);
const Color kBorder = rgb(0x1E2C3B);
const Color kFg = rgb(0xE8F1FA);
const Color kTitle = rgb(0xF1F5F9);
const Color kSubtitle = rgb(0x7C8CA0);
const Color kPillBg = rgb(0x121B26);
const Color kPillBorder = rgb(0x243446);
const Color kPillFg = rgb(0x9FB3C8);

struct LeafData {
    uint32_t value = 0;
    uint32_t progress = 0;
    uint32_t accent = 0;
};

enum class UpdateMode {
    Automatic,
    PaintOnly,
};

struct BenchState {
    std::array<LeafData, kLeaves> leaves{};
    uint64_t frame = 0;
    bool armed = false;
    bool animate = true;
    // Default path: stable layout + retained bindings. Leaf text bindings use
    // one Signal per leaf group (8 groups, 4 leaves each) so a tick only
    // re-evaluates the 4 active leaf texts; progress bars and the frame pill
    // share the tick Signal. BENCH_UPDATE_MODE=paint_only selects the manual
    // set_paint_update/find/text_value/set_bounds path for A/B comparison.
    // BENCH_LEGACY_REBUILD=1 restores the full-rebuild fallback (fixed layout).
    bool legacy_rebuild = false;
    UpdateMode update_mode = UpdateMode::Automatic;
    Signal<uint64_t> tick{0};
    std::array<Signal<uint64_t>, 8> leaf_groups{};
    // Manual paint-only constrains the frame label to a fixed width (widest
    // digit glyph) so digit-shape changes stay inside a fixed box (audit-safe).
    float manual_frame_width = 0.0f;
    bool log_fps = false;
    uint64_t fps_frames = 0;
    std::chrono::steady_clock::time_point fps_start{};
};

std::chrono::steady_clock::time_point g_start{};
bool g_printed = false;

uint32_t next_rand(uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

BenchState& state() {
    static BenchState s = [] {
        BenchState out;
        uint32_t seed = 0x5EED1234u;
        for (LeafData& leaf : out.leaves) {
            leaf.value = next_rand(seed) % 1000;
            leaf.progress = next_rand(seed) % 101;
            leaf.accent = next_rand(seed) % 8;
        }
        const char* anim = std::getenv("BENCH_ANIM");
        out.animate = !anim || std::string(anim) != "0";
        const char* legacy = std::getenv("BENCH_LEGACY_REBUILD");
        out.legacy_rebuild = legacy && std::string(legacy) != "0";
        const char* mode = std::getenv("BENCH_UPDATE_MODE");
        out.update_mode = (mode && std::string(mode) == "paint_only")
                              ? UpdateMode::PaintOnly
                              : UpdateMode::Automatic;
        if (out.update_mode == UpdateMode::PaintOnly) out.legacy_rebuild = false;
        const char* fps = std::getenv("BENCH_FPS");
        out.log_fps = fps && std::string(fps) != "0";
        out.fps_start = std::chrono::steady_clock::now();
        return out;
    }();
    return s;
}

Element label(const std::string& value, float size, Color color,
              FontWeight weight = FontWeight::Regular) {
    Element node = text(value);
    node.text_size(size).text_color(color).font_weight(weight).text_selectable(false);
    return node;
}

void advance_leaves(BenchState& s) {
    const size_t active = size_t(s.frame % 8u);
    for (size_t i = 0; i < s.leaves.size(); ++i) {
        if (i % 8 == active) {
            LeafData& leaf = s.leaves[i];
            leaf.value = (leaf.value + uint32_t(1 + i % 7)) % 1000u;
        }
    }
}

void log_fps_tick(BenchState& s) {
    if (!s.log_fps) return;
    s.fps_frames += 1;
    const auto now = std::chrono::steady_clock::now();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        now - s.fps_start)
                        .count();
    if (ms >= 1000) {
        std::printf("BENCH_FPS %.1f\n",
                    double(s.fps_frames) * 1000.0 / double(ms));
        std::fflush(stdout);
        s.fps_frames = 0;
        s.fps_start = now;
    }
}

void arm_tick(Ui& ui) {
    BenchState& s = state();
    if (!s.animate || s.armed) return;
    s.armed = true;
    ui.schedule_after(1.0f / 60.0f, [&ui]() {
        BenchState& st = state();
        st.armed = false;
        st.frame += 1;
        advance_leaves(st);
        log_fps_tick(st);
        if (st.legacy_rebuild) {
            ui.request_repaint();
        } else if (st.update_mode == UpdateMode::PaintOnly) {
            ui.request_paint();
            arm_tick(ui);
        } else {
            // Only the active group's leaf-text bindings re-evaluate; the
            // shared tick drives the 32 progress fills and the frame pill.
            const size_t active = size_t(st.frame % 8u);
            st.leaf_groups[active].set(st.frame);
            st.tick.set(st.frame);
            arm_tick(ui);
        }
    });
}

Element make_leaf(int index, uint64_t frame) {
    BenchState& s = state();
    const LeafData& data = s.leaves[size_t(index)];
    const uint32_t value = data.value;
    const uint32_t progress =
        uint32_t((uint64_t(data.progress) + frame * uint64_t(1 + index % 5)) % 101u);
    const Color accent = rgb(kPalette[data.accent % 8]);
    const bool manual = s.update_mode == UpdateMode::PaintOnly;

    char text_buf[24];
    std::snprintf(text_buf, sizeof(text_buf), "L%03d %03u", index, value);

    Element card = div().flex_col().gap(1.0f).p(1.0f).rounded(4.0f)
                       .bg(kSurface).border(1.0f, accent);
    Element leaf_text = label(text_buf, 8.5f, kFg, FontWeight::Bold);
    char key_buf[48];
    std::snprintf(key_buf, sizeof(key_buf), "deep.leaf_text.%d", index);
    leaf_text.key(key_buf);
    if (!manual) {
        BenchState* sp = &s;
        const Signal<uint64_t>* group = &s.leaf_groups[size_t(index) % 8];
        leaf_text.bind_text(
            [sp, index]() {
                char buf[24];
                std::snprintf(buf, sizeof(buf), "L%03d %03u", index,
                              sp->leaves[size_t(index)].value);
                return std::string(buf);
            },
            {group});
    }
    card.child(leaf_text);

    Element track = div().w(pct(100.0f)).h(px(3.0f)).bg(kSurfaceAlt);
    std::snprintf(key_buf, sizeof(key_buf), "deep.track.%d", index);
    track.key(key_buf);
    Element fill = div().h(pct(100.0f)).w(pct(float(progress))).bg(accent);
    std::snprintf(key_buf, sizeof(key_buf), "deep.fill.%d", index);
    fill.key(key_buf);
    if (!manual) {
        BenchState* sp = &s;
        const Signal<uint64_t>* tick = &s.tick;
        fill.bind_bounds(
            [sp, index](const Rect& rect, const Rect& parent) {
                const uint32_t pr = uint32_t(
                    (uint64_t(sp->leaves[size_t(index)].progress) +
                     sp->frame * uint64_t(1 + index % 5)) % 101u);
                Rect out = rect;
                out.x = parent.x;
                out.y = parent.y;
                out.w = parent.w * (float(pr) / 100.0f);
                out.h = parent.h;
                return out;
            },
            {tick});
    }
    track.child(fill);
    card.child(track);
    return card;
}

Element make_node(int depth, int& leaf_index, uint64_t frame, float grow_weight) {
    if (depth == kDepth) {
        const int index = leaf_index++;
        Element leaf = make_leaf(index, frame);
        leaf.grow(grow_weight).basis(px(0.0f));
        return leaf;
    }

    const float gap = 2.0f + float(depth % 3);
    const bool horizontal = (depth % 2) == 0;

    Element node = div().p(1.0f).gap(gap);
    if (depth % 6 == 0) {
        node.rounded(4.0f).border(1.0f, kBorder);
    }
    if (horizontal) {
        node.flex_row();
    } else {
        node.flex_col();
    }

    if (depth < kSplitLevels) {
        const float w0 = float(5 + (depth % 2));
        const float w1 = float(5 + ((depth + 1) % 2));
        node.child(make_node(depth + 1, leaf_index, frame, w0));
        node.child(make_node(depth + 1, leaf_index, frame, w1));
    } else {
        node.child(make_node(depth + 1, leaf_index, frame, 1.0f));
    }
    node.grow(grow_weight).basis(px(0.0f));
    return node;
}

void apply_paint_update(Ui& ui) {
    BenchState& s = state();
    const uint64_t frame = s.frame;
    const size_t active = size_t(frame % 8u);

    for (int i = 0; i < kLeaves; ++i) {
        if (size_t(i) % 8 == active) {
            char key[40];
            std::snprintf(key, sizeof(key), "deep.leaf_text.%d", i);
            Element leaf_text = ui.find(key);
            char buf[24];
            std::snprintf(buf, sizeof(buf), "L%03d %03u", i,
                          s.leaves[size_t(i)].value);
            leaf_text.text_value(buf);
        }
        char track_key[40];
        std::snprintf(track_key, sizeof(track_key), "deep.track.%d", i);
        char fill_key[40];
        std::snprintf(fill_key, sizeof(fill_key), "deep.fill.%d", i);
        Element track = ui.find(track_key);
        Element fill = ui.find(fill_key);
        const Rect tr = track.rect();
        const uint32_t progress = uint32_t(
            (uint64_t(s.leaves[size_t(i)].progress) +
             frame * uint64_t(1 + i % 5)) % 101u);
        Rect out = fill.rect();
        out.x = tr.x;
        out.y = tr.y;
        out.w = tr.w * (float(progress) / 100.0f);
        out.h = tr.h;
        fill.set_bounds(out);
    }

    char frame_text[32];
    std::snprintf(frame_text, sizeof(frame_text), "FRAME %04llu",
                  static_cast<unsigned long long>(frame));
    Element header = ui.find("deep.header");
    Element pill = ui.find("deep.frame_pill");
    Element frame_label = ui.find("deep.frame_pill_text");
    frame_label.text_value(frame_text);
    const float pill_chrome = pill.style().padding.left +
                              pill.style().padding.right +
                              pill.style().border_width * 2.0f;
    const float label_pad = pill.style().padding.left +
                            pill.style().border_width;
    const float tw = s.manual_frame_width > 0.0f
                         ? s.manual_frame_width
                         : measure_text_width(frame_text, 11.0f, FontWeight::SemiBold);
    const Rect header_r = header.rect();
    const float new_w = tw + pill_chrome;
    Rect pill_out = pill.rect();
    pill_out.x = header_r.x + header_r.w - new_w;
    pill_out.w = new_w;
    pill.set_bounds(pill_out);
    Rect label_out = frame_label.rect();
    label_out.x = pill_out.x + label_pad;
    label_out.w = tw;
    frame_label.set_bounds(label_out);
}

} // namespace

void mark_start(std::chrono::steady_clock::time_point start) {
    g_start = start;
}

Element build(Ui& ui) {
    if (!g_printed) {
        g_printed = true;
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - g_start)
                            .count();
        std::printf("FIRST_RENDER_US %lld\n", static_cast<long long>(us));
        std::fflush(stdout);
    }

    BenchState& s = state();
    const bool manual = s.update_mode == UpdateMode::PaintOnly;
    if (manual) ui.set_paint_update([&ui]() { apply_paint_update(ui); });
    arm_tick(ui);

    Element root = div().flex_col().size_full().p(16.0f).gap(10.0f).bg(kBg);

    Element header = div().flex().items_center().justify_between()
                         .h(px(38.0f)).w(pct(100.0f)).key("deep.header");
    Element title_col = div().flex_col().gap(1.0f);
    title_col.child(label("Deep Tree Benchmark", 20.0f, kTitle, FontWeight::Bold));
    title_col.child(label("seed 0x5EED1234 · depth 12 · 383 nodes · 32 leaves",
                          10.0f, kSubtitle));
    header.child(title_col);

    char frame_text[32];
    std::snprintf(frame_text, sizeof(frame_text), "FRAME %04llu",
                  static_cast<unsigned long long>(s.frame));
    Element pill = div().flex().items_center().h(px(26.0f)).px(10.0f)
                       .rounded(8.0f).bg(kPillBg).border(1.0f, kPillBorder)
                       .key("deep.frame_pill");
    Element frame_label = label(frame_text, 11.0f, kPillFg, FontWeight::SemiBold);
    frame_label.key("deep.frame_pill_text");
    if (manual) {
        float max_w = 0.0f;
        for (char d = '0'; d <= '9'; ++d) {
            char probe[32];
            std::snprintf(probe, sizeof(probe), "FRAME %c%c%c%c", d, d, d, d);
            max_w = std::max(max_w, measure_text_width(probe, 11.0f, FontWeight::SemiBold));
        }
        s.manual_frame_width = max_w;
        frame_label.w(px(max_w));
    }
    pill.child(frame_label);
    if (!manual) {
        BenchState* sp = &s;
        const Signal<uint64_t>* tick = &s.tick;
        const float pill_chrome = pill.style().padding.left +
                                  pill.style().padding.right +
                                  pill.style().border_width * 2.0f;
        const float label_pad = pill.style().padding.left +
                                pill.style().border_width;
        auto pill_text = [sp]() {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "FRAME %04llu",
                          static_cast<unsigned long long>(sp->frame));
            return std::string(buf);
        };
        frame_label.bind_text(pill_text, {tick});
        frame_label.bind_bounds(
            [sp, label_pad](const Rect& rect, const Rect& parent) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "FRAME %04llu",
                              static_cast<unsigned long long>(sp->frame));
                const float tw = measure_text_width(buf, 11.0f, FontWeight::SemiBold);
                Rect out = rect;
                out.x = parent.x + label_pad;
                out.w = tw;
                return out;
            },
            {tick});
        pill.bind_bounds(
            [sp, pill_chrome](const Rect& rect, const Rect& parent) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "FRAME %04llu",
                              static_cast<unsigned long long>(sp->frame));
                const float tw = measure_text_width(buf, 11.0f, FontWeight::SemiBold);
                const float new_w = tw + pill_chrome;
                Rect out = rect;
                out.x = parent.x + parent.w - new_w;
                out.w = new_w;
                return out;
            },
            {tick});
    }
    header.child(pill);
    root.child(header);

    int leaf_index = 0;
    root.child(make_node(0, leaf_index, s.frame, 1.0f));

    return root;
}

} // namespace deep_tree_bench_example
