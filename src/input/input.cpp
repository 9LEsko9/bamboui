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

#include "input.hpp"
#include "bounds_index.hpp"
#include <bamboo/ui/scroll.hpp>

#include <bamboo/core/dragdrop.hpp>
#include <bamboo/core/log.hpp>

#include "../core/open_url.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace bamboo::input {

namespace {

// One index per process: the frame object and its geometry epochs are checked
// on every query.
BoundsIndex& bounds_index() {
    static BoundsIndex index;
    return index;
}

// Siblings are hit from the top of the stack down: the highest paint index
// wins, and equal indexes keep reverse tree order.
template <class T, class Fn>
T find_first(const Frame& frame, const Node& node, T miss, Fn&& query) {
    T found = miss;
    bool layered = false;
    for (const NodeId child : node.children) {
        if (frame.node(child).style.index != 0) {
            layered = true;
            break;
        }
    }
    auto visit = [&](NodeId child) {
        if (found == miss) found = query(child);
    };
    if (!layered) {
        for (auto it = node.children.rbegin(); it != node.children.rend(); ++it) {
            visit(*it);
        }
        return found;
    }
    std::vector<NodeId> ordered = node.children;
    std::stable_sort(ordered.begin(), ordered.end(), [&frame](NodeId a, NodeId b) {
        return frame.node(a).style.index < frame.node(b).style.index;
    });
    for (auto it = ordered.rbegin(); it != ordered.rend(); ++it) visit(*it);
    return found;
}

// An absolutely positioned child escapes its parent's box: that is how a menu
// hangs below its trigger. Flow children stay inside the box they were laid
// out in, so scrolled-out content is not clickable.
bool reachable(const Frame& frame, NodeId child, bool contains, float x, float y) {
    if (contains) return true;
    if (frame.node(child).style.position == PositionMode::Absolute) return true;
    // A flow child still hosts absolutely positioned descendants (a menu
    // hanging below a short row): descend when they cover the point.
    return bounds_index().absolute_contains(child, x, y);
}

// Effective paint layer, matching the renderer's nested stacking-context rule.
int effective_layer(const Frame& frame, NodeId id) {
    std::vector<NodeId> path;
    for (NodeId cur = id; cur != kInvalidNode; cur = frame.node(cur).parent) {
        path.push_back(cur);
    }
    int layer = 0;
    bool layered = false;
    for (auto it = path.rbegin(); it != path.rend(); ++it) {
        const int index = frame.node(*it).style.index;
        if (index != 0 && (!layered || index >= layer)) {
            layer = index;
            layered = true;
        }
    }
    return layer;
}

// True if any node assigned to `layer` contains (x,y). Used to block input
// from falling through to lower layers when an overlay covers the point, even
// if that overlay node is not itself hoverable/clickable.
bool layer_contains_point(const Frame& frame, int layer, float x, float y) {
    for (NodeId id = 0; id < frame.node_count(); ++id) {
        const Node& n = frame.node(id);
        if (effective_layer(frame, id) != layer) continue;
        if (id == frame.root()) continue;
        if (n.pointer_events_none) continue;
        if (n.rect.contains(x, y)) return true;
    }
    return false;
}

// Layers paint in ascending order, so the top one answers the pointer first:
// an open menu sits above every base-layer row behind it, not under it.
std::vector<int> layers_desc(const Frame& frame) {
    std::vector<int> out{0};
    for (NodeId id = 0; id < frame.node_count(); ++id) {
        const int index = effective_layer(frame, id);
        if (index != 0 && std::find(out.begin(), out.end(), index) == out.end()) {
            out.push_back(index);
        }
    }
    std::sort(out.begin(), out.end(), [](int a, int b) { return a > b; });
    return out;
}

NodeId hit_test_recursive(const Frame& frame, NodeId id, float x, float y, int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome || node.pointer_events_none) return kInvalidNode;
    const bool contains = id == frame.root() || node.rect.contains(x, y);

    const NodeId hit = find_first<NodeId>(
        frame, node, kInvalidNode, [&](NodeId child) {
            if (!reachable(frame, child, contains, x, y)) return kInvalidNode;
            return hit_test_recursive(frame, child, x, y, layer);
        });
    if (hit != kInvalidNode) return hit;
    if (!contains || node.pointer_events_none) return kInvalidNode;
    if (effective_layer(frame, id) != layer) return kInvalidNode;
    return id;
}

