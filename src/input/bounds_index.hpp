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

#pragma once
#include <bamboo/core/frame.hpp>
#include <cstdint>
#include <vector>

namespace bamboo::input {

// Per-frame subtree bounds: the union of every rect in a subtree, including
// absolutely positioned descendants that escape their parents. Hit-testing
// walks the tree top-down; when a subtree's bounds miss the pointer nothing
// inside it can contain a hit, so the whole branch is skipped instead of
// visited. Rebuilt only when the frame or its layout actually changes.
class BoundsIndex {
public:
    void ensure(const Frame& frame);
    [[nodiscard]] bool contains(NodeId id, float x, float y) const {
        return id < m_bounds.size() && m_bounds[id].contains(x, y);
    }
    // Bounds of absolutely positioned descendants only (menus hanging
    // below a short row). Hit-testing may descend into a flow child when
    // the point lands in this set even if the child box itself misses it.
    [[nodiscard]] bool absolute_contains(NodeId id, float x, float y) const;

private:
    const Frame* m_frame = nullptr;
    uint32_t m_generation = 0xFFFFFFFFu;
    uint32_t m_layout_epoch = 0xFFFFFFFFu;
    uint32_t m_node_count = 0xFFFFFFFFu;
    std::vector<Rect> m_bounds;
    std::vector<Rect> m_absolute_bounds;
};

} // namespace bamboo::input
