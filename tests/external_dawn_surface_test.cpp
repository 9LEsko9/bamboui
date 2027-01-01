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

// ExternalDawnSurface tests: API defaults, callback lifecycle, headless GPU
// draw & pixel readback, compute-to-render ordering, depth occlusion (Near->Far
// vs Far->Near and depth disabled), resize, zero-size, multi-surface isolation,
// fixed-grid animation scheduling, worker-thread concurrent invalidation, and
// create/destroy/resize stress loops.

#include <bamboo/core/frame.hpp>
#include <bamboo/gpu/Device.hpp>
#include <bamboo/gpu/ExternalDawnSurface.hpp>
#include <bamboo/gpu/OffscreenTarget.hpp>
#include <bamboo/ui/element.hpp>
#include <bamboo/ui/layout.hpp>
#include <bamboo/ui/theme.hpp>

#include "gpu/bridge.hpp"
#include "render/renderer.hpp"

#include <dawn/webgpu_cpp.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
        std::fflush(stdout);
    }
}

struct TriVertex {
    float x, y, z;
    float r, g, b;
};

constexpr const char* kTriWgsl = R"(
struct VsIn {
    @location(0) pos : vec3<f32>,
    @location(1) col : vec3<f32>,
};
struct VsOut {
    @builtin(position) pos : vec4<f32>,
    @location(0) col : vec3<f32>,
};
@vertex fn vs_main(in : VsIn) -> VsOut {
    var out : VsOut;
    out.pos = vec4<f32>(in.pos, 1.0);
    out.col = in.col;
    return out;
}
@fragment fn fs_main(in : VsOut) -> @location(0) vec4<f32> {
    return vec4<f32>(in.col, 1.0);
}
)";

constexpr const char* kComputeWgsl = R"(
@group(0) @binding(0) var<storage, read_write> out_color : vec4<f32>;
@compute @workgroup_size(1) fn cs_main() {
    out_color = vec4<f32>(0.15, 0.85, 0.35, 1.0);
}
)";

constexpr const char* kReadStorageWgsl = R"(
@group(0) @binding(0) var<storage, read> in_color : vec4<f32>;
@vertex fn vs_main(@builtin(vertex_index) vid : u32) -> @builtin(position) vec4<f32> {
    var pos = array<vec2<f32>, 3>(
        vec2<f32>(-1.0, -1.0),
        vec2<f32>( 3.0, -1.0),
        vec2<f32>(-1.0,  3.0)
    );
    return vec4<f32>(pos[vid], 0.0, 1.0);
}
@fragment fn fs_main() -> @location(0) vec4<f32> {
    return in_color;
}
)";

wgpu::RenderPipeline make_tri_pipeline(wgpu::Device dev, bool with_depth) {
    wgpu::ShaderSourceWGSL wgsl{};
    wgsl.code = kTriWgsl;
    wgpu::ShaderModuleDescriptor smd{};
    smd.nextInChain = &wgsl;
    wgpu::ShaderModule mod = dev.CreateShaderModule(&smd);

    wgpu::VertexAttribute attrs[2]{};
    attrs[0].format = wgpu::VertexFormat::Float32x3;
    attrs[0].offset = 0;
    attrs[0].shaderLocation = 0;
    attrs[1].format = wgpu::VertexFormat::Float32x3;
    attrs[1].offset = 12;
    attrs[1].shaderLocation = 1;
    wgpu::VertexBufferLayout vbl{};
    vbl.arrayStride = sizeof(TriVertex);
    vbl.attributeCount = 2;
    vbl.attributes = attrs;

    wgpu::ColorTargetState cts{};
    cts.format = wgpu::TextureFormat::RGBA8Unorm;
    wgpu::FragmentState fs{};
    fs.module = mod;
    fs.entryPoint = "fs_main";
    fs.targetCount = 1;
    fs.targets = &cts;

    wgpu::RenderPipelineDescriptor rpd{};
    rpd.vertex.module = mod;
    rpd.vertex.entryPoint = "vs_main";
    rpd.vertex.bufferCount = 1;
    rpd.vertex.buffers = &vbl;
    rpd.fragment = &fs;
    rpd.primitive.topology = wgpu::PrimitiveTopology::TriangleList;

    wgpu::DepthStencilState ds{};
    if (with_depth) {
        ds.format = wgpu::TextureFormat::Depth32Float;
        ds.depthWriteEnabled = wgpu::OptionalBool::True;
        ds.depthCompare = wgpu::CompareFunction::Less;
        rpd.depthStencil = &ds;
    }
    return dev.CreateRenderPipeline(&rpd);
}