const LinkRegion* link_recursive(const Frame& frame, NodeId id, float x, float y,
                                 int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return nullptr;
    if (!node.rect.contains(x, y) && id != frame.root() &&
        !bounds_index().absolute_contains(id, x, y)) {
        return nullptr;
    }

    if (const LinkRegion* hit = find_first<const LinkRegion*>(
            frame, node, nullptr,
            [&](NodeId child) { return link_recursive(frame, child, x, y, layer); })) {
        return hit;
    }
    if (!node.pointer_events_none && effective_layer(frame, id) == layer) {
        for (auto it = node.links.rbegin(); it != node.links.rend(); ++it) {
            if (it->rect.contains(x, y)) return &*it;
        }
    }
    return nullptr;
}

NodeId clickable_recursive(const Frame& frame, NodeId id, float x, float y, int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome || node.pointer_events_none) return kInvalidNode;
    const bool contains = id == frame.root() || node.rect.contains(x, y);

    if (const NodeId hit = find_first<NodeId>(
            frame, node, kInvalidNode,
            [&](NodeId child) {
                if (!reachable(frame, child, contains, x, y)) return kInvalidNode;
                if (!bounds_index().contains(child, x, y)) return kInvalidNode;
                return clickable_recursive(frame, child, x, y, layer);
            });
        hit != kInvalidNode) {
        return hit;
    }
    if (!contains || node.pointer_events_none ||
        (!node.on_click && !node.motion_on_click)) {
        return kInvalidNode;
    }
    return effective_layer(frame, id) == layer ? id : kInvalidNode;
}

NodeId right_clickable_recursive(const Frame& frame, NodeId id, float x, float y,
                                  int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome || node.pointer_events_none) return kInvalidNode;
    const bool contains = id == frame.root() || node.rect.contains(x, y);

    if (const NodeId hit = find_first<NodeId>(
            frame, node, kInvalidNode,
            [&](NodeId child) {
                if (!reachable(frame, child, contains, x, y)) return kInvalidNode;
                if (!bounds_index().contains(child, x, y)) return kInvalidNode;
                return right_clickable_recursive(frame, child, x, y, layer);
            });
        hit != kInvalidNode) {
        return hit;
    }
    if (!contains || node.pointer_events_none || !node.on_right_click) return kInvalidNode;
    return effective_layer(frame, id) == layer ? id : kInvalidNode;
}

struct DragHit {
    NodeId id = kInvalidNode;
    // A node marked ignore_drag sits under the pointer: stop looking for a
    // drag source entirely, including on ancestors.
    bool blocked = false;
    bool operator==(const DragHit& other) const {
        return id == other.id && blocked == other.blocked;
    }
};

DragHit draggable_recursive(const Frame& frame, NodeId id, float x, float y, int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return {};
    const bool contains = id == frame.root() || node.rect.contains(x, y);
    if (contains && node.ignore_drag && !node.pointer_events_none &&
        effective_layer(frame, id) == layer) {
        return {kInvalidNode, true};
    }

    const DragHit hit = find_first<DragHit>(
        frame, node, DragHit{},
        [&](NodeId child) {
            if (!reachable(frame, child, contains, x, y)) return DragHit{};
            if (!bounds_index().contains(child, x, y)) return DragHit{};
            return draggable_recursive(frame, child, x, y, layer);
        });
    if (hit.blocked || hit.id != kInvalidNode) return hit;
    if (!contains || node.pointer_events_none ||
        !(node.on_drag || node.on_drag_xy)) {
        return {};
    }
    return {effective_layer(frame, id) == layer ? id : kInvalidNode, false};
}

DragHit drag_source_recursive(const Frame& frame, NodeId id, float x, float y, int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return {};
    const bool contains = id == frame.root() || node.rect.contains(x, y);
    if (contains && node.ignore_drag && !node.pointer_events_none &&
        effective_layer(frame, id) == layer) {
        return {kInvalidNode, true};
    }

    const DragHit hit = find_first<DragHit>(
        frame, node, DragHit{},
        [&](NodeId child) {
            if (!reachable(frame, child, contains, x, y)) return DragHit{};
            if (!bounds_index().contains(child, x, y)) return DragHit{};
            return drag_source_recursive(frame, child, x, y, layer);
        });
    if (hit.blocked || hit.id != kInvalidNode) return hit;
    if (!contains || node.pointer_events_none || !node.drag_item) return {};
    return {effective_layer(frame, id) == layer ? id : kInvalidNode, false};
}

