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

#include "internal.hpp"

#include <bamboo/core/log.hpp>

#include <algorithm>

#include <algorithm>
#include <cstring>

namespace bamboo::gpu {

namespace {

uint64_t vertex_format_code(VertexFormat format) {
    return uint64_t(format) + 1;
}

wgpu::VertexFormat to_wgpu(VertexFormat format) {
    switch (format) {
        case VertexFormat::Float32: return wgpu::VertexFormat::Float32;
        case VertexFormat::Float32x2: return wgpu::VertexFormat::Float32x2;
        case VertexFormat::Float32x3: return wgpu::VertexFormat::Float32x3;
        case VertexFormat::Float32x4: return wgpu::VertexFormat::Float32x4;
        case VertexFormat::Uint32: return wgpu::VertexFormat::Uint32;
    }
    return wgpu::VertexFormat::Float32;
}

wgpu::BlendComponent blend_component(BlendMode mode, bool alpha) {
    wgpu::BlendComponent c{};
    c.operation = wgpu::BlendOperation::Add;
    switch (mode) {
        case BlendMode::None:
        case BlendMode::Premultiplied:
            c.srcFactor = wgpu::BlendFactor::One;
            c.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
            break;
        case BlendMode::Alpha:
            c.srcFactor = alpha ? wgpu::BlendFactor::One : wgpu::BlendFactor::SrcAlpha;
            c.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
            break;
        case BlendMode::Additive:
            c.srcFactor = wgpu::BlendFactor::One;
            c.dstFactor = wgpu::BlendFactor::One;
            break;
    }
    return c;
}

wgpu::CompareFunction to_wgpu(DepthCompare compare) {
    switch (compare) {
        case DepthCompare::Never: return wgpu::CompareFunction::Never;
        case DepthCompare::Less: return wgpu::CompareFunction::Less;
        case DepthCompare::Equal: return wgpu::CompareFunction::Equal;
        case DepthCompare::LessEqual: return wgpu::CompareFunction::LessEqual;
        case DepthCompare::Greater: return wgpu::CompareFunction::Greater;
        case DepthCompare::GreaterEqual: return wgpu::CompareFunction::GreaterEqual;
        case DepthCompare::Always: return wgpu::CompareFunction::Always;
    }
    return wgpu::CompareFunction::Less;
}

} // namespace

uint64_t pipeline_key_hash(const PipelineDesc& desc) {
    uint64_t h = desc.shader.valid() ? desc.shader.source_hash() : 0;
    // Include validity bit so invalid shaders never collide with an empty
    // valid shader hash.
    h = detail::mix_key(h, desc.shader.valid() ? 1u : 0u);
    h = detail::mix_key(h, detail::fnv1a(desc.vertex_entry.data(), desc.vertex_entry.size()));
    h = detail::mix_key(h, detail::fnv1a(desc.fragment_entry.data(), desc.fragment_entry.size()));
    h = detail::mix_key(h, uint64_t(desc.color_format));
    h = detail::mix_key(h, uint64_t(desc.blend));
    h = detail::mix_key(h, uint64_t(desc.topology));
    h = detail::mix_key(h, uint64_t(desc.cull_mode));
    h = detail::mix_key(h, desc.vertex_layout.stride);
    for (const VertexAttribute& attr : desc.vertex_layout.attributes) {
        h = detail::mix_key(h, attr.shader_location);
        h = detail::mix_key(h, vertex_format_code(attr.format));
        h = detail::mix_key(h, attr.offset);
    }
    h = detail::mix_key(h, desc.depth.enabled ? 1u : 0u);
    h = detail::mix_key(h, desc.depth.write ? 1u : 0u);
    h = detail::mix_key(h, uint64_t(desc.depth.compare));
    h = detail::mix_key(h, uint64_t(desc.depth.format));
    for (const BindGroupLayout& layout : desc.layouts) {
        h = detail::mix_key(h, detail::Access::layout_id(layout));
    }
    return h;
}

std::shared_ptr<PipelineCache> Device::create_pipeline_cache(uint32_t max_entries) const {
    if (!valid()) return nullptr;
    auto cache = std::make_shared<PipelineCache>();
    cache->handle_ = std::make_shared<detail::PipelineCacheHandle>();
    cache->handle_->max_entries = max_entries > 0 ? max_entries : state_->limits.pipeline_cache_entries;
    if (cache->handle_->max_entries == 0) cache->handle_->max_entries = 1;
    cache->owner_ = state_;
    return cache;
}

Pipeline PipelineCache::get_or_create(const PipelineDesc& desc) {
    Pipeline out;
    if (!handle_ || !owner_ || !owner_->valid()) {
        if (out.handle_ == nullptr) {
            out.handle_ = std::make_shared<detail::PipelineHandle>();
            out.handle_->valid = false;
            out.handle_->diagnostics = "gpu: pipeline cache has no valid device";
        }
        return out;
    }
    const uint64_t key = pipeline_key_hash(desc);
    auto found = handle_->entries.find(key);
    if (found != handle_->entries.end()) {
        ++handle_->hits;
        return found->second.pipeline;
    }
    ++handle_->misses;

    auto handle = std::make_shared<detail::PipelineHandle>();
    handle->key = key;
    out.handle_ = handle;
    out.owner_ = owner_;

    auto cache_result = [&] {
        detail::PipelineCacheEntry entry;
        entry.pipeline = out;
        entry.key = key;
        handle_->entries.emplace(key, std::move(entry));
        handle_->insertion_order.push_back(key);

        while (handle_->entries.size() > handle_->max_entries &&
               handle_->insertion_order.size() > 1) {
            if (handle_->insertion_head >= handle_->insertion_order.size()) {
                handle_->insertion_order.clear();
                handle_->insertion_head = 0;
                for (const auto& [k, unused] : handle_->entries) {
                    handle_->insertion_order.push_back(k);
                }
            }
            const uint64_t oldest = handle_->insertion_order[handle_->insertion_head++];
            auto it = handle_->entries.find(oldest);
            if (it == handle_->entries.end()) continue;
            if (oldest == key) break;
            handle_->entries.erase(it);
            ++handle_->evictions;
        }
        if (handle_->insertion_head > 256 &&
            handle_->insertion_head * 2 > handle_->insertion_order.size()) {
            handle_->insertion_order.erase(
                handle_->insertion_order.begin(),
                handle_->insertion_order.begin() + std::ptrdiff_t(handle_->insertion_head));
            handle_->insertion_head = 0;
        }
    };

    const std::shared_ptr<detail::ShaderModuleHandle> shader =
        detail::Access::shader_handle(desc.shader);
    if (!shader || !shader->valid || !shader->module) {
        handle->valid = false;
        ++handle_->failures;
        handle->diagnostics = shader ? shader->diagnostics
                                     : std::string("gpu: pipeline has no shader module");
        if (handle->diagnostics.empty()) handle->diagnostics = "gpu: invalid shader module";
        BAMBOO_ERROR("gpu: pipeline '%s' skipped: invalid shader (%s)",
                     desc.label.c_str(), handle->diagnostics.c_str());
        cache_result();
        return out;
    }

    wgpu::BindGroupLayout raw_layouts[8]{};
    if (desc.layouts.size() > 8) {
        handle->diagnostics = "gpu: pipeline supports at most 8 bind group layouts";
        handle->valid = false;
        ++handle_->failures;
        cache_result();
        return out;
    }
    for (size_t i = 0; i < desc.layouts.size(); ++i) {
        raw_layouts[i] = detail::Access::layout(desc.layouts[i]);
    }
    wgpu::PipelineLayoutDescriptor pl{};
    pl.label = desc.label.c_str();
    pl.bindGroupLayoutCount = desc.layouts.size();
    pl.bindGroupLayouts = raw_layouts;
    wgpu::PipelineLayout pipeline_layout = owner_->device.CreatePipelineLayout(&pl);
    if (!pipeline_layout) {
        handle->diagnostics = "gpu: CreatePipelineLayout failed";
        handle->valid = false;
        ++handle_->failures;
        cache_result();
        return out;
    }

    std::vector<wgpu::VertexAttribute> attrs;
    attrs.reserve(desc.vertex_layout.attributes.size());
    for (const VertexAttribute& a : desc.vertex_layout.attributes) {
        wgpu::VertexAttribute wa{};
        wa.format = to_wgpu(a.format);
        wa.offset = a.offset;
        wa.shaderLocation = a.shader_location;
        attrs.push_back(wa);
    }
    wgpu::VertexBufferLayout vbl{};
    vbl.arrayStride = desc.vertex_layout.stride;
    vbl.stepMode = wgpu::VertexStepMode::Vertex;
    vbl.attributeCount = attrs.size();
    vbl.attributes = attrs.data();

    wgpu::VertexState vs{};
    vs.module = shader->module;
    vs.entryPoint = desc.vertex_entry.c_str();
    vs.bufferCount = desc.vertex_layout.stride > 0 ? 1 : 0;
    vs.buffers = desc.vertex_layout.stride > 0 ? &vbl : nullptr;

    wgpu::BlendState blend{};
    blend.color = blend_component(desc.blend, false);
    blend.alpha = blend_component(desc.blend, true);
    wgpu::ColorTargetState color{};
    color.format = detail::to_wgpu(desc.color_format);
    color.blend = desc.blend == BlendMode::None ? nullptr : &blend;
    color.writeMask = wgpu::ColorWriteMask::All;

    wgpu::FragmentState fs{};
    bool has_fragment = !desc.fragment_entry.empty();
    if (has_fragment) {
        fs.module = shader->module;
        fs.entryPoint = desc.fragment_entry.c_str();
        fs.targetCount = 1;
        fs.targets = &color;
    }

    wgpu::DepthStencilState depth{};
    if (desc.depth.enabled) {
        depth.format = detail::to_wgpu(desc.depth.format);
        depth.depthWriteEnabled = desc.depth.write ? wgpu::OptionalBool::True
                                                   : wgpu::OptionalBool::False;
        depth.depthCompare = to_wgpu(desc.depth.compare);
    }

    wgpu::RenderPipelineDescriptor pd{};
    pd.label = desc.label.c_str();
    pd.layout = pipeline_layout;
    pd.vertex = vs;
    pd.fragment = has_fragment ? &fs : nullptr;
    pd.depthStencil = desc.depth.enabled ? &depth : nullptr;
    pd.multisample.count = 1;
    switch (desc.topology) {
        case Topology::TriangleList: pd.primitive.topology = wgpu::PrimitiveTopology::TriangleList; break;
        case Topology::LineList: pd.primitive.topology = wgpu::PrimitiveTopology::LineList; break;
        case Topology::PointList: pd.primitive.topology = wgpu::PrimitiveTopology::PointList; break;
    }
    switch (desc.cull_mode) {
        case CullMode::None: pd.primitive.cullMode = wgpu::CullMode::None; break;
        case CullMode::Front: pd.primitive.cullMode = wgpu::CullMode::Front; break;
        case CullMode::Back: pd.primitive.cullMode = wgpu::CullMode::Back; break;
    }
    pd.primitive.frontFace = wgpu::FrontFace::CCW;

    wgpu::RenderPipeline pipeline = owner_->device.CreateRenderPipeline(&pd);
    if (!pipeline) {
        handle->valid = false;
        handle->diagnostics = "gpu: CreateRenderPipeline failed";
        ++handle_->failures;
        BAMBOO_ERROR("gpu: pipeline '%s' creation failed", desc.label.c_str());
    } else {
        handle->valid = true;
        handle->pipeline = pipeline;
    }
    cache_result();
    return out;
}

PipelineCacheStats PipelineCache::stats() const {
    PipelineCacheStats out;
    if (!handle_) return out;
    out.hits = handle_->hits;
    out.misses = handle_->misses;
    out.failures = handle_->failures;
    out.entries = handle_->entries.size();
    out.evictions = handle_->evictions;
    return out;
}

void PipelineCache::clear() {
    if (!handle_) return;
    handle_->entries.clear();
    handle_->insertion_order.clear();
    handle_->insertion_head = 0;
}

const GpuLimits& PipelineCache::limits() const {
    static const GpuLimits empty{};
    return owner_ ? owner_->limits : empty;
}

} // namespace bamboo::gpu
