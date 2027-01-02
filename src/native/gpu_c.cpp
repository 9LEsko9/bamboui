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

#include "native_internal.hpp"

#include <bamboo/gpu/CommandEncoder.hpp>
#include <bamboo/gpu/Device.hpp>
#include <bamboo/gpu/Descriptors.hpp>
#include <bamboo/gpu/OffscreenTarget.hpp>
#include <bamboo/gpu/PipelineCache.hpp>
#include <bamboo/gpu/Resources.hpp>

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace bamboo::native::detail {

namespace {

constexpr uint64_t kEncoderHandle = 0xFFFF000000000001ull;
constexpr uint64_t kTargetHandle = 0xFFFF000000000002ull;

bool copy_to_buffer(char* out, size_t capacity, const std::string& text) {
    if (!out || capacity == 0) return false;
    const size_t n = std::min(text.size(), capacity - 1);
    if (n) std::memcpy(out, text.data(), n);
    out[n] = '\0';
    return true;
}

bool map_format(uint32_t value, gpu::TextureFormat& out) {
    switch (value) {
        case BAMBOO_NATIVE_GPU_FORMAT_RGBA8_UNORM: out = gpu::TextureFormat::RGBA8Unorm; return true;
        case BAMBOO_NATIVE_GPU_FORMAT_BGRA8_UNORM: out = gpu::TextureFormat::BGRA8Unorm; return true;
        case BAMBOO_NATIVE_GPU_FORMAT_RGBA16_FLOAT: out = gpu::TextureFormat::RGBA16Float; return true;
        case BAMBOO_NATIVE_GPU_FORMAT_DEPTH24_PLUS: out = gpu::TextureFormat::Depth24Plus; return true;
        case BAMBOO_NATIVE_GPU_FORMAT_DEPTH32_FLOAT: out = gpu::TextureFormat::Depth32Float; return true;
    }
    return false;
}

bool map_vertex_format(uint32_t value, gpu::VertexFormat& out) {
    switch (value) {
        case BAMBOO_NATIVE_GPU_VERTEX_FLOAT32: out = gpu::VertexFormat::Float32; return true;
        case BAMBOO_NATIVE_GPU_VERTEX_FLOAT32X2: out = gpu::VertexFormat::Float32x2; return true;
        case BAMBOO_NATIVE_GPU_VERTEX_FLOAT32X3: out = gpu::VertexFormat::Float32x3; return true;
        case BAMBOO_NATIVE_GPU_VERTEX_FLOAT32X4: out = gpu::VertexFormat::Float32x4; return true;
        case BAMBOO_NATIVE_GPU_VERTEX_UINT32: out = gpu::VertexFormat::Uint32; return true;
    }
    return false;
}

gpu::BlendMode map_blend(uint32_t value) {
    switch (value) {
        case BAMBOO_NATIVE_GPU_BLEND_NONE: return gpu::BlendMode::None;
        case BAMBOO_NATIVE_GPU_BLEND_ALPHA: return gpu::BlendMode::Alpha;
        case BAMBOO_NATIVE_GPU_BLEND_PREMULTIPLIED: return gpu::BlendMode::Premultiplied;
        case BAMBOO_NATIVE_GPU_BLEND_ADDITIVE: return gpu::BlendMode::Additive;
    }
    return gpu::BlendMode::Premultiplied;
}

gpu::Topology map_topology(uint32_t value) {
    switch (value) {
        case BAMBOO_NATIVE_GPU_TOPOLOGY_LINE_LIST: return gpu::Topology::LineList;
        case BAMBOO_NATIVE_GPU_TOPOLOGY_POINT_LIST: return gpu::Topology::PointList;
        case BAMBOO_NATIVE_GPU_TOPOLOGY_TRIANGLE_LIST:
        default: return gpu::Topology::TriangleList;
    }
}

gpu::CullMode map_cull(uint32_t value) {
    switch (value) {
        case BAMBOO_NATIVE_GPU_CULL_FRONT: return gpu::CullMode::Front;
        case BAMBOO_NATIVE_GPU_CULL_BACK: return gpu::CullMode::Back;
        case BAMBOO_NATIVE_GPU_CULL_NONE:
        default: return gpu::CullMode::None;
    }
}

gpu::LoadOp map_load_op(uint32_t value) {
    switch (value) {
        case BAMBOO_NATIVE_GPU_LOAD_LOAD: return gpu::LoadOp::Load;
        case BAMBOO_NATIVE_GPU_LOAD_UNDEFINED: return gpu::LoadOp::Undefined;
        case BAMBOO_NATIVE_GPU_LOAD_CLEAR:
        default: return gpu::LoadOp::Clear;
    }
}

gpu::DepthCompare map_compare(uint32_t value) {
    switch (value) {
        case BAMBOO_NATIVE_GPU_COMPARE_NEVER: return gpu::DepthCompare::Never;
        case BAMBOO_NATIVE_GPU_COMPARE_LESS: return gpu::DepthCompare::Less;
        case BAMBOO_NATIVE_GPU_COMPARE_EQUAL: return gpu::DepthCompare::Equal;
        case BAMBOO_NATIVE_GPU_COMPARE_LESS_EQUAL: return gpu::DepthCompare::LessEqual;
        case BAMBOO_NATIVE_GPU_COMPARE_GREATER: return gpu::DepthCompare::Greater;
        case BAMBOO_NATIVE_GPU_COMPARE_GREATER_EQUAL: return gpu::DepthCompare::GreaterEqual;
        case BAMBOO_NATIVE_GPU_COMPARE_ALWAYS: return gpu::DepthCompare::Always;
    }
    return gpu::DepthCompare::Less;
}

} // namespace

class GpuSession {
public:
    explicit GpuSession(const gpu::Device& dev) : device(dev) {
        cache = device.create_pipeline_cache(256);
    }
    ~GpuSession() { resources.clear(); }

    struct Resource {
        enum class Kind : uint8_t {
            Buffer, Texture, View, Sampler, Shader, Layout, BindGroup, Pipeline, Pass
        };
        Kind kind = Kind::Buffer;
        gpu::Buffer buffer{};
        gpu::Texture texture{};
        gpu::TextureView view{};
        gpu::Sampler sampler{};
        gpu::ShaderModule shader{};
        gpu::BindGroupLayout layout{};
        gpu::BindGroup bind_group{};
        gpu::Pipeline pipeline{};
        std::unique_ptr<gpu::RenderPass> pass{};
    };

    gpu::Device device{};
    std::shared_ptr<gpu::PipelineCache> cache{};
    std::unordered_map<uint64_t, Resource> resources{};
    uint64_t next_handle = 1;
    gpu::CommandEncoder* encoder = nullptr;
    const gpu::OffscreenTarget* target = nullptr;
    uint64_t encoder_handle = 0;
    uint64_t target_handle = 0;
    std::string error{};

    uint64_t add(Resource resource) {
        const uint64_t handle = next_handle++;
        resources.emplace(handle, std::move(resource));
        return handle;
    }

    Resource* find(uint64_t handle) {
        auto it = resources.find(handle);
        return it == resources.end() ? nullptr : &it->second;
    }

    template <typename T>
    T* typed(uint64_t handle, Resource::Kind kind) {
        Resource* r = find(handle);
        if (!r || r->kind != kind) return nullptr;
        if constexpr (std::is_same_v<T, gpu::Buffer>) return &r->buffer;
        else if constexpr (std::is_same_v<T, gpu::Texture>) return &r->texture;
        else if constexpr (std::is_same_v<T, gpu::TextureView>) return &r->view;
        else if constexpr (std::is_same_v<T, gpu::Sampler>) return &r->sampler;
        else if constexpr (std::is_same_v<T, gpu::ShaderModule>) return &r->shader;
        else if constexpr (std::is_same_v<T, gpu::BindGroupLayout>) return &r->layout;
        else if constexpr (std::is_same_v<T, gpu::BindGroup>) return &r->bind_group;
        else if constexpr (std::is_same_v<T, gpu::Pipeline>) return &r->pipeline;
        else if constexpr (std::is_same_v<T, gpu::RenderPass>) return r->pass.get();
        return nullptr;
    }

    void set_error(const std::string& message) { error = message; }
};

namespace {

GpuSession* session(void* host) { return static_cast<GpuSession*>(host); }

bamboo_native_gpu_buffer c_create_buffer(void* host, uint64_t size, uint32_t usage,
                                         const char* label) {
    GpuSession* s = session(host);
    if (!s || !s->device.valid() || size == 0) return 0;
    gpu::BufferDesc desc;
    desc.size = size;
    desc.usage = gpu::BufferUsage(usage);
    desc.label = label ? label : "native gpu buffer";
    gpu::Buffer buffer = s->device.create_buffer(desc);
    if (!buffer.valid()) {
        s->set_error("gpu: create_buffer failed");
        return 0;
    }
    GpuSession::Resource resource;
    resource.kind = GpuSession::Resource::Kind::Buffer;
    resource.buffer = buffer;
    return s->add(std::move(resource));
}

void c_destroy_buffer(void* host, bamboo_native_gpu_buffer handle) {
    GpuSession* s = session(host);
    if (!s) return;
    auto it = s->resources.find(handle);
    if (it != s->resources.end() && it->second.kind == GpuSession::Resource::Kind::Buffer)
        s->resources.erase(it);
}

bamboo_native_result c_write_buffer(void* host, bamboo_native_gpu_buffer handle,
                                    uint64_t offset, const void* data, uint64_t size) {
    GpuSession* s = session(host);
    if (!s || !data || size == 0) return BAMBOO_NATIVE_ERROR_INVALID_ARGUMENT;
    gpu::Buffer* buffer = s->typed<gpu::Buffer>(handle, GpuSession::Resource::Kind::Buffer);
    if (!buffer || !buffer->valid()) return BAMBOO_NATIVE_ERROR_INVALID_ARGUMENT;
    if (offset > buffer->size() || size > buffer->size() - offset ||
        size > static_cast<uint64_t>(SIZE_MAX)) {
        s->set_error("gpu: write_buffer out of bounds");
        return BAMBOO_NATIVE_ERROR_INVALID_ARGUMENT;
    }
    s->device.write_buffer(*buffer, offset,
                           std::span<const uint8_t>(static_cast<const uint8_t*>(data), size_t(size)));
    return BAMBOO_NATIVE_OK;
}

bamboo_native_gpu_texture c_create_texture(void* host, uint32_t width, uint32_t height,
                                           uint32_t format, uint32_t usage,
                                           const char* label) {
    GpuSession* s = session(host);
    if (!s || width == 0 || height == 0) return 0;
    gpu::TextureFormat tf{};
    if (!map_format(format, tf)) {
        s->set_error("gpu: unknown texture format");
        return 0;
    }
    gpu::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = tf;
    desc.usage = gpu::TextureUsage(usage);
    desc.label = label ? label : "native gpu texture";
    gpu::Texture texture = s->device.create_texture(desc);
    if (!texture.valid()) {
        s->set_error("gpu: create_texture failed");
        return 0;
    }
    GpuSession::Resource resource;
    resource.kind = GpuSession::Resource::Kind::Texture;
    resource.texture = texture;
    return s->add(std::move(resource));
}

void c_destroy_texture(void* host, bamboo_native_gpu_texture handle) {
    GpuSession* s = session(host);
    if (!s) return;
    auto it = s->resources.find(handle);
    if (it != s->resources.end() && it->second.kind == GpuSession::Resource::Kind::Texture)
        s->resources.erase(it);
}

bamboo_native_result c_write_texture(void* host, bamboo_native_gpu_texture handle,
                                     const void* data, uint64_t data_size,
                                     uint32_t bytes_per_row, uint32_t width,
                                     uint32_t height) {
    GpuSession* s = session(host);
    if (!s || !data || width == 0 || height == 0) return BAMBOO_NATIVE_ERROR_INVALID_ARGUMENT;
    gpu::Texture* texture = s->typed<gpu::Texture>(handle, GpuSession::Resource::Kind::Texture);
    if (!texture || !texture->valid()) return BAMBOO_NATIVE_ERROR_INVALID_ARGUMENT;
    const uint64_t min_row = uint64_t(width) * 4u;
    const uint64_t required = uint64_t(bytes_per_row) * uint64_t(height);
    if (uint64_t(bytes_per_row) < min_row || required > data_size ||
        data_size > std::numeric_limits<size_t>::max()) {
        s->set_error("gpu: write_texture data is smaller than rows*stride");
        return BAMBOO_NATIVE_ERROR_INVALID_ARGUMENT;
    }
    s->device.write_texture(*texture,
                            std::span<const uint8_t>(static_cast<const uint8_t*>(data),
                                                     size_t(data_size)),
                            bytes_per_row, width, height);
    return BAMBOO_NATIVE_OK;
}

bamboo_native_gpu_texture_view c_create_texture_view(void* host,
                                                     bamboo_native_gpu_texture texture_handle) {
    GpuSession* s = session(host);
    if (!s) return 0;
    gpu::Texture* texture = s->typed<gpu::Texture>(texture_handle,
                                                   GpuSession::Resource::Kind::Texture);
    if (!texture || !texture->valid()) return 0;
    gpu::TextureView view = s->device.create_view(*texture);
    if (!view.valid()) {
        s->set_error("gpu: create_view failed");
        return 0;
    }
    GpuSession::Resource resource;
    resource.kind = GpuSession::Resource::Kind::View;
    resource.view = view;
    return s->add(std::move(resource));
}

void c_destroy_texture_view(void* host, bamboo_native_gpu_texture_view handle) {
    GpuSession* s = session(host);
    if (!s) return;
    auto it = s->resources.find(handle);
    if (it != s->resources.end() && it->second.kind == GpuSession::Resource::Kind::View)
        s->resources.erase(it);
}

bamboo_native_gpu_sampler c_create_sampler(void* host, uint32_t min_filter,
                                           uint32_t mag_filter, uint32_t address_u,
                                           uint32_t address_v) {
    GpuSession* s = session(host);
    if (!s) return 0;
    gpu::SamplerDesc desc;
    desc.min_filter = min_filter == BAMBOO_NATIVE_GPU_FILTER_NEAREST
                          ? gpu::FilterMode::Nearest : gpu::FilterMode::Linear;
    desc.mag_filter = mag_filter == BAMBOO_NATIVE_GPU_FILTER_NEAREST
                          ? gpu::FilterMode::Nearest : gpu::FilterMode::Linear;
    auto address = [](uint32_t v) {
        switch (v) {
            case BAMBOO_NATIVE_GPU_ADDRESS_REPEAT: return gpu::AddressMode::Repeat;
            case BAMBOO_NATIVE_GPU_ADDRESS_MIRRORED_REPEAT: return gpu::AddressMode::MirroredRepeat;
            default: return gpu::AddressMode::ClampToEdge;
        }
    };
    desc.address_u = address(address_u);
    desc.address_v = address(address_v);
    desc.label = "native gpu sampler";
    gpu::Sampler sampler = s->device.create_sampler(desc);
    if (!sampler.valid()) {
        s->set_error("gpu: create_sampler failed");
        return 0;
    }
    GpuSession::Resource resource;
    resource.kind = GpuSession::Resource::Kind::Sampler;
    resource.sampler = sampler;
    return s->add(std::move(resource));
}

void c_destroy_sampler(void* host, bamboo_native_gpu_sampler handle) {
    GpuSession* s = session(host);
    if (!s) return;
    auto it = s->resources.find(handle);
    if (it != s->resources.end() && it->second.kind == GpuSession::Resource::Kind::Sampler)
        s->resources.erase(it);
}

bamboo_native_gpu_shader c_compile_shader(void* host, const char* wgsl, const char* label,
                                          char* diagnostics, size_t diagnostics_capacity) {
    GpuSession* s = session(host);
    if (diagnostics && diagnostics_capacity) diagnostics[0] = '\0';
    if (!s || !wgsl) return 0;
    gpu::ShaderDesc desc;
    desc.label = label ? label : "native gpu shader";
    desc.wgsl = wgsl;
    gpu::ShaderModule module = s->device.compile_shader(desc);
    copy_to_buffer(diagnostics, diagnostics_capacity, module.diagnostics());
    if (!module.valid()) {
        s->set_error("gpu: shader compilation failed: " + module.diagnostics());
        return 0;
    }
    GpuSession::Resource resource;
    resource.kind = GpuSession::Resource::Kind::Shader;
    resource.shader = module;
    return s->add(std::move(resource));
}

void c_destroy_shader(void* host, bamboo_native_gpu_shader handle) {
    GpuSession* s = session(host);
    if (!s) return;
    auto it = s->resources.find(handle);
    if (it != s->resources.end() && it->second.kind == GpuSession::Resource::Kind::Shader)
        s->resources.erase(it);
}

bamboo_native_gpu_bind_group_layout c_create_bind_group_layout(
    void* host, const bamboo_native_gpu_bind_group_layout_entry* entries,
    uint32_t count, const char* label) {
    GpuSession* s = session(host);
    if (!s || count > 32 || (count > 0 && !entries)) return 0;
    gpu::BindGroupLayoutDesc desc;
    desc.label = label ? label : "native gpu layout";
    for (uint32_t i = 0; i < count; ++i) {
        const auto& e = entries[i];
        if (e.struct_size != 0 && e.struct_size < sizeof(e)) {
            s->set_error("gpu: bind group layout entry struct_size too small");
            return 0;
        }
        gpu::BindGroupLayoutEntry entry;
        entry.binding = e.binding;
        entry.visibility = gpu::ShaderStage(e.visibility);
        switch (e.kind) {
            case BAMBOO_NATIVE_GPU_BINDING_UNIFORM_BUFFER:
                entry.kind = gpu::BindGroupLayoutEntry::Kind::UniformBuffer;
                break;
            case BAMBOO_NATIVE_GPU_BINDING_STORAGE_BUFFER:
                entry.kind = gpu::BindGroupLayoutEntry::Kind::StorageBuffer;
                break;
            case BAMBOO_NATIVE_GPU_BINDING_TEXTURE:
                entry.kind = gpu::BindGroupLayoutEntry::Kind::Texture;
                break;
            case BAMBOO_NATIVE_GPU_BINDING_SAMPLER:
                entry.kind = gpu::BindGroupLayoutEntry::Kind::Sampler;
                break;
            default:
                s->set_error("gpu: unknown bind group layout entry kind");
                return 0;
        }
        entry.min_binding_size = e.min_binding_size;
        entry.dynamic_offset = e.dynamic_offset != 0;
        entry.storage_read_only = e.storage_read_only != 0;
        desc.entries.push_back(entry);
    }
    gpu::BindGroupLayout layout = s->device.create_bind_group_layout(desc);
    if (!layout.valid()) {
        s->set_error("gpu: create_bind_group_layout failed");
        return 0;
    }
    GpuSession::Resource resource;
    resource.kind = GpuSession::Resource::Kind::Layout;
    resource.layout = layout;
    return s->add(std::move(resource));
}

void c_destroy_bind_group_layout(void* host, bamboo_native_gpu_bind_group_layout handle) {
    GpuSession* s = session(host);
    if (!s) return;
    auto it = s->resources.find(handle);
    if (it != s->resources.end() && it->second.kind == GpuSession::Resource::Kind::Layout)
        s->resources.erase(it);
}

bamboo_native_gpu_bind_group c_create_bind_group(
    void* host, bamboo_native_gpu_bind_group_layout layout_handle,
    const bamboo_native_gpu_bind_group_entry* entries, uint32_t count, const char* label) {
    GpuSession* s = session(host);
    if (!s || count > 32 || (count > 0 && !entries)) return 0;
    gpu::BindGroupLayout* raw_layout =
        s->typed<gpu::BindGroupLayout>(layout_handle, GpuSession::Resource::Kind::Layout);
    if (!raw_layout || !raw_layout->valid()) return 0;
    std::vector<gpu::BindGroupEntry> converted;
    converted.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const auto& e = entries[i];
        if (e.struct_size != 0 && e.struct_size < sizeof(e)) {
            s->set_error("gpu: bind group entry struct_size too small");
            return 0;
        }
        gpu::BindGroupEntry entry;
        entry.binding = e.binding;
        entry.offset = e.offset;
        entry.size = e.size;
        switch (e.kind) {
            case BAMBOO_NATIVE_GPU_BINDING_UNIFORM_BUFFER:
            case BAMBOO_NATIVE_GPU_BINDING_STORAGE_BUFFER: {
                gpu::Buffer* buffer = s->typed<gpu::Buffer>(e.resource,
                                                            GpuSession::Resource::Kind::Buffer);
                if (!buffer || !buffer->valid()) return 0;
                entry.kind = gpu::BindGroupEntry::Kind::Buffer;
                entry.buffer = *buffer;
                break;
            }
            case BAMBOO_NATIVE_GPU_BINDING_TEXTURE: {
                gpu::TextureView* view = s->typed<gpu::TextureView>(
                    e.resource, GpuSession::Resource::Kind::View);
                if (!view || !view->valid()) return 0;
                entry.kind = gpu::BindGroupEntry::Kind::Texture;
                entry.view = *view;
                break;
            }
            case BAMBOO_NATIVE_GPU_BINDING_SAMPLER: {
                gpu::Sampler* sampler = s->typed<gpu::Sampler>(
                    e.resource, GpuSession::Resource::Kind::Sampler);
                if (!sampler || !sampler->valid()) return 0;
                entry.kind = gpu::BindGroupEntry::Kind::Sampler;
                entry.sampler = *sampler;
                break;
            }
            default:
                s->set_error("gpu: unknown bind group entry kind");
                return 0;
        }
        converted.push_back(entry);
    }
    gpu::BindGroup group = s->device.create_bind_group(*raw_layout, converted);
    if (!group.valid()) {
        s->set_error("gpu: create_bind_group failed");
        return 0;
    }
    GpuSession::Resource resource;
    resource.kind = GpuSession::Resource::Kind::BindGroup;
    resource.bind_group = group;
    (void)label;
    return s->add(std::move(resource));
}

void c_destroy_bind_group(void* host, bamboo_native_gpu_bind_group handle) {
    GpuSession* s = session(host);
    if (!s) return;
    auto it = s->resources.find(handle);
    if (it != s->resources.end() && it->second.kind == GpuSession::Resource::Kind::BindGroup)
        s->resources.erase(it);
}

bamboo_native_gpu_pipeline c_create_pipeline(void* host,
                                             const bamboo_native_gpu_pipeline_desc* desc,
                                             char* diagnostics,
                                             size_t diagnostics_capacity) {
    GpuSession* s = session(host);
    if (diagnostics && diagnostics_capacity) diagnostics[0] = '\0';
    if (!s || !desc) return 0;
    if (desc->struct_size != 0 && desc->struct_size < sizeof(*desc)) {
        copy_to_buffer(diagnostics, diagnostics_capacity, "pipeline desc struct_size too small");
        return 0;
    }
    if (desc->layout_count > BAMBOO_NATIVE_MAX_BIND_GROUP_LAYOUTS) {
        copy_to_buffer(diagnostics, diagnostics_capacity, "too many bind group layouts");
        return 0;
    }
    gpu::ShaderModule* shader =
        s->typed<gpu::ShaderModule>(desc->shader, GpuSession::Resource::Kind::Shader);
    if (!shader || !shader->valid()) {
        copy_to_buffer(diagnostics, diagnostics_capacity, "pipeline references an invalid shader");
        return 0;
    }
    gpu::PipelineDesc pd;
    pd.shader = *shader;
    pd.vertex_entry = desc->vertex_entry ? desc->vertex_entry : "vs_main";
    pd.fragment_entry = desc->fragment_entry ? desc->fragment_entry : "";
    pd.label = desc->label ? desc->label : "native gpu pipeline";
    if (!map_format(desc->color_format, pd.color_format)) {
        copy_to_buffer(diagnostics, diagnostics_capacity, "unknown pipeline color format");
        return 0;
    }
    pd.blend = map_blend(desc->blend);
    pd.topology = map_topology(desc->topology);
    pd.cull_mode = map_cull(desc->cull_mode);
    for (uint32_t i = 0; i < desc->layout_count; ++i) {
        gpu::BindGroupLayout* layout =
            s->typed<gpu::BindGroupLayout>(desc->layouts[i],
                                           GpuSession::Resource::Kind::Layout);
        if (!layout || !layout->valid()) {
            copy_to_buffer(diagnostics, diagnostics_capacity,
                           "pipeline references an invalid bind group layout");
            return 0;
        }
        pd.layouts.push_back(*layout);
    }
    pd.vertex_layout.stride = desc->vertex_stride;
    if (desc->vertex_attribute_count > 0 && !desc->vertex_attributes) {
        copy_to_buffer(diagnostics, diagnostics_capacity, "null vertex attribute array");
        return 0;
    }
    for (uint32_t i = 0; i < desc->vertex_attribute_count; ++i) {
        const auto& a = desc->vertex_attributes[i];
        if (a.struct_size != 0 && a.struct_size < sizeof(a)) {
            copy_to_buffer(diagnostics, diagnostics_capacity,
                           "vertex attribute struct_size too small");
            return 0;
        }
        gpu::VertexAttribute attr;
        attr.shader_location = a.shader_location;
        if (!map_vertex_format(a.format, attr.format)) {
            copy_to_buffer(diagnostics, diagnostics_capacity, "unknown vertex format");
            return 0;
        }
        attr.offset = a.offset;
        pd.vertex_layout.attributes.push_back(attr);
    }
    pd.depth.enabled = desc->depth_enabled != 0;
    pd.depth.write = desc->depth_write != 0;
    pd.depth.compare = map_compare(desc->depth_compare);
    if (pd.depth.enabled && !map_format(desc->depth_format, pd.depth.format)) {
        copy_to_buffer(diagnostics, diagnostics_capacity, "unknown depth format");
        return 0;
    }
    if (pd.depth.enabled && desc->depth_format == BAMBOO_NATIVE_GPU_FORMAT_RGBA8_UNORM) {
        pd.depth.format = gpu::TextureFormat::Depth24Plus;
    }
    gpu::Pipeline pipeline = s->cache ? s->cache->get_or_create(pd) : gpu::Pipeline{};
    if (!pipeline.valid()) {
        copy_to_buffer(diagnostics, diagnostics_capacity, pipeline.diagnostics());
        s->set_error("gpu: pipeline creation failed: " + pipeline.diagnostics());
        return 0;
    }
    GpuSession::Resource resource;
    resource.kind = GpuSession::Resource::Kind::Pipeline;
    resource.pipeline = pipeline;
    return s->add(std::move(resource));
}

void c_destroy_pipeline(void* host, bamboo_native_gpu_pipeline handle) {
    GpuSession* s = session(host);
    if (!s) return;
    auto it = s->resources.find(handle);
    if (it != s->resources.end() && it->second.kind == GpuSession::Resource::Kind::Pipeline)
        s->resources.erase(it);
}

bamboo_native_gpu_render_pass c_begin_render_pass(
    void* host, uint64_t encoder, uint64_t target,
    const bamboo_native_gpu_render_pass_desc* desc) {
    GpuSession* s = session(host);
    if (!s || !s->encoder || !s->target) return 0;
    if (encoder != s->encoder_handle || target != s->target_handle) {
        s->set_error("gpu: begin_render_pass uses stale encoder/target handles");
        return 0;
    }
    gpu::RenderPassDesc rpd;
    if (desc) {
        if (desc->struct_size != 0 && desc->struct_size < sizeof(*desc)) {
            s->set_error("gpu: render pass desc struct_size too small");
            return 0;
        }
        rpd.color_load = map_load_op(desc->color_load);
        rpd.clear = {desc->clear_r, desc->clear_g, desc->clear_b, desc->clear_a};
        rpd.depth_load = map_load_op(desc->depth_load);
        rpd.depth_clear = desc->depth_clear;
        rpd.has_depth = desc->has_depth != 0;
    } else {
        rpd.color_load = gpu::LoadOp::Clear;
        rpd.clear = {0.0f, 0.0f, 0.0f, 1.0f};
    }
    auto pass = std::make_unique<gpu::RenderPass>(s->encoder->begin_render_pass(*s->target, rpd));
    if (!pass->active()) {
        s->set_error("gpu: begin_render_pass failed");
        return 0;
    }
    GpuSession::Resource resource;
    resource.kind = GpuSession::Resource::Kind::Pass;
    resource.pass = std::move(pass);
    return s->add(std::move(resource));
}

void c_end_render_pass(void* host, bamboo_native_gpu_render_pass handle) {
    GpuSession* s = session(host);
    if (!s) return;
    auto it = s->resources.find(handle);
    if (it == s->resources.end() || it->second.kind != GpuSession::Resource::Kind::Pass)
        return;
    if (it->second.pass) it->second.pass->end();
    s->resources.erase(it);
}

void c_render_pass_set_pipeline(void* host, bamboo_native_gpu_render_pass pass_handle,
                                bamboo_native_gpu_pipeline pipeline_handle) {
    GpuSession* s = session(host);
    if (!s) return;
    gpu::RenderPass* pass = s->typed<gpu::RenderPass>(pass_handle,
                                                      GpuSession::Resource::Kind::Pass);
    gpu::Pipeline* pipeline = s->typed<gpu::Pipeline>(pipeline_handle,
                                                      GpuSession::Resource::Kind::Pipeline);
    if (pass && pipeline) pass->set_pipeline(*pipeline);
}

void c_render_pass_set_bind_group(void* host, bamboo_native_gpu_render_pass pass_handle,
                                  uint32_t group, bamboo_native_gpu_bind_group group_handle) {
    GpuSession* s = session(host);
    if (!s) return;
    gpu::RenderPass* pass = s->typed<gpu::RenderPass>(pass_handle,
                                                      GpuSession::Resource::Kind::Pass);
    gpu::BindGroup* bind_group = s->typed<gpu::BindGroup>(
        group_handle, GpuSession::Resource::Kind::BindGroup);
    if (pass && bind_group) pass->set_bind_group(group, *bind_group);
}

void c_render_pass_set_vertex_buffer(void* host, bamboo_native_gpu_render_pass pass_handle,
                                     uint32_t slot, bamboo_native_gpu_buffer buffer_handle,
                                     uint64_t offset) {
    GpuSession* s = session(host);
    if (!s) return;
    gpu::RenderPass* pass = s->typed<gpu::RenderPass>(pass_handle,
                                                      GpuSession::Resource::Kind::Pass);
    gpu::Buffer* buffer = s->typed<gpu::Buffer>(buffer_handle,
                                                GpuSession::Resource::Kind::Buffer);
    if (pass && buffer) pass->set_vertex_buffer(slot, *buffer, offset);
}

void c_render_pass_set_index_buffer(void* host, bamboo_native_gpu_render_pass pass_handle,
                                    bamboo_native_gpu_buffer buffer_handle, uint64_t offset) {
    GpuSession* s = session(host);
    if (!s) return;
    gpu::RenderPass* pass = s->typed<gpu::RenderPass>(pass_handle,
                                                      GpuSession::Resource::Kind::Pass);
    gpu::Buffer* buffer = s->typed<gpu::Buffer>(buffer_handle,
                                                GpuSession::Resource::Kind::Buffer);
    if (pass && buffer) pass->set_index_buffer(*buffer, offset);
}

void c_render_pass_set_viewport(void* host, bamboo_native_gpu_render_pass pass_handle,
                                float x, float y, float width, float height,
                                float min_depth, float max_depth) {
    GpuSession* s = session(host);
    if (!s) return;
    gpu::RenderPass* pass = s->typed<gpu::RenderPass>(pass_handle,
                                                      GpuSession::Resource::Kind::Pass);
    if (pass) pass->set_viewport(x, y, width, height, min_depth, max_depth);
}

void c_render_pass_set_scissor(void* host, bamboo_native_gpu_render_pass pass_handle,
                               uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    GpuSession* s = session(host);
    if (!s) return;
    gpu::RenderPass* pass = s->typed<gpu::RenderPass>(pass_handle,
                                                      GpuSession::Resource::Kind::Pass);
    if (pass) pass->set_scissor(x, y, width, height);
}

void c_render_pass_draw(void* host, bamboo_native_gpu_render_pass pass_handle,
                        uint32_t vertex_count, uint32_t instance_count,
                        uint32_t first_vertex, uint32_t first_instance) {
    GpuSession* s = session(host);
    if (!s) return;
    gpu::RenderPass* pass = s->typed<gpu::RenderPass>(pass_handle,
                                                      GpuSession::Resource::Kind::Pass);
    if (pass) pass->draw(vertex_count, instance_count, first_vertex, first_instance);
}

void c_render_pass_draw_indexed(void* host, bamboo_native_gpu_render_pass pass_handle,
                                uint32_t index_count, uint32_t instance_count,
                                uint32_t first_index, int32_t base_vertex,
                                uint32_t first_instance) {
    GpuSession* s = session(host);
    if (!s) return;
    gpu::RenderPass* pass = s->typed<gpu::RenderPass>(pass_handle,
                                                      GpuSession::Resource::Kind::Pass);
    if (pass) pass->draw_indexed(index_count, instance_count, first_index, base_vertex,
                                 first_instance);
}

const char* c_last_error(void* host) {
    GpuSession* s = session(host);
    return s ? s->error.c_str() : "";
}

} // namespace