NodeId drop_target_recursive(const Frame& frame, NodeId id, float x, float y, int layer,
                             std::string_view item, std::string_view group) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return kInvalidNode;
    // An item being dragged never receives itself, and its subtree travels with
    // it, so the whole branch is out of the running.
    if (dragdrop::carries(node)) return kInvalidNode;
    const bool contains = id == frame.root() || node.rect.contains(x, y);

    if (const NodeId hit = find_first<NodeId>(
            frame, node, kInvalidNode,
            [&](NodeId child) {
                if (!reachable(frame, child, contains, x, y)) return kInvalidNode;
                if (!bounds_index().contains(child, x, y)) return kInvalidNode;
                return drop_target_recursive(frame, child, x, y, layer, item, group);
            });
        hit != kInvalidNode) {
        return hit;
    }
    if (!contains || !node.drop_target) return kInvalidNode;
    if (!dragdrop::accepts(node.drop_accept, item, group)) return kInvalidNode;
    return effective_layer(frame, id) == layer ? id : kInvalidNode;
}

NodeId resize_grip_recursive(const Frame& frame, NodeId id, float x, float y, int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return kInvalidNode;
    const bool contains = id == frame.root() || node.rect.contains(x, y);

    if (const NodeId hit = find_first<NodeId>(
            frame, node, kInvalidNode,
            [&](NodeId child) {
                if (!reachable(frame, child, contains, x, y)) return kInvalidNode;
                if (!bounds_index().contains(child, x, y)) return kInvalidNode;
                return resize_grip_recursive(frame, child, x, y, layer);
            });
        hit != kInvalidNode) {
        return hit;
    }
    if (!contains || !node.resize_grip) return kInvalidNode;
    return effective_layer(frame, id) == layer ? id : kInvalidNode;
}

NodeId splitter_recursive(const Frame& frame, NodeId id, float x, float y, int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return kInvalidNode;
    Rect hit_rect = node.rect;
    if (node.splitter) {
        const float pad = 4.0f;
        if (node.split_axis == FlexDirection::Row) {
            hit_rect.x -= pad;
            hit_rect.w += pad * 2.0f;
        } else {
            hit_rect.y -= pad;
            hit_rect.h += pad * 2.0f;
        }
    }
    const bool contains = id == frame.root() || hit_rect.contains(x, y);

    if (const NodeId hit = find_first<NodeId>(
            frame, node, kInvalidNode,
            [&](NodeId child) {
                if (!reachable(frame, child, contains, x, y)) return kInvalidNode;
                if (!bounds_index().contains(child, x, y)) return kInvalidNode;
                return splitter_recursive(frame, child, x, y, layer);
            });
        hit != kInvalidNode) {
        return hit;
    }
    if (!contains || !node.splitter) return kInvalidNode;
    return effective_layer(frame, id) == layer ? id : kInvalidNode;
}

Rect scrollbar_hit_rect(const Node& node) {
    const ScrollOptions& opts = node.style.scroll;
    const float width = std::max(std::max(opts.width, opts.hover_width), 1.0f) + 4.0f;
    const Rect& track = node.scrollbar_track;
    const float x = opts.side == ScrollbarSide::Right ? track.x + track.w - width
                                                       : track.x;
    return Rect{x, track.y - 2.0f, width, track.h + 4.0f};
}

bool scrollbar_available(const Node& node) {
    if (!node.style.scroll.enabled || node.style.scroll.mode == ScrollbarMode::Hidden) {
        return false;
    }
    if (!node.scrollbar_visible && node.style.scroll.mode != ScrollbarMode::Hover) {
        return false;
    }
    // Reveal-on-hover is a paint animation, not a hit-test rule: the pointer
    // can only click the lane while it is already over the container, so the
    // lane stays interactive whenever the bar exists.
    return node.scrollbar_visible || node.scrollbar_hovered ||
           node.style.scroll.mode == ScrollbarMode::Hover;
}

