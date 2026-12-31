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

#include <bamboo/embedded_c.h>

#include <bamboo/bamboo.hpp>
#include <bamboo/core/embedded.hpp>

#include <cstring>
#include <climits>
#include <memory>
#include <string>

namespace {

struct EmbeddedHandle {
    std::unique_ptr<bamboo::Embedded> impl;
};

bamboo::Ui* asUi(BambooUi* ui) {
    return reinterpret_cast<bamboo::Ui*>(ui);
}

bamboo::Element* asElement(BambooElement* element) {
    return reinterpret_cast<bamboo::Element*>(element);
}

EmbeddedHandle* handleOf(BambooEmbedded* handle) {
    return reinterpret_cast<EmbeddedHandle*>(handle);
}

} // namespace

extern "C" {

BambooEmbedded* bamboo_embedded_create(BambooBuildFn build, void* userdata) {
    if (!build) return nullptr;

    auto fn = [build, userdata](bamboo::Ui& ui) {
        BambooElement* raw = build(reinterpret_cast<BambooUi*>(&ui), userdata);
        if (!raw) return bamboo::Element{};
        bamboo::Element result = *asElement(raw);
        delete asElement(raw);
        return result;
    };

    auto embedded = bamboo::Embedded::offscreen(bamboo::Theme::dark(), fn);
    if (!embedded) return nullptr;
    return reinterpret_cast<BambooEmbedded*>(new EmbeddedHandle{std::move(embedded)});
}

int bamboo_embedded_render(BambooEmbedded* handle, int w, int h,
                           uint8_t* rgba, int* out_stride) {
    return bamboo_embedded_render_with_capacity(handle, w, h, rgba, SIZE_MAX, out_stride);
}

int bamboo_embedded_render_with_capacity(BambooEmbedded* handle, int w, int h,
                                         uint8_t* rgba, size_t rgba_capacity,
                                         int* out_stride) {
    if (!handle || !rgba || w <= 0 || h <= 0) return 0;
    if (static_cast<size_t>(w) > SIZE_MAX / 4) return 0;
    const size_t row_bytes = static_cast<size_t>(w) * 4;
    if (row_bytes > static_cast<size_t>(INT_MAX)) return 0;
    if (row_bytes > SIZE_MAX / static_cast<size_t>(h) ||
        rgba_capacity < row_bytes * static_cast<size_t>(h)) return 0;
    const std::vector<uint8_t> pixels = handleOf(handle)->impl->render(w, h);
    if (pixels.size() != row_bytes * static_cast<size_t>(h)) return 0;
    std::memcpy(rgba, pixels.data(), pixels.size());
    if (out_stride) *out_stride = static_cast<int>(row_bytes);
    return 1;
}

void bamboo_embedded_pointer(BambooEmbedded* handle, float x, float y) {
    if (handle) handleOf(handle)->impl->set_pointer(x, y);
}

void bamboo_embedded_mouse(BambooEmbedded* handle, int down) {
    if (handle) handleOf(handle)->impl->set_mouse_down(down != 0);
}

void bamboo_embedded_destroy(BambooEmbedded* handle) {
    delete handleOf(handle);
}

BambooElement* bamboo_element_new(void) {
    return reinterpret_cast<BambooElement*>(new bamboo::Element());
}

void bamboo_element_destroy(BambooElement* element) {
    delete asElement(element);
}

void bamboo_element_set_text(BambooElement* element, BambooUi* ui,
                             const char* value, float size) {
    if (!element || !ui || !value) return;
    *asElement(element) = asUi(ui)->components().create(
        "text", *asUi(ui),
        bamboo::Props{}.set("value", std::string(value)).set("size", size));
}

void bamboo_element_add_child(BambooElement* parent, BambooElement* child) {
    if (!parent || !child || parent == child) return;
    asElement(parent)->child(*asElement(child));
    delete asElement(child);
}

} // extern "C"
