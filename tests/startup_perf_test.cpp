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

// Startup performance contract tests:
//  - CPU-first software rasterizer composition for rects + text + scale +
//    rounded corners/borders, and rejection of GPU-only features (shadows);
//  - lazy pipeline compilation (Renderer::init creates only rect/text
//    pipelines; tri/AA/image stay uncompiled until used);
//  - loader hygiene on Linux: internal symbols stay hidden and optional
//    ICU/GIO/OpenSSL libraries are not mapped for a basic ASCII frame.

#include <bamboo/bamboo.hpp>
#include <bamboo/core/bench.hpp>
#include <bamboo/gpu/Device.hpp>
#include <bamboo/ui/theme.hpp>

#if defined(__linux__)
#include "gpu/bridge.hpp"
#endif
#include "layout/layout.hpp"
#include "render/renderer.hpp"
#include "text/text_internal.hpp"

#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#if defined(__linux__)
#include <dlfcn.h>
#endif

using namespace bamboo;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

uint8_t channel(const render::Renderer::SoftwareFrame& f, int x, int y, int c) {
    const size_t i = (size_t(y) * size_t(f.width) + size_t(x)) * 4u + size_t(c);
    return i < f.rgba.size() ? f.rgba[i] : 0;
}

struct CpuScene {
    Frame frame;
    Element root;
    explicit CpuScene() {
        Theme::set(Theme::dark());
        txt::init();
        frame.begin(200.0f, 100.0f, 1);
        detail::set_frame(&frame);
        root = div().w(px(200.0f)).h(px(100.0f)).flex_row().items_center()
                   .p(20.0f).gap(10.0f).rounded(10.0f)
                   .bg(rgb(0x112233)).border(2.0f, rgb(0xFF0000));
        Element swatch = div().w(px(40.0f)).h(px(20.0f)).bg(rgb(0x00FF00));
        Element label = text("Hello startup").text_size(14.0f)
                            .text_color(rgb(0xFFFFFF));
        root.child(swatch).child(label);
        frame.append(frame.root(), root.id());
        layout::resolve_inheritance(frame, frame.root());
        layout::compute(frame, frame.root(), 200.0f, 100.0f, 1.0f);
    }
    ~CpuScene() { detail::set_frame(nullptr); }
};

void test_software_raster() {
    CpuScene scene;
    render::Renderer cpu;
    render::Renderer::SoftwareFrame out;
    check(cpu.render_software(scene.frame, Theme::current(), 1.0f, 0.0, out),
          "CPU rasterizer accepts rect+text frame");
    check(out.width == 200 && out.height == 100,
          "CPU raster dimensions match logical viewport at scale 1");
    check(out.rgba.size() == 200u * 100u * 4u, "CPU raster RGBA size is valid");
    if (out.width != 200 || out.height != 100) return;

    // Interior background and solid child fill.
    check(channel(out, 150, 80, 0) == 0x11 && channel(out, 150, 80, 1) == 0x22 &&
              channel(out, 150, 80, 2) == 0x33,
          "CPU raster paints background rect colour");
    // Swatch is centered vertically inside border+padding (x=22, y≈40..60).
    int green_pixels = 0;
    for (int y = 30; y < 70; ++y) {
        for (int x = 20; x < 65; ++x) {
            if (channel(out, x, y, 0) == 0 && channel(out, x, y, 1) == 255 &&
                channel(out, x, y, 2) == 0) {
                ++green_pixels;
            }
        }
    }
    check(green_pixels >= 700, "CPU raster paints child rect colour");
    // Rounded corner leaves the theme background rather than border/box pixels.
    check(channel(out, 0, 0, 0) == Theme::current().bg.r &&
              channel(out, 0, 0, 1) == Theme::current().bg.g &&
              channel(out, 0, 0, 2) == Theme::current().bg.b,
          "CPU rounded corner is clipped to the background");
    // Border ring near the top edge is red.
    check(channel(out, 100, 1, 0) > 150 && channel(out, 100, 1, 1) < 120,
          "CPU raster paints the border ring");

    // Text glyphs must actually be rasterized and tinted inside the text box.
    int text_pixels = 0;
    for (int y = 20; y < 70; ++y) {
        for (int x = 72; x < 190; ++x) {
            const int r = channel(out, x, y, 0);
            const int g = channel(out, x, y, 1);
            const int b = channel(out, x, y, 2);
            if (r > 70 && g > 70 && b > 70) ++text_pixels;
        }
    }
    check(text_pixels > 12, "CPU raster draws visible text glyphs");

    // High-DPI scale produces physical pixels and scales geometry.
    render::Renderer::SoftwareFrame scaled;
    check(cpu.render_software(scene.frame, Theme::current(), 2.0f, 0.0, scaled),
          "CPU rasterizer accepts scale 2.0");
    check(scaled.width == 400 && scaled.height == 200,
          "CPU raster scale 2 dimensions are physical pixels");
    if (scaled.width == 400) {
        int green_scaled = 0;
        for (int y = 60; y < 140; ++y) {
            for (int x = 40; x < 130; ++x) {
                if (channel(scaled, x, y, 0) == 0 &&
                    channel(scaled, x, y, 1) == 255 &&
                    channel(scaled, x, y, 2) == 0) {
                    ++green_scaled;
                }
            }
        }
        check(green_scaled >= 2800, "CPU raster scale 2 scales rects correctly");
    }

    // GPU-only features (shadows) must fall back instead of rendering wrong.
    CpuScene shadow_scene;
    shadow_scene.frame.begin(200.0f, 100.0f, 2);
    Element shadowed = div().w(px(30.0f)).h(px(30.0f)).bg(rgb(0xFFFFFF))
                           .shadow(6.0f, 4.0f, rgba(0x000000, 120));
    shadow_scene.frame.append(shadow_scene.frame.root(), shadowed.id());
    layout::compute(shadow_scene.frame, shadow_scene.frame.root(), 200.0f, 100.0f, 1.0f);
    render::Renderer::SoftwareFrame rejected;
    check(!cpu.render_software(shadow_scene.frame, Theme::current(), 1.0f, 0.0, rejected),
          "CPU rasterizer rejects frames with shadows (GPU fallback)");
}

