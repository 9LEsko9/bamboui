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
#include <cstring>

namespace bamboo::gpu {

namespace {

wgpu::LoadOp to_wgpu(LoadOp op) {
    switch (op) {
        case LoadOp::Load: return wgpu::LoadOp::Load;
        case LoadOp::Undefined: return wgpu::LoadOp::Undefined;
        case LoadOp::Clear:
        default: return wgpu::LoadOp::Clear;
    }
}

} // namespace

// ── Device texture/offscreen helpers ───────────────────────────────────────
OffscreenTarget Device::create_offscreen_target(uint32_t width, uint32_t height,
                                                TextureFormat format, bool with_depth) const {
    OffscreenTarget out;
    if (!valid() || width == 0 || height == 0) return out;
    if (width > state_->limits.max_offscreen_dimension ||
        height > state_->limits.max_offscreen_dimension) {
        BAMBOO_WARN("gpu: offscreen target %ux%u exceeds max_offscreen_dimension %u",
                    width, height, state_->limits.max_offscreen_dimension);
        return out;
    }
    out.owner_ = state_;
    out.handle_ = std::make_shared<detail::OffscreenTargetHandle>();
    auto recreate = [&](uint32_t w, uint32_t h) -> bool {
        detail::OffscreenTargetHandle& hd = *out.handle_;
        wgpu::TextureDescriptor td{};
        td.label = "bamboo gpu offscreen color";
        td.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
                   wgpu::TextureUsage::CopySrc | wgpu::TextureUsage::CopyDst;
        td.dimension = wgpu::TextureDimension::e2D;
        td.size = {w, h, 1};
        td.format = detail::to_wgpu(format);
        td.mipLevelCount = 1;
        td.sampleCount = 1;
        hd.color = state_->device.CreateTexture(&td);
        if (!hd.color) return false;
        hd.color_view = hd.color.CreateView();
        hd.width = w;
        hd.height = h;
        hd.format = format;
        hd.has_depth = with_depth;
        if (with_depth) {
            wgpu::TextureDescriptor dd{};
            dd.label = "bamboo gpu offscreen depth";
            dd.usage = wgpu::TextureUsage::RenderAttachment;
            dd.dimension = wgpu::TextureDimension::e2D;
            dd.size = {w, h, 1};
            dd.format = wgpu::TextureFormat::Depth32Float;
            dd.mipLevelCount = 1;
            dd.sampleCount = 1;
            hd.depth = state_->device.CreateTexture(&dd);
            if (!hd.depth) return false;
            hd.depth_view = hd.depth.CreateView();
        }
        return true;
    };
    if (!recreate(width, height)) return OffscreenTarget{};
    return out;
}

bool Device::resize_offscreen_target(OffscreenTarget& target, uint32_t width, uint32_t height) const {
    if (!valid() || !target.handle_ || width == 0 || height == 0) return false;
    if (width > state_->limits.max_offscreen_dimension ||
        height > state_->limits.max_offscreen_dimension) {
        return false;
    }
    if (target.handle_->width == width && target.handle_->height == height) return true;
    const TextureFormat format = target.handle_->format;
    const bool depth = target.handle_->has_depth;
    target = create_offscreen_target(width, height, format, depth);
    return target.valid();
}

void Device::write_buffer(const Buffer& buffer, uint64_t offset, std::span<const uint8_t> data) const {
    if (!valid() || !buffer.valid() || data.empty()) return;
    if (offset > buffer.size() || data.size() > buffer.size() - offset) {
        BAMBOO_WARN("gpu: write_buffer out of bounds (%llu + %zu > %llu)",
                    static_cast<unsigned long long>(offset), data.size(),
                    static_cast<unsigned long long>(buffer.size()));
        return;
    }
    state_->queue.WriteBuffer(detail::Access::buffer(buffer), offset, data.data(), data.size());
}

void Device::write_texture(const Texture& texture, std::span<const uint8_t> pixels,
                           uint32_t bytes_per_row, uint32_t width, uint32_t height) const {
    if (!valid() || !texture.valid() || pixels.empty() || width == 0 || height == 0) return;
    const uint64_t min_row = uint64_t(width) * 4u;
    if (bytes_per_row < min_row || pixels.size() < uint64_t(bytes_per_row) * height) return;
    wgpu::TexelCopyTextureInfo dst{};
    dst.texture = detail::Access::texture(texture);
    dst.mipLevel = 0;
    dst.origin = {0, 0, 0};
    dst.aspect = wgpu::TextureAspect::All;
    wgpu::TexelCopyBufferLayout layout{};
    layout.offset = 0;
    layout.bytesPerRow = bytes_per_row;
    layout.rowsPerImage = height;
    wgpu::Extent3D extent{width, height, 1};
    state_->queue.WriteTexture(&dst, pixels.data(), pixels.size(), &layout, &extent);
}

std::vector<uint8_t> Device::read_pixels(const Texture& texture) const {
    std::vector<uint8_t> out;
    if (!valid() || !texture.valid()) return out;
    if (texture.format() != TextureFormat::RGBA8Unorm &&
        texture.format() != TextureFormat::BGRA8Unorm) {
        return out;
    }
    if ((detail::Access::texture_usage(texture) & uint32_t(TextureUsage::CopySrc)) == 0) {
        return out;
    }
    const uint32_t w = texture.width();
    const uint32_t h = texture.height();
    const uint64_t bytes_per_row = ((uint64_t(w) * 4u + 255u) / 256u) * 256u;
    const uint64_t buffer_size = bytes_per_row * h;

    wgpu::BufferDescriptor bd{};
    bd.label = "bamboo gpu readback";
    bd.size = buffer_size;
    bd.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead;
    wgpu::Buffer buffer = state_->device.CreateBuffer(&bd);
    if (!buffer) return out;

    wgpu::CommandEncoder encoder = state_->device.CreateCommandEncoder();
    wgpu::TexelCopyTextureInfo src{};
    src.texture = detail::Access::texture(texture);
    src.mipLevel = 0;
    src.origin = {0, 0, 0};
    src.aspect = wgpu::TextureAspect::All;
    wgpu::TexelCopyBufferInfo dst{};
    dst.buffer = buffer;
    dst.layout.bytesPerRow = bytes_per_row;
    dst.layout.rowsPerImage = h;
    wgpu::Extent3D extent{w, h, 1};
    encoder.CopyTextureToBuffer(&src, &dst, &extent);
    wgpu::CommandBuffer commands = encoder.Finish();
    state_->queue.Submit(1, &commands);

    bool done = false;
    bool ok = false;
    auto future = buffer.MapAsync(
        wgpu::MapMode::Read, 0, buffer_size, wgpu::CallbackMode::WaitAnyOnly,
        [&](wgpu::MapAsyncStatus status, wgpu::StringView) {
            ok = status == wgpu::MapAsyncStatus::Success;
            done = true;
        });
    if (state_->instance) state_->instance.WaitAny(future, UINT64_MAX);
    if (!done || !ok) return out;

    std::vector<uint8_t> raw(static_cast<size_t>(buffer_size));
    if (buffer.ReadMappedRange(0, raw.data(), buffer_size) != wgpu::Status::Success) {
        buffer.Unmap();
        return out;
    }
    buffer.Unmap();
    const bool swap = texture.format() == TextureFormat::BGRA8Unorm;
    out.resize(size_t(w) * size_t(h) * 4u);
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* row = raw.data() + uint64_t(y) * bytes_per_row;
        uint8_t* dst_row = out.data() + size_t(y) * size_t(w) * 4u;
        for (uint32_t x = 0; x < w; ++x) {
            const uint8_t r = row[x * 4 + 0];
            const uint8_t g = row[x * 4 + 1];
            const uint8_t b = row[x * 4 + 2];
            const uint8_t a = row[x * 4 + 3];
            dst_row[x * 4 + 0] = swap ? b : r;
            dst_row[x * 4 + 1] = g;
            dst_row[x * 4 + 2] = swap ? r : b;
            dst_row[x * 4 + 3] = a;
        }
    }
    return out;
}