bool render_single_surface(bamboo::render::Renderer& renderer,
                           const std::shared_ptr<bamboo::gpu::Device>& device,
                           const std::shared_ptr<bamboo::gpu::ExternalDawnSurface>& surface,
                           uint32_t w, uint32_t h, double now_s,
                           std::vector<uint8_t>* out_pixels) {
    using namespace bamboo;
    Frame frame;
    frame.begin(float(w), float(h), 1);
    bamboo::detail::set_frame(&frame);
    Element root = div().w(px(float(w))).h(px(float(h))).custom_paint(surface);
    frame.append(frame.root(), root.id());
    layout::compute(frame, frame.root(), float(w), float(h), 1.0f);

    gpu::OffscreenTarget target = device->create_offscreen_target(
        w, h, gpu::TextureFormat::RGBA8Unorm, false);
    if (!target.valid()) {
        bamboo::detail::set_frame(nullptr);
        return false;
    }
    renderer.render(frame, Theme::dark(),
                    gpu::bridge::view(target.color_view()),
                    gpu::bridge::texture(target.color_texture()), 1.0f, now_s, false);
    if (out_pixels) {
        *out_pixels = device->read_pixels(target.color_texture());
    }
    bamboo::detail::set_frame(nullptr);
    return !out_pixels || out_pixels->size() == size_t(w) * size_t(h) * 4u;
}

} // namespace