const bamboo_native_gpu_api* host_gpu_api_table() {
    static const bamboo_native_gpu_api table = [] {
        bamboo_native_gpu_api api{};
        api.struct_size = sizeof(api);
        api.api_version = BAMBOO_NATIVE_ABI_VERSION;
        api.create_buffer = &c_create_buffer;
        api.destroy_buffer = &c_destroy_buffer;
        api.write_buffer = &c_write_buffer;
        api.create_texture = &c_create_texture;
        api.destroy_texture = &c_destroy_texture;
        api.write_texture = &c_write_texture;
        api.create_texture_view = &c_create_texture_view;
        api.destroy_texture_view = &c_destroy_texture_view;
        api.create_sampler = &c_create_sampler;
        api.destroy_sampler = &c_destroy_sampler;
        api.compile_shader = &c_compile_shader;
        api.destroy_shader = &c_destroy_shader;
        api.create_bind_group_layout = &c_create_bind_group_layout;
        api.destroy_bind_group_layout = &c_destroy_bind_group_layout;
        api.create_bind_group = &c_create_bind_group;
        api.destroy_bind_group = &c_destroy_bind_group;
        api.create_pipeline = &c_create_pipeline;
        api.destroy_pipeline = &c_destroy_pipeline;
        api.begin_render_pass = &c_begin_render_pass;
        api.end_render_pass = &c_end_render_pass;
        api.render_pass_set_pipeline = &c_render_pass_set_pipeline;
        api.render_pass_set_bind_group = &c_render_pass_set_bind_group;
        api.render_pass_set_vertex_buffer = &c_render_pass_set_vertex_buffer;
        api.render_pass_set_index_buffer = &c_render_pass_set_index_buffer;
        api.render_pass_set_viewport = &c_render_pass_set_viewport;
        api.render_pass_set_scissor = &c_render_pass_set_scissor;
        api.render_pass_draw = &c_render_pass_draw;
        api.render_pass_draw_indexed = &c_render_pass_draw_indexed;
        api.last_error = &c_last_error;
        return api;
    }();
    return &table;
}

