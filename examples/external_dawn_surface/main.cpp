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

// Minimal standalone example of bamboo::gpu::ExternalDawnSurface:
// renders a depth-tested rotating 3D cube using a custom WGSL pipeline on
// BamboUI's shared Dawn device, queue, and per-frame command encoder.

#include <bamboo/bamboo.hpp>
#include <bamboo/gpu/ExternalDawnSurface.hpp>

#include <dawn/webgpu_cpp.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

using namespace bamboo;

namespace {

constexpr const char* kCubeWgsl = R"(
struct Uniforms {
    mvp : mat4x4<f32>,
};
@group(0) @binding(0) var<uniform> u : Uniforms;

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
    out.pos = u.mvp * vec4<f32>(in.pos, 1.0);
    out.col = in.col;
    return out;
}

@fragment fn fs_main(in : VsOut) -> @location(0) vec4<f32> {
    return vec4<f32>(in.col, 1.0);
}
)";

struct Vertex {
    float x, y, z;
    float r, g, b;
};

constexpr std::array<Vertex, 36> kCubeVertices = {{
    // +Z front (cyan)
    {-0.6f,-0.6f, 0.6f, 0.20f,0.75f,0.95f}, { 0.6f,-0.6f, 0.6f, 0.20f,0.75f,0.95f}, { 0.6f, 0.6f, 0.6f, 0.20f,0.75f,0.95f},
    {-0.6f,-0.6f, 0.6f, 0.20f,0.75f,0.95f}, { 0.6f, 0.6f, 0.6f, 0.20f,0.75f,0.95f}, {-0.6f, 0.6f, 0.6f, 0.20f,0.75f,0.95f},
    // -Z back (orange)
    { 0.6f,-0.6f,-0.6f, 0.95f,0.55f,0.20f}, {-0.6f,-0.6f,-0.6f, 0.95f,0.55f,0.20f}, {-0.6f, 0.6f,-0.6f, 0.95f,0.55f,0.20f},
    { 0.6f,-0.6f,-0.6f, 0.95f,0.55f,0.20f}, {-0.6f, 0.6f,-0.6f, 0.95f,0.55f,0.20f}, { 0.6f, 0.6f,-0.6f, 0.95f,0.55f,0.20f},
    // +X right (green)
    { 0.6f,-0.6f, 0.6f, 0.30f,0.85f,0.45f}, { 0.6f,-0.6f,-0.6f, 0.30f,0.85f,0.45f}, { 0.6f, 0.6f,-0.6f, 0.30f,0.85f,0.45f},
    { 0.6f,-0.6f, 0.6f, 0.30f,0.85f,0.45f}, { 0.6f, 0.6f,-0.6f, 0.30f,0.85f,0.45f}, { 0.6f, 0.6f, 0.6f, 0.30f,0.85f,0.45f},
    // -X left (magenta)
    {-0.6f,-0.6f,-0.6f, 0.88f,0.32f,0.62f}, {-0.6f,-0.6f, 0.6f, 0.88f,0.32f,0.62f}, {-0.6f, 0.6f, 0.6f, 0.88f,0.32f,0.62f},
    {-0.6f,-0.6f,-0.6f, 0.88f,0.32f,0.62f}, {-0.6f, 0.6f, 0.6f, 0.88f,0.32f,0.62f}, {-0.6f, 0.6f,-0.6f, 0.88f,0.32f,0.62f},
    // +Y top (gold)
    {-0.6f, 0.6f, 0.6f, 0.95f,0.85f,0.28f}, { 0.6f, 0.6f, 0.6f, 0.95f,0.85f,0.28f}, { 0.6f, 0.6f,-0.6f, 0.95f,0.85f,0.28f},
    {-0.6f, 0.6f, 0.6f, 0.95f,0.85f,0.28f}, { 0.6f, 0.6f,-0.6f, 0.95f,0.85f,0.28f}, {-0.6f, 0.6f,-0.6f, 0.95f,0.85f,0.28f},
    // -Y bottom (indigo)
    {-0.6f,-0.6f,-0.6f, 0.45f,0.48f,0.92f}, { 0.6f,-0.6f,-0.6f, 0.45f,0.48f,0.92f}, { 0.6f,-0.6f, 0.6f, 0.45f,0.48f,0.92f},
    {-0.6f,-0.6f,-0.6f, 0.45f,0.48f,0.92f}, { 0.6f,-0.6f, 0.6f, 0.45f,0.48f,0.92f}, {-0.6f,-0.6f, 0.6f, 0.45f,0.48f,0.92f},
}};

