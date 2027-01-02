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

// Retained scene, automatic dirty classification, incremental layout and live
// bindings — all headless, exercising the same modules App::run() uses.

#include <bamboo/bamboo.hpp>
#include <bamboo/core/inspector.hpp>
#include <bamboo/core/state.hpp>
#include <bamboo/ui/signal.hpp>

#include "core/bindings.hpp"
#include "core/retained.hpp"
#include "input/bounds_index.hpp"
#include "layout/layout.hpp"
#include "text/text_internal.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace bamboo;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

bool near(float a, float b, float eps = 0.02f) { return std::fabs(a - b) <= eps; }

void collect_dfs(const Frame& f, NodeId id, std::vector<Rect>& out) {
    out.push_back(f.node(id).rect);
    for (NodeId c : f.node(id).children) collect_dfs(f, c, out);
}

std::vector<Rect> all_rects(const Frame& f) {
    std::vector<Rect> out;
    collect_dfs(f, f.root(), out);
    return out;
}

bool rects_equal(const std::vector<Rect>& a, const std::vector<Rect>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (!near(a[i].x, b[i].x) || !near(a[i].y, b[i].y) ||
            !near(a[i].w, b[i].w) || !near(a[i].h, b[i].h)) {
            return false;
        }
    }
    return true;
}

NodeId find_key(const Frame& f, std::string_view key) {
    for (NodeId id = 0; id < NodeId(f.node_count()); ++id) {
        if (f.node(id).key == key) return id;
    }
    return kInvalidNode;
}

retained::LayoutContext ctx_for(float w, float h, uint32_t gen) {
    retained::LayoutContext c;
    c.width = w;
    c.height = h;
    c.scale = 1.0f;
    c.font_generation = gen;
    c.theme_font_size = Theme::current().font_size;
    return c;
}

struct Model {
    float box_w = 200.0f;
    float box_h = 120.0f;
    float gap = 4.0f;
    float fill_w = 40.0f;
    Color bg = rgb(0x112233);
    Color fill_bg = rgb(0x00FF00);
    float radius = 0.0f;
    std::string label = "FRAME 0001";
};

Element build_model(Frame& f, const Model& m, uint32_t gen, float vw = 300.0f,
                    float vh = 200.0f) {
    f.begin(vw, vh, gen);
    detail::set_frame(&f);
    Element root = div().w(px(m.box_w)).h(px(m.box_h)).flex_col().gap(m.gap)
                       .bg(m.bg).rounded(m.radius).key("root");
    Element box = div().w(pct(100.0f)).h(px(60.0f)).p(4.0f).flex_col().gap(2.0f)
                      .bg(rgb(0x202020)).key("box");
    Element track = div().w(px(150.0f)).h(px(20.0f)).bg(rgb(0x333333)).key("track");
    Element fill = div().w(px(m.fill_w)).h(px(10.0f)).bg(m.fill_bg).key("fill");
    track.child(fill);
    box.child(track);
    Element label = text(m.label).text_size(12.0f).text_color(rgb(0xFFFFFF)).key("label");
    box.child(label);
    root.child(box);
    f.append(f.root(), root.id());
    return root;
}

void run_layout(Frame& f, const retained::Analysis& an, float w, float h) {
    if (an.mode == retained::LayoutMode::Full) {
        layout::compute(f, f.root(), w, h, 1.0f);
    } else if (an.mode == retained::LayoutMode::Incremental) {
        for (NodeId r : an.relayout_roots) {
            check(layout::relayout_subtree(f, r, 1.0f), "incremental relayout succeeds");
        }
        layout::run_layout_hooks(f, f.root());
    } else {
        layout::run_layout_hooks(f, f.root());
    }
}