int main() {
    using namespace bamboo;
    using namespace bamboo::gpu;

    // ── 1. API defaults, callbacks, invalidation, error handling (no GPU) ──
    {
        ExternalDawnSurface surf;
        check(surf.kind() == CustomPaintKind::ExternalDawn, "kind is ExternalDawn");
        check(!surf.with_depth(), "depth disabled by default");
        check(!surf.animated(), "animated false by default");
        check(surf.paint_hz() == 0.0f, "paint_hz 0 by default");
        check(!surf.premultiplied(), "premultiplied false by default");
        check(!surf.failed(), "not failed by default");
        check(surf.error().empty(), "error empty by default");

        surf.set_paint_hz(-15.0f);
        check(surf.paint_hz() == 0.0f, "negative paint_hz clamped to 0");
        surf.set_paint_hz(60.0f);
        check(surf.paint_hz() == 60.0f, "positive paint_hz stored");
        // Non-finite / extreme cadences must not reach the pacing loop, where
        // step = 1/hz would degenerate to 0 (inf) or spin (huge finite).
        surf.set_paint_hz(std::numeric_limits<float>::infinity());
        check(surf.paint_hz() == 0.0f, "infinite paint_hz rejected to 0");
        surf.set_paint_hz(std::numeric_limits<float>::quiet_NaN());
        check(surf.paint_hz() == 0.0f, "NaN paint_hz rejected to 0");
        surf.set_paint_hz(1.0e30f);
        check(surf.paint_hz() == 1000.0f, "extreme paint_hz capped at 1000");

        const uint64_t g0 = surf.generation();
        surf.invalidate();
        check(surf.generation() == g0 + 1, "invalidate increments generation");

        // Empty callback returns true cleanly
        ExternalDawnContext dummy{};
        std::string err;
        check(surf.record(dummy, &err), "empty record callback succeeds");

        // Failing callback sets failed() and error(), then recovers
        surf.set_record_callback([](const ExternalDawnContext&, std::string* e) {
            if (e) *e = "simulated failure";
            return false;
        });
        check(!surf.record(dummy, &err), "failing callback returns false");
        check(surf.failed() && surf.error() == "simulated failure", "error captured");

        int post_calls = 0;
        int shutdown_calls = 0;
        surf.set_post_submit_callback([&](double) { ++post_calls; });
        surf.set_shutdown_callback([&]() { ++shutdown_calls; });
        surf.frame_complete(1.0);
        surf.notify_shutdown();
        check(post_calls == 1, "post_submit callback fires");
        check(shutdown_calls == 1, "shutdown callback fires");
        // Same surface attached to several nodes / renderer entries must not
        // re-fire shutdown until it records again.
        surf.notify_shutdown();
        surf.notify_shutdown();
        check(shutdown_calls == 1, "duplicate notify_shutdown is a no-op");
        (void)surf.record(dummy, &err); // failing callback; still re-arms shutdown
        surf.notify_shutdown();
        check(shutdown_calls == 2, "shutdown fires again after recording again");

        // Replacement & removal
        surf.set_record_callback([](const ExternalDawnContext&, std::string*) { return true; });
        check(surf.record(dummy, &err) && !surf.failed() && surf.error().empty(),
              "callback recovery clears failed/error");
        surf.set_record_callback({});
        surf.set_post_submit_callback({});
        surf.set_shutdown_callback({});
        surf.frame_complete(2.0);
        surf.notify_shutdown();
        check(post_calls == 1 && shutdown_calls == 2, "cleared callbacks do not fire");
    }

    // ── 2. Thread-safety stress: concurrent invalidations + callback swaps ──
    {
        ExternalDawnSurface surf;
        std::atomic<bool> stop{false};
        std::vector<std::thread> workers;
        for (int t = 0; t < 4; ++t) {
            workers.emplace_back([&]() {
                for (int i = 0; i < 500; ++i) {
                    surf.invalidate();
                    (void)surf.content_signature(double(i) * 0.001);
                }
            });
        }
        for (int i = 0; i < 200; ++i) {
            surf.set_record_callback([](const ExternalDawnContext&, std::string*) { return true; });
            ExternalDawnContext ctx{};
            (void)surf.record(ctx, nullptr);
        }
        stop.store(true);
        for (auto& th : workers) th.join();
        check(surf.generation() == 1 + 4 * 500, "all concurrent invalidations accounted for");
    }

    // ── 3. Headless GPU integration tests ───────────────────────────────────
    std::string gpu_err;
    auto device = Device::create_headless({}, &gpu_err);
    if (!device || !device->valid()) {
        std::printf("SKIP headless GPU ExternalDawnSurface tests (%s)\n", gpu_err.c_str());
        std::printf("external dawn surface tests: %d failure(s)\n", g_failures);
        return g_failures == 0 ? 0 : 1;
    }

    render::Renderer renderer;
    check(renderer.init(gpu::bridge::device(*device), gpu::bridge::queue(*device),
                        wgpu::TextureFormat::RGBA8Unorm),
          "headless renderer init");

    // 3a. Shared device identity, clear color, and post-submit hook
    {
        auto surf = std::make_shared<ExternalDawnSurface>();
        bool saw_identity = false;
        int record_calls = 0;
        int post_submits = 0;
        surf->set_post_submit_callback([&](double) { ++post_submits; });
        surf->set_record_callback([&](const ExternalDawnContext& ctx, std::string*) {
            ++record_calls;
            saw_identity = (ctx.struct_size == sizeof(ExternalDawnContext)) &&
                           (ctx.abi_version == kExternalDawnAbiVersion) &&
                           (ctx.device == gpu::bridge::device(*device).Get()) &&
                           (ctx.queue == gpu::bridge::queue(*device).Get()) &&
                           (ctx.command_encoder != nullptr) &&
                           (ctx.color_view != nullptr) &&
                           (ctx.depth_view == nullptr) &&
                           (!ctx.depth_enabled) &&
                           (ctx.color_format == TextureFormat::RGBA8Unorm) &&
                           (ctx.sample_count == 1) &&
                           (ctx.width == 64 && ctx.height == 64);
            wgpu::CommandEncoder enc(ctx.command_encoder);
            wgpu::TextureView cv(ctx.color_view);
            wgpu::RenderPassColorAttachment ca{};
            ca.view = cv;
            ca.loadOp = wgpu::LoadOp::Clear;
            ca.storeOp = wgpu::StoreOp::Store;
            ca.clearValue = {0.9, 0.2, 0.3, 1.0};
            wgpu::RenderPassDescriptor rpd{};
            rpd.colorAttachmentCount = 1;
            rpd.colorAttachments = &ca;
            auto pass = enc.BeginRenderPass(&rpd);
            pass.End();
            return true;
        });

        std::vector<uint8_t> px;
        check(render_single_surface(renderer, device, surf, 64, 64, 0.0, &px),
              "clear color render succeeds");
        check(saw_identity, "shared device/queue/instance/encoder/format identity verified");
        check(record_calls == 1 && post_submits == 1, "record and post_submit called once");
        const size_t mid = (32u * 64u + 32u) * 4u;
        check(px[mid + 0] > 210 && px[mid + 1] < 70 && px[mid + 2] > 60 && px[mid + 3] > 240,
              "clear color pixels composited accurately");

        // Static scene: second render without invalidate() must NOT re-record
        check(render_single_surface(renderer, device, surf, 64, 64, 1.0, nullptr),
              "static second frame succeeds");
        check(record_calls == 1, "static surface skips redundant record without invalidate()");

        // Explicit invalidate triggers exactly one re-record
        surf->invalidate();
        check(render_single_surface(renderer, device, surf, 64, 64, 2.0, nullptr),
              "invalidated frame succeeds");
        check(record_calls == 2, "invalidate() triggers record once");
    }

    // 3b. Depth correctness (Near->Far vs Far->Near + Depth Disabled)
    {
        wgpu::Device raw_dev = gpu::bridge::device(*device);
        wgpu::Queue raw_q = gpu::bridge::queue(*device);
        wgpu::RenderPipeline pipe_depth = make_tri_pipeline(raw_dev, true);
        wgpu::RenderPipeline pipe_nodepth = make_tri_pipeline(raw_dev, false);

        const TriVertex near_red[3] = {
            {-0.8f, -0.8f, 0.2f, 1.0f, 0.0f, 0.0f},
            { 0.8f, -0.8f, 0.2f, 1.0f, 0.0f, 0.0f},
            { 0.0f,  0.8f, 0.2f, 1.0f, 0.0f, 0.0f},
        };
        const TriVertex far_blue[3] = {
            {-0.8f, -0.8f, 0.8f, 0.0f, 0.0f, 1.0f},
            { 0.8f, -0.8f, 0.8f, 0.0f, 0.0f, 1.0f},
            { 0.0f,  0.8f, 0.8f, 0.0f, 0.0f, 1.0f},
        };
        auto make_vbo = [&](const TriVertex* v) {
            wgpu::BufferDescriptor bd{};
            bd.size = sizeof(TriVertex) * 3;
            bd.usage = wgpu::BufferUsage::Vertex | wgpu::BufferUsage::CopyDst;
            wgpu::Buffer b = raw_dev.CreateBuffer(&bd);
            raw_q.WriteBuffer(b, 0, v, bd.size);
            return b;
        };
        wgpu::Buffer vbo_near = make_vbo(near_red);
        wgpu::Buffer vbo_far = make_vbo(far_blue);

        auto run_depth_case = [&](bool with_depth, bool near_first) -> std::array<uint8_t, 4> {
            auto surf = std::make_shared<ExternalDawnSurface>();
            surf->set_with_depth(with_depth);
            surf->set_record_callback([&](const ExternalDawnContext& ctx, std::string*) {
                wgpu::CommandEncoder enc(ctx.command_encoder);
                wgpu::TextureView cv(ctx.color_view);
                wgpu::TextureView dv(ctx.depth_view);
                wgpu::RenderPassColorAttachment ca{};
                ca.view = cv;
                ca.loadOp = wgpu::LoadOp::Clear;
                ca.storeOp = wgpu::StoreOp::Store;
                ca.clearValue = {0, 0, 0, 1};
                wgpu::RenderPassDepthStencilAttachment da{};
                wgpu::RenderPassDescriptor rpd{};
                rpd.colorAttachmentCount = 1;
                rpd.colorAttachments = &ca;
                if (with_depth) {
                    da.view = dv;
                    da.depthLoadOp = wgpu::LoadOp::Clear;
                    da.depthStoreOp = wgpu::StoreOp::Store;
                    da.depthClearValue = 1.0f;
                    rpd.depthStencilAttachment = &da;
                }
                auto pass = enc.BeginRenderPass(&rpd);
                pass.SetPipeline(with_depth ? pipe_depth : pipe_nodepth);
                pass.SetVertexBuffer(0, near_first ? vbo_near : vbo_far);
                pass.Draw(3);
                pass.SetVertexBuffer(0, near_first ? vbo_far : vbo_near);
                pass.Draw(3);
                pass.End();
                return true;
            });
            std::vector<uint8_t> px;
            render_single_surface(renderer, device, surf, 64, 64, 0.0, &px);
            const size_t mid = (36u * 64u + 32u) * 4u;
            return {px[mid], px[mid + 1], px[mid + 2], px[mid + 3]};
        };

        const auto d_nf = run_depth_case(true, true);
        const auto d_fn = run_depth_case(true, false);
        check(d_nf[0] > 220 && d_nf[2] < 30, "depth enabled Near->Far keeps near RED");
        check(d_fn[0] > 220 && d_fn[2] < 30, "depth enabled Far->Near keeps near RED");

        const auto nd_nf = run_depth_case(false, true);
        const auto nd_fn = run_depth_case(false, false);
        check(nd_nf[2] > 220 && nd_nf[0] < 30, "depth disabled Near->Far overwrites with BLUE");
        check(nd_fn[0] > 220 && nd_fn[2] < 30, "depth disabled Far->Near overwrites with RED");
    }

    // 3c. Compute-to-render ordering in one shared command encoder
    {
        wgpu::Device raw_dev = gpu::bridge::device(*device);
        wgpu::BufferDescriptor sbd{};
        sbd.size = 16;
        sbd.usage = wgpu::BufferUsage::Storage;
        wgpu::Buffer color_buf = raw_dev.CreateBuffer(&sbd);

        wgpu::ShaderSourceWGSL cs_wgsl{};
        cs_wgsl.code = kComputeWgsl;
        wgpu::ShaderModuleDescriptor cs_md{};
        cs_md.nextInChain = &cs_wgsl;
        wgpu::ComputePipelineDescriptor cpd{};
        cpd.compute.module = raw_dev.CreateShaderModule(&cs_md);
        cpd.compute.entryPoint = "cs_main";
        wgpu::ComputePipeline cp = raw_dev.CreateComputePipeline(&cpd);
        wgpu::BindGroupEntry cbe{};
        cbe.binding = 0;
        cbe.buffer = color_buf;
        cbe.size = 16;
        wgpu::BindGroupDescriptor cbgd{};
        cbgd.layout = cp.GetBindGroupLayout(0);
        cbgd.entryCount = 1;
        cbgd.entries = &cbe;
        wgpu::BindGroup cbg = raw_dev.CreateBindGroup(&cbgd);

        wgpu::ShaderSourceWGSL rs_wgsl{};
        rs_wgsl.code = kReadStorageWgsl;
        wgpu::ShaderModuleDescriptor rs_md{};
        rs_md.nextInChain = &rs_wgsl;
        wgpu::ShaderModule rs_mod = raw_dev.CreateShaderModule(&rs_md);
        wgpu::ColorTargetState cts{};
        cts.format = wgpu::TextureFormat::RGBA8Unorm;
        wgpu::FragmentState fs{};
        fs.module = rs_mod;
        fs.entryPoint = "fs_main";
        fs.targetCount = 1;
        fs.targets = &cts;
        wgpu::RenderPipelineDescriptor rpd{};
        rpd.vertex.module = rs_mod;
        rpd.vertex.entryPoint = "vs_main";
        rpd.fragment = &fs;
        wgpu::RenderPipeline rp = raw_dev.CreateRenderPipeline(&rpd);
        wgpu::BindGroupDescriptor rbgd{};
        rbgd.layout = rp.GetBindGroupLayout(0);
        rbgd.entryCount = 1;
        rbgd.entries = &cbe;
        wgpu::BindGroup rbg = raw_dev.CreateBindGroup(&rbgd);

        auto surf = std::make_shared<ExternalDawnSurface>();
        surf->set_record_callback([&](const ExternalDawnContext& ctx, std::string*) {
            wgpu::CommandEncoder enc(ctx.command_encoder);
            {
                auto cpass = enc.BeginComputePass();
                cpass.SetPipeline(cp);
                cpass.SetBindGroup(0, cbg);
                cpass.DispatchWorkgroups(1);
                cpass.End();
            }
            {
                wgpu::TextureView cv(ctx.color_view);
                wgpu::RenderPassColorAttachment ca{};
                ca.view = cv;
                ca.loadOp = wgpu::LoadOp::Clear;
                ca.storeOp = wgpu::StoreOp::Store;
                ca.clearValue = {0, 0, 0, 1};
                wgpu::RenderPassDescriptor desc{};
                desc.colorAttachmentCount = 1;
                desc.colorAttachments = &ca;
                auto rpass = enc.BeginRenderPass(&desc);
                rpass.SetPipeline(rp);
                rpass.SetBindGroup(0, rbg);
                rpass.Draw(3);
                rpass.End();
            }
            return true;
        });

        std::vector<uint8_t> px;
        check(render_single_surface(renderer, device, surf, 32, 32, 0.0, &px),
              "compute-to-render frame succeeds");
        const size_t mid = (16u * 32u + 16u) * 4u;
        check(px[mid + 0] < 60 && px[mid + 1] > 195 && px[mid + 2] > 70 && px[mid + 2] < 115,
              "compute shader output visible in subsequent render pass");
    }

    // 3d. Resize, zero-size, multi-surface isolation
    {
        auto surf = std::make_shared<ExternalDawnSurface>();
        bool saw_resize = false;
        uint32_t last_w = 0, last_h = 0;
        int calls = 0;
        surf->set_record_callback([&](const ExternalDawnContext& ctx, std::string*) {
            ++calls;
            saw_resize = ctx.resized;
            last_w = ctx.width;
            last_h = ctx.height;
            return true;
        });
        check(render_single_surface(renderer, device, surf, 64, 48, 0.0, nullptr), "initial 64x48");
        check(saw_resize && last_w == 64 && last_h == 48, "initial frame sets resized=true 64x48");
        check(render_single_surface(renderer, device, surf, 96, 72, 0.1, nullptr), "resize 96x72");
        check(saw_resize && last_w == 96 && last_h == 72, "resize sets resized=true 96x72");

        // Zero-sized node must NOT invoke record()
        Frame zframe;
        zframe.begin(64.0f, 64.0f, 1);
        bamboo::detail::set_frame(&zframe);
        Element zroot = div().w(px(64)).h(px(64)).child(div().w(px(0)).h(px(0)).custom_paint(surf));
        zframe.append(zframe.root(), zroot.id());
        layout::compute(zframe, zframe.root(), 64.0f, 64.0f, 1.0f);
        auto zt = device->create_offscreen_target(64, 64, TextureFormat::RGBA8Unorm, false);
        const int before_zero = calls;
        renderer.render(zframe, Theme::dark(), gpu::bridge::view(zt.color_view()),
                        gpu::bridge::texture(zt.color_texture()), 1.0f, 0.2, false);
        bamboo::detail::set_frame(nullptr);
        check(calls == before_zero, "zero-size surface skips record safely");

        // Multi-surface isolation (RED left, GREEN right)
        auto s_left = std::make_shared<ExternalDawnSurface>();
        auto s_right = std::make_shared<ExternalDawnSurface>();
        auto clear_cb = [](double r, double g, double b) {
            return [=](const ExternalDawnContext& ctx, std::string*) {
                wgpu::CommandEncoder enc(ctx.command_encoder);
                wgpu::TextureView cv(ctx.color_view);
                wgpu::RenderPassColorAttachment ca{};
                ca.view = cv;
                ca.loadOp = wgpu::LoadOp::Clear;
                ca.storeOp = wgpu::StoreOp::Store;
                ca.clearValue = {r, g, b, 1.0};
                wgpu::RenderPassDescriptor rpd{};
                rpd.colorAttachmentCount = 1;
                rpd.colorAttachments = &ca;
                auto p = enc.BeginRenderPass(&rpd);
                p.End();
                return true;
            };
        };
        s_left->set_record_callback(clear_cb(0.95, 0.05, 0.05));
        s_right->set_record_callback(clear_cb(0.05, 0.95, 0.05));
        Frame mframe;
        mframe.begin(64.0f, 32.0f, 1);
        bamboo::detail::set_frame(&mframe);
        Element mroot = div().flex().flex_row().w(px(64)).h(px(32))
            .child(div().w(px(32)).h(px(32)).custom_paint(s_left))
            .child(div().w(px(32)).h(px(32)).custom_paint(s_right));
        mframe.append(mframe.root(), mroot.id());
        layout::compute(mframe, mframe.root(), 64.0f, 32.0f, 1.0f);
        auto mt = device->create_offscreen_target(64, 32, TextureFormat::RGBA8Unorm, false);
        renderer.render(mframe, Theme::dark(), gpu::bridge::view(mt.color_view()),
                        gpu::bridge::texture(mt.color_texture()), 1.0f, 0.0, false);
        auto mpx = device->read_pixels(mt.color_texture());
        bamboo::detail::set_frame(nullptr);
        const size_t lp = (16u * 64u + 16u) * 4u;
        const size_t rp = (16u * 64u + 48u) * 4u;
        check(mpx[lp + 0] > 210 && mpx[lp + 1] < 40, "multi-surface left renders RED");
        check(mpx[rp + 1] > 210 && mpx[rp + 0] < 40, "multi-surface right renders GREEN");
    }

    // 3e. Fixed-grid animation scheduling (30 / 60 / 120 Hz)
    {
        for (float hz : {30.0f, 60.0f, 120.0f}) {
            auto surf = std::make_shared<ExternalDawnSurface>();
            surf->set_animated(true);
            surf->set_paint_hz(hz);
            int rec_count = 0;
            surf->set_record_callback([&](const ExternalDawnContext&, std::string*) {
                ++rec_count;
                return true;
            });
            const double step = 1.0 / double(hz);
            render_single_surface(renderer, device, surf, 32, 32, 1.0, nullptr);
            const double next1 = renderer.next_animation_time();
            check(std::fabs(next1 - (1.0 + step)) < 1e-4, "fixed-grid schedules t + 1/hz");

            // Unrelated early UI repaint at mid-step must NOT re-record or drift deadline
            render_single_surface(renderer, device, surf, 32, 32, 1.0 + step * 0.4, nullptr);
            check(rec_count == 1, "mid-step UI repaint skips redundant external record");
            check(std::fabs(renderer.next_animation_time() - (1.0 + step)) < 1e-4,
                  "mid-step UI repaint preserves fixed-grid deadline");

            // Arrival at deadline records and advances strictly by +step
            render_single_surface(renderer, device, surf, 32, 32, 1.0 + step, nullptr);
            check(rec_count == 2, "deadline arrival records next animated frame");
            check(std::fabs(renderer.next_animation_time() - (1.0 + 2.0 * step)) < 1e-4,
                  "fixed-grid advances to t + 2/hz");
        }
    }

    // 3f. Stress: 100 create/render/destroy + 100 animation toggles with a
    // rendered frame each + 500 rendered resizes
    {
        int lifecycle_calls = 0;
        int lifecycle_shutdowns = 0;
        for (int i = 0; i < 100; ++i) {
            auto s = std::make_shared<ExternalDawnSurface>();
            s->set_with_depth((i % 2) == 0);
            s->set_animated((i % 3) == 0);
            s->set_paint_hz(60.0f);
            s->set_record_callback([&](const ExternalDawnContext&, std::string*) {
                ++lifecycle_calls;
                return true;
            });
            s->set_shutdown_callback([&]() { ++lifecycle_shutdowns; });
            if (!render_single_surface(renderer, device, s, 64, 64, 500.0 + double(i) * 0.01,
                                       nullptr)) {
                check(false, "stress create/render failed");
                break;
            }
            s->notify_shutdown();
            s->notify_shutdown(); // duplicate must stay a no-op
        }
        check(lifecycle_calls == 100, "100 create/render/destroy cycles recorded");
        check(lifecycle_shutdowns == 100, "shutdown fired once per destroyed surface");
        auto stress_surf = std::make_shared<ExternalDawnSurface>();
        stress_surf->set_with_depth(true);
        int stress_calls = 0;
        stress_surf->set_record_callback([&](const ExternalDawnContext&, std::string*) {
            ++stress_calls;
            return true;
        });
        stress_surf->set_paint_hz(60.0f);
        for (int i = 0; i < 100; ++i) {
            stress_surf->set_animated((i % 2) == 0);
            stress_surf->invalidate();
            if (!render_single_surface(renderer, device, stress_surf, 64, 64,
                                       1000.0 + double(i) * 0.02, nullptr)) {
                check(false, "stress animation-toggle render failed");
                break;
            }
        }
        check(stress_calls == 100, "100 animation toggles each rendered a frame");
        // 500 resize transitions (varying 16..192)
        uint32_t seed = 1337u;
        for (int i = 0; i < 500; ++i) {
            seed = seed * 1664525u + 1013904223u;
            const uint32_t rw = 16u + (seed % 160u);
            const uint32_t rh = 16u + ((seed >> 8) % 120u);
            if (!render_single_surface(renderer, device, stress_surf, rw, rh, double(i) * 0.01, nullptr)) {
                check(false, "stress resize failed");
                break;
            }
        }
        check(stress_calls == 600, "500 random resizes completed cleanly");
    }

    // 3g. Renderer shutdown notifies surfaces even after they leave the tree.
    {
        auto surf = std::make_shared<ExternalDawnSurface>();
        int records = 0;
        int shutdowns = 0;
        surf->set_record_callback([&](const ExternalDawnContext&, std::string*) {
            ++records;
            return true;
        });
        surf->set_shutdown_callback([&]() { ++shutdowns; });
        check(render_single_surface(renderer, device, surf, 32, 32, 2000.0, nullptr),
              "detached-shutdown initial render");
        auto other = std::make_shared<ExternalDawnSurface>();
        other->set_record_callback([](const ExternalDawnContext&, std::string*) { return true; });
        check(render_single_surface(renderer, device, other, 32, 32, 2000.1, nullptr),
              "detached-shutdown frame without original surface");
        renderer.notify_external_dawn_shutdown();
        check(records == 1, "detached surface rendered once before removal");
        check(shutdowns == 1, "detached external surface shutdown notified on renderer teardown");
        renderer.notify_external_dawn_shutdown();
        check(shutdowns == 1, "renderer shutdown notification is not repeated");
    }

    std::printf("external dawn surface tests: %d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