// ── Command encoder ────────────────────────────────────────────────────────
CommandEncoder::CommandEncoder() = default;
CommandEncoder::~CommandEncoder() = default;
CommandEncoder::CommandEncoder(CommandEncoder&&) noexcept = default;
CommandEncoder& CommandEncoder::operator=(CommandEncoder&&) noexcept = default;

bool CommandEncoder::valid() const {
    return handle_ && bool(handle_->encoder) && !handle_->finished;
}

std::unique_ptr<CommandEncoder> Device::create_command_encoder() const {
    if (!valid()) return nullptr;
    auto encoder = std::make_unique<CommandEncoder>();
    encoder->handle_ = std::make_shared<detail::CommandEncoderHandle>();
    wgpu::CommandEncoderDescriptor desc{};
    desc.label = "bamboo gpu encoder";
    encoder->handle_->encoder = state_->device.CreateCommandEncoder(&desc);
    if (!encoder->handle_->encoder) return nullptr;
    encoder->owner_ = state_;
    return encoder;
}

void Device::submit(CommandEncoder& encoder) const {
    if (!valid() || !encoder.handle_ || !encoder.handle_->encoder ||
        encoder.handle_->finished) {
        return;
    }
    wgpu::CommandBuffer commands = encoder.handle_->encoder.Finish();
    encoder.handle_->finished = true;
    if (!commands) return;
    state_->queue.Submit(1, &commands);
}

