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

using namespace bamboo;

namespace random_bench_example {
namespace {

constexpr int kCards = 25;
constexpr int kBars = 32;
constexpr uint32_t kPalette[8] = {
    0x60A5FA, 0xF472B6, 0x34D399, 0xFBBF24,
    0xA78BFA, 0xFB7185, 0x22D3EE, 0xFB923C,
};

struct CardData {
    uint32_t value = 0;
    uint32_t progress = 0;
    uint32_t accent = 0;
    uint32_t code = 0;
};

enum class UpdateMode {
    Automatic,
    PaintOnly,
};

struct BenchState {
    std::array<CardData, kCards> cards{};
    uint64_t frame = 0;
    bool armed = false;
    bool animate = true;
    // Default path: bindings update the retained tree in place when the tick
    // Signal changes (no rebuild, no layout). BENCH_UPDATE_MODE=paint_only
    // selects the manual set_paint_update/find/text_value/set_bounds path for
    // A/B comparison. BENCH_LEGACY_REBUILD=1 keeps the build-per-tick fallback.
    bool legacy_rebuild = false;
    UpdateMode update_mode = UpdateMode::Automatic;
    Signal<uint64_t> tick{0};
    // Manual paint-only constrains the two frame labels to fixed widths
    // (widest digit glyph) so digit-shape changes stay audit-safe.
    float manual_frame_width = 0.0f;
    float manual_live_width = 0.0f;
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
        for (CardData& card : out.cards) {
            card.value = next_rand(seed) % 1000;
            card.progress = next_rand(seed) % 101;
            card.accent = next_rand(seed) % 8;
            card.code = next_rand(seed) % 9000 + 1000;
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

std::string format_frame_text(uint64_t frame) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "FRAME %04llu",
                  static_cast<unsigned long long>(frame));
    return buf;
}

std::string format_live_text(uint64_t frame) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "frame %04llu",
                  static_cast<unsigned long long>(frame));
    return buf;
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
        log_fps_tick(st);
        if (st.legacy_rebuild) {
            ui.request_repaint();
        } else if (st.update_mode == UpdateMode::PaintOnly) {
            ui.request_paint();
            arm_tick(ui);
        } else {
            st.tick.set(st.frame);
            arm_tick(ui);
        }
    });
}

Element make_card(int index, const CardData& data) {
    const Color accent = rgb(kPalette[data.accent % 8]);
    Element card = div().flex_col().justify_between()
                       .grow(1.0f).basis(px(0.0f)).h(px(100.0f))
                       .p(12.0f).rounded(12.0f).bg(rgb(0x111A24))
                       .border(1.0f, rgb(0x1E2C3B));

    char title[32];
    std::snprintf(title, sizeof(title), "Item %02d", index + 1);
    Element top = div().flex().items_center().justify_between();
    top.child(label(title, 11.0f, rgb(0x8FA3B8), FontWeight::Medium));
    top.child(div().size(px(8.0f), px(8.0f)).rounded_full().bg(accent));
    card.child(top);

    char value[16];
    std::snprintf(value, sizeof(value), "%03u", data.value);
    card.child(label(value, 24.0f, rgb(0xE8F1FA), FontWeight::Bold));

    char progress[16];
    std::snprintf(progress, sizeof(progress), "%03u%%", data.progress);
    Element track = div().flex().items_center().grow(1.0f).basis(px(0.0f))
                        .h(px(5.0f)).rounded_full().bg(rgb(0x1C2836)).clip();
    track.child(div().h(px(5.0f)).w(pct(float(data.progress)))
                    .rounded_full().bg(accent));
    Element bottom = div().flex().items_center().gap(8.0f).w(pct(100.0f));
    bottom.child(track);
    bottom.child(label(progress, 10.0f, rgb(0x8FA3B8)));
    card.child(bottom);
    return card;
}

