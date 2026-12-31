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

// Headless markdown UI suite: inline runs/backgrounds, selectable=false,
// code/table parts and scrollbars, labels/i18n, math callbacks/native layout,
// images/policy/embeds, streaming caret on non-text blocks, virtualization
// invalidation/anchors/benchmark, editing stable state and search highlight.

#include "markdown_test_util.hpp"

#include <bamboo/components/markdown/MarkdownApi.hpp>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

using namespace bamboo;
using namespace bamboo::markdown;
using mdtest::TestUi;
using mdtest::check;
using mdtest::contains;
using mdtest::gather_text;

template <class Fn>
NodeId find_node(const Frame& frame, Fn&& pred) {
    for (NodeId i = 0; i < NodeId(frame.node_count()); ++i) {
        if (pred(frame.node(i), i)) return i;
    }
    return kInvalidNode;
}

template <class Fn>
NodeId find_node_in_subtree(const Frame& frame, NodeId root, Fn&& pred) {
    if (root == kInvalidNode) return kInvalidNode;
    if (pred(frame.node(root), root)) return root;
    for (NodeId child : frame.node(root).children) {
        if (NodeId found = find_node_in_subtree(frame, child, pred)) return found;
    }
    return kInvalidNode;
}

NodeId ancestor_with_click(const Frame& frame, NodeId id) {
    for (NodeId cur = id; cur != kInvalidNode; cur = frame.node(cur).parent) {
        if (frame.node(cur).on_click) return cur;
    }
    return kInvalidNode;
}

NodeId clickable_with_text(const Frame& frame, NodeId root, std::string_view needle) {
    std::function<bool(NodeId)> subtree_has_text = [&](NodeId id) -> bool {
        const Node& n = frame.node(id);
        if (n.kind == NodeKind::Text && n.text.find(needle) != std::string::npos) return true;
        for (NodeId child : n.children) {
            if (subtree_has_text(child)) return true;
        }
        return false;
    };
    std::function<NodeId(NodeId)> scan = [&](NodeId id) -> NodeId {
        const Node& n = frame.node(id);
        if (n.kind == NodeKind::Text && n.text.find(needle) != std::string::npos) {
            if (NodeId click = ancestor_with_click(frame, id)) return click;
        }
        if (n.on_click && subtree_has_text(id)) return id;
        for (NodeId child : n.children) {
            const NodeId found = scan(child);
            if (found != kInvalidNode) return found;
        }
        return kInvalidNode;
    };
    return scan(root);
}

std::string join_runs(const Node& node) {
    std::string out;
    for (const TextRun& run : node.runs) out += run.text;
    return out;
}

void write_png_header(const std::string& path, uint32_t w, uint32_t h) {
    unsigned char head[24] = {};
    const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::memcpy(head, sig, 8);
    head[11] = 13;
    std::memcpy(head + 12, "IHDR", 4);
    head[16] = uint8_t(w >> 24); head[17] = uint8_t(w >> 16);
    head[18] = uint8_t(w >> 8); head[19] = uint8_t(w);
    head[20] = uint8_t(h >> 24); head[21] = uint8_t(h >> 16);
    head[22] = uint8_t(h >> 8); head[23] = uint8_t(h);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(head), 24);
}

void write_text(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    out << content;
}

} // namespace

