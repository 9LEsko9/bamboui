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

// BamboUI · benchmark scenes
//
// One binary, deterministic scenes selected by BAMBOO_SCENE. The bench runner
// (tools/bambobench.py) launches it, injects input with xdotool when needed and
// reads the core's per-frame trace (BAMBOO_BENCH_FRAMES) plus /proc memory.
//
//   empty    one base surface
//   cards    N cards in a wrapping grid
//   text     N markdown paragraphs (glyph heavy)
//   rows     N rows in a scrolling column (layout heavy)
//   editor   a code editor with N generated lines
//   explorer a file-tree shaped panel with N rows
//   mixed    desktop-app shape: header, explorer, editor-ish center, chat
//   modal    mixed with an open modal overlay
//   blur     mixed with a blurred floating bar
//   hover    N full-width rows with a hover style (pointer sweep target)
//   stress   mixed + request_repaint() every build (continuous rebuild)
//
// BAMBOO_SCENE_COUNT overrides N. BAMBOO_SCENE_W/H set the window size.

#include <bamboo/bamboo.hpp>
#include <bamboo/components/button/ButtonApi.hpp>
#include <bamboo/components/code_editor/CodeEditorApi.hpp>
#include <bamboo/components/overlay/OverlayApi.hpp>

#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

using namespace bamboo;

namespace {

std::string env_or(const char* name, const char* fallback) {
    const char* v = std::getenv(name);
    return (v && *v) ? std::string(v) : std::string(fallback);
}

int env_int(const char* name, int fallback) {
    const char* v = std::getenv(name);
    if (!v || !*v) return fallback;
    return std::atoi(v);
}

const std::string& scene() {
    static const std::string value = env_or("BAMBOO_SCENE", "mixed");
    return value;
}

int count() {
    static const int value = env_int("BAMBOO_SCENE_COUNT", 200);
    return value;
}

Element txt(Ui& ui, std::string value, float size, Color color,
             const char* weight = "regular") {
    Element el = ui.components().create(
        "text", ui, Props{}.set("value", std::move(value))
                        .set("size", double(size)).set("weight", weight));
    el.text_color(color);
    return el;
}

const char* lorem() {
    return "BamboUI **renderiza** texto con markdown inline, codigo, enlaces y "
           "enfasis. El layout mide cada parrafo con HarfBuzz e ICU, y el atlas de "
           "glifos se hornea en build para que el primer frame no rasterice.";
}

Element card(Ui& ui, const Theme& t, int i) {
    Element c = div().flex_col().gap(6.0f).p(10.0f).w(px(200.0f)).h(px(120.0f))
                    .bg(t.surface).rounded(t.radius_sm).border(1.0f, t.border);
    c.child(txt(ui, "Componente " + std::to_string(i), 13.0f, t.fg, "semibold"));
    c.child(txt(ui, "tarjeta de benchmark", 11.0f, t.fg_muted));
    c.child(spacer());
    c.child(txt(ui, "ID " + std::to_string(1000 + i), 10.0f, t.fg_muted));
    return c;
}

Element rows_scene(Ui& ui, const Theme& t, int n) {
    Element list = div().flex_col().size_full().scroll_enabled(true).scroll_key("bench_rows");
    for (int i = 0; i < n; ++i) {
        Element row = div().flex().items_center().gap(8.0f).h(px(26.0f)).px(10.0f)
                          .bg((i % 2) ? t.surface : t.bg);
        row.child(txt(ui, "fila " + std::to_string(i), 12.0f, t.fg));
        row.child(spacer());
        row.child(txt(ui, std::to_string(i * 7 % 997), 11.0f, t.fg_muted));
        list.child(row);
    }
    return list;
}

Element hover_scene(Ui& ui, const Theme& t, int n) {
    Element list = div().flex_col().size_full().scroll_enabled(true).scroll_key("bench_hover");
    for (int i = 0; i < n; ++i) {
        Element row = div().flex().items_center().gap(10.0f).h(px(28.0f)).px(12.0f)
                          .key("bench_hover_" + std::to_string(i))
                          .bg(t.surface).rounded(6.0f);
        Style hover = row.style();
        hover.bg = t.primary;
        row.hover_style(hover);
        row.child(txt(ui, "hover target " + std::to_string(i), 12.0f, t.fg));
        list.child(row);
    }
    return list;
}

Element mixed_scene(Ui& ui, const Theme& t, bool with_modal, bool with_blur) {
    Element root = div().flex_col().size_full().bg(t.bg);

    Element header = div().flex().items_center().h(px(36.0f)).px(12.0f).gap(8.0f)
                         .bg(t.surface).border(1.0f, t.border);
    header.child(txt(ui, "BamboUI · bench", 12.5f, t.fg, "semibold"));
    header.child(spacer());
    header.child(txt(ui, "mixed scene", 11.0f, t.fg_muted));
    root.child(header);

    Element body = div().flex().grow(1.0f).basis(px(0.0f)).w(pct(100.0f));

    Element left = div().flex_col().w(px(240.0f)).h(pct(100.0f)).p(6.0f).gap(2.0f)
                       .bg(t.surface_alt);
    for (int i = 0; i < 40; ++i) {
        Element r = div().flex().items_center().h(px(22.0f)).px(6.0f);
        r.child(txt(ui, "src/archivo_" + std::to_string(i) + ".cpp", 11.0f,
                    (i % 5) ? t.fg_muted : t.fg));
        left.child(r);
    }
    body.child(left);

    Element center = div().flex_col().grow(1.0f).basis(px(0.0f)).h(pct(100.0f))
                         .p(16.0f).gap(10.0f).bg(t.bg);
    center.child(txt(ui, "Panel central", 16.0f, t.fg, "semibold"));
    for (int i = 0; i < 12; ++i) {
        center.child(txt(ui, lorem(), 12.5f, t.fg_muted));
    }
    center.child(spacer());
    body.child(center);

    Element right = div().flex_col().w(px(300.0f)).h(pct(100.0f)).p(10.0f).gap(8.0f)
                        .bg(t.surface);
    for (int i = 0; i < 20; ++i) {
        Element bubble = div().flex_col().p(8.0f).gap(2.0f).rounded(8.0f)
                              .bg((i % 2) ? t.surface_alt : t.bg);
        bubble.child(txt(ui, "mensaje " + std::to_string(i), 11.5f, t.fg, "medium"));
        bubble.child(txt(ui, "texto de chat de prueba", 10.5f, t.fg_muted));
        right.child(bubble);
    }
    body.child(right);
    root.child(body);

    Element footer = div().flex().items_center().h(px(24.0f)).px(10.0f)
                         .bg(t.surface).border(1.0f, t.border);
    footer.child(txt(ui, "status · benchmark", 10.5f, t.fg_muted));
    root.child(footer);

    if (with_blur) {
        Element bar = div().absolute().left(120.0f).top(90.0f).w(px(520.0f)).h(px(64.0f))
                          .p(12.0f).bg(rgba(0x101010, 200)).rounded(10.0f)
                          .border(1.0f, t.border);
        bar.blur(12.0f);
        bar.child(txt(ui, "barra con blur de fondo", 12.0f, t.fg));
        root.child(bar);
    }

    if (with_modal) {
        overlay::OverlayProps scrim;
        scrim.opacity = 0.55f;
        Element modal = overlay::build(scrim);
        Element panel = div().flex_col().w(px(420.0f)).p(20.0f).gap(10.0f)
                            .bg(t.surface).rounded(12.0f).border(1.0f, t.border);
        panel.child(txt(ui, "Modal de benchmark", 16.0f, t.fg, "semibold"));
        panel.child(txt(ui, lorem(), 12.0f, t.fg_muted));
        modal.child(panel);
        root.child(modal);
    }
    return root;
}

} // namespace

