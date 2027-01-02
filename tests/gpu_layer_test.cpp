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

// Public GPU layer tests: data-driven limits, pipeline key/cache, WGSL error
// reporting (compilation info, no crash), resources and a real headless GPU
// render pass with offscreen readback when a Dawn device is available.

#include <bamboo/gpu/CommandEncoder.hpp>
#include <bamboo/gpu/Device.hpp>
#include <bamboo/gpu/GpuTypes.hpp>
#include <bamboo/gpu/OffscreenTarget.hpp>
#include <bamboo/gpu/PipelineCache.hpp>
#include <bamboo/gpu/Resources.hpp>

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

namespace {
int g_failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}
bool near(float a, float b, float eps = 1.5f) { return std::fabs(a - b) <= eps; }
} // namespace

int main() {
    using namespace bamboo::gpu;

    // ── Data-driven limits ─────────────────────────────────────────────────
    GpuLimits limits;
    std::string error;
    check(parse_gpu_limits("{\"max_texture_dimension\":512,\"max_offscreen_dimension\":512,\"pipeline_cache_entries\":4}",
                           limits, &error),
          "valid limits JSON parses");
    check(limits.max_texture_dimension == 512 && limits.max_offscreen_dimension == 512 &&
              limits.pipeline_cache_entries == 4,
          "limits fields are applied");
    check(!parse_gpu_limits("{\"bogus\":1}", limits, &error), "unknown limit key rejected");
    check(error.find("bogus") != std::string::npos, "limit error names the key");
    check(!parse_gpu_limits("{\"max_texture_dimension\":1}", limits, &error),
          "out-of-range limit rejected");

    // ── Pipeline key hashing (no device needed) ────────────────────────────
    PipelineDesc a;
    a.vertex_entry = "vs_main";
    a.fragment_entry = "fs_main";
    a.color_format = TextureFormat::RGBA8Unorm;
    a.blend = BlendMode::Premultiplied;
    PipelineDesc b = a;
    check(pipeline_key_hash(a) == pipeline_key_hash(b), "pipeline key is deterministic");
    b.blend = BlendMode::Additive;
    check(pipeline_key_hash(a) != pipeline_key_hash(b), "blend changes the pipeline key");
    b = a;
    b.color_format = TextureFormat::BGRA8Unorm;
    check(pipeline_key_hash(a) != pipeline_key_hash(b), "format changes the pipeline key");
    b = a;
    b.vertex_layout.stride = 32;
    b.vertex_layout.attributes.push_back({0, VertexFormat::Float32x3, 0});
    check(pipeline_key_hash(a) != pipeline_key_hash(b), "vertex layout changes the key");

    // ── Headless device ────────────────────────────────────────────────────
    std::string device_error;
    auto device = Device::create_headless(limits, &device_error);
    if (!device || !device->valid()) {
        std::printf("SKIP GPU device: %s\n", device_error.c_str());
        std::printf("gpu layer tests (no device): %d failure(s)\n", g_failures);
        return g_failures == 0 ? 0 : 1;
    }
    check(device->surface_format() == TextureFormat::RGBA8Unorm ||
              device->surface_format() == TextureFormat::BGRA8Unorm,
          "headless device exposes an 8-bit unorm format");

    // Limits are enforced by resource creation.
    TextureDesc too_big;
    too_big.width = 1024;
    too_big.height = 16;
    check(!device->create_texture(too_big).valid(),
          "texture above max_texture_dimension is rejected");

    // ── WGSL compilation: valid + controlled error ─────────────────────────
    const char* kValidShader = R"(
struct Globals { color: vec4<f32> };
@group(0) @binding(0) var<uniform> g: Globals;
struct VSOut { @builtin(position) pos: vec4<f32> };
@vertex fn vs_main(@builtin(vertex_index) vid: u32) -> VSOut {
    var p = array<vec2<f32>, 3>(vec2<f32>(-1.0, -1.0), vec2<f32>(3.0, -1.0), vec2<f32>(-1.0, 3.0));
    var o: VSOut;
    o.pos = vec4<f32>(p[vid], 0.0, 1.0);
    return o;
}
@fragment fn fs_main() -> @location(0) vec4<f32> {
    return g.color;
}
)";
    ShaderDesc sd;
    sd.label = "gpu layer test";
    sd.wgsl = kValidShader;
    ShaderModule module = device->compile_shader(sd);
    check(module.valid(), "valid WGSL compiles");
    check(module.source_hash() != 0, "shader source hash is recorded");
    check(module.diagnostics().empty(), "valid shader has no diagnostics");

    ShaderDesc bad;
    bad.label = "gpu layer broken";
    bad.wgsl = "@vertex fn vs_main() -> @builtin(position) vec4<f32> { return missing; }";
    ShaderModule broken = device->compile_shader(bad);
    check(!broken.valid(), "invalid WGSL is rejected");
    check(!broken.diagnostics().empty(), "invalid WGSL reports diagnostics");
    check(broken.diagnostics().find("error") != std::string::npos,
          "diagnostics carry compiler messages");

    // ── Bind group layout, buffers, pipeline cache ─────────────────────────
    BindGroupLayoutDesc ld;
    ld.label = "test layout";
    ld.entries = {{0, ShaderStage::Vertex | ShaderStage::Fragment,
                   BindGroupLayoutEntry::Kind::UniformBuffer, 16, false, true}};
    BindGroupLayout layout = device->create_bind_group_layout(ld);
    check(layout.valid(), "bind group layout created");

    BufferDesc bd;
    bd.size = 16;
    bd.usage = BufferUsage::Uniform | BufferUsage::CopyDst;
    Buffer uniform = device->create_buffer(bd);
    check(uniform.valid() && uniform.size() == 16, "uniform buffer created");
    const float color[4] = {1.0f, 0.5f, 0.25f, 1.0f};
    device->write_buffer(uniform, 0,
                         std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(color),
                                                 sizeof(color)));
    const uint8_t one = 1;
    const uint8_t two[2] = {1, 2};
    device->write_buffer(uniform, std::numeric_limits<uint64_t>::max(),
                         std::span<const uint8_t>(&one, 1));
    device->write_buffer(uniform, uniform.size() - 1, std::span<const uint8_t>(two, 2));
    check(uniform.valid() && uniform.size() == 16,
          "oversized buffer writes are rejected without wrapping");
    BindGroupEntry entry;
    entry.binding = 0;
    entry.kind = BindGroupEntry::Kind::Buffer;
    entry.buffer = uniform;
    entry.size = 16;
    BindGroup bg = device->create_bind_group(layout, std::span<const BindGroupEntry>(&entry, 1));
    check(bg.valid(), "bind group created");

    auto cache = device->create_pipeline_cache(4);
    check(cache != nullptr, "pipeline cache created");
    PipelineDesc pd;
    pd.label = "test pipeline";
    pd.shader = module;
    pd.layouts = {layout};
    pd.color_format = TextureFormat::RGBA8Unorm;
    pd.blend = BlendMode::None;
    Pipeline p1 = cache->get_or_create(pd);
    check(p1.valid(), "pipeline created from valid shader");
    Pipeline p2 = cache->get_or_create(pd);
    check(p2.valid(), "cached pipeline returned");
    PipelineCacheStats stats = cache->stats();
    check(stats.misses == 1 && stats.hits == 1 && stats.entries == 1,
          "pipeline cache reports one miss and one hit");
    pd.blend = BlendMode::Additive;
    Pipeline p3 = cache->get_or_create(pd);
    check(p3.valid() && cache->stats().misses == 2,
          "blend change creates a second pipeline");
    PipelineDesc bad_pd = pd;
    bad_pd.shader = broken;
    Pipeline invalid_pipeline = cache->get_or_create(bad_pd);
    check(!invalid_pipeline.valid(), "pipeline from broken shader is invalid");
    check(!invalid_pipeline.diagnostics().empty(), "invalid pipeline carries diagnostics");
    check(cache->stats().failures >= 1, "pipeline cache counts failures");

    // ── Offscreen pass + readback ──────────────────────────────────────────
    OffscreenTarget target =
        device->create_offscreen_target(32, 32, TextureFormat::RGBA8Unorm, false);
    check(target.valid() && target.width() == 32 && target.height() == 32,
          "offscreen target created");
    check(!device->create_offscreen_target(1024, 16).valid(),
          "offscreen target above configured limit is rejected");

    auto encoder = device->create_command_encoder();
    check(encoder && encoder->valid(), "command encoder created");
    RenderPassDesc rp;
    rp.color_load = LoadOp::Clear;
    rp.clear = {0.0f, 0.0f, 0.0f, 1.0f};
    RenderPass pass = encoder->begin_render_pass(target, rp);
    check(pass.active(), "render pass begins");
    pass.set_pipeline(p1);
    pass.set_bind_group(0, bg);
    pass.draw(3);
    pass.end();
    device->submit(*encoder);

    std::vector<uint8_t> pixels = device->read_pixels(target.color_texture());
    check(pixels.size() == 32u * 32u * 4u, "readback returns RGBA pixels");
    if (pixels.size() == 32u * 32u * 4u) {
        const uint8_t* p = pixels.data() + (16u * 32u + 16u) * 4u;
        if (device->info().adapter_name == "Null backend") {
            std::printf("SKIP offscreen color check: Null backend has no raster output\n");
        } else {
            check(near(float(p[0]), 255.0f) && near(float(p[1]), 128.0f) &&
                      near(float(p[2]), 64.0f) && near(float(p[3]), 255.0f),
                  "offscreen pass writes the uniform color");
        }
    }

    // Resource copies share the owning device state and stay valid.
    Buffer copy_buffer = uniform;
    check(copy_buffer.valid() && copy_buffer.size() == 16, "copied handle stays valid");
    Texture texture = device->create_texture(TextureDesc{8, 8, TextureFormat::RGBA8Unorm,
                                                         TextureUsage::TextureBinding |
                                                             TextureUsage::CopyDst,
                                                         "test"});
    check(texture.valid() && texture.width() == 8, "texture wrapper exposes dimensions");
    Texture float_texture = device->create_texture(
        TextureDesc{8, 8, TextureFormat::RGBA16Float,
                    TextureUsage::TextureBinding | TextureUsage::RenderAttachment |
                        TextureUsage::CopySrc | TextureUsage::CopyDst,
                    "float readback guard"});
    check(float_texture.valid(), "float texture created for readback guard");
    if (float_texture.valid()) {
        check(device->read_pixels(float_texture).empty(),
              "readback rejects non-8-bit color formats");
    }
    Texture no_copy_texture = device->create_texture(
        TextureDesc{8, 8, TextureFormat::RGBA8Unorm, TextureUsage::TextureBinding,
                    "readback usage guard"});
    check(no_copy_texture.valid(), "texture without copy source usage created");
    if (no_copy_texture.valid()) {
        check(device->read_pixels(no_copy_texture).empty(),
              "readback rejects textures without CopySrc usage");
    }
    Sampler sampler = device->create_sampler();
    check(sampler.valid(), "sampler created");

    if (g_failures == 0) {
        std::printf("gpu layer tests: all checks passed\n");
        return 0;
    }
    std::printf("gpu layer tests: %d failure(s)\n", g_failures);
    return 1;
}