void Device::poll() const {
    if (!valid()) return;
    if (state_->instance) {
        // Processing one empty WaitAny tick lets Dawn deliver completed
        // callbacks without blocking.
        state_->instance.WaitAny(wgpu::Future{0}, 0);
    }
}

void Device::wait_idle() const {
    if (!valid()) return;
    if (state_->instance) state_->instance.WaitAny(wgpu::Future{0}, 1000);
}

// ── RenderPass ─────────────────────────────────────────────────────────────
RenderPass::RenderPass(RenderPass&& other) noexcept
    : encoder_(std::move(other.encoder_)), handle_(std::move(other.handle_)) {
    other.encoder_ = nullptr;
    other.handle_ = nullptr;
}
RenderPass& RenderPass::operator=(RenderPass&& other) noexcept {
    if (this != &other) {
        end();
        encoder_ = std::move(other.encoder_);
        handle_ = std::move(other.handle_);
        other.encoder_ = nullptr;
        other.handle_ = nullptr;
    }
    return *this;
}
RenderPass::~RenderPass() { end(); }

bool RenderPass::active() const { return handle_ && handle_->active; }

void RenderPass::set_pipeline(const Pipeline& pipeline) {
    if (!active() || !pipeline.valid()) return;
    handle_->pass.SetPipeline(detail::Access::pipeline(pipeline));
}

void RenderPass::set_bind_group(uint32_t group, const BindGroup& bind_group,
                                std::span<const uint32_t> dynamic_offsets) {
    if (!active() || !bind_group.valid()) return;
    handle_->pass.SetBindGroup(group, detail::Access::bind_group(bind_group),
                               dynamic_offsets.size(), dynamic_offsets.data());
}

void RenderPass::set_vertex_buffer(uint32_t slot, const Buffer& buffer, uint64_t offset) {
    if (!active() || !buffer.valid()) return;
    handle_->pass.SetVertexBuffer(slot, detail::Access::buffer(buffer), offset);
}

void RenderPass::set_index_buffer(const Buffer& buffer, uint64_t offset) {
    if (!active() || !buffer.valid()) return;
    handle_->pass.SetIndexBuffer(detail::Access::buffer(buffer), wgpu::IndexFormat::Uint32, offset);
}

void RenderPass::set_viewport(float x, float y, float w, float h, float min_depth,
                              float max_depth) {
    if (!active()) return;
    handle_->pass.SetViewport(x, y, w, h, min_depth, max_depth);
}

void RenderPass::set_scissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    if (!active()) return;
    handle_->pass.SetScissorRect(x, y, w, h);
}

void RenderPass::draw(uint32_t vertex_count, uint32_t instance_count, uint32_t first_vertex,
                      uint32_t first_instance) {
    if (!active() || vertex_count == 0 || instance_count == 0) return;
    handle_->pass.Draw(vertex_count, instance_count, first_vertex, first_instance);
}

void RenderPass::draw_indexed(uint32_t index_count, uint32_t instance_count,
                              uint32_t first_index, int32_t base_vertex,
                              uint32_t first_instance) {
    if (!active() || index_count == 0 || instance_count == 0) return;
    handle_->pass.DrawIndexed(index_count, instance_count, first_index, base_vertex,
                              first_instance);
}