// Lane a horizontal bar answers in. It spans the bar's own lane plus a couple
// of pixels, so a thin bar is still easy to grab.
Rect scrollbar_x_hit_rect(const Node& node) {
    const Rect& track = node.scrollbar_x_track;
    return Rect{track.x - 2.0f, track.y - 2.0f, track.w + 4.0f, track.h + 4.0f};
}

bool scrollbar_available_x(const Node& node) {
    const ScrollbarMode mode_x = bamboo::horizontal_scrollbar_mode(node.style.scroll);
    if (!node.style.scroll.enabled || node.style.scroll.axis == ScrollAxis::Vertical ||
        mode_x == ScrollbarMode::Hidden) {
        return false;
    }
    if (!node.scrollbar_x_visible && mode_x != ScrollbarMode::Hover) {
        return false;
    }
    return node.scrollbar_x_visible || node.scrollbar_x_hovered ||
           mode_x == ScrollbarMode::Hover;
}

NodeId scroll_recursive(const Frame& frame, NodeId id, float x, float y, int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return kInvalidNode;
    const bool contains = id == frame.root() || node.rect.contains(x, y);

    if (const NodeId hit = find_first<NodeId>(
            frame, node, kInvalidNode,
            [&](NodeId child) {
                if (!reachable(frame, child, contains, x, y)) return kInvalidNode;
                if (!bounds_index().contains(child, x, y)) return kInvalidNode;
                return scroll_recursive(frame, child, x, y, layer);
            });
        hit != kInvalidNode) {
        return hit;
    }
    if (!contains || effective_layer(frame, id) != layer) return kInvalidNode;
    if (node.style.scroll.enabled && (node.scroll_max > 0.0f || node.scroll_max_x > 0.0f)) {
        return id;
    }
    return kInvalidNode;
}

NodeId scrollbar_recursive(const Frame& frame, NodeId id, float x, float y, int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return kInvalidNode;
    const bool contains = id == frame.root() || node.rect.contains(x, y);

    if (const NodeId hit = find_first<NodeId>(
            frame, node, kInvalidNode,
            [&](NodeId child) {
                if (!reachable(frame, child, contains, x, y)) return kInvalidNode;
                if (!bounds_index().contains(child, x, y)) return kInvalidNode;
                return scrollbar_recursive(frame, child, x, y, layer);
            });
        hit != kInvalidNode) {
        return hit;
    }
    if (!contains || effective_layer(frame, id) != layer) return kInvalidNode;
    if (scrollbar_available(node) && scrollbar_hit_rect(node).contains(x, y)) return id;
    return kInvalidNode;
}

NodeId thumb_recursive(const Frame& frame, NodeId id, float x, float y, int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return kInvalidNode;
    const bool contains = id == frame.root() || node.rect.contains(x, y);

    if (const NodeId hit = find_first<NodeId>(
            frame, node, kInvalidNode,
            [&](NodeId child) {
                if (!reachable(frame, child, contains, x, y)) return kInvalidNode;
                if (!bounds_index().contains(child, x, y)) return kInvalidNode;
                return thumb_recursive(frame, child, x, y, layer);
            });
        hit != kInvalidNode) {
        return hit;
    }
    if (!contains || effective_layer(frame, id) != layer) return kInvalidNode;
    if (scrollbar_available(node)) {
        const Rect lane = scrollbar_hit_rect(node);
        const Rect thumb{lane.x, node.scrollbar_thumb.y - 2.0f, lane.w,
                         node.scrollbar_thumb.h + 4.0f};
        if (thumb.contains(x, y)) return id;
    }
    if (scrollbar_available_x(node)) {
        const Rect lane = scrollbar_x_hit_rect(node);
        const Rect thumb{node.scrollbar_x_thumb.x - 2.0f, lane.y,
                         node.scrollbar_x_thumb.w + 4.0f, lane.h};
        if (thumb.contains(x, y)) return id;
    }
    return kInvalidNode;
}