using Mat4f = std::array<float, 16>;

Mat4f mul(const Mat4f& a, const Mat4f& b) {
    Mat4f r{};
    for (int c = 0; c < 4; ++c) {
        for (int row = 0; row < 4; ++row) {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k) s += a[k * 4 + row] * b[c * 4 + k];
            r[c * 4 + row] = s;
        }
    }
    return r;
}

Mat4f perspective_zo(float fovy_rad, float aspect, float near_z, float far_z) {
    const float f = 1.0f / std::tan(fovy_rad * 0.5f);
    Mat4f m{};
    m[0] = f / std::max(aspect, 0.01f);
    m[5] = f;
    m[10] = far_z / (near_z - far_z);
    m[11] = -1.0f;
    m[14] = (far_z * near_z) / (near_z - far_z);
    return m;
}

Mat4f translate(float x, float y, float z) {
    Mat4f m{};
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    m[12] = x;
    m[13] = y;
    m[14] = z;
    return m;
}

Mat4f rotate_y(float a) {
    Mat4f m{};
    m[0] = std::cos(a);
    m[2] = -std::sin(a);
    m[5] = 1.0f;
    m[8] = std::sin(a);
    m[10] = std::cos(a);
    m[15] = 1.0f;
    return m;
}

Mat4f rotate_x(float a) {
    Mat4f m{};
    m[0] = 1.0f;
    m[5] = std::cos(a);
    m[6] = std::sin(a);
    m[9] = -std::sin(a);
    m[10] = std::cos(a);
    m[15] = 1.0f;
    return m;
}

struct CubeRenderer {
    wgpu::RenderPipeline pipeline_depth{};
    wgpu::RenderPipeline pipeline_nodepth{};
    wgpu::Buffer vbo{};
    wgpu::Buffer ubo{};
    wgpu::BindGroup bg{};
    uint64_t device_generation = 0;

    void release() {
        bg = nullptr;
        ubo = nullptr;
        vbo = nullptr;
        pipeline_depth = nullptr;
        pipeline_nodepth = nullptr;
        device_generation = 0;
    }

