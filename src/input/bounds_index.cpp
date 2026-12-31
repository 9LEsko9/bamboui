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

#include "bounds_index.hpp"

#include <algorithm>
#include <limits>

namespace bamboo::input {

namespace {

Rect union_rect(const Rect& a, const Rect& b) {
    const float x0 = std::min(a.x, b.x);
    const float y0 = std::min(a.y, b.y);
    const float x1 = std::max(a.x + a.w, b.x + b.w);
    const float y1 = std::max(a.y + a.h, b.y + b.h);
    return Rect{x0, y0, x1 - x0, y1 - y0};
}

Rect empty_rect() {
    const float inf = std::numeric_limits<float>::infinity();
    return Rect{inf, inf, -inf, -inf};
}

bool rect_empty(const Rect& r) { return r.w < 0.0f || r.h < 0.0f; }

// Returns the subtree bounds and fills out[id]. Also computes the union
// of the subtrees rooted at absolutely positioned descendants into
// absolute_out[id] (empty when the subtree has none).
Rect subtree_bounds(const Frame& frame, NodeId id, std::vector<Rect>& out,
                    std::vector<Rect>& absolute_out) {
    Rect bounds = frame.node(id).rect;
    bounds.x -= 4.0f;
    bounds.y -= 4.0f;
    bounds.w += 8.0f;
    bounds.h += 8.0f;
    Rect absolute_bounds = empty_rect();
    for (const NodeId child : frame.node(id).children) {
        bounds = union_rect(bounds, subtree_bounds(frame, child, out, absolute_out));
        if (!rect_empty(absolute_out[child])) {
            absolute_bounds = rect_empty(absolute_bounds)
                                    ? absolute_out[child]
                                    : union_rect(absolute_bounds, absolute_out[child]);
        }
    }
    out[id] = bounds;
    if (frame.node(id).style.position == PositionMode::Absolute) {
        absolute_bounds = rect_empty(absolute_bounds) ? bounds : union_rect(bounds, absolute_bounds);
    }
    absolute_out[id] = absolute_bounds;
    return bounds;
}

} // namespace

void BoundsIndex::ensure(const Frame& frame) {
    if (m_frame == &frame && m_generation == frame.generation() &&
        m_layout_epoch == frame.layout_epoch() &&
        m_node_count == frame.node_count()) {
        return;
    }
    m_frame = &frame;
    m_generation = frame.generation();
    m_layout_epoch = frame.layout_epoch();
    m_node_count = frame.node_count();
    m_bounds.assign(frame.node_count(), Rect{});
    m_absolute_bounds.assign(frame.node_count(), empty_rect());
    if (frame.root() != kInvalidNode) subtree_bounds(frame, frame.root(), m_bounds, m_absolute_bounds);
}

bool BoundsIndex::absolute_contains(NodeId id, float x, float y) const {
    return id < m_absolute_bounds.size() && m_absolute_bounds[id].contains(x, y);
}

} // namespace bamboo::input