NodeId scrollbar_x_recursive(const Frame& frame, NodeId id, float x, float y, int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return kInvalidNode;
    const bool contains = id == frame.root() || node.rect.contains(x, y);

    if (const NodeId hit = find_first<NodeId>(
            frame, node, kInvalidNode,
            [&](NodeId child) {
                if (!reachable(frame, child, contains, x, y)) return kInvalidNode;
                if (!bounds_index().contains(child, x, y)) return kInvalidNode;
                return scrollbar_x_recursive(frame, child, x, y, layer);
            });
        hit != kInvalidNode) {
        return hit;
    }
    if (!contains || effective_layer(frame, id) != layer) return kInvalidNode;
    if (scrollbar_available_x(node) && scrollbar_x_hit_rect(node).contains(x, y)) return id;
    return kInvalidNode;
}

NodeId hoverable_recursive(const Frame& frame, NodeId id, float x, float y, int layer) {
    bounds_index().ensure(frame);
    const Node& node = frame.node(id);
    if (node.inspector_chrome || node.pointer_events_none) return kInvalidNode;
    const bool contains = id == frame.root() || node.rect.contains(x, y);

    if (const NodeId hit = find_first<NodeId>(
            frame, node, kInvalidNode,
            [&](NodeId child) {
                if (!reachable(frame, child, contains, x, y)) return kInvalidNode;
                if (!bounds_index().contains(child, x, y)) return kInvalidNode;
                return hoverable_recursive(frame, child, x, y, layer);
            });
        hit != kInvalidNode) {
        return hit;
    }
    if (!contains || effective_layer(frame, id) != layer) return kInvalidNode;
    // A press animation is a reaction to the pointer, not a surface the pointer
    // hovers: counting it here let invisible overlay layers (and the small
    // animated children of a control) steal the hover from the node that
    // actually declares a hover style. Press motion is driven every frame from
    // the real hover target instead.
    return (node.has_hover_style || node.motion_on_hover || node.on_hover_enter ||
            node.on_hover_leave || node.on_hover_move)
               ? id
               : kInvalidNode;
}

// A press inside any descendant counts as inside: overlay children are
// absolutely positioned, so their box can escape the overlay's own rect.
bool subtree_contains(const Frame& frame, NodeId id, float x, float y) {
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return false;
    if (node.rect.contains(x, y)) return true;
    for (const NodeId child : node.children) {
        if (subtree_contains(frame, child, x, y)) return true;
    }
    return false;
}

void collect_outside_handlers(const Frame& frame, NodeId id, float x, float y,
                              std::vector<std::function<void()>>& out) {
    const Node& node = frame.node(id);
    if (node.inspector_chrome) return;
    if (node.on_click_outside && !subtree_contains(frame, id, x, y)) {
        out.push_back(node.on_click_outside);
        if (std::getenv("BAMBOO_CLICK_TRACE")) {
            std::fprintf(stderr,
                         "[click] outside-handler node=%u rect=(%.1f,%.1f,%.1f,%.1f) key=%s comp=%s\n",
                         id, node.rect.x, node.rect.y, node.rect.w, node.rect.h,
                         node.key.c_str(), node.component.c_str());
        }
    }
    for (const NodeId child : node.children) {
        collect_outside_handlers(frame, child, x, y, out);
    }
}

} // namespace

NodeId hit_test(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        if (const NodeId hit = hit_test_recursive(frame, frame.root(), x, y, layer);
            hit != kInvalidNode) {
            return hit;
        }
        // Block fall-through when an overlay covers the point.
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

const LinkRegion* link_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return nullptr;
    // Top-down: try the layer first, then block lower layers when it covers
    // the point, matching the other layer-aware input queries.
    for (const int layer : layers_desc(frame)) {
        if (const LinkRegion* link = link_recursive(frame, frame.root(), x, y, layer)) {
            return link;
        }
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) return nullptr;
    }
    return nullptr;
}

NodeId text_at(const Frame& frame, float x, float y) {
    const NodeId id = hit_test(frame, x, y);
    if (id == kInvalidNode) return kInvalidNode;
    const Node& node = frame.node(id);
    if (node.kind != NodeKind::Text) return kInvalidNode;
    if (!node.text_selectable) return kInvalidNode;
    if (node.text.empty() && !node.editable) return kInvalidNode;
    return id;
}

NodeId draggable_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        const DragHit hit = draggable_recursive(frame, frame.root(), x, y, layer);
        if (hit.blocked) return kInvalidNode;
        if (hit.id != kInvalidNode) return hit.id;
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

