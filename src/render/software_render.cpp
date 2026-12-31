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

#include "renderer.hpp"

#include <bamboo/core/bench.hpp>
#include <bamboo/core/log.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace bamboo::render {

namespace {

float smoothstepf(float e0, float e1, float x) {
    if (e0 == e1) return x < e0 ? 0.0f : 1.0f;
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline void blend_premultiplied(uint8_t* dst, float sr, float sg, float sb, float sa) {
    if (sa <= 0.0f && sr <= 0.0f && sg <= 0.0f && sb <= 0.0f) return;
    if (sa > 1.0f) sa = 1.0f;
    const float inv = 1.0f - sa;
    int r = int(sr * 255.0f + float(dst[0]) * inv + 0.5f);
    int g = int(sg * 255.0f + float(dst[1]) * inv + 0.5f);
    int b = int(sb * 255.0f + float(dst[2]) * inv + 0.5f);
    dst[0] = uint8_t(r > 255 ? 255 : r);
    dst[1] = uint8_t(g > 255 ? 255 : g);
    dst[2] = uint8_t(b > 255 ? 255 : b);
    dst[3] = 255;
}

inline float rounded_box_distance(float pxx, float pyy, float half_w, float half_h,
                                  float rtl, float rtr, float rbr, float rbl) {
    const float radius = pxx > 0.0f ? (pyy > 0.0f ? rbr : rtr)
                                    : (pyy > 0.0f ? rbl : rtl);
    const float rr = std::min(radius, std::min(half_w, half_h));
    const float qx = std::fabs(pxx) - half_w + rr;
    const float qy = std::fabs(pyy) - half_h + rr;
    const float dx = std::max(qx, 0.0f);
    const float dy = std::max(qy, 0.0f);
    const float dist = (dx <= 0.0f || dy <= 0.0f)
                           ? std::max(dx, dy)
                           : std::sqrt(dx * dx + dy * dy);
    return dist + std::min(std::max(qx, qy), 0.0f) - rr;
}

bool frame_software_safe(const Frame& frame) {
    for (NodeId id = 0; id < frame.node_count(); ++id) {
        const Node& n = frame.node(id);
        if (!n.image_path.empty() || n.image_rgba || !n.icon_svg.empty() ||
            n.custom_paint) {
            return false;
        }
        if (n.style.effect.enabled()) return false;
        if (n.has_hover_style && n.hover_style->effect.enabled()) return false;
    }
    return true;
}

} // namespace

bool Renderer::render_software(const Frame& frame, const Theme& theme, float scale,
                               double now_seconds, SoftwareFrame& out) {
    out.width = 0;
    out.height = 0;
    out.rgba.clear();
    if (!frame_software_safe(frame)) return false;
    if (theme.bg.a != 255) return false;

    const auto paint_begin = std::chrono::steady_clock::now();
    const bool cpu_trace = std::getenv("BAMBOO_CPU_TRACE") != nullptr;
    auto stamp = [&](const char* what, auto since) {
        if (!cpu_trace) return;
        const auto now = std::chrono::steady_clock::now();
        std::fprintf(stderr, "[cpu] %s=%.2fms\n", what,
                     std::chrono::duration<double, std::milli>(now - since).count());
    };
    const auto atlas_t0 = std::chrono::steady_clock::now();
    // Fresh CPU-only glyph atlas: no GPU texture/sampler, no baked mirror copy.
    if (!m_atlas.init_cpu(2048)) return false;
    stamp("atlas_init", atlas_t0);

    m_rects.clear();
    m_glyphs.clear();
    m_text_gradients.clear();
    m_text_gradient_stops.clear();
    m_tris.clear();
    m_aa_instances.clear();
    m_images.clear();
    m_rasters.clear();
    m_raster_images.clear();
    m_base_blurs.clear();
    m_layers.clear();
    m_partial = false;
    m_damage.clear();
    m_damage_full = false;
    m_damage_cleared = false;
    m_damage_union = Rect{};
    m_translate_active = false;
    m_paint_surface = Color{theme.bg.r, theme.bg.g, theme.bg.b, 255};
    m_base_raster_area = Rect{};
    m_base_raster_pending = false;
    m_pointer = frame.pointer();
    m_pointer_effects = false;
    paint(frame, frame.root(), 1.0f, scale, now_seconds, theme, -1, 0, Rect{}, false);
    const auto paint_end = std::chrono::steady_clock::now();
    out.paint_ms = std::chrono::duration<double, std::milli>(paint_end - paint_begin).count();
    stamp("paint", paint_begin);

    const auto reject_rects = [](const std::vector<RectInstance>& rects) {
        for (const RectInstance& inst : rects) {
            if (inst.shape[0] > 0.5f || inst.shape[3] > 0.5f) return true;
            if (inst.params[2] > 0.0f) return true;
            if (inst.xform[0] > 0.5f) return true;
            if (inst.cp_a[0] > 0.5f) return true;
        }
        return false;
    };
    const auto reject_glyphs = [](const std::vector<GlyphInstance>& glyphs) {
        for (const GlyphInstance& inst : glyphs) {
            if (inst.params[1] > 0.5f || inst.params[2] > 0.5f) return true;
        }
        return false;
    };
    if (!m_base_blurs.empty() || !m_images.empty() || !m_rasters.empty() ||
        !m_tris.empty() || !m_aa_instances.empty()) {
        return false;
    }
    if (reject_rects(m_rects) || reject_glyphs(m_glyphs)) return false;
    for (const Layer& layer : m_layers) {
        if (!layer.blurs.empty() || !layer.images.empty() || !layer.rasters.empty() ||
            !layer.tris.empty() || !layer.aa.empty()) {
            return false;
        }
        if (reject_rects(layer.rects) || reject_glyphs(layer.glyphs)) return false;
    }

    const int width = std::max(1, int(std::lround(frame.viewport().w * scale)));
    const int height = std::max(1, int(std::lround(frame.viewport().h * scale)));
    out.width = width;
    out.height = height;
    out.rgba.resize(size_t(width) * size_t(height) * 4u);
    for (size_t i = 0; i < out.rgba.size(); i += 4) {
        out.rgba[i + 0] = theme.bg.r;
        out.rgba[i + 1] = theme.bg.g;
        out.rgba[i + 2] = theme.bg.b;
        out.rgba[i + 3] = 255;
    }

    const auto raster_begin = std::chrono::steady_clock::now();
    const float aa = std::max(0.5f / std::max(scale, 0.001f), 0.25f);

    const float inv_scale = 1.0f / std::max(scale, 0.0001f);
    const auto draw_rects = [&](const std::vector<RectInstance>& rects) {
        for (const RectInstance& inst : rects) {
            const float rx = inst.rect[0], ry = inst.rect[1];
            const float rw = inst.rect[2], rh = inst.rect[3];
            if (rw <= 0.0f || rh <= 0.0f) continue;
            const float cr = inst.color[0], cg = inst.color[1], cb = inst.color[2],
                        ca = inst.color[3];
            const float br = inst.border_color[0], bg = inst.border_color[1],
                        bb = inst.border_color[2], ba = inst.border_color[3];
            const float border = std::max(inst.params[0], 0.0f);
            const bool has_clip = inst.clip[2] > 0.0f && inst.clip[3] > 0.0f;
            float cx0 = rx, cy0 = ry, cx1 = rx + rw, cy1 = ry + rh;
            if (has_clip) {
                cx0 = std::max(cx0, inst.clip[0]);
                cy0 = std::max(cy0, inst.clip[1]);
                cx1 = std::min(cx1, inst.clip[0] + inst.clip[2]);
                cy1 = std::min(cy1, inst.clip[1] + inst.clip[3]);
            }
            if (cx1 <= cx0 || cy1 <= cy0) continue;
            const int px0 = std::max(0, int(std::ceil(cx0 * scale - 0.5f)));
            const int py0 = std::max(0, int(std::ceil(cy0 * scale - 0.5f)));
            const int px1 = std::min(width, int(std::ceil(cx1 * scale - 0.5f)));
            const int py1 = std::min(height, int(std::ceil(cy1 * scale - 0.5f)));
            if (px1 <= px0 || py1 <= py0) continue;
            const float max_radius = std::max(std::max(inst.radius[0], inst.radius[1]),
                                              std::max(inst.radius[2], inst.radius[3]));
            const bool simple = max_radius <= 0.0f && border <= 0.0f;
            const bool fill_opaque = ca >= 0.999f;
            const uint32_t fill_word =
                uint32_t(std::min(255, int(cr * 255.0f + 0.5f))) |
                (uint32_t(std::min(255, int(cg * 255.0f + 0.5f))) << 8) |
                (uint32_t(std::min(255, int(cb * 255.0f + 0.5f))) << 16) | (255u << 24);
            if (simple) {
                if (fill_opaque) {
                    for (int y = py0; y < py1; ++y) {
                        uint8_t* row = out.rgba.data() + size_t(y) * size_t(width) * 4u;
                        uint32_t* dst = reinterpret_cast<uint32_t*>(row + size_t(px0) * 4u);
                        for (int x = px0; x < px1; ++x) *dst++ = fill_word;
                    }
                } else {
                    for (int y = py0; y < py1; ++y) {
                        const float ly = (float(y) + 0.5f) * inv_scale;
                        (void)ly;
                        uint8_t* row = out.rgba.data() + size_t(y) * size_t(width) * 4u;
                        uint8_t* dst = row + size_t(px0) * 4u;
                        for (int x = px0; x < px1; ++x, dst += 4)
                            blend_premultiplied(dst, cr, cg, cb, ca);
                    }
                }
                continue;
            }
            const float half_w = rw * 0.5f, half_h = rh * 0.5f;
            const float mid_x = rx + half_w, mid_y = ry + half_h;
            const float inset = max_radius + border + aa * 2.0f + 0.5f;
            const bool has_interior = half_w > inset && half_h > inset;
            int ipx0 = px0, ipx1 = px0, ipy0 = py0, ipy1 = py0;
            if (has_interior) {
                ipx0 = std::max(px0, int(std::ceil((mid_x - (half_w - inset)) * scale - 0.5f)));
                ipx1 = std::min(px1, int(std::floor((mid_x + (half_w - inset)) * scale - 0.5f)) + 1);
                ipy0 = std::max(py0, int(std::ceil((mid_y - (half_h - inset)) * scale - 0.5f)));
                ipy1 = std::min(py1, int(std::floor((mid_y + (half_h - inset)) * scale - 0.5f)) + 1);
            }
            for (int y = py0; y < py1; ++y) {
                const float ly = (float(y) + 0.5f) * inv_scale;
                uint8_t* row = out.rgba.data() + size_t(y) * size_t(width) * 4u;
                const bool y_interior = has_interior && y >= ipy0 && y < ipy1;
                float lx = (float(px0) + 0.5f) * inv_scale;
                for (int x = px0; x < px1; ++x, lx += inv_scale) {
                    uint8_t* px_out = row + size_t(x) * 4u;
                    if (y_interior && x >= ipx0 && x < ipx1) {
                        if (fill_opaque) px_out[0] = uint8_t(fill_word & 0xFFu),
                                         px_out[1] = uint8_t((fill_word >> 8) & 0xFFu),
                                         px_out[2] = uint8_t((fill_word >> 16) & 0xFFu),
                                         px_out[3] = 255;
                        else
                            blend_premultiplied(px_out, cr, cg, cb, ca);
                        continue;
                    }
                    const float d = rounded_box_distance(
                        lx - mid_x, ly - mid_y, half_w, half_h, inst.radius[0],
                        inst.radius[1], inst.radius[2], inst.radius[3]);
                    const float body = 1.0f - smoothstepf(-aa, aa, d);
                    const float inner =
                        border > 0.0f
                            ? 1.0f - smoothstepf(-border - aa, -border + aa, d)
                            : body;
                    const float ring = std::clamp(body - inner, 0.0f, 1.0f);
                    const float fill = std::max(inner, 0.0f);
                    const float sr = cr * fill + br * ring;
                    const float sg = cg * fill + bg * ring;
                    const float sb = cb * fill + bb * ring;
                    const float sa = std::clamp(ca * fill + ba * ring, 0.0f, 1.0f);
                    blend_premultiplied(px_out, std::min(sr, sa), std::min(sg, sa),
                                        std::min(sb, sa), sa);
                }
            }
        }
    };

    const auto draw_glyphs = [&](const std::vector<GlyphInstance>& glyphs) {
        for (const GlyphInstance& inst : glyphs) {
            const float rx = inst.rect[0], ry = inst.rect[1];
            const float rw = inst.rect[2], rh = inst.rect[3];
            if (rw <= 0.0f || rh <= 0.0f) continue;
            const bool has_clip = inst.clip[2] > 0.0f && inst.clip[3] > 0.0f;
            float cx0 = rx, cy0 = ry, cx1 = rx + rw, cy1 = ry + rh;
            if (has_clip) {
                cx0 = std::max(cx0, inst.clip[0]);
                cy0 = std::max(cy0, inst.clip[1]);
                cx1 = std::min(cx1, inst.clip[0] + inst.clip[2]);
                cy1 = std::min(cy1, inst.clip[1] + inst.clip[3]);
            }
            if (cx1 <= cx0 || cy1 <= cy0) continue;
            const int px0 = std::max(0, int(std::ceil(cx0 * scale - 0.5f)));
            const int py0 = std::max(0, int(std::ceil(cy0 * scale - 0.5f)));
            const int px1 = std::min(width, int(std::ceil(cx1 * scale - 0.5f)));
            const int py1 = std::min(height, int(std::ceil(cy1 * scale - 0.5f)));
            if (px1 <= px0 || py1 <= py0) continue;
            const float fill_r = inst.color[0], fill_g = inst.color[1],
                        fill_b = inst.color[2], fill_a = inst.color[3];
            const bool color_glyph = inst.params[0] > 0.5f;
            const float brightness = 0.30f * fill_r + 0.59f * fill_g + 0.11f * fill_b;
            const float contrast_k = std::clamp(4.0f * (0.75f - brightness), 0.0f, 1.0f);
            const float inv_w = 1.0f / rw;
            const float inv_h = 1.0f / rh;
            for (int y = py0; y < py1; ++y) {
                const float ly = (float(y) + 0.5f) * inv_scale;
                const float v = (ly - ry) * inv_h;
                uint8_t* row = out.rgba.data() + size_t(y) * size_t(width) * 4u;
                float lx = (float(px0) + 0.5f) * inv_scale;
                for (int x = px0; x < px1; ++x, lx += inv_scale) {
                    const float u = (lx - rx) * inv_w;
                    const float su = inst.uv[0] + (inst.uv[2] - inst.uv[0]) * u;
                    const float sv = inst.uv[1] + (inst.uv[3] - inst.uv[1]) * v;
                    float mask[4] = {0, 0, 0, 0};
                    if (!m_atlas.sample_linear(su, sv, mask)) continue;
                    uint8_t* px_out = row + size_t(x) * 4u;
                    if (color_glyph) {
                        blend_premultiplied(px_out, mask[0] * fill_a,
                                            mask[1] * fill_a, mask[2] * fill_a,
                                            mask[3] * fill_a);
                        continue;
                    }
                    const float cov_r = mask[0], cov_g = mask[1], cov_b = mask[2];
                    const float alpha = std::max(cov_r, std::max(cov_g, cov_b));
                    if (alpha <= 0.0f) continue;
                    const float enhanced = alpha * (contrast_k + 1.0f) /
                                           (alpha * contrast_k + 1.0f);
                    const float brightness_adjustment = 0.14805f * brightness - 0.89468f;
                    const float correction =
                        brightness_adjustment * alpha + (1.47588f * brightness - 0.32467f);
                    const float corrected =
                        enhanced + enhanced * (1.0f - enhanced) * correction;
                    const float ratio = corrected / alpha;
                    const float sr = fill_r * cov_r * ratio;
                    const float sg = fill_g * cov_g * ratio;
                    const float sb = fill_b * cov_b * ratio;
                    const float sa = fill_a * corrected;
                    blend_premultiplied(px_out, sr, sg, sb, sa);
                }
            }
        }
    };

    const auto rect_t0 = std::chrono::steady_clock::now();
    draw_rects(m_rects);
    stamp("base_rects", rect_t0);
    const auto glyph_t0 = std::chrono::steady_clock::now();
    draw_glyphs(m_glyphs);
    stamp("base_glyphs", glyph_t0);
    std::vector<size_t> order(m_layers.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return m_layers[a].index < m_layers[b].index;
    });
    for (const size_t idx : order) {
        const Layer& layer = m_layers[idx];
        if (layer.rects.empty() && layer.glyphs.empty()) continue;
        const auto layer_t0 = std::chrono::steady_clock::now();
        draw_rects(layer.rects);
        stamp("layer_rects", layer_t0);
        const auto lg_t0 = std::chrono::steady_clock::now();
        draw_glyphs(layer.glyphs);
        stamp("layer_glyphs", lg_t0);
    }
    const auto raster_end = std::chrono::steady_clock::now();
    out.raster_ms = std::chrono::duration<double, std::milli>(raster_end - raster_begin).count();
    return true;
}

} // namespace bamboo::render