void test_classification() {
    Frame f;
    Model m;
    uint32_t gen = 1;
    build_model(f, m, gen);
    layout::resolve_inheritance(f, f.root());
    retained::RetainedScene scene;
    const auto ctx = ctx_for(300.0f, 200.0f, txt::font_generation());
    auto a0 = scene.analyze(f, f.root(), ctx);
    check(a0.mode == retained::LayoutMode::Full, "first frame does full layout");
    check(a0.change == retained::ChangeClass::Global, "first frame is global");
    layout::compute(f, f.root(), 300.0f, 200.0f, 1.0f);
    scene.finalize(f, f.root(), ctx);
    const auto rects_before = all_rects(f);
    const NodeId root_id = 1;

    // Paint-only change: background + radius + shadow.
    m.bg = rgb(0x445566);
    m.radius = 8.0f;
    build_model(f, m, ++gen);
    layout::resolve_inheritance(f, f.root());
    auto a1 = scene.analyze(f, f.root(), ctx);
    check(a1.mode == retained::LayoutMode::Skip, "paint-only change skips layout");
    check(a1.change == retained::ChangeClass::Paint, "paint-only change classified paint");
    // Geometry from the retained scene must have been copied.
    check(rects_equal(all_rects(f), rects_before), "skip layout reuses geometry");
    run_layout(f, a1, 300.0f, 200.0f);
    scene.finalize(f, f.root(), ctx);

    // Text change with identical metrics (digits are tabular) skips layout.
    m.label = "FRAME 0002";
    build_model(f, m, ++gen);
    layout::resolve_inheritance(f, f.root());
    auto a2 = scene.analyze(f, f.root(), ctx);
    check(a2.mode == retained::LayoutMode::Skip, "same-metrics text change skips layout");
    check(f.node(f.root()).children.size() == 1, "tree shape intact");
    (void)root_id;
    run_layout(f, a2, 300.0f, 200.0f);
    scene.finalize(f, f.root(), ctx);

    // Layout change inside a fixed box: incremental relayout of that box.
    m.fill_w = 80.0f;
    build_model(f, m, ++gen);
    layout::resolve_inheritance(f, f.root());
    auto a3 = scene.analyze(f, f.root(), ctx);
    check(a3.mode == retained::LayoutMode::Incremental,
          "fixed-box layout change uses incremental layout");
    check(a3.relayout_roots.size() == 1, "one incremental root");
    run_layout(f, a3, 300.0f, 200.0f);
    scene.finalize(f, f.root(), ctx);
    // A/B against a fresh full layout.
    Frame fresh;
    build_model(fresh, m, 1000 + gen);
    layout::resolve_inheritance(fresh, fresh.root());
    layout::compute(fresh, fresh.root(), 300.0f, 200.0f, 1.0f);
    check(rects_equal(all_rects(f), all_rects(fresh)),
          "incremental layout matches full layout");

    // Structural change inside a fixed box: keyed reconciliation matches the
    // box and relayouts only that branch; the final geometry matches a fresh
    // full layout.
    build_model(f, m, ++gen);
    Element extra = text("extra").key("extra");
    Element(1).child(extra);
    layout::resolve_inheritance(f, f.root());
    auto a4 = scene.analyze(f, f.root(), ctx);
    check(a4.change == retained::ChangeClass::Structural, "structural change classified");
    check(a4.mode == retained::LayoutMode::Incremental,
          "structural change inside fixed box relayouts its branch");
    run_layout(f, a4, 300.0f, 200.0f);
    scene.finalize(f, f.root(), ctx);
    Frame fresh_struct;
    build_model(fresh_struct, m, 700 + gen);
    layout::resolve_inheritance(fresh_struct, fresh_struct.root());
    Element extra2 = text("extra").key("extra");
    Element(1).child(extra2);
    layout::compute(fresh_struct, fresh_struct.root(), 300.0f, 200.0f, 1.0f);
    check(rects_equal(all_rects(f), all_rects(fresh_struct)),
          "keyed structural branch layout matches full layout");

    // Structural change at an auto-sized boundary falls back to full layout.
    build_model(f, m, ++gen);
    scene.finalize(f, f.root(), ctx); // reset snapshot to the clean tree
    build_model(f, m, ++gen);
    Element top_extra = text("top");
    f.append(f.root(), top_extra.id());
    layout::resolve_inheritance(f, f.root());
    auto a4b = scene.analyze(f, f.root(), ctx);
    check(a4b.mode == retained::LayoutMode::Full,
          "structural change outside fixed boxes forces full layout");

    // Global context change (viewport).
    build_model(f, m, ++gen);
    layout::resolve_inheritance(f, f.root());
    const auto ctx2 = ctx_for(400.0f, 200.0f, txt::font_generation());
    auto a5 = scene.analyze(f, f.root(), ctx2);
    check(a5.mode == retained::LayoutMode::Full, "viewport change forces full layout");
    check(a5.change == retained::ChangeClass::Global, "viewport change classified global");
}