WindowOptions bamboo_app_window() {
    WindowOptions options;
    options.title = "BamboUI bench · " + scene();
    options.width = env_int("BAMBOO_SCENE_W", 1280);
    options.height = env_int("BAMBOO_SCENE_H", 800);
    return options;
}

Theme bamboo_app_theme() {
    Theme t = Theme::dark();
    t.bg = rgb(0x0B0B0B);
    t.surface = rgb(0x151515);
    t.surface_alt = rgb(0x202020);
    t.fg = rgb(0xF5F5F5);
    t.fg_muted = rgb(0x9E9E9E);
    t.border = rgb(0x333333);
    t.primary = rgb(0x68D391);
    t.primary_fg = rgb(0x0B0B0B);
    return t;
}

Element bamboo_app_view(Ui& ui) {
    const Theme& t = ui.theme();
    const std::string& s = scene();
    const int n = count();

    Element root;
    if (s == "empty") {
        root = ui.components().create("base", ui, Props{}.set("padding", 24.0));
    } else if (s == "cards") {
        Element grid = div().flex().wrap().gap(8.0f).size_full().scroll_enabled(true);
        for (int i = 0; i < n; ++i) grid.child(card(ui, t, i));
        root = grid;
    } else if (s == "text") {
        Element col = div().flex_col().size_full().p(24.0f).gap(6.0f).scroll_enabled(true);
        for (int i = 0; i < n; ++i) col.child(txt(ui, lorem(), 13.0f, t.fg));
        root = col;
    } else if (s == "rows") {
        root = rows_scene(ui, t, n);
    } else if (s == "editor") {
        std::ostringstream src;
        for (int i = 0; i < n; ++i) {
            src << "int field_" << i << " = " << i << "; // benchmark line\n";
        }
        code_editor::CodeEditorProps props;
        props.name = "bench_editor";
        props.value = src.str();
        props.size = 13.0f;
        Element ed = code_editor::build(ui, props);
        ed.size_full();
        root = ed;
    } else if (s == "explorer") {
        root = hover_scene(ui, t, n);
    } else if (s == "hover") {
        root = hover_scene(ui, t, n);
    } else if (s == "modal") {
        root = mixed_scene(ui, t, true, false);
    } else if (s == "blur") {
        root = mixed_scene(ui, t, false, true);
    } else {
        root = mixed_scene(ui, t, false, false);
    }

    // Continuous rebuild: the frame benchmark measures the full path
    // (build + layout + paint + present) under constant invalidation.
    const char* rebuild = std::getenv("BAMBOO_SCENE_REBUILD");
    if (s == "stress" || (rebuild && *rebuild && *rebuild != '0')) {
        ui.request_repaint();
    }
    return root;
}

int main() {
    return App::run(bamboo_app_window(), bamboo_app_theme(), bamboo_app_view);
}
