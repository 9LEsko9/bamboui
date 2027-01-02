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
// Internal state of the public GPU layer. Dawn/WGPU types live only here and
// in src/gpu/*.cpp; public headers stay opaque.

#include <bamboo/gpu/CommandEncoder.hpp>
#include <bamboo/gpu/Device.hpp>
#include <bamboo/gpu/GpuTypes.hpp>
#include <bamboo/gpu/OffscreenTarget.hpp>
#include <bamboo/gpu/PipelineCache.hpp>
#include <bamboo/gpu/Resources.hpp>
#include <bamboo/gpu/Descriptors.hpp>

#include <dawn/webgpu_cpp.h>

#include <atomic>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace bamboo::gpu::detail {

struct DeviceState {
    wgpu::Instance instance{};
    wgpu::Adapter adapter{};
    wgpu::Device device{};
    wgpu::Queue queue{};
    wgpu::TextureFormat format = wgpu::TextureFormat::BGRA8Unorm;
    GpuLimits limits{};
    DeviceInfo info{};
    uint64_t id = 0;
    bool headless = false;

    [[nodiscard]] bool valid() const { return bool(device); }
};

struct BufferHandle {
    wgpu::Buffer buffer{};
    uint64_t size = 0;
};

struct TextureHandle {
    wgpu::Texture texture{};
    uint32_t width = 0;
    uint32_t height = 0;
    TextureFormat format = TextureFormat::RGBA8Unorm;
    uint32_t usage = 0;
};

struct TextureViewHandle {
    wgpu::TextureView view{};
};

struct SamplerHandle {
    wgpu::Sampler sampler{};
};

struct ShaderModuleHandle {
    wgpu::ShaderModule module{};
    bool valid = false;
    std::string diagnostics{};
    std::string label{};
    std::string source{};
    uint64_t source_hash = 0;
};

struct BindGroupLayoutHandle {
    wgpu::BindGroupLayout layout{};
    uint64_t id = 0;
    std::vector<BindGroupLayoutEntry> entries{};
};

struct BindGroupHandle {
    wgpu::BindGroup group{};
};

struct PipelineHandle {
    wgpu::RenderPipeline pipeline{};
    bool valid = false;
    std::string diagnostics{};
    uint64_t key = 0;
};

struct PipelineCacheEntry {
    Pipeline pipeline{};
    uint64_t key = 0;
};

struct PipelineCacheHandle {
    std::unordered_map<uint64_t, PipelineCacheEntry> entries{};
    uint64_t max_entries = 256;
    uint64_t hits = 0;
    uint64_t misses = 0;
    uint64_t failures = 0;
    uint64_t evictions = 0;
    std::vector<uint64_t> insertion_order{};
    size_t insertion_head = 0;
};

struct OffscreenTargetHandle {
    wgpu::Texture color{};
    wgpu::TextureView color_view{};
    wgpu::Texture depth{};
    wgpu::TextureView depth_view{};
    uint32_t width = 0;
    uint32_t height = 0;
    TextureFormat format = TextureFormat::RGBA8Unorm;
    bool has_depth = false;
};

struct CommandEncoderHandle {
    wgpu::CommandEncoder encoder{};
    bool finished = false;
};

struct RenderPassHandle {
    wgpu::RenderPassEncoder pass{};
    bool active = false;
};

inline wgpu::TextureFormat to_wgpu(TextureFormat format) {
    switch (format) {
        case TextureFormat::RGBA8Unorm: return wgpu::TextureFormat::RGBA8Unorm;
        case TextureFormat::BGRA8Unorm: return wgpu::TextureFormat::BGRA8Unorm;
        case TextureFormat::RGBA16Float: return wgpu::TextureFormat::RGBA16Float;
        case TextureFormat::Depth24Plus: return wgpu::TextureFormat::Depth24Plus;
        case TextureFormat::Depth32Float: return wgpu::TextureFormat::Depth32Float;
    }
    return wgpu::TextureFormat::RGBA8Unorm;
}