void test_bindings() {
    Frame f;
    Model m;
    Signal<int> live{1};
    Signal<float> width_sig{40.0f};
    Signal<Color> color_sig{rgb(0x112233)};
    uint32_t gen = 1;
    f.begin(300.0f, 200.0f, gen);
    detail::set_frame(&f);
    Element root = div().w(px(200.0f)).h(px(120.0f)).flex_col().gap(4.0f)
                       .bg(rgb(0x112233)).key("root");
    Element box = div().w(pct(100.0f)).h(px(60.0f)).flex_col().gap(2.0f)
                      .bg(rgb(0x202020)).key("box");
    Element track = div().w(px(150.0f)).h(px(20.0f)).bg(rgb(0x333333)).key("track");
    Element fill = div().w(px(m.fill_w)).h(px(10.0f)).bg(rgb(0x00FF00)).key("fill");
    fill.bind_bounds(
        [&width_sig](const Rect& rect, const Rect&) {
            Rect out = rect;
            out.w = width_sig.get();
            return out;
        },
        {&width_sig});
    track.child(fill);
    box.child(track);
    box.bind_bg([&color_sig]() { return color_sig.get(); }, {&color_sig});
    Element label = text("FRAME 0001").text_size(12.0f).key("label");
    label.bind_text([&live]() { return "FRAME 000" + std::to_string(live.get()); }, {&live});
    box.child(label);
    root.child(box);
    f.append(f.root(), root.id());

    layout::resolve_inheritance(f, f.root());
    bindings::BindingEngine engine;
    engine.install(f);
    check(engine.size() == 3, "three bindings installed");
    check(engine.has_signal(&live) && engine.has_signal(&width_sig) &&
              engine.has_signal(&color_sig),
          "signal index");

    // Initial pass: style/text before layout, bounds after layout.
    engine.apply_all(f, false, false);
    layout::compute(f, f.root(), 300.0f, 200.0f, 1.0f);
    engine.apply_all(f, true, false);
    const NodeId fill_id = find_key(f, "fill");
    const NodeId box_id = find_key(f, "box");
    check(fill_id != kInvalidNode && near(f.node(fill_id).rect.w, 40.0f),
          "initial bounds binding applied");
    input::BoundsIndex hit_index;
    hit_index.ensure(f);
    check(hit_index.absolute_contains(fill_id, f.node(fill_id).rect.x + 35.0f,
                                      f.node(fill_id).rect.y + 5.0f),
          "bounds index sees initial bound");
    (void)gen;

    // Paint-only style binding.
    color_sig.set(rgb(0xA0B0C0));
    auto u1 = engine.evaluate(f, &color_sig, nullptr, true, true);
    check(u1.changed && !u1.layout_changed, "bg binding is paint-only");
    check(box_id != kInvalidNode && f.node(box_id).style.bg.r == 0xA0,
          "bg binding wrote the node style");
    check(!u1.damage.empty(), "paint binding produces damage");

    // Bounds override (progress fill inside fixed track).
    width_sig.set(95.0f);
    auto u2 = engine.evaluate(f, &width_sig, nullptr, true, true);
    check(u2.changed && !u2.layout_changed, "bounds binding is retained geometry");
    check(near(f.node(fill_id).rect.w, 95.0f), "bounds binding updated rect");
    check(hit_index.absolute_contains(fill_id, f.node(fill_id).rect.x + 90.0f,
                                      f.node(fill_id).rect.y + 5.0f),
          "bounds index refreshes after live bounds binding");
    check(!u2.damage.empty(), "bounds binding produces damage");

    // Text binding with constrained width (box is column stretch).
    live = 2;
    auto u3 = engine.evaluate(f, &live, nullptr, true, true);
    check(u3.changed && !u3.layout_changed, "constrained text binding is paint-only");
    NodeId label_id = kInvalidNode;
    for (NodeId id = 0; id < f.node_count(); ++id)
        if (f.node(id).key == "label") label_id = id;
    check(label_id != kInvalidNode && f.node(label_id).text == "FRAME 0002",
          "text binding updated text");

    // Layout-affecting style binding on a node (gap) reports layout change.
    Signal<float> gap_sig{2.0f};
    Frame f2;
    f2.begin(300.0f, 200.0f, 5);
    detail::set_frame(&f2);
    Element root2 = div().w(px(200.0f)).h(px(100.0f)).flex_col().gap(2.0f);
    root2.bind_style([&gap_sig](Style& s) { s.gap = gap_sig.get(); }, {&gap_sig});
    root2.child(div().h(px(10.0f)));
    root2.child(div().h(px(10.0f)));
    f2.append(f2.root(), root2.id());
    layout::resolve_inheritance(f2, f2.root());
    bindings::BindingEngine e2;
    e2.install(f2);
    e2.apply_all(f2, true, false);
    layout::compute(f2, f2.root(), 300.0f, 200.0f, 1.0f);
    gap_sig.set(10.0f);
    auto u4 = e2.evaluate(f2, &gap_sig, nullptr, true, true);
    check(u4.layout_changed, "gap style binding reports layout change");
}