NodeId drag_source_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        const DragHit hit = drag_source_recursive(frame, frame.root(), x, y, layer);
        if (hit.blocked) return kInvalidNode;
        if (hit.id != kInvalidNode) return hit.id;
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

NodeId drop_target_at(const Frame& frame, float x, float y, std::string_view item,
                      std::string_view group) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        if (const NodeId hit = drop_target_recursive(frame, frame.root(), x, y, layer, item,
                                                     group);
            hit != kInvalidNode) {
            return hit;
        }
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

NodeId resize_grip_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        if (const NodeId hit = resize_grip_recursive(frame, frame.root(), x, y, layer);
            hit != kInvalidNode) {
            return hit;
        }
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

NodeId splitter_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        if (const NodeId hit = splitter_recursive(frame, frame.root(), x, y, layer);
            hit != kInvalidNode) {
            return hit;
        }
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

NodeId scroll_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        if (const NodeId hit = scroll_recursive(frame, frame.root(), x, y, layer);
            hit != kInvalidNode) {
            return hit;
        }
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

NodeId scrollbar_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        if (const NodeId hit = scrollbar_recursive(frame, frame.root(), x, y, layer);
            hit != kInvalidNode) {
            return hit;
        }
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

NodeId scrollbar_thumb_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        if (const NodeId hit = thumb_recursive(frame, frame.root(), x, y, layer);
            hit != kInvalidNode) {
            return hit;
        }
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

NodeId scrollbar_x_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        if (const NodeId hit = scrollbar_x_recursive(frame, frame.root(), x, y, layer);
            hit != kInvalidNode) {
            return hit;
        }
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

NodeId scrollbar_x_thumb_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        const NodeId id = thumb_recursive(frame, frame.root(), x, y, layer);
        if (id == kInvalidNode) continue;
        const Node& node = frame.node(id);
        if (!scrollbar_available_x(node)) continue;
        const Rect lane = scrollbar_x_hit_rect(node);
        const Rect thumb{node.scrollbar_x_thumb.x - 2.0f, lane.y,
                         node.scrollbar_x_thumb.w + 4.0f, lane.h};
        if (thumb.contains(x, y)) return id;
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

NodeId hover_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        if (const NodeId hit = hoverable_recursive(frame, frame.root(), x, y, layer);
            hit != kInvalidNode) {
            return hit;
        }
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

NodeId clickable_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    for (const int layer : layers_desc(frame)) {
        if (const NodeId hit = clickable_recursive(frame, frame.root(), x, y, layer);
            hit != kInvalidNode) {
            return hit;
        }
        if (layer != 0 && layer_contains_point(frame, layer, x, y)) {
            return kInvalidNode;
        }
    }
    return kInvalidNode;
}

bool dispatch_click_outside(Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return false;

    std::vector<std::function<void()>> handlers;
    collect_outside_handlers(frame, frame.root(), x, y, handlers);
    // Copied first: a handler may rewind the arena by rebuilding the tree.
    for (auto& handler : handlers) handler();
    return !handlers.empty();
}

namespace {
// Normalized local coordinate for a one-axis drag surface: x left->right for
// horizontal controls, bottom->top for vertical controls. The node's rect is
// read before any callback runs because a rebuild can recycle it.
float drag_local(const Node& node, float x, float y) {
    return node.drag_vertical
               ? (node.rect.h > 0.0f
                      ? 1.0f - std::clamp((y - node.rect.y) / node.rect.h, 0.0f, 1.0f)
                      : 0.0f)
               : (node.rect.w > 0.0f
                      ? std::clamp((x - node.rect.x) / node.rect.w, 0.0f, 1.0f)
                      : 0.0f);
}
} // namespace

void dispatch_drag(Frame& frame, NodeId id, float x, float y) {
    if (id == kInvalidNode || id >= frame.node_count()) return;
    Node& node = frame.node(id);
    // 2D surfaces take both normalized axes; copying the handler first keeps
    // the call safe when it rebuilds the tree.
    if (node.on_drag_xy) {
        const float nx = node.rect.w > 0.0f
                             ? std::clamp((x - node.rect.x) / node.rect.w, 0.0f, 1.0f)
                             : 0.0f;
        const float ny = node.rect.h > 0.0f
                             ? std::clamp((y - node.rect.y) / node.rect.h, 0.0f, 1.0f)
                             : 0.0f;
        auto handler = node.on_drag_xy;
        handler(nx, ny);
        return;
    }
    if (!node.on_drag) return;
    const float local = drag_local(node, x, y);
    auto handler = node.on_drag;
    handler(local);
}