inline TextureFormat from_wgpu(wgpu::TextureFormat format) {
    switch (format) {
        case wgpu::TextureFormat::BGRA8Unorm: return TextureFormat::BGRA8Unorm;
        case wgpu::TextureFormat::RGBA16Float: return TextureFormat::RGBA16Float;
        case wgpu::TextureFormat::Depth24Plus: return TextureFormat::Depth24Plus;
        case wgpu::TextureFormat::Depth32Float: return TextureFormat::Depth32Float;
        case wgpu::TextureFormat::RGBA8Unorm:
        default: return TextureFormat::RGBA8Unorm;
    }
}

inline wgpu::BufferUsage to_wgpu(BufferUsage usage) {
    uint64_t bits = 0;
    if (uint32_t(usage & BufferUsage::Vertex)) bits |= uint64_t(wgpu::BufferUsage::Vertex);
    if (uint32_t(usage & BufferUsage::Index)) bits |= uint64_t(wgpu::BufferUsage::Index);
    if (uint32_t(usage & BufferUsage::Uniform)) bits |= uint64_t(wgpu::BufferUsage::Uniform);
    if (uint32_t(usage & BufferUsage::Storage)) bits |= uint64_t(wgpu::BufferUsage::Storage);
    if (uint32_t(usage & BufferUsage::CopySrc)) bits |= uint64_t(wgpu::BufferUsage::CopySrc);
    if (uint32_t(usage & BufferUsage::CopyDst)) bits |= uint64_t(wgpu::BufferUsage::CopyDst);
    return wgpu::BufferUsage(bits);
}

inline wgpu::TextureUsage to_wgpu(TextureUsage usage) {
    uint64_t bits = 0;
    if (uint32_t(usage & TextureUsage::RenderAttachment)) bits |= uint64_t(wgpu::TextureUsage::RenderAttachment);
    if (uint32_t(usage & TextureUsage::TextureBinding)) bits |= uint64_t(wgpu::TextureUsage::TextureBinding);
    if (uint32_t(usage & TextureUsage::CopySrc)) bits |= uint64_t(wgpu::TextureUsage::CopySrc);
    if (uint32_t(usage & TextureUsage::CopyDst)) bits |= uint64_t(wgpu::TextureUsage::CopyDst);
    if (uint32_t(usage & TextureUsage::StorageBinding)) bits |= uint64_t(wgpu::TextureUsage::StorageBinding);
    return wgpu::TextureUsage(bits);
}

inline wgpu::ShaderStage to_wgpu(ShaderStage stage) {
    uint32_t bits = 0;
    if (uint32_t(stage & ShaderStage::Vertex)) bits |= uint32_t(wgpu::ShaderStage::Vertex);
    if (uint32_t(stage & ShaderStage::Fragment)) bits |= uint32_t(wgpu::ShaderStage::Fragment);
    if (uint32_t(stage & ShaderStage::Compute)) bits |= uint32_t(wgpu::ShaderStage::Compute);
    return wgpu::ShaderStage(bits);
}

inline uint64_t fnv1a(const void* data, size_t size, uint64_t seed = 1469598103934665603ull) {
    const auto* p = static_cast<const uint8_t*>(data);
    uint64_t h = seed;
    for (size_t i = 0; i < size; ++i) {
        h ^= uint64_t(p[i]);
        h *= 1099511628211ull;
    }
    return h;
}

inline uint64_t mix_key(uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    return h;
}

