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

#include <bamboo/canvas/Canvas2D.hpp>

#include "text/text_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace bamboo::canvas {

namespace {

CanvasRect intersect_rect(const CanvasRect& a, const CanvasRect& b) {
    const float x0 = std::max(a.x, b.x);
    const float y0 = std::max(a.y, b.y);
    const float x1 = std::min(a.x + a.w, b.x + b.w);
    const float y1 = std::min(a.y + a.h, b.y + b.h);
    return {x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
}

std::vector<CanvasPoint> rounded_rect_points(float x, float y, float w, float h, float r) {
    std::vector<CanvasPoint> pts;
    const float radius = std::max(0.0f, std::min(r, std::min(w, h) * 0.5f));
    const int seg = 6;
    auto arc = [&](float cx, float cy, float a0, float a1) {
        for (int i = 0; i <= seg; ++i) {
            const float t = float(i) / float(seg);
            const float a = a0 + (a1 - a0) * t;
            pts.push_back({cx + std::cos(a) * radius, cy + std::sin(a) * radius});
        }
    };
    if (radius <= 0.0f) {
        return {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
    }
    arc(x + w - radius, y + radius, -1.5707963f, 0.0f);
    arc(x + w - radius, y + h - radius, 0.0f, 1.5707963f);
    arc(x + radius, y + h - radius, 1.5707963f, 3.1415926f);
    arc(x + radius, y + radius, 3.1415926f, 4.7123889f);
    return pts;
}

std::vector<CanvasPoint> ellipse_points(float cx, float cy, float rx, float ry) {
    const int segments = 48;
    std::vector<CanvasPoint> pts;
    pts.reserve(size_t(segments));
    for (int i = 0; i < segments; ++i) {
        const float a = float(i) / float(segments) * 6.2831853f;
        pts.push_back({cx + std::cos(a) * rx, cy + std::sin(a) * ry});
    }
    return pts;
}

uint64_t hash_mix(uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    return h;
}

} // namespace

Canvas2D::Canvas2D() {
    m_state.fill = Paint::solid(colors::white);
    m_state.stroke = Paint::solid(colors::white);
}

uint64_t Canvas2D::content_signature(double now_seconds) const {
    uint64_t h = 1469598103934665603ull;
    h = hash_mix(h, m_revision);
    h = hash_mix(h, uint64_t(m_primitives.size()));
    if (animated() && m_paint_hz > 0.0f) {
        h = hash_mix(h, uint64_t(std::floor(std::max(0.0, now_seconds) * double(m_paint_hz))));
    }
    return h;
}

bool Canvas2D::animated() const {
    return m_paint_hz > 0.0f && !m_paused && bool(m_frame_callback);
}

void Canvas2D::prepare(double now_seconds) const {
    if (!animated()) return;
    const double tick = std::floor(std::max(0.0, now_seconds) * double(m_paint_hz));
    if (tick == m_last_tick) return;
    m_last_tick = tick;
    const double local = tick / double(m_paint_hz);
    if (m_frame_callback) m_frame_callback(const_cast<Canvas2D&>(*this), local);
}

void Canvas2D::clear() {
    m_primitives.clear();
    m_path.clear();
    ++m_revision;
}

void Canvas2D::request_redraw() { ++m_revision; }

void Canvas2D::set_paint_hz(float hz) {
    m_paint_hz = std::max(0.0f, hz);
    m_last_tick = -1.0;
    ++m_revision;
}

void Canvas2D::set_animation_callback(std::function<void(Canvas2D&, double)> callback) {
    m_frame_callback = std::move(callback);
    m_last_tick = -1.0;
    ++m_revision;
}

void Canvas2D::set_paused(bool paused) {
    if (m_paused == paused) return;
    m_paused = paused;
    ++m_revision;
}

CanvasPoint Canvas2D::transform_point(float x, float y) const {
    return {m_state.a * x + m_state.c * y + m_state.e,
            m_state.b * x + m_state.d * y + m_state.f};
}

CanvasPoint Canvas2D::transform_vector(float x, float y) const {
    return {m_state.a * x + m_state.c * y, m_state.b * x + m_state.d * y};
}

float Canvas2D::transform_scale() const {
    const float det = std::fabs(m_state.a * m_state.d - m_state.b * m_state.c);
    return det > 1e-8f ? std::sqrt(det) : 1.0f;
}

void Canvas2D::transform_rect(float x, float y, float w, float h, CanvasRect& out,
                              bool& axis_aligned) const {
    axis_aligned = std::fabs(m_state.b) <= 1e-6f && std::fabs(m_state.c) <= 1e-6f;
    const CanvasPoint p0 = transform_point(x, y);
    const CanvasPoint p1 = transform_point(x + w, y);
    const CanvasPoint p2 = transform_point(x + w, y + h);
    const CanvasPoint p3 = transform_point(x, y + h);
    const float minx = std::min(std::min(p0.x, p1.x), std::min(p2.x, p3.x));
    const float maxx = std::max(std::max(p0.x, p1.x), std::max(p2.x, p3.x));
    const float miny = std::min(std::min(p0.y, p1.y), std::min(p2.y, p3.y));
    const float maxy = std::max(std::max(p0.y, p1.y), std::max(p2.y, p3.y));
    out = {minx, miny, maxx - minx, maxy - miny};
}

void Canvas2D::transform_paint(Paint& paint) const {
    if (paint.kind == PaintKind::Solid || paint.kind == PaintKind::None) return;
    const float s = transform_scale();
    if (paint.gradient.kind == Gradient::Kind::Linear) {
        const CanvasPoint p0 = transform_point(paint.gradient.x0, paint.gradient.y0);
        const CanvasPoint p1 = transform_point(paint.gradient.x1, paint.gradient.y1);
        paint.gradient.x0 = p0.x; paint.gradient.y0 = p0.y;
        paint.gradient.x1 = p1.x; paint.gradient.y1 = p1.y;
    } else {
        const CanvasPoint c = transform_point(paint.gradient.cx, paint.gradient.cy);
        paint.gradient.cx = c.x; paint.gradient.cy = c.y;
        paint.gradient.radius *= s;
        paint.gradient.r1 *= s;
        paint.gradient.r0 *= s;
    }
}

void Canvas2D::save() { m_stack.push_back(m_state); }

void Canvas2D::restore() {
    if (m_stack.empty()) return;
    m_state = m_stack.back();
    m_stack.pop_back();
}

void Canvas2D::reset_state() { m_state = State{}; m_stack.clear(); }

void Canvas2D::translate(float x, float y) {
    m_state.e += m_state.a * x + m_state.c * y;
    m_state.f += m_state.b * x + m_state.d * y;
}

void Canvas2D::scale(float sx, float sy) {
    m_state.a *= sx;
    m_state.b *= sx;
    m_state.c *= sy;
    m_state.d *= sy;
}

void Canvas2D::rotate(float radians) {
    const float c = std::cos(radians), s = std::sin(radians);
    const float a = m_state.a, b = m_state.b, cc = m_state.c, d = m_state.d;
    m_state.a = a * c + cc * s;
    m_state.b = b * c + d * s;
    m_state.c = a * -s + cc * c;
    m_state.d = b * -s + d * c;
}

void Canvas2D::set_transform(float a, float b, float c, float d, float e, float f) {
    m_state.a = a; m_state.b = b; m_state.c = c; m_state.d = d; m_state.e = e; m_state.f = f;
}

void Canvas2D::reset_transform() {
    m_state.a = 1; m_state.b = 0; m_state.c = 0; m_state.d = 1; m_state.e = 0; m_state.f = 0;
}

void Canvas2D::set_global_alpha(float alpha) {
    m_state.alpha = std::clamp(alpha, 0.0f, 1.0f);
}

void Canvas2D::set_clip_rect(float x, float y, float w, float h) {
    const CanvasPoint p0 = transform_point(x, y);
    const CanvasPoint p1 = transform_point(x + w, y);
    const CanvasPoint p2 = transform_point(x + w, y + h);
    const CanvasPoint p3 = transform_point(x, y + h);
    const float minx = std::min(std::min(p0.x, p1.x), std::min(p2.x, p3.x));
    const float maxx = std::max(std::max(p0.x, p1.x), std::max(p2.x, p3.x));
    const float miny = std::min(std::min(p0.y, p1.y), std::min(p2.y, p3.y));
    const float maxy = std::max(std::max(p0.y, p1.y), std::max(p2.y, p3.y));
    const CanvasRect next{minx, miny, maxx - minx, maxy - miny};
    m_state.clip = m_state.has_clip ? intersect_rect(m_state.clip, next) : next;
    m_state.has_clip = true;
}

void Canvas2D::reset_clip() {
    m_state.has_clip = false;
    m_state.clip = {};
}

void Canvas2D::set_fill(Paint paint) { m_state.fill = std::move(paint); }
void Canvas2D::set_stroke(Paint paint) { m_state.stroke = std::move(paint); }
void Canvas2D::set_line_width(float width) { m_state.line_width = std::max(0.0f, width); }

void Canvas2D::set_fill_linear(float x0, float y0, float x1, float y1,
                               std::vector<GradientStop> stops) {
    Paint p;
    p.kind = PaintKind::LinearGradient;
    p.gradient.kind = Gradient::Kind::Linear;
    p.gradient.x0 = x0; p.gradient.y0 = y0; p.gradient.x1 = x1; p.gradient.y1 = y1;
    p.gradient.stops = std::move(stops);
    m_state.fill = std::move(p);
}

void Canvas2D::set_fill_radial(float cx, float cy, float radius,
                               std::vector<GradientStop> stops) {
    Paint p;
    p.kind = PaintKind::RadialGradient;
    p.gradient.kind = Gradient::Kind::Radial;
    p.gradient.cx = cx; p.gradient.cy = cy;
    p.gradient.radius = radius; p.gradient.r1 = radius;
    p.gradient.stops = std::move(stops);
    m_state.fill = std::move(p);
}

void Canvas2D::set_font(float size, bool bold) {
    m_state.font_size = std::max(kCanvasMinFontSize, size);
    m_state.bold = bold;
}

void Canvas2D::set_text_align(CanvasTextAlign align) { m_state.text_align = align; }

void Canvas2D::push_primitive(Primitive prim) {
    prim.opacity = m_state.alpha;
    if (m_state.has_clip) {
        prim.has_clip = true;
        prim.clip = m_state.clip;
    }
    m_primitives.push_back(std::move(prim));
    ++m_revision;
}

void Canvas2D::finish_fill_primitive(const Primitive& prim) { push_primitive(prim); }

void Canvas2D::emit_fill_geometry(PrimitiveKind kind, float x, float y, float w, float h,
                                  float radius, std::span<const CanvasPoint> local_points,
                                  bool ellipse, float cx, float cy, float rx, float ry) {
    Paint fill = m_state.fill;
    transform_paint(fill);
    const float s = transform_scale();
    bool axis = false;
    CanvasRect out{};
    transform_rect(x, y, w, h, out, axis);
    if (ellipse) {
        const bool axis_ellipse = std::fabs(m_state.b) <= 1e-6f && std::fabs(m_state.c) <= 1e-6f;
        if (axis_ellipse) {
            Primitive p;
            p.kind = PrimitiveKind::Ellipse;
            p.rect = out;
            p.has_fill = fill.kind != PaintKind::None;
            p.fill = fill;
            push_primitive(std::move(p));
            return;
        }
        std::vector<CanvasPoint> pts = ellipse_points(cx, cy, rx, ry);
        for (CanvasPoint& pt : pts) pt = transform_point(pt.x, pt.y);
        Primitive p;
        p.kind = PrimitiveKind::Polygon;
        p.points = std::move(pts);
        p.has_fill = fill.kind != PaintKind::None;
        p.fill = fill;
        push_primitive(std::move(p));
        return;
    }
    if (kind == PrimitiveKind::Rect || kind == PrimitiveKind::RoundRect) {
        if (axis) {
            Primitive p;
            p.kind = radius > 0.0f ? PrimitiveKind::RoundRect : PrimitiveKind::Rect;
            p.rect = out;
            p.radius = radius * s;
            p.has_fill = fill.kind != PaintKind::None;
            p.fill = fill;
            push_primitive(std::move(p));
            return;
        }
        std::vector<CanvasPoint> pts =
            rounded_rect_points(x, y, w, h, kind == PrimitiveKind::RoundRect ? radius : 0.0f);
        for (CanvasPoint& pt : pts) pt = transform_point(pt.x, pt.y);
        Primitive p;
        p.kind = PrimitiveKind::Polygon;
        p.points = std::move(pts);
        p.has_fill = fill.kind != PaintKind::None;
        p.fill = fill;
        push_primitive(std::move(p));
        return;
    }
    if (!local_points.empty()) {
        std::vector<CanvasPoint> pts;
        pts.reserve(local_points.size());
        for (const CanvasPoint& pt : local_points) pts.push_back(transform_point(pt.x, pt.y));
        Primitive p;
        p.kind = PrimitiveKind::Polygon;
        p.points = std::move(pts);
        p.has_fill = fill.kind != PaintKind::None;
        p.fill = fill;
        push_primitive(std::move(p));
    }
}

void Canvas2D::fill_rect(float x, float y, float w, float h) {
    emit_fill_geometry(PrimitiveKind::Rect, x, y, w, h, 0.0f, {}, false, 0, 0, 0, 0);
}

void Canvas2D::fill_round_rect(float x, float y, float w, float h, float radius) {
    emit_fill_geometry(PrimitiveKind::RoundRect, x, y, w, h, radius, {}, false, 0, 0, 0, 0);
}

void Canvas2D::stroke_rect(float x, float y, float w, float h, float radius) {
    Paint stroke = m_state.stroke;
    transform_paint(stroke);
    const float sw = m_state.line_width * transform_scale();
    bool axis = false;
    CanvasRect out{};
    transform_rect(x, y, w, h, out, axis);
    if (axis && stroke.kind == PaintKind::Solid) {
        Primitive p;
        p.kind = radius > 0.0f ? PrimitiveKind::RoundRect : PrimitiveKind::Rect;
        p.rect = out;
        p.radius = radius * transform_scale();
        p.has_stroke = true;
        p.stroke = stroke;
        p.stroke_width = sw;
        push_primitive(std::move(p));
        return;
    }
    std::vector<CanvasPoint> pts = rounded_rect_points(x, y, w, h, radius);
    Primitive p;
    p.kind = PrimitiveKind::Polyline;
    for (CanvasPoint& pt : pts) pt = transform_point(pt.x, pt.y);
    p.points = std::move(pts);
    p.closed = true;
    p.has_stroke = true;
    p.stroke = stroke;
    p.stroke_width = sw;
    push_primitive(std::move(p));
}

void Canvas2D::fill_circle(float cx, float cy, float radius) {
    fill_ellipse(cx, cy, radius, radius);
}

void Canvas2D::stroke_circle(float cx, float cy, float radius) {
    stroke_ellipse(cx, cy, radius, radius);
}

void Canvas2D::fill_ellipse(float cx, float cy, float rx, float ry) {
    emit_fill_geometry(PrimitiveKind::Ellipse, cx - rx, cy - ry, rx * 2.0f, ry * 2.0f, 0.0f, {},
                       true, cx, cy, rx, ry);
}

void Canvas2D::stroke_ellipse(float cx, float cy, float rx, float ry) {
    Paint stroke = m_state.stroke;
    transform_paint(stroke);
    const float sw = m_state.line_width * transform_scale();
    const bool axis = std::fabs(m_state.b) <= 1e-6f && std::fabs(m_state.c) <= 1e-6f;
    if (axis && stroke.kind == PaintKind::Solid) {
        const CanvasPoint c = transform_point(cx, cy);
        const CanvasPoint ex = transform_vector(rx, 0.0f);
        const CanvasPoint ey = transform_vector(0.0f, ry);
        Primitive p;
        p.kind = PrimitiveKind::Ellipse;
        p.rect = {c.x - std::fabs(ex.x), c.y - std::fabs(ey.y),
                  std::fabs(ex.x) * 2.0f, std::fabs(ey.y) * 2.0f};
        p.has_stroke = true;
        p.stroke = stroke;
        p.stroke_width = sw;
        push_primitive(std::move(p));
        return;
    }
    std::vector<CanvasPoint> pts = ellipse_points(cx, cy, rx, ry);
    Primitive p;
    p.kind = PrimitiveKind::Polyline;
    for (CanvasPoint& pt : pts) pt = transform_point(pt.x, pt.y);
    p.points = std::move(pts);
    p.closed = true;
    p.has_stroke = true;
    p.stroke = stroke;
    p.stroke_width = sw;
    push_primitive(std::move(p));
}

void Canvas2D::draw_line(float x0, float y0, float x1, float y1) {
    const CanvasPoint a = transform_point(x0, y0);
    const CanvasPoint b = transform_point(x1, y1);
    Paint stroke = m_state.stroke;
    transform_paint(stroke);
    Primitive p;
    p.kind = PrimitiveKind::Line;
    p.x0 = a.x; p.y0 = a.y; p.x1 = b.x; p.y1 = b.y;
    p.has_stroke = true;
    p.stroke = stroke;
    p.stroke_width = m_state.line_width * transform_scale();
    push_primitive(std::move(p));
}

void Canvas2D::fill_polygon(std::span<const CanvasPoint> points) {
    if (points.size() < 3) return;
    Paint fill = m_state.fill;
    transform_paint(fill);
    Primitive p;
    p.kind = PrimitiveKind::Polygon;
    p.points.reserve(points.size());
    for (const CanvasPoint& pt : points) p.points.push_back(transform_point(pt.x, pt.y));
    p.has_fill = fill.kind != PaintKind::None;
    p.fill = fill;
    push_primitive(std::move(p));
}

void Canvas2D::stroke_polygon(std::span<const CanvasPoint> points, bool closed) {
    if (points.size() < 2) return;
    Paint stroke = m_state.stroke;
    transform_paint(stroke);
    Primitive p;
    p.kind = PrimitiveKind::Polyline;
    p.points.reserve(points.size());
    for (const CanvasPoint& pt : points) p.points.push_back(transform_point(pt.x, pt.y));
    p.closed = closed;
    p.has_stroke = true;
    p.stroke = stroke;
    p.stroke_width = m_state.line_width * transform_scale();
    push_primitive(std::move(p));
}

void Canvas2D::begin_path() { m_path.clear(); }

void Canvas2D::move_to(float x, float y) {
    m_path.push_back(SubPath{});
    m_path.back().points.push_back(transform_point(x, y));
}

void Canvas2D::line_to(float x, float y) {
    if (m_path.empty()) move_to(x, y);
    else m_path.back().points.push_back(transform_point(x, y));
}

void Canvas2D::quadratic_to(float cx, float cy, float x, float y) {
    if (m_path.empty()) move_to(x, y);
    SubPath& path = m_path.back();
    const CanvasPoint p0 = path.points.back();
    const CanvasPoint c = transform_point(cx, cy);
    const CanvasPoint p1 = transform_point(x, y);
    constexpr int kSegments = 14;
    for (int i = 1; i <= kSegments; ++i) {
        const float t = float(i) / float(kSegments);
        const float u = 1.0f - t;
        path.points.push_back({u * u * p0.x + 2.0f * u * t * c.x + t * t * p1.x,
                               u * u * p0.y + 2.0f * u * t * c.y + t * t * p1.y});
    }
}

void Canvas2D::cubic_to(float c1x, float c1y, float c2x, float c2y, float x, float y) {
    if (m_path.empty()) move_to(x, y);
    SubPath& path = m_path.back();
    const CanvasPoint p0 = path.points.back();
    const CanvasPoint c1 = transform_point(c1x, c1y);
    const CanvasPoint c2 = transform_point(c2x, c2y);
    const CanvasPoint p1 = transform_point(x, y);
    constexpr int kSegments = 20;
    for (int i = 1; i <= kSegments; ++i) {
        const float t = float(i) / float(kSegments);
        const float u = 1.0f - t;
        const float b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
        path.points.push_back({b0 * p0.x + b1 * c1.x + b2 * c2.x + b3 * p1.x,
                               b0 * p0.y + b1 * c1.y + b2 * c2.y + b3 * p1.y});
    }
}

void Canvas2D::arc(float cx, float cy, float radius, float start_rad, float end_rad, bool ccw) {
    float sweep = end_rad - start_rad;
    if (ccw) {
        while (sweep > 0.0f) sweep -= 6.2831853f;
    } else {
        while (sweep < 0.0f) sweep += 6.2831853f;
    }
    const int segments = std::max(2, int(std::ceil(std::fabs(sweep) / 6.2831853f * 64.0f)));
    if (m_path.empty()) m_path.push_back(SubPath{});
    SubPath& path = m_path.back();
    for (int i = 0; i <= segments; ++i) {
        const float t = float(i) / float(segments);
        const float a = start_rad + sweep * t;
        path.points.push_back(transform_point(cx + std::cos(a) * radius,
                                              cy + std::sin(a) * radius));
    }
}

void Canvas2D::close_path() {
    if (!m_path.empty()) m_path.back().closed = true;
}

void Canvas2D::rect_path(float x, float y, float w, float h) {
    const CanvasPoint p0 = transform_point(x, y);
    const CanvasPoint p1 = transform_point(x + w, y);
    const CanvasPoint p2 = transform_point(x + w, y + h);
    const CanvasPoint p3 = transform_point(x, y + h);
    SubPath sp;
    sp.points = {p0, p1, p2, p3};
    sp.closed = true;
    m_path.push_back(std::move(sp));
}

void Canvas2D::round_rect_path(float x, float y, float w, float h, float radius) {
    const std::vector<CanvasPoint> local = rounded_rect_points(x, y, w, h, radius);
    SubPath sp;
    sp.points.reserve(local.size());
    for (const CanvasPoint& pt : local) sp.points.push_back(transform_point(pt.x, pt.y));
    sp.closed = true;
    m_path.push_back(std::move(sp));
}

void Canvas2D::circle_path(float cx, float cy, float radius) {
    arc(cx, cy, radius, 0.0f, 6.2831853f, false);
    close_path();
}

void Canvas2D::fill() { emit_path_fill_or_stroke(true, false); }
void Canvas2D::stroke() { emit_path_fill_or_stroke(false, true); }

void Canvas2D::emit_path_fill_or_stroke(bool do_fill, bool do_stroke) {
    if (do_fill) {
        Paint fill = m_state.fill;
        transform_paint(fill);
        if (fill.kind == PaintKind::None) return;
        for (const SubPath& sp : m_path) {
            if (sp.points.size() < 3) continue;
            Primitive p;
            p.kind = PrimitiveKind::Polygon;
            p.points = sp.points;
            p.has_fill = true;
            p.fill = fill;
            push_primitive(std::move(p));
        }
    }
    if (do_stroke) {
        Paint stroke = m_state.stroke;
        transform_paint(stroke);
        if (stroke.kind == PaintKind::None) return;
        const float sw = m_state.line_width * transform_scale();
        for (const SubPath& sp : m_path) {
            if (sp.points.size() < 2) continue;
            Primitive p;
            p.kind = PrimitiveKind::Polyline;
            p.points = sp.points;
            p.closed = sp.closed;
            p.has_stroke = true;
            p.stroke = stroke;
            p.stroke_width = sw;
            push_primitive(std::move(p));
        }
    }
}

void Canvas2D::fill_text(std::string_view text, float x, float y) {
    if (text.empty()) return;
    const CanvasPoint p = transform_point(x, y);
    const float size = m_state.font_size * transform_scale();
    if (size <= 0.01f) return;
    Paint fill = m_state.fill;
    if (fill.kind == PaintKind::LinearGradient || fill.kind == PaintKind::RadialGradient) {
        fill = Paint::solid(sample_paint(fill, x, y));
    }
    Primitive prim;
    prim.kind = PrimitiveKind::Text;
    prim.text = std::string(text);
    prim.x0 = p.x;
    prim.y0 = p.y;
    prim.font_size = size;
    prim.bold = m_state.bold;
    prim.text_align = m_state.text_align;
    prim.has_fill = true;
    prim.fill = fill;
    push_primitive(std::move(prim));
}

float Canvas2D::measure_text(std::string_view text) const {
    if (text.empty()) return 0.0f;
    const txt::FontId font = txt::default_font();
    const float weight = m_state.bold ? 700.0f : 400.0f;
    const txt::ShapedRun run = txt::shape(font, m_state.font_size, text, weight);
    return run.width;
}

void Canvas2D::draw_image(std::string path, float x, float y, float w, float h) {
    bool axis = false;
    CanvasRect out{};
    transform_rect(x, y, w, h, out, axis);
    Primitive p;
    p.kind = PrimitiveKind::Image;
    p.image_path = std::move(path);
    p.image_dst = out;
    push_primitive(std::move(p));
}

void Canvas2D::draw_image_rgba(std::string key, std::shared_ptr<const std::vector<uint8_t>> rgba,
                               int width, int height, uint64_t generation, float x, float y,
                               float w, float h) {
    bool axis = false;
    CanvasRect out{};
    transform_rect(x, y, w, h, out, axis);
    Primitive p;
    p.kind = PrimitiveKind::Image;
    p.image_key = std::move(key);
    p.image_rgba = std::move(rgba);
    p.image_width = width;
    p.image_height = height;
    p.image_generation = generation;
    p.image_dst = out;
    push_primitive(std::move(p));
}

Color Canvas2D::sample_paint(const Paint& paint, float x, float y) {
    if (paint.kind == PaintKind::None) return colors::transparent;
    if (paint.kind == PaintKind::Solid) return paint.color;
    const Gradient& g = paint.gradient;
    if (g.stops.empty()) return paint.color;
    float t = 0.0f;
    if (g.kind == Gradient::Kind::Linear) {
        const float dx = g.x1 - g.x0, dy = g.y1 - g.y0;
        const float len2 = dx * dx + dy * dy;
        t = len2 > 1e-8f ? ((x - g.x0) * dx + (y - g.y0) * dy) / len2 : 0.0f;
    } else {
        const float radius = std::max(1e-4f, g.radius > 0.0f ? g.radius : g.r1);
        t = std::hypot(x - g.cx, y - g.cy) / radius;
    }
    t = std::clamp(t, 0.0f, 1.0f);
    if (g.stops.size() == 1 || t <= g.stops.front().offset) return g.stops.front().color;
    for (size_t i = 0; i + 1 < g.stops.size(); ++i) {
        const GradientStop& a = g.stops[i];
        const GradientStop& b = g.stops[i + 1];
        if (t <= b.offset || i + 2 == g.stops.size()) {
            const float span = b.offset - a.offset;
            const float k = span > 1e-6f ? std::clamp((t - a.offset) / span, 0.0f, 1.0f)
                                         : 1.0f;
            return mix(a.color, b.color, k);
        }
    }
    return g.stops.back().color;
}

} // namespace bamboo::canvas