void dispatch_drag_begin(Frame& frame, NodeId id, float x, float y) {
    if (id == kInvalidNode || id >= frame.node_count()) return;
    Node& node = frame.node(id);
    if (!node.drag_hooks || !node.drag_hooks->on_drag_begin) return;
    const float local = drag_local(node, x, y);
    auto handler = node.drag_hooks->on_drag_begin;
    handler(local);
}

void dispatch_drag_end(Frame& frame, NodeId id, float x, float y) {
    if (id == kInvalidNode || id >= frame.node_count()) return;
    Node& node = frame.node(id);
    if (!node.drag_hooks || !node.drag_hooks->on_drag_end) return;
    const float local = drag_local(node, x, y);
    auto handler = node.drag_hooks->on_drag_end;
    handler(local);
}

NodeId double_clickable_at(const Frame& frame, float x, float y) {
    if (frame.root() == kInvalidNode) return kInvalidNode;
    NodeId hit = hit_test(frame, x, y);
    for (NodeId cur = hit; cur != kInvalidNode && cur < frame.node_count();
         cur = frame.node(cur).parent) {
        const Node& node = frame.node(cur);
        if (node.drag_hooks && node.drag_hooks->on_double_click) return cur;
    }
    return kInvalidNode;
}

bool dispatch_double_click(Frame& frame, float x, float y) {
    const NodeId id = double_clickable_at(frame, x, y);
    if (id == kInvalidNode) return false;
    auto handler = frame.node(id).drag_hooks->on_double_click;
    if (!handler) return false;
    handler();
    return true;
}

bool dispatch_click(Frame& frame, float x, float y) {
    // Links are per-run, so they are resolved before node-level handlers.
    if (const LinkRegion* link = link_at(frame, x, y)) {
        // Copy first: a handler may rebuild the frame and free the region.
        const std::string href = link->href;
        for (NodeId cur = link->node; cur != kInvalidNode && cur < frame.node_count();
             cur = frame.node(cur).parent) {
            if (!frame.node(cur).on_link) continue;
            auto handler = frame.node(cur).on_link;
            if (handler(href)) return true;
        }
        BAMBOO_INFO("Link: opening %s", href.c_str());
        if (platform::open_url(href)) return true;
    }

    const NodeId id = clickable_at(frame, x, y);
    if (id == kInvalidNode) return false;
    Node& node = frame.node(id);
    auto handler = node.on_click; // the handler may rebuild the frame
    const bool animated = node.motion_on_click;
    if (handler) handler();
    return handler || animated;
}

bool dispatch_right_click(Frame& frame, float x, float y) {
    for (const int layer : layers_desc(frame)) {
        const NodeId id = right_clickable_recursive(frame, frame.root(), x, y, layer);
        if (id == kInvalidNode) continue;
        Node& node = frame.node(id);
        if (!node.on_right_click) continue;
        const float local_x = x - node.rect.x;
        const float local_y = y - node.rect.y;
        auto handler = node.on_right_click; // the handler may rebuild the frame
        handler(local_x, local_y);
        return true;
    }
    return false;
}

Cursor resolve_cursor(const Frame& frame, NodeId hit, Cursor automatic) {
    if (hit == kInvalidNode || hit >= frame.node_count()) return automatic;
    Cursor forced = Cursor::Auto;
    CursorSet disabled{};
    for (NodeId cur = hit; cur != kInvalidNode; cur = frame.node(cur).parent) {
        const Node& n = frame.node(cur);
        if (forced == Cursor::Auto && n.cursor != Cursor::Auto) forced = n.cursor;
        disabled = disabled | n.cursor_disabled;
    }
    Cursor shape = forced != Cursor::Auto ? forced : automatic;
    if (shape == Cursor::Auto) shape = Cursor::Arrow;
    if (shape != Cursor::Hidden && disabled.has(shape)) shape = Cursor::Arrow;
    if (shape == Cursor::Arrow && disabled.has(Cursor::Arrow)) shape = Cursor::Hidden;
    return shape;
}

} // namespace bamboo::input