void test_state_binding() {
    State st;
    st.set_string("title", "A");
    st.begin_read_tracking();
    (void)st.get_float("volume", 1.0f);
    st.end_read_tracking();
    check(st.read_in_build("volume"), "build read tracked");
    check(!st.read_in_build("title"), "unread key not tracked");

    Frame f;
    f.begin(200.0f, 100.0f, 9);
    detail::set_frame(&f);
    Element root = div().w(px(150.0f)).h(px(80.0f)).flex_col();
    Element label = text("A").text_size(12.0f).key("label");
    label.bind_text([&st]() { return st.get_string("title", ""); }, {}, {"title"});
    root.child(label);
    f.append(f.root(), root.id());
    layout::resolve_inheritance(f, f.root());
    bindings::BindingEngine engine;
    engine.install(f);
    check(engine.has_state_key("title"), "state key dependency indexed");
    engine.apply_all(f, false, false);
    layout::compute(f, f.root(), 200.0f, 100.0f, 1.0f);
    engine.apply_all(f, true, false);
    NodeId label_id = kInvalidNode;
    for (NodeId id = 0; id < f.node_count(); ++id)
        if (f.node(id).key == "label") label_id = id;
    check(label_id != kInvalidNode && f.node(label_id).text == "A", "initial state text");
    st.set_string("title", "B");
    const std::string_view key = "title";
    auto u = engine.evaluate(f, nullptr, &key, true, true);
    check(u.changed && f.node(label_id).text == "B", "state key binding updates text");
}

void test_incremental_fuzz() {
    // Deterministic mutations: paint-only and localized layout changes. Each
    // step compares retained/incremental layout against a fresh full layout.
    Frame retained_frame;
    retained::RetainedScene scene;
    Model m;
    uint32_t gen = 1;
    build_model(retained_frame, m, gen);
    layout::resolve_inheritance(retained_frame, retained_frame.root());
    const auto ctx = ctx_for(300.0f, 200.0f, txt::font_generation());
    auto an = scene.analyze(retained_frame, retained_frame.root(), ctx);
    layout::compute(retained_frame, retained_frame.root(), 300.0f, 200.0f, 1.0f);
    scene.finalize(retained_frame, retained_frame.root(), ctx);
    size_t skip_count = 0, inc_count = 0, full_count = 0;
    uint32_t rng = 0x1234567u;
    auto next = [&rng]() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    };
    int same_text_w = 0;
    for (int step = 0; step < 80; ++step) {
        const uint32_t r = next();
        const int kind = int(r % 5);
        if (kind == 0) {
            m.bg = rgb(0x100000 | (r & 0x00FFFF));
            m.radius = float(r % 12);
        } else if (kind == 1) {
            m.fill_w = 10.0f + float(r % 130);
        } else if (kind == 2) {
            m.gap = 1.0f + float(r % 7);
        } else if (kind == 3) {
            m.label = "FRAME 000" + std::to_string(int(r % 9) + 1);
            ++same_text_w;
        } else {
            m.fill_bg = rgb(0x200000 | (r & 0x00FFFF));
        }
        build_model(retained_frame, m, ++gen);
        layout::resolve_inheritance(retained_frame, retained_frame.root());
        an = scene.analyze(retained_frame, retained_frame.root(), ctx);
        if (an.mode == retained::LayoutMode::Skip) ++skip_count;
        else if (an.mode == retained::LayoutMode::Incremental) ++inc_count;
        else ++full_count;
        run_layout(retained_frame, an, 300.0f, 200.0f);
        scene.finalize(retained_frame, retained_frame.root(), ctx);

        Frame fresh;
        build_model(fresh, m, 5000u + gen);
        layout::resolve_inheritance(fresh, fresh.root());
        layout::compute(fresh, fresh.root(), 300.0f, 200.0f, 1.0f);
        check(rects_equal(all_rects(retained_frame), all_rects(fresh)),
              "fuzz retained layout equals full layout");
    }
    check(skip_count > 0, "fuzz exercised skip-layout path");
    check(inc_count + full_count > 0, "fuzz exercised local layout path");
    (void)same_text_w;
}