int main() {
    using namespace bamboo::markdown;

    // ── Highlight recurses into nested children; runs cover plain text ─────
    {
        TestUi ui;
        Frame frame;
        frame.begin(700.0f, 500.0f, 1);
        detail::set_frame(&frame);
        ViewProps p;
        p.source = "==hi **bold** [ln](https://x) `code`==";
        p.key = "hl";
        p.typography.mark_bg = rgb(0xF0E010);
        Element root = view(ui, p);
        const NodeId tn = find_node(frame, [&](const Node& n, NodeId) {
            return n.kind == NodeKind::Text && contains(n.text, "hi ");
        });
        check(tn != kInvalidNode, "highlight paragraph renders");
        if (tn != kInvalidNode) {
            const Node& node = frame.node(tn);
            check(join_runs(node) == node.text,
                  "highlight runs cover the plain text exactly");
            check(node.text == "hi bold ln code", "highlight preserves nested plain text");
            bool bold = false, link = false, code = false, mark_bg = false;
            for (const TextRun& run : node.runs) {
                if (run.text == "bold" && (run.weight >= FontWeight::SemiBold ||
                                           run.weight_num >= 600.0f) &&
                    run.background.r == 0xF0 && run.background.g == 0xE0) {
                    bold = true;
                }
                if (run.text == "ln" && run.link && run.href == "https://x") {
                    link = true;
                }
                if (run.text == "code" && run.code && run.background.visible()) {
                    code = true;
                }
                if (run.background.r == 0xF0 && run.background.g == 0xE0) mark_bg = true;
            }
            check(bold && link && code && mark_bg,
                  "highlight preserves bold/link/code and mark background");
        }
        detail::set_frame(nullptr);
    }
    // Inline code uses Typography::code_bg through TextRun::background.
    {
        TestUi ui;
        Frame frame;
        frame.begin(500.0f, 200.0f, 2);
        detail::set_frame(&frame);
        ViewProps p;
        p.source = "a `code` b";
        p.key = "codebg";
        p.typography.code_bg = rgb(0x123456);
        Element root = view(ui, p);
        const NodeId tn = find_node(frame, [&](const Node& n, NodeId) {
            return n.kind == NodeKind::Text && contains(n.text, "code");
        });
        bool bg_ok = false;
        if (tn != kInvalidNode) {
            for (const TextRun& run : frame.node(tn).runs) {
                if (run.code && run.text == "code" && run.background.r == 0x12 &&
                    run.background.g == 0x34 && run.background.b == 0x56) {
                    bg_ok = true;
                }
            }
        }
        check(bg_ok, "inline code uses Typography::code_bg run background");
        detail::set_frame(nullptr);
    }

    // ── selectable=false everywhere ─────────────────────────────────────────
    {
        TestUi ui;
        Frame frame;
        frame.begin(700.0f, 900.0f, 3);
        detail::set_frame(&frame);
        ViewProps p;
        p.source =
            "---\ntitle: X\n---\n\nText `inline`\n\n```\ncode\n```\n\n"
            "<div>html</div>\n\n| A | B |\n| - | - |\n| 1 | 2 |\n";
        p.key = "nosel";
        p.selectable = false;
        Element root = view(ui, p);
        int selectable_texts = 0;
        for (NodeId i = 0; i < NodeId(frame.node_count()); ++i) {
            const Node& n = frame.node(i);
            if (n.kind == NodeKind::Text && n.text_selectable) {
                ++selectable_texts;
            }
        }
        check(selectable_texts == 0,
              "selectable=false marks every text node non-selectable");
        detail::set_frame(nullptr);
    }

    // ── Code block scrollbars, wrap toggle and copy labels ──────────────────
    {
        TestUi ui;
        Frame frame;
        frame.begin(600.0f, 500.0f, 4);
        detail::set_frame(&frame);
        ViewProps p;
        p.source = "```cpp\nint main() { return 0; } // long line long line long line\n```\n";
        p.key = "codeui";
        p.code_max_height = 120.0f;
        p.labels.copy = "Copiar";
        p.labels.copied = "Copiado";
        Element root = view(ui, p);
        NodeId scroller = find_node(frame, [&](const Node& n, NodeId) {
            return n.style.scroll.enabled && n.style.scroll.axis == ScrollAxis::Both;
        });
        check(scroller != kInvalidNode, "code_max_height uses a both-axis scroller");
        if (scroller != kInvalidNode) {
            const ScrollOptions& so = frame.node(scroller).style.scroll;
            check(so.mode == ScrollbarMode::Auto && so.mode_x == ScrollbarMode::Auto,
                  "code_max_height has visible vertical and horizontal scrollbars");
        }
        NodeId copy_node = clickable_with_text(frame, root.id(), "Copiar");
        check(copy_node != kInvalidNode, "code copy button uses Labels::copy");
        if (copy_node != kInvalidNode && frame.node(copy_node).on_click) {
            frame.node(copy_node).on_click();
            check(contains(ui.clipboard, "int main()"), "copy button copies code");
        }
        // Wrap toggle changes the code text wrapping.
        ViewProps wrapped = p;
        wrapped.key = "codeui_wrap";
        wrapped.code_wrap = true;
        Frame frame2;
        frame2.begin(600.0f, 500.0f, 5);
        detail::set_frame(&frame2);
        Element root2 = view(ui, wrapped);
        const NodeId code_text = find_node(frame2, [&](const Node& n, NodeId) {
            return n.kind == NodeKind::Text && contains(n.text, "int main()");
        });
        check(code_text != kInvalidNode &&
                  frame2.node(code_text).style.text_wrap == TextWrap::Wrap,
              "code_wrap wraps code text");
        detail::set_frame(nullptr);
    }

    // ── Tables: horizontal scroll, copy, caption, parts ─────────────────────
    {
        TestUi ui;
        Frame frame;
        frame.begin(600.0f, 600.0f, 6);
        detail::set_frame(&frame);
        ViewProps p;
        p.source =
            "| Name | Description | Value |\n| --- | :---: | ---: |\n"
            "| alpha | a fairly long description cell | 12 |\n| beta | short | 4 |\n"
            "Table: Demo table\n";
        p.key = "tableui";
        int rows = 0, cells = 0, caption_hooks = 0;
        p.parts.table_row = [&](Element&) { ++rows; };
        p.parts.table_cell = [&](Element&) { ++cells; };
        p.parts.table_caption = [&](Element&) { ++caption_hooks; };
        Element root = view(ui, p);
        NodeId scroller = find_node(frame, [&](const Node& n, NodeId) {
            return n.style.scroll.enabled && n.style.scroll.axis == ScrollAxis::Horizontal;
        });
        check(scroller != kInvalidNode &&
                  frame.node(scroller).style.scroll.mode_x == ScrollbarMode::Auto,
              "table has a horizontal scrollbar");
        std::string text;
        gather_text(frame, root.id(), text);
        check(contains(text, "Demo table") && contains(text, "alpha"),
              "table caption and cells render");
        check(rows == 3 && cells >= 3 && caption_hooks == 1, "table parts hooks fire");
        NodeId copy = clickable_with_text(frame, root.id(), "Copy table");
        check(copy != kInvalidNode, "table copy button present");
        if (copy != kInvalidNode && frame.node(copy).on_click) {
            frame.node(copy).on_click();
            check(contains(ui.clipboard, "| Name | Description | Value |"),
                  "table copy copies markdown");
        }
        detail::set_frame(nullptr);
    }

    // ── Labels / i18n / details part / callout data table ───────────────────
    {
        TestUi ui;
        Frame frame;
        frame.begin(600.0f, 600.0f, 7);
        detail::set_frame(&frame);
        ViewProps p;
        p.source = "---\ntitle: X\n---\n\n> [!important]\n> Body\n\n"
                   "<details open><summary>S</summary>\n\nD\n\n</details>\n\n"
                   "Note[^n]\n\n[^n]: body\n";
        p.key = "labels";
        p.labels.translate = [](std::string_view key, std::string_view fallback) {
            if (key == "properties") return std::string("Propiedades");
            if (key == "footnotes") return std::string("Notas");
            if (key == "callout.important") return std::string("Importante");
            return std::string(fallback);
        };
        int details_hook = 0;
        p.parts.details = [&](Element&) { ++details_hook; };
        Element root = view(ui, p);
        std::string text;
        gather_text(frame, root.id(), text);
        check(contains(text, "Propiedades") && contains(text, "Notas") &&
                  contains(text, "Importante"),
              "Labels::translate localizes properties/footnotes/callouts");
        check(details_hook == 1, "Parts::details hook fires");
        check(contains(text, "D") && contains(text, "Body"), "details/callout render bodies");
        detail::set_frame(nullptr);
    }

    // ── Math callback and native typeset fallback ───────────────────────────
    {
        TestUi ui;
        Frame frame;
        frame.begin(700.0f, 800.0f, 8);
        detail::set_frame(&frame);
        ViewProps p;
        p.source =
            "Inline $E = mc^2$ and block:\n\n$$\n\\frac{a+b}{2} = \\sqrt{x}\n$$\n\n"
            "$$\n\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}\n$$\n";
        p.key = "mathui";
        int block_hooks = 0;
        p.parts.math_block = [&](Element&) { ++block_hooks; };
        Element root = view(ui, p);
        std::string mtext;
        gather_text(frame, root.id(), mtext);
        check(contains(mtext, "mc²"), "inline math remains Unicode text");
        check(contains(mtext, "a+b") && contains(mtext, "√"),
              "native fraction/sqrt typeset renders stacked parts");
        check(contains(mtext, "a") && contains(mtext, "b") && contains(mtext, "c") &&
                  contains(mtext, "d"),
              "native matrix typeset renders cells");
        check(block_hooks == 2, "math_block parts hook runs per block");
        // Custom render_math inline + block.
        ViewProps custom = p;
        custom.key = "mathcb";
        int inline_calls = 0, block_calls = 0;
        custom.render_math = [&](Ui&, const MathInfo& info) {
            if (info.block) ++block_calls; else ++inline_calls;
            Element el = text(std::string("MATH:") + info.tex);
            return el;
        };
        custom.source = "A \\(x\\) B\n\n$$y$$\n";
        Frame f2;
        f2.begin(600.0f, 400.0f, 9);
        detail::set_frame(&f2);
        Element r2 = view(ui, custom);
        std::string t2;
        gather_text(f2, r2.id(), t2);
        check(inline_calls == 1 && block_calls == 1 &&
                  contains(t2, "MATH:x") && contains(t2, "MATH:y"),
              "render_math callback handles inline and block math");
        detail::set_frame(nullptr);
    }

    // ── Images: local/SVG/portrait/caption/policy/loader/embed ──────────────
    {
        const std::string dir =
            (std::filesystem::temp_directory_path() / "bamboo-markdown-ui-assets").string();
        std::filesystem::create_directories(dir);
        write_png_header(dir + "/portrait.png", 200, 400);
        write_png_header(dir + "/land.png", 400, 200);
        write_text(dir + "/vec.svg",
                   "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"120\" height=\"80\"></svg>");

        TestUi ui;
        Frame frame;
        frame.begin(600.0f, 1200.0f, 10);
        detail::set_frame(&frame);
        ViewProps p;
        p.source =
            "![portrait](portrait.png \"Cap\")\n\n![land](land.png)\n\n"
            "![vec](vec.svg)\n\n![miss](missing.png)\n\n"
            "![escape](../secret.png)\n\n![[portrait.png]]\n";
        p.key = "images";
        p.base_path = dir;
        Element root = view(ui, p);
        std::string text;
        gather_text(frame, root.id(), text);
        bool portrait = false, land = false, svg = false;
        for (NodeId i = 0; i < NodeId(frame.node_count()); ++i) {
            const Node& n = frame.node(i);
            if (n.image_path.find("portrait.png") != std::string::npos) portrait = true;
            if (n.image_path.find("land.png") != std::string::npos) land = true;
            if (n.icon_svg.find("<svg") != std::string::npos) svg = true;
            if (n.image_path.find("portrait.png") != std::string::npos) {
                check(n.style.aspect_ratio > 0.0f, "portrait image keeps aspect ratio");
            }
        }
        check(portrait && land && svg, "local PNG/SVG images load with sandbox");
        check(contains(text, "Cap"), "image title renders as caption");
        check(contains(text, "miss") && contains(text, "Image unavailable"),
              "missing image shows alt + unavailable placeholder");
        check(contains(text, "escape") && contains(text, "Image blocked by policy"),
              "path traversal image is blocked");
        detail::set_frame(nullptr);

        // Remote policy and async loader (Pending -> Ready), plus data SVG.
        {
            TestUi ui2;
            Frame f;
            f.begin(500.0f, 500.0f, 11);
            detail::set_frame(&f);
            ViewProps rp;
            rp.source = "![remote](https://example.com/a.png)";
            rp.key = "remote";
            Element r = view(ui2, rp);
            std::string t;
            gather_text(f, r.id(), t);
            check(contains(t, "Image blocked by policy"), "remote blocked by default");

            ViewProps lp = rp;
            lp.key = "remote_loader";
            lp.image_limits.allow_remote = true;
            int calls = 0;
            lp.image_loader = [&](const ImageRequest& req) -> ImageResult {
                ++calls;
                ImageResult out;
                if (!req.remote) {
                    out.status = ImageResult::Status::Error;
                    return out;
                }
                if (calls == 1) {
                    out.status = ImageResult::Status::Pending;
                    return out;
                }
                out.status = ImageResult::Status::Ready;
                out.path = dir + "/land.png";
                out.width = 400;
                out.height = 200;
                return out;
            };
            Frame lf1;
            lf1.begin(500.0f, 500.0f, 12);
            detail::set_frame(&lf1);
            Element rl1 = view(ui2, lp);
            std::string lt1;
            gather_text(lf1, rl1.id(), lt1);
            check(calls == 1 && contains(lt1, "Loading image"),
                  "async image loader Pending shows loading placeholder");
            Frame lf2;
            lf2.begin(500.0f, 500.0f, 13);
            detail::set_frame(&lf2);
            Element rl2 = view(ui2, lp);
            (void)rl2;
            bool loaded = false;
            for (NodeId i = 0; i < NodeId(lf2.node_count()); ++i) {
                if (lf2.node(i).image_path.find("land.png") != std::string::npos) loaded = true;
            }
            check(calls == 2 && loaded, "async image loader Ready renders image");

            ViewProps dp;
            dp.source =
                "![d](data:image/svg+xml,%3Csvg%20xmlns='http://www.w3.org/2000/svg'"
                "%20width='20'%20height='10'%3E%3C/svg%3E)";
            dp.key = "dataimg";
            Frame df;
            df.begin(400.0f, 300.0f, 14);
            detail::set_frame(&df);
            Element dr = view(ui2, dp);
            (void)dr;
            bool data_svg = false;
            for (NodeId i = 0; i < NodeId(df.node_count()); ++i) {
                if (df.node(i).icon_svg.find("<svg") != std::string::npos) data_svg = true;
            }
            check(data_svg, "data:image/svg+xml image renders inline SVG");
            detail::set_frame(nullptr);
        }
    }

    // ── Embed props propagation (render_code, callout_icons) ────────────────
    {
        TestUi ui;
        Frame frame;
        frame.begin(600.0f, 600.0f, 15);
        detail::set_frame(&frame);
        ViewProps p;
        p.source = "![[Note]]";
        p.key = "embedprops";
        p.callout_icons = false;
        p.resolve_embed = [](std::string_view) -> std::optional<std::string> {
            return std::string("> [!note] N\n> body\n\n```custom\ncode\n```\n");
        };
        int custom_calls = 0;
        p.render_code["custom"] = [&](Ui&, const CodeBlockInfo&) {
            ++custom_calls;
            Element el = text("CUSTOM-RENDER");
            el.text_size(12.0f);
            return el;
        };
        Element root = view(ui, p);
        std::string text;
        gather_text(frame, root.id(), text);
        check(custom_calls == 1 && contains(text, "CUSTOM-RENDER"),
              "embed propagates render_code hooks");
        check(mdtest::count_svg_icons(frame, root.id()) == 0,
              "embed propagates callout_icons=false");
        detail::set_frame(nullptr);
    }

    // ── Streaming caret works when the last block is non-text ───────────────
    {
        const std::vector<std::string> sources = {
            "```cpp\ncode\n```",
            "| a |\n| - |\n| b |",
            "$$x^2$$",
            "![alt](missing.png)",
            "<div>hi</div>",
        };
        for (const std::string& src : sources) {
            TestUi ui;
            Frame frame;
            frame.begin(500.0f, 500.0f, 16);
            detail::set_frame(&frame);
            ViewProps p;
            p.source = src;
            p.key = "caret_non_text";
            p.streaming = true;
            p.streaming_caret = StreamingCaretMode::Block;
            Element root = view(ui, p);
            (void)root;
            bool glyph = false;
            for (NodeId i = 0; i < NodeId(frame.node_count()); ++i) {
                if (frame.node(i).kind == NodeKind::Text &&
                    frame.node(i).text == "\u258D") glyph = true;
            }
            check(glyph, "streaming caret overlays non-text final block");
            detail::set_frame(nullptr);
        }
    }

    // ── Virtualization invalidation, style hash and outline jump ────────────
    {
        TestUi ui;
        std::string big;
        for (int i = 0; i < 120; ++i) {
            if (i % 10 == 0) {
                big += "## Section " + std::to_string(i) + "\n\n";
            }
            big += "Paragraph " + std::to_string(i) +
                   " with enough words to wrap onto two lines in a narrow viewport.\n\n";
        }
        Document parsed = parse(big);
        const auto headings = parsed.headings();
        ViewProps p;
        p.source = big;
        p.key = "virt";
        p.scroll = true;
        p.virtualize = true;
        p.virtual_width = 520.0f;
        p.virtual_height = 200.0f;
        const std::string prefix = "virt#block:";
        auto count_blocks_for = [&](const Frame& f, std::string_view pre) {
            int count = 0;
            for (NodeId i = 0; i < NodeId(f.node_count()); ++i) {
                if (f.node(i).key.rfind(pre, 0) == 0) ++count;
            }
            return count;
        };
        auto count_blocks = [&](const Frame& f) { return count_blocks_for(f, prefix); };
        Frame f1;
        f1.begin(600.0f, 400.0f, 20);
        detail::set_frame(&f1);
        Element r1 = view(ui, p);
        const size_t total = parsed.blocks.size();
        check(count_blocks(f1) == int(total), "first virtual frame measures all blocks");
        layout::compute(f1, r1.id(), 600.0f, 400.0f, 1.0f);
        ui.run_scheduled();
        ui.scroll_y = 800.0f;
        Frame f2;
        f2.begin(600.0f, 400.0f, 21);
        detail::set_frame(&f2);
        Element r2 = view(ui, p);
        (void)r2;
        const int mounted = count_blocks(f2);
        check(mounted > 0 && mounted < int(total), "virtual window mounts subset");
        // Outline jump to an unmounted late heading resolves through anchors.
        TestUi outline_ui;
        outline_ui.scroll_y = 0.0f;
        outline_ui.accept_scroll_into_view = false;
        Frame fo;
        fo.begin(300.0f, 800.0f, 22);
        detail::set_frame(&fo);
        Element ol = outline(outline_ui, parsed, "virt", 3);
        (void)ol;
        // Find a clickable outline row for the last heading.
        NodeId click = clickable_with_text(fo, ol.id(), headings.back().text);
        check(click != kInvalidNode, "virtual outline row clickable");
        if (click != kInvalidNode && fo.node(click).on_click) {
            fo.node(click).on_click();
            check(!outline_ui.scroll_sets.empty() &&
                      outline_ui.scroll_sets.back().first == "virt#scroll" &&
                      outline_ui.scroll_sets.back().second > 100.0f,
                  "outline jump scrolls virtualized view to unmounted heading");
        }
        // Style change invalidates height cache; first frame again builds all.
        ViewProps p2 = p;
        p2.typography.size = 17.0f;
        Frame f3;
        f3.begin(600.0f, 400.0f, 23);
        detail::set_frame(&f3);
        Element r3 = view(ui, p2);
        (void)r3;
        check(count_blocks(f3) == int(total),
              "style change invalidates virtual heights and remeasures");
        // Clear cache API works and doesn't leak keys.
        clear_virtual_cache();
        detail::set_frame(nullptr);

        // 2000-block benchmark smoke: first frame builds all wrappers.
        std::string huge;
        for (int i = 0; i < 2000; ++i) {
            huge += "Paragraph " + std::to_string(i) + " **bold** `code` [link](https://x).\n\n";
        }
        TestUi bench_ui;
        Frame bf;
        bf.begin(600.0f, 400.0f, 24);
        detail::set_frame(&bf);
        ViewProps bp;
        bp.source = huge;
        bp.key = "bench";
        bp.scroll = true;
        bp.virtualize = true;
        bp.virtual_width = 520.0f;
        bp.virtual_height = 200.0f;
        const auto start = std::chrono::steady_clock::now();
        Element br = view(bench_ui, bp);
        (void)br;
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - start)
                                 .count();
        check(count_blocks_for(bf, "bench#block:") == 2000,
              "2000-block document builds all blocks on frame 1");
        check(elapsed < 10000, "2000-block first frame benchmark completes under 10s");
        std::printf("markdown 2000-block first frame: %lld ms\n", (long long)elapsed);
        detail::set_frame(nullptr);
    }

    // ── Editing: pre-parsed disabled, stable state, raw code, live preview ──
    {
        TestUi ui;
        Frame frame;
        frame.begin(600.0f, 600.0f, 30);
        detail::set_frame(&frame);
        ViewProps p;
        p.document = std::make_shared<Document>(parse("# Title\n\nBody"));
        p.editing = true;
        p.key = "preparsed";
        int edits = 0;
        p.on_edit = [&](uint32_t, uint32_t, std::string_view) { ++edits; };
        Element root = view(ui, p);
        (void)root;
        bool any_clickable = false;
        for (NodeId i = 0; i < NodeId(frame.node_count()); ++i) {
            if (frame.node(i).on_click && frame.node(i).cursor == Cursor::IBeam) any_clickable = true;
        }
        check(!any_clickable, "editing disabled for pre-parsed document with empty source");
        detail::set_frame(nullptr);
    }
    {
        // Stable fold state survives edits to another block.
        TestUi ui;
        Frame frame;
        frame.begin(600.0f, 500.0f, 31);
        detail::set_frame(&frame);
        std::string src = "Intro\n\n> [!note]- Foldable\n> SECRET_BODY\n";
        Document doc = parse(src);
        uint64_t callout_id = 0;
        for (const Block& b : doc.blocks) {
            if (b.kind == BlockKind::Callout) callout_id = b.stable_id;
        }
        ui.state().set_int("stable#fold:" + std::to_string(callout_id), 0);
        ViewProps p;
        p.source = src;
        p.key = "stable";
        Element r1 = view(ui, p);
        std::string t1;
        gather_text(frame, r1.id(), t1);
        check(contains(t1, "SECRET_BODY"), "fold state opens callout");
        std::string edited = "Intro edited\n\n> [!note]- Foldable\n> SECRET_BODY\n";
        p.source = edited;
        Element r2 = view(ui, p);
        std::string t2;
        gather_text(frame, r2.id(), t2);
        check(contains(t2, "SECRET_BODY"),
              "fold state keyed by stable block id survives earlier edit");
        detail::set_frame(nullptr);
    }
    {
        // Raw code block editing; session key stays stable while editing.
        TestUi ui;
        Frame frame;
        frame.begin(600.0f, 500.0f, 32);
        detail::set_frame(&frame);
        std::string src = "Para\n\n```cpp\nint x = 1;\n```\n";
        ViewProps p;
        p.source = src;
        p.key = "editcode";
        p.editing = true;
        p.live_preview = true;
        p.on_edit = [&](uint32_t begin, uint32_t end, std::string_view text) {
            if (begin <= end && end <= src.size()) src.replace(begin, end - begin, text);
        };
        Element r1 = view(ui, p);
        (void)r1;
        NodeId code_click = clickable_with_text(frame, frame.root(), "int x = 1;");
        // clickable_with_text scans from root; frame.root() may not include our element? use r1.id
        code_click = clickable_with_text(frame, r1.id(), "int x = 1;");
        check(code_click != kInvalidNode, "code block clickable in editing mode");
        if (code_click != kInvalidNode && frame.node(code_click).on_click) {
            frame.node(code_click).on_click();
        }
        Element r2 = view(ui, p);
        (void)r2;
        NodeId ed = find_node(frame, [&](const Node& n, NodeId) { return n.editable; });
        check(ed != kInvalidNode && contains(frame.node(ed).text, "```cpp") &&
                  contains(frame.node(ed).text, "int x = 1;"),
              "code editor shows the raw fenced block");
        const std::string key_before = ed != kInvalidNode ? frame.node(ed).key : "";
        if (ed != kInvalidNode && frame.node(ed).on_text_change) {
            frame.node(ed).on_text_change("```cpp\nint x = 2;\n```");
            check(contains(src, "int x = 2;"), "code edit splices into source");
        }
        Element r3 = view(ui, p);
        (void)r3;
        NodeId ed2 = find_node(frame, [&](const Node& n, NodeId) { return n.editable; });
        check(ed2 != kInvalidNode && frame.node(ed2).key == key_before,
              "edit session key stays stable across content changes");
        if (ed2 != kInvalidNode && frame.node(ed2).on_escape) {
            frame.node(ed2).on_escape();
            check(ui.state().get_int("editcode#editing", -1) == -1,
                  "Esc leaves editing");
        }
        detail::set_frame(nullptr);
    }

    // ── Editable properties UI ──────────────────────────────────────────────
    {
        TestUi ui;
        Frame frame;
        frame.begin(600.0f, 400.0f, 33);
        detail::set_frame(&frame);
        ViewProps p;
        p.source = "---\ntitle: Old\n---\nBody\n";
        p.key = "props";
        p.properties_editable = true;
        std::string seen_key, seen_value;
        p.on_property_change = [&](std::string_view key, std::string_view value) {
            seen_key = std::string(key);
            seen_value = std::string(value);
        };
        Element root = view(ui, p);
        (void)root;
        NodeId ed = find_node(frame, [&](const Node& n, NodeId) { return n.editable; });
        check(ed != kInvalidNode, "editable properties create editable values");
        if (ed != kInvalidNode && frame.node(ed).on_text_change) {
            frame.node(ed).on_text_change("New");
            check(seen_key == "title" && seen_value == "New",
                  "property edit reports key/value");
        }
        detail::set_frame(nullptr);
    }

    // ── Search highlight runs, heading permalink, footnote backref ──────────
    {
        TestUi ui;
        Frame frame;
        frame.begin(600.0f, 400.0f, 34);
        detail::set_frame(&frame);
        ViewProps p;
        p.source = "Hello world and WORLD\n\n# Head\n\nRef[^n]\n\n[^n]: Note body\n";
        p.key = "searchui";
        p.search_query = "WORLD";
        p.typography.search_bg = rgb(0xAABBCC);
        p.heading_permalinks = true;
        Element root = view(ui, p);
        NodeId tn = find_node(frame, [&](const Node& n, NodeId) {
            return n.kind == NodeKind::Text && contains(n.text, "Hello world");
        });
        check(tn != kInvalidNode, "search paragraph renders");
        if (tn != kInvalidNode) {
            const Node& node = frame.node(tn);
            check(join_runs(node) == node.text, "search runs cover plain text");
            int hits = 0;
            for (const TextRun& run : node.runs) {
                if (run.background.r == 0xAA && run.background.g == 0xBB &&
                    run.background.b == 0xCC) {
                    ++hits;
                }
            }
            check(hits == 2, "search highlights both case-insensitive matches");
        }
        NodeId perm = clickable_with_text(frame, root.id(), "#");
        check(perm != kInvalidNode, "heading permalink present");
        if (perm != kInvalidNode && frame.node(perm).on_click) {
            frame.node(perm).on_click();
            check(ui.clipboard == "#head", "heading permalink copies anchor");
        }
        NodeId back = clickable_with_text(frame, root.id(), "\u21A9");
        check(back != kInvalidNode, "footnote backref present");
        ui.accept_scroll_into_view = true;
        ui.scroll_into_view_calls.clear();
        if (back != kInvalidNode && frame.node(back).on_click) {
            frame.node(back).on_click();
            check(!ui.scroll_into_view_calls.empty() &&
                      contains(ui.scroll_into_view_calls.back(), "fnref-n"),
                  "footnote backref scrolls to the reference anchor");
        }
        detail::set_frame(nullptr);
    }

    // ── TOC block rendering and callout data table default titles ────────────
    {
        TestUi ui;
        Frame frame;
        frame.begin(600.0f, 400.0f, 35);
        detail::set_frame(&frame);
        Options opt;
        opt.toc = true;
        ViewProps p;
        p.source = "[TOC]\n\n# Alpha\n## Beta\n";
        p.options = opt;
        p.key = "tocui";
        Element root = view(ui, p);
        std::string text;
        gather_text(frame, root.id(), text);
        check(contains(text, "Alpha") && contains(text, "Beta"),
              "Toc block renders outline entries");
        detail::set_frame(nullptr);
    }

    if (mdtest::g_failures == 0) std::printf("all markdown UI tests passed\n");
    return mdtest::g_failures == 0 ? 0 : 1;
}