// Friend-granted accessors used by the bridge and the implementation files.
struct Access {
    static wgpu::Device device(const Device& d) {
        return d.state_ ? d.state_->device : wgpu::Device{};
    }
    static wgpu::Queue queue(const Device& d) {
        return d.state_ ? d.state_->queue : wgpu::Queue{};
    }
    static wgpu::Instance instance(const Device& d) {
        return d.state_ ? d.state_->instance : wgpu::Instance{};
    }
    static std::shared_ptr<DeviceState> state(const Device& d) { return d.state_; }
    static Device wrap(std::shared_ptr<DeviceState> state) {
        Device d;
        d.state_ = std::move(state);
        return d;
    }

    static wgpu::Buffer buffer(const Buffer& b) {
        return b.handle_ ? b.handle_->buffer : wgpu::Buffer{};
    }
    static wgpu::Texture texture(const Texture& t) {
        return t.handle_ ? t.handle_->texture : wgpu::Texture{};
    }
    static uint32_t texture_usage(const Texture& t) {
        return t.handle_ ? t.handle_->usage : 0;
    }
    static wgpu::TextureView view(const TextureView& v) {
        return v.handle_ ? v.handle_->view : wgpu::TextureView{};
    }
    static wgpu::Sampler sampler(const Sampler& s) {
        return s.handle_ ? s.handle_->sampler : wgpu::Sampler{};
    }
    static wgpu::ShaderModule shader(const ShaderModule& s) {
        return s.handle_ ? s.handle_->module : wgpu::ShaderModule{};
    }
    static wgpu::BindGroupLayout layout(const BindGroupLayout& l) {
        return l.handle_ ? l.handle_->layout : wgpu::BindGroupLayout{};
    }
    static wgpu::BindGroup bind_group(const BindGroup& b) {
        return b.handle_ ? b.handle_->group : wgpu::BindGroup{};
    }
    static wgpu::RenderPipeline pipeline(const Pipeline& p) {
        return p.handle_ ? p.handle_->pipeline : wgpu::RenderPipeline{};
    }
    static wgpu::CommandEncoder encoder(CommandEncoder& e) {
        return e.handle_ ? e.handle_->encoder : wgpu::CommandEncoder{};
    }
    static std::shared_ptr<ShaderModuleHandle> shader_handle(const ShaderModule& s) {
        return s.handle_;
    }
    static uint64_t layout_id(const BindGroupLayout& l) {
        return l.handle_ ? l.handle_->id : 0;
    }
    static std::shared_ptr<BindGroupLayoutHandle> layout_handle(const BindGroupLayout& l) {
        return l.handle_;
    }
    static const std::shared_ptr<PipelineCacheHandle>& cache_handle(const PipelineCache& c) {
        return c.handle_;
    }
    static std::shared_ptr<PipelineCacheHandle>& cache_handle(PipelineCache& c) {
        return c.handle_;
    }
    static const std::shared_ptr<DeviceState>& owner(const PipelineCache& c) { return c.owner_; }
    static std::shared_ptr<DeviceState>& owner(PipelineCache& c) { return c.owner_; }

    static Texture make_texture(std::shared_ptr<DeviceState> state, wgpu::Texture texture,
                                uint32_t width, uint32_t height, TextureFormat format,
                                uint32_t usage = 0) {
        Texture out;
        out.handle_ = std::make_shared<TextureHandle>();
        out.handle_->texture = texture;
        out.handle_->width = width;
        out.handle_->height = height;
        out.handle_->format = format;
        out.handle_->usage = usage;
        out.owner_ = std::move(state);
        return out;
    }
    static TextureView make_view(std::shared_ptr<DeviceState> state, wgpu::TextureView view) {
        TextureView out;
        out.handle_ = std::make_shared<TextureViewHandle>();
        out.handle_->view = view;
        out.owner_ = std::move(state);
        return out;
    }
    static Sampler make_sampler(std::shared_ptr<DeviceState> state, wgpu::Sampler sampler) {
        Sampler out;
        out.handle_ = std::make_shared<SamplerHandle>();
        out.handle_->sampler = sampler;
        out.owner_ = std::move(state);
        return out;
    }
};

} // namespace bamboo::gpu::detail