void test_update_mode_and_paint_audit() {
    Frame f;
    f.begin(300.0f, 200.0f, 77);
    detail::set_frame(&f);
    Element root = div().w(px(200.0f)).h(px(100.0f)).flex_col().gap(2.0f).key("root");
    Element header = div().w(pct(100.0f)).h(px(30.0f)).key("header");
    Element pill = div().w(px(20.0f)).h(px(10.0f)).key("pill");
    header.child(pill);
    root.child(header);
    Element label = text("A").text_size(12.0f).key("label");
    root.child(label);
    f.append(f.root(), root.id());
    layout::resolve_inheritance(f, f.root());
    layout::compute(f, f.root(), 300.0f, 200.0f, 1.0f);
    const NodeId root_element = root.id();
    const NodeId header_id = header.id();
    const NodeId pill_id = pill.id();

    retained::PaintAudit audit;
    audit.capture(f, f.root(), f.generation());
    f.node(pill_id).style.bg = rgb(0x123456);
    check(audit.check(f, f.root(), f.generation(), false) == 0,
          "paint-only manual change passes audit");

    audit.capture(f, f.root(), f.generation());
    Rect moved = f.node(pill_id).rect;
    moved.x += 5.0f;
    f.node(pill_id).rect = moved;
    check(audit.check(f, f.root(), f.generation(), false) == 0,
          "geometry inside fixed ancestor passes audit");

    audit.capture(f, f.root(), f.generation());
    Rect root_rect = f.node(root_element).rect;
    root_rect.x += 8.0f;
    f.node(root_element).rect = root_rect;
    check(audit.check(f, f.root(), f.generation(), false) >= 1,
          "geometry outside fixed box is flagged");

    audit.capture(f, f.root(), f.generation());
    f.node(header_id).style.gap = 6.0f;
    check(audit.check(f, f.root(), f.generation(), false) >= 1,
          "layout-affecting manual change is flagged");

    f.set_update_mode(UpdateMode::PaintBindings);
    check(std::string(update_mode_name(f.update_mode())) == "paint(bindings)",
          "frame update mode name");
    check(inspect_update_mode(f) == "update=paint(bindings)",
          "inspector exposes update mode");
    InspectOptions opts;
    opts.show_update_mode = true;
    const std::string dump = inspect_tree(f, opts);
    check(dump.rfind("update=paint(bindings)\n", 0) == 0,
          "inspect_tree can prepend update mode");
    f.set_update_mode(UpdateMode::LayoutIncremental);
    check(std::string(update_mode_name(f.update_mode())) == "layout-incremental",
          "incremental update mode name");
}

} // namespace

int main() {
    if (!txt::init()) {
        std::printf("text init failed\n");
        return 1;
    }
    Theme::set(Theme::dark());
    test_classification();
    test_bindings();
    test_state_binding();
    test_incremental_fuzz();
    test_update_mode_and_paint_audit();
    if (g_failures == 0) {
        std::printf("retained tests passed\n");
        return 0;
    }
    std::printf("%d failure(s)\n", g_failures);
    return 1;
}