    bool ensure_init(const gpu::ExternalDawnContext& ctx) {
        if (pipeline_depth && device_generation == ctx.device_generation) return true;
        release();

        // Dawn's ObjectBase(CType) calls AddRef on construction and Release on
        // destruction; we never call Acquire() on borrowed handles.
        wgpu::Device dev(ctx.device);
        wgpu::Queue q(ctx.queue);

        wgpu::ShaderSourceWGSL wgsl{};
        wgsl.code = kCubeWgsl;
        wgpu::ShaderModuleDescriptor smd{};
        smd.nextInChain = &wgsl;
        wgpu::ShaderModule mod = dev.CreateShaderModule(&smd);

        wgpu::BindGroupLayoutEntry bge{};
        bge.binding = 0;
        bge.visibility = wgpu::ShaderStage::Vertex;
        bge.buffer.type = wgpu::BufferBindingType::Uniform;
        wgpu::BindGroupLayoutDescriptor bgld{};
        bgld.entryCount = 1;
        bgld.entries = &bge;
        wgpu::BindGroupLayout bgl = dev.CreateBindGroupLayout(&bgld);

        wgpu::PipelineLayoutDescriptor pld{};
        pld.bindGroupLayoutCount = 1;
        pld.bindGroupLayouts = &bgl;
        wgpu::PipelineLayout pl = dev.CreatePipelineLayout(&pld);

        wgpu::VertexAttribute attrs[2]{};
        attrs[0].format = wgpu::VertexFormat::Float32x3;
        attrs[0].offset = 0;
        attrs[0].shaderLocation = 0;
        attrs[1].format = wgpu::VertexFormat::Float32x3;
        attrs[1].offset = 12;
        attrs[1].shaderLocation = 1;
        wgpu::VertexBufferLayout vbl{};
        vbl.arrayStride = sizeof(Vertex);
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
        rpd.layout = pl;
        rpd.vertex.module = mod;
        rpd.vertex.entryPoint = "vs_main";
        rpd.vertex.bufferCount = 1;
        rpd.vertex.buffers = &vbl;
        rpd.fragment = &fs;
        rpd.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
        rpd.primitive.cullMode = wgpu::CullMode::None;

        pipeline_nodepth = dev.CreateRenderPipeline(&rpd);

        wgpu::DepthStencilState ds{};
        ds.format = wgpu::TextureFormat::Depth32Float;
        ds.depthWriteEnabled = wgpu::OptionalBool::True;
        ds.depthCompare = wgpu::CompareFunction::Less;
        rpd.depthStencil = &ds;
        pipeline_depth = dev.CreateRenderPipeline(&rpd);

        wgpu::BufferDescriptor vbd{};
        vbd.size = sizeof(kCubeVertices);
        vbd.usage = wgpu::BufferUsage::Vertex | wgpu::BufferUsage::CopyDst;
        vbo = dev.CreateBuffer(&vbd);
        q.WriteBuffer(vbo, 0, kCubeVertices.data(), sizeof(kCubeVertices));

        wgpu::BufferDescriptor ubd{};
        ubd.size = sizeof(Mat4f);
        ubd.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
        ubo = dev.CreateBuffer(&ubd);

        wgpu::BindGroupEntry bg_entry{};
        bg_entry.binding = 0;
        bg_entry.buffer = ubo;
        bg_entry.size = sizeof(Mat4f);
        wgpu::BindGroupDescriptor bgd{};
        bgd.layout = bgl;
        bgd.entryCount = 1;
        bgd.entries = &bg_entry;
        bg = dev.CreateBindGroup(&bgd);

        device_generation = ctx.device_generation;
        return static_cast<bool>(pipeline_depth && pipeline_nodepth && vbo && ubo && bg);
    }
};

struct AppState {
    std::shared_ptr<gpu::ExternalDawnSurface> surface = std::make_shared<gpu::ExternalDawnSurface>();
    CubeRenderer cube{};
    float yaw = 0.65f;
    float pitch = 0.45f;
    float dist = 3.2f;
    bool spinning = true;
    bool depth_on = true;
    bool dragging = false;
    float last_x = 0.0f;
    float last_y = 0.0f;
    uint64_t frames = 0;
    uint64_t submits = 0;
    uint64_t smoke_frames = 0;
    double max_runtime_s = 0.0;
    bool fixed_info = false;
    uint32_t vp_w = 0;
    uint32_t vp_h = 0;
    double last_ui_sync_s = -1.0;
    std::function<void()> trigger_ui_repaint{};
    std::chrono::steady_clock::time_point start_tp = std::chrono::steady_clock::now();
};

} // namespace