void apply_paint_update(Ui& ui) {
    BenchState& s = state();
    const uint64_t frame = s.frame;

    char frame_text[32];
    std::snprintf(frame_text, sizeof(frame_text), "FRAME %04llu",
                  static_cast<unsigned long long>(frame));
    Element header = ui.find("bench.header");
    Element pill = ui.find("bench.frame_pill");
    Element frame_label = ui.find("bench.frame_pill_text");
    frame_label.text_value(frame_text);
    const float pill_chrome = pill.style().padding.left +
                              pill.style().padding.right +
                              pill.style().border_width * 2.0f;
    const float label_pad = pill.style().padding.left +
                            pill.style().border_width;
    const float tw = s.manual_frame_width > 0.0f
                         ? s.manual_frame_width
                         : measure_text_width(frame_text, 12.0f, FontWeight::SemiBold);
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

    char live_text[32];
    std::snprintf(live_text, sizeof(live_text), "frame %04llu",
                  static_cast<unsigned long long>(frame));
    Element live_label = ui.find("bench.live_frame");
    live_label.text_value(live_text);
    Rect live_out = live_label.rect();
    live_out.w = s.manual_live_width > 0.0f
                     ? s.manual_live_width
                     : measure_text_width(live_text, 11.0f, FontWeight::Regular);
    live_label.set_bounds(live_out);

    Element bars = ui.find("bench.bars");
    const Rect bars_r = bars.rect();
    for (int i = 0; i < kBars; ++i) {
        char key[32];
        std::snprintf(key, sizeof(key), "bench.bar.%d", i);
        Element bar = ui.find(key);
        const Rect cur = bar.rect();
        const float bh = 8.0f +
            float((uint64_t(i) * 17u + frame * 7u) % 37u);
        Rect out = cur;
        out.y = bars_r.y + bars_r.h - bh;
        out.h = bh;
        bar.set_bounds(out);
    }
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

    Element root = div().flex_col().size_full().p(24.0f).gap(14.0f)
                       .bg(rgb(0x0B1018));

    Element header = div().flex().items_center().justify_between()
                         .h(px(46.0f)).w(pct(100.0f)).key("bench.header");
    Element title_col = div().flex_col().gap(2.0f);
    title_col.child(label("Random UI Benchmark", 24.0f, rgb(0xF1F5F9),
                          FontWeight::Bold));
    title_col.child(label("seed 0x5EED1234 · 25 cards · 32 bars", 11.0f,
                          rgb(0x7C8CA0)));
    header.child(title_col);

    char frame_text[32];
    std::snprintf(frame_text, sizeof(frame_text), "FRAME %04llu",
                  static_cast<unsigned long long>(s.frame));
    Element frame_pill = div().flex().items_center().h(px(30.0f)).px(12.0f)
                             .rounded(9.0f).bg(rgb(0x121B26))
                             .border(1.0f, rgb(0x243446))
                             .key("bench.frame_pill");
    Element frame_label = label(frame_text, 12.0f, rgb(0x9FB3C8),
                                FontWeight::SemiBold);
    frame_label.key("bench.frame_pill_text");
    if (manual) {
        float max_w = 0.0f;
        for (char d = '0'; d <= '9'; ++d) {
            char probe[32];
            std::snprintf(probe, sizeof(probe), "FRAME %c%c%c%c", d, d, d, d);
            max_w = std::max(max_w, measure_text_width(probe, 12.0f, FontWeight::SemiBold));
        }
        s.manual_frame_width = max_w;
        frame_label.w(px(max_w));
    }
    frame_pill.child(frame_label);
    if (!manual) {
        BenchState* sp = &s;
        const Signal<uint64_t>* tick = &s.tick;
        const float pill_chrome = frame_pill.style().padding.left +
                                  frame_pill.style().padding.right +
                                  frame_pill.style().border_width * 2.0f;
        const float label_pad = frame_pill.style().padding.left +
                                frame_pill.style().border_width;
        frame_label.bind_text([sp]() { return format_frame_text(sp->frame); }, {tick});
        frame_label.bind_bounds(
            [sp, label_pad](const Rect& rect, const Rect& parent) {
                const float tw = measure_text_width(format_frame_text(sp->frame), 12.0f,
                                                    FontWeight::SemiBold);
                Rect out = rect;
                out.x = parent.x + label_pad;
                out.w = tw;
                return out;
            },
            {tick});
        frame_pill.bind_bounds(
            [sp, pill_chrome](const Rect& rect, const Rect& parent) {
                const float tw = measure_text_width(format_frame_text(sp->frame), 12.0f,
                                                    FontWeight::SemiBold);
                const float new_w = tw + pill_chrome;
                Rect out = rect;
                out.x = parent.x + parent.w - new_w;
                out.w = new_w;
                return out;
            },
            {tick});
    }
    header.child(frame_pill);
    root.child(header);

    Element grid = div().flex_col().gap(12.0f).w(pct(100.0f));
    for (int row = 0; row < 5; ++row) {
        Element row_el = div().flex().gap(12.0f).w(pct(100.0f));
        for (int col = 0; col < 5; ++col) {
            const int index = row * 5 + col;
            row_el.child(make_card(index, s.cards[size_t(index)]));
        }
        grid.child(row_el);
    }
    root.child(grid);

    Element footer = div().flex().items_center().gap(14.0f).h(px(78.0f))
                         .w(pct(100.0f))
                         .p(14.0f).rounded(14.0f).bg(rgb(0x111A24))
                         .border(1.0f, rgb(0x1E2C3B));
    Element left = div().flex_col().gap(2.0f).w(px(118.0f));
    left.child(label("LIVE SIGNAL", 9.5f, rgb(0x8FA3B8), FontWeight::SemiBold));
    char live[32];
    std::snprintf(live, sizeof(live), "frame %04llu",
                  static_cast<unsigned long long>(s.frame));
    Element live_label = label(live, 11.0f, rgb(0xD7E3EF));
    live_label.key("bench.live_frame");
    if (manual) {
        float max_w = 0.0f;
        for (char d = '0'; d <= '9'; ++d) {
            char probe[32];
            std::snprintf(probe, sizeof(probe), "frame %c%c%c%c", d, d, d, d);
            max_w = std::max(max_w, measure_text_width(probe, 11.0f, FontWeight::Regular));
        }
        s.manual_live_width = max_w;
        live_label.w(px(max_w));
    }
    if (!manual) {
        BenchState* sp = &s;
        const Signal<uint64_t>* tick = &s.tick;
        live_label.bind_text([sp]() { return format_live_text(sp->frame); }, {tick});
        live_label.bind_bounds(
            [sp](const Rect& rect, const Rect&) {
                Rect out = rect;
                out.w = measure_text_width(format_live_text(sp->frame), 11.0f,
                                           FontWeight::Regular);
                return out;
            },
            {tick});
    }
    left.child(live_label);
    footer.child(left);

    Element bars = div().flex().items_end().gap(3.0f).grow(1.0f).basis(px(0.0f))
                       .h(px(46.0f)).clip().key("bench.bars");
    for (int i = 0; i < kBars; ++i) {
        const int h = 8 + int((uint64_t(i) * 17u + s.frame * 7u) % 37u);
        char bar_key[32];
        std::snprintf(bar_key, sizeof(bar_key), "bench.bar.%d", i);
        Element bar = div().grow(1.0f).basis(px(0.0f)).h(px(float(h)))
                           .rounded(3.0f).bg(rgb(kPalette[size_t(i) % 8]));
        bar.key(bar_key);
        if (!manual) {
            BenchState* sp = &s;
            const Signal<uint64_t>* tick = &s.tick;
            bar.bind_bounds(
                [sp, i](const Rect& rect, const Rect& parent) {
                    const float bh = 8.0f +
                        float((uint64_t(i) * 17u + sp->frame * 7u) % 37u);
                    Rect out = rect;
                    out.y = parent.y + parent.h - bh;
                    out.h = bh;
                    return out;
                },
                {tick});
        }
        bars.child(bar);
    }
    footer.child(bars);
    root.child(footer);

    return root;
}

} // namespace random_bench_example