std::shared_ptr<GpuSession> create_gpu_session(const gpu::Device& device) {
    if (!device.valid()) return nullptr;
    return std::make_shared<GpuSession>(device);
}

bool gpu_session_begin_frame(GpuSession& session, gpu::CommandEncoder& encoder,
                             const gpu::OffscreenTarget& target,
                             uint64_t& encoder_handle, uint64_t& target_handle) {
    if (!encoder.valid() || !target.valid()) return false;
    session.encoder = &encoder;
    session.target = &target;
    session.encoder_handle = kEncoderHandle;
    session.target_handle = kTargetHandle;
    encoder_handle = kEncoderHandle;
    target_handle = kTargetHandle;
    session.error.clear();
    return true;
}

void gpu_session_end_frame(GpuSession& session) {
    for (auto it = session.resources.begin(); it != session.resources.end();) {
        if (it->second.kind == GpuSession::Resource::Kind::Pass) {
            if (it->second.pass) it->second.pass->end();
            it = session.resources.erase(it);
        } else {
            ++it;
        }
    }
    session.encoder = nullptr;
    session.target = nullptr;
    session.encoder_handle = 0;
    session.target_handle = 0;
}

const std::string& gpu_session_error(const GpuSession& session) { return session.error; }

void gpu_session_clear_resources(GpuSession& session) {
    session.resources.clear();
    session.encoder = nullptr;
    session.target = nullptr;
    session.encoder_handle = 0;
    session.target_handle = 0;
}

} // namespace bamboo::native::detail