void test_lazy_pipelines() {
#if defined(__linux__)
    std::string error;
    auto device = gpu::Device::create_headless({}, &error);
    if (!device || !device->valid()) {
        std::printf("SKIP lazy pipelines: no headless GPU device (%s)\n", error.c_str());
        return;
    }
    const wgpu::Device raw_device = gpu::bridge::device(*device);
    const wgpu::Queue raw_queue = gpu::bridge::queue(*device);
    const wgpu::Instance raw_instance = gpu::bridge::instance(*device);
    const uint64_t pipelines_before = bench::counters().gpu_pipelines;
    const uint64_t shaders_before = bench::counters().gpu_shader_modules;
    render::Renderer renderer;
    check(renderer.init(raw_device, raw_queue, wgpu::TextureFormat::BGRA8Unorm,
                        raw_instance),
          "Renderer::init succeeds on headless device");
    const uint64_t pipelines_created =
        bench::counters().gpu_pipelines - pipelines_before;
    const uint64_t shaders_created =
        bench::counters().gpu_shader_modules - shaders_before;
    check(pipelines_created == 3,
          "Renderer::init compiles only rect, opaque-rect and text pipelines");
    const bool spirv = std::getenv("BAMBOO_SPIRV") != nullptr;
    check(shaders_created == (spirv ? 4u : 2u),
          "Renderer::init creates only rect+text shader modules");
#endif
}

void test_loader_hygiene() {
#if defined(__linux__)
    check(dlsym(RTLD_DEFAULT, "_ZN6bamboo5Theme7currentEv") != nullptr,
          "public bamboo C++ symbol is exported");
    check(dlsym(RTLD_DEFAULT, "stbi_load") == nullptr,
          "bundled third-party symbol is hidden from dynamic exports");
    check(dlsym(RTLD_DEFAULT, "glfwInit") == nullptr,
          "bundled GLFW symbols are hidden from dynamic exports");
    std::ifstream maps("/proc/self/maps");
    std::string line;
    bool icu = false, gio = false, openssl = false;
    while (std::getline(maps, line)) {
        if (line.find("libicuuc") != std::string::npos) icu = true;
        if (line.find("libgio-2.0") != std::string::npos) gio = true;
        if (line.find("libssl.so") != std::string::npos ||
            line.find("libcrypto.so") != std::string::npos) {
            openssl = true;
        }
    }
    check(!icu, "basic ASCII frame never loads libicuuc");
    check(!gio, "basic app never loads libgio before IME/portal use");
    check(!openssl, "basic app never loads OpenSSL before font fetch");
#endif
}

} // namespace

int main() {
    test_software_raster();
    // Check loader hygiene before creating the headless GPU device: software
    // Vulkan drivers (lavapipe) load libLLVM, which depends on libicuuc, and
    // that is unrelated to BamboUI's own lazy loading.
    test_loader_hygiene();
    test_lazy_pipelines();
    if (g_failures == 0) std::printf("all startup performance tests passed\n");
    return g_failures == 0 ? 0 : 1;
}