int main(int argc, char** argv) {
    auto state = std::make_shared<AppState>();
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--smoke-frames" && i + 1 < argc) {
            state->smoke_frames = std::stoull(argv[++i]);
        } else if (arg == "--max-runtime" && i + 1 < argc) {
            state->max_runtime_s = std::stod(argv[++i]);
        } else if (arg == "--static") {
            state->spinning = false;
        } else if (arg == "--fixed-info") {
            // Soak-test control: keep the sidebar text constant while the
            // surface still renders so layout/shaping caches can be isolated.
            state->fixed_info = true;
        }
    }

    state->surface->set_with_depth(state->depth_on);
    state->surface->set_animated(state->spinning);
    state->surface->set_paint_hz(state->spinning ? 60.0f : 0.0f);

    state->surface->set_shutdown_callback([state]() {
        state->cube.release();
    });

    state->surface->set_post_submit_callback([state](double) {
        ++state->submits;
    });

    state->surface->set_record_callback(
        [state](const gpu::ExternalDawnContext& ctx, std::string* error) -> bool {
            if (!state->cube.ensure_init(ctx)) {
                if (error) *error = "failed to initialize cube WebGPU pipeline";
                return false;
            }
            if (state->spinning) state->yaw += 0.015f;
            state->vp_w = ctx.width;
            state->vp_h = ctx.height;

            const float aspect = float(ctx.width) / float(std::max(1u, ctx.height));
            const Mat4f mvp = mul(
                perspective_zo(0.85f, aspect, 0.1f, 50.0f),
                mul(translate(0.0f, 0.0f, -state->dist),
                    mul(rotate_x(state->pitch), rotate_y(state->yaw))));

            // Borrow queue & transient per-frame encoder/views; never cache or finish them.
            wgpu::Queue q(ctx.queue);
            q.WriteBuffer(state->cube.ubo, 0, mvp.data(), sizeof(mvp));

            wgpu::CommandEncoder enc(ctx.command_encoder);
            wgpu::TextureView color_view(ctx.color_view);
            wgpu::TextureView depth_view(ctx.depth_view);

            wgpu::RenderPassColorAttachment ca{};
            ca.view = color_view;
            ca.loadOp = wgpu::LoadOp::Clear;
            ca.storeOp = wgpu::StoreOp::Store;
            ca.clearValue = {0.07, 0.09, 0.13, 1.0};

            wgpu::RenderPassDepthStencilAttachment da{};
            wgpu::RenderPassDescriptor rpd{};
            rpd.colorAttachmentCount = 1;
            rpd.colorAttachments = &ca;
            if (ctx.depth_enabled && depth_view) {
                da.view = depth_view;
                da.depthLoadOp = wgpu::LoadOp::Clear;
                da.depthStoreOp = wgpu::StoreOp::Store;
                da.depthClearValue = 1.0f;
                rpd.depthStencilAttachment = &da;
            }

            wgpu::RenderPassEncoder pass = enc.BeginRenderPass(&rpd);
            pass.SetPipeline(ctx.depth_enabled ? state->cube.pipeline_depth
                                               : state->cube.pipeline_nodepth);
            pass.SetBindGroup(0, state->cube.bg);
            pass.SetVertexBuffer(0, state->cube.vbo);
            pass.Draw(uint32_t(kCubeVertices.size()));
            pass.End();

            ++state->frames;
            if (state->trigger_ui_repaint &&
                (state->frames == 1 ||
                 (state->spinning && (ctx.now_seconds - state->last_ui_sync_s) >= 0.5))) {
                state->last_ui_sync_s = ctx.now_seconds;
                state->trigger_ui_repaint();
            }
            if (state->smoke_frames > 0 && state->frames >= state->smoke_frames) {
                std::printf("[external_dawn_surface] smoke OK: frames=%llu submits=%llu vp=%ux%u\n",
                            static_cast<unsigned long long>(state->frames),
                            static_cast<unsigned long long>(state->submits),
                            state->vp_w, state->vp_h);
                std::fflush(stdout);
                std::_Exit(0);
            }
            if (state->max_runtime_s > 0.0) {
                const double el = std::chrono::duration<double>(
                                      std::chrono::steady_clock::now() - state->start_tp)
                                      .count();
                if (el >= state->max_runtime_s) {
                    std::printf("[external_dawn_surface] runtime OK: %.1fs frames=%llu submits=%llu\n",
                                el, static_cast<unsigned long long>(state->frames),
                                static_cast<unsigned long long>(state->submits));
                    std::fflush(stdout);
                    std::_Exit(0);
                }
            }
            return true;
        });

    WindowOptions opts;
    opts.title = "BamboUI — ExternalDawnSurface Example";
    opts.width = 1040;
    opts.height = 660;

    return App::run(opts, Theme::dark(), [state](Ui& ui) -> Element {
        state->trigger_ui_repaint = [&ui]() { ui.request_repaint(); };
        const Color c_bg{18, 21, 27, 255};
        const Color c_panel{26, 30, 39, 255};
        const Color c_btn{46, 53, 68, 255};
        const Color c_btn_on{42, 118, 224, 255};
        const Color c_border{64, 73, 90, 255};
        const Color c_text{238, 242, 248, 255};
        const Color c_muted{168, 179, 198, 255};

        auto btn = [&](const std::string& label, bool active, std::function<void()> on_click) {
            return div()
                .px(14.0f)
                .py(9.0f)
                .rounded(6.0f)
                .bg(active ? c_btn_on : c_btn)
                .border(1.0f, c_border)
                .on_click(std::move(on_click))
                .child(text(label).text_color(c_text).text_size(14.0f));
        };

        auto viewport = div()
            .key("external-dawn-viewport")
            .focusable(true)
            .grow(1.0f)
            .size_full()
            .custom_paint(state->surface)
            .on_pointer_down([state](float x, float y) {
                state->dragging = true;
                state->last_x = x;
                state->last_y = y;
            })
            .on_pointer_move([state, &ui](float x, float y) {
                if (!state->dragging) return;
                state->yaw += (x - state->last_x) * 0.01f;
                state->pitch = std::clamp(state->pitch + (y - state->last_y) * 0.01f, -1.4f, 1.4f);
                state->last_x = x;
                state->last_y = y;
                state->surface->invalidate();
                ui.request_paint();
            })
            .on_pointer_up([state](float, float) { state->dragging = false; })
            .on_wheel([state, &ui](float, float dy) {
                state->dist = std::clamp(state->dist - dy * 0.25f, 1.6f, 12.0f);
                state->surface->invalidate();
                ui.request_paint();
                return true;
            });

        char info_buf[96];
        if (state->fixed_info) {
            std::snprintf(info_buf, sizeof(info_buf), "Viewport: %ux%u | Frames: fixed",
                          state->vp_w, state->vp_h);
        } else {
            std::snprintf(info_buf, sizeof(info_buf), "Viewport: %ux%u | Frames: %llu",
                          state->vp_w, state->vp_h,
                          static_cast<unsigned long long>(state->frames));
        }

        auto sidebar = div()
            .w(px(280.0f))
            .h(pct(100.0f))
            .bg(c_panel)
            .border(1.0f, c_border)
            .p(18.0f)
            .flex_col()
            .gap(12.0f)
            .child(text("ExternalDawnSurface").text_color(c_text).text_size(19.0f))
            .child(text("Shared Dawn device, queue, and encoder with optional Depth32Float.")
                       .text_color(c_muted)
                       .text_size(13.0f))
            .child(text(info_buf).text_color(c_muted).text_size(13.0f))
            .child(btn(state->spinning ? "Animation: ON (60 Hz)" : "Animation: OFF (Static)",
                       state->spinning, [state, &ui]() {
                           state->spinning = !state->spinning;
                           state->surface->set_animated(state->spinning);
                           state->surface->set_paint_hz(state->spinning ? 60.0f : 0.0f);
                           state->surface->invalidate();
                           ui.request_repaint();
                       }))
            .child(btn(state->depth_on ? "Depth32Float: ON" : "Depth32Float: OFF", state->depth_on,
                       [state, &ui]() {
                           state->depth_on = !state->depth_on;
                           state->surface->set_with_depth(state->depth_on);
                           state->surface->invalidate();
                           ui.request_repaint();
                       }))
            .child(btn("Reset Camera", false, [state, &ui]() {
                state->yaw = 0.65f;
                state->pitch = 0.45f;
                state->dist = 3.2f;
                state->surface->invalidate();
                ui.request_repaint();
            }))
            .child(text("Drag to orbit · Wheel to zoom").text_color(c_muted).text_size(12.0f));

        return div().flex().flex_row().size_full().bg(c_bg)
            .child(std::move(viewport))
            .child(std::move(sidebar));
    });
}