void RenderPass::end() {
    if (handle_ && handle_->active) {
        handle_->pass.End();
        handle_->active = false;
    }
}

RenderPass CommandEncoder::begin_render_pass(const OffscreenTarget& target,
                                             const RenderPassDesc& desc) {
    if (!valid() || !target.valid()) return {};
    const detail::OffscreenTargetHandle& th = *target.handle_;
    wgpu::RenderPassColorAttachment color{};
    color.view = th.color_view;
    color.loadOp = to_wgpu(desc.color_load);
    color.storeOp = wgpu::StoreOp::Store;
    color.clearValue = {desc.clear.r, desc.clear.g, desc.clear.b, desc.clear.a};
    wgpu::RenderPassDepthStencilAttachment depth{};
    wgpu::RenderPassDescriptor pass_desc{};
    pass_desc.colorAttachmentCount = 1;
    pass_desc.colorAttachments = &color;
    if (th.has_depth) {
        depth.view = th.depth_view;
        depth.depthLoadOp = to_wgpu(desc.depth_load);
        depth.depthStoreOp = wgpu::StoreOp::Store;
        depth.depthClearValue = desc.depth_clear;
        pass_desc.depthStencilAttachment = &depth;
    }
    auto handle = std::make_shared<detail::RenderPassHandle>();
    handle->pass = handle_->encoder.BeginRenderPass(&pass_desc);
    if (!handle->pass) {
        // Dawn validation failure returns an "error" pass encoder rather than
        // null on some backends; still keep active only when non-null.
        if (!handle->pass) return {};
    }
    handle->active = true;
    RenderPass out;
    out.encoder_ = handle_;
    out.handle_ = handle;
    return out;
}

void CommandEncoder::copy_texture(const Texture& src, const Texture& dst, uint32_t width,
                                  uint32_t height, uint32_t src_x, uint32_t src_y,
                                  uint32_t dst_x, uint32_t dst_y) {
    if (!valid() || !src.valid() || !dst.valid() || width == 0 || height == 0) return;
    wgpu::TexelCopyTextureInfo s{};
    s.texture = detail::Access::texture(src);
    s.mipLevel = 0;
    s.origin = {src_x, src_y, 0};
    s.aspect = wgpu::TextureAspect::All;
    wgpu::TexelCopyTextureInfo d{};
    d.texture = detail::Access::texture(dst);
    d.mipLevel = 0;
    d.origin = {dst_x, dst_y, 0};
    d.aspect = wgpu::TextureAspect::All;
    wgpu::Extent3D extent{width, height, 1};
    handle_->encoder.CopyTextureToTexture(&s, &d, &extent);
}

// ── OffscreenTarget accessors ──────────────────────────────────────────────
bool OffscreenTarget::valid() const {
    return handle_ && bool(handle_->color) && bool(handle_->color_view) &&
           (!handle_->has_depth || (bool(handle_->depth) && bool(handle_->depth_view)));
}
uint32_t OffscreenTarget::width() const { return handle_ ? handle_->width : 0; }
uint32_t OffscreenTarget::height() const { return handle_ ? handle_->height : 0; }
TextureFormat OffscreenTarget::format() const {
    return handle_ ? handle_->format : TextureFormat::RGBA8Unorm;
}
bool OffscreenTarget::has_depth() const { return handle_ && handle_->has_depth; }
Texture OffscreenTarget::color_texture() const {
    if (!handle_) return {};
    return detail::Access::make_texture(
        owner_, handle_->color, handle_->width, handle_->height, handle_->format,
        uint32_t(TextureUsage::RenderAttachment | TextureUsage::TextureBinding |
                 TextureUsage::CopySrc | TextureUsage::CopyDst));
}
TextureView OffscreenTarget::color_view() const {
    if (!handle_) return {};
    return detail::Access::make_view(owner_, handle_->color_view);
}
TextureView OffscreenTarget::depth_view() const {
    if (!handle_) return {};
    return detail::Access::make_view(owner_, handle_->depth_view);
}

} // namespace bamboo::gpu
