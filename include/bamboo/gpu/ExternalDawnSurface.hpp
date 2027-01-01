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
// Custom WebGPU/Dawn rendering hook sharing BamboUI's active GPU device, queue,
// and per-frame command encoder into a host-managed offscreen target
// (RGBA8Unorm + optional Depth32Float) composited into the retained UI tree
// with no CPU readback.
//
// Forward-declares Dawn's opaque C handle structs so public callers that do not
// use Dawn pay zero header dependency, while callers including <webgpu/webgpu.h>
// or <dawn/webgpu_cpp.h> receive compile-time handle type safety.

#include <bamboo/gpu/GpuTypes.hpp>
#include <bamboo/ui/custom_paint.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

// Forward declarations matching Dawn's C ABI (webgpu/webgpu.h).
struct WGPUInstanceImpl;
struct WGPUDeviceImpl;
struct WGPUQueueImpl;
struct WGPUCommandEncoderImpl;
struct WGPUTextureViewImpl;

extern "C" void bamboo_external_dawn_wake_main_loop();

namespace bamboo::gpu {

inline constexpr uint32_t kExternalDawnAbiVersion = 1u;

// Non-owning per-frame rendering context passed to ExternalDawnSurface::RecordFn.
//
// Ownership and lifetime rules:
// - `instance`, `device`, `queue`: borrowed from BamboUI; valid until the
//   surface's ShutdownFn is invoked (or `device_generation` changes). When
//   wrapping in Dawn C++ types (e.g. `wgpu::Device(ctx.device)`), note that
//   Dawn's ObjectBase(CType) constructor calls AddRef and its destructor calls
//   Release; NEVER call `Acquire()` on a borrowed handle.
// - `command_encoder`, `color_view`, `depth_view`: transient per-frame borrows
//   valid ONLY during the `RecordFn` invocation. NEVER retain them across
//   frames, NEVER call Finish/Release on `command_encoder`, and ensure every
//   render/compute pass opened inside `RecordFn` is ended before returning.
struct ExternalDawnContext {
    uint32_t struct_size = sizeof(ExternalDawnContext);
    uint32_t abi_version = kExternalDawnAbiVersion;

    WGPUInstanceImpl* instance = nullptr;
    WGPUDeviceImpl* device = nullptr;
    WGPUQueueImpl* queue = nullptr;
    WGPUCommandEncoderImpl* command_encoder = nullptr;
    WGPUTextureViewImpl* color_view = nullptr;
    WGPUTextureViewImpl* depth_view = nullptr;

    uint32_t width = 0;
    uint32_t height = 0;
    TextureFormat color_format = TextureFormat::RGBA8Unorm;
    TextureFormat depth_format = TextureFormat::Depth32Float;
    uint32_t sample_count = 1;
    uint64_t device_generation = 0;
    double now_seconds = 0.0;
    bool depth_enabled = false;
    bool resized = false;
    bool device_changed = false;
};

class ExternalDawnSurface final : public CustomPaintSource {
public:
    using RecordFn = std::function<bool(const ExternalDawnContext&, std::string* error)>;
    using PostSubmitFn = std::function<void(double now_seconds)>;
    using ShutdownFn = std::function<void()>;

    ExternalDawnSurface() : m_id(next_id()) {}
    ~ExternalDawnSurface() override = default;

    [[nodiscard]] uint64_t id() const { return m_id; }

    // Thread-safe callback registration. Callbacks are invoked on the UI/render
    // thread outside internal locks. failed()/error() are also UI/render-thread
    // state: read them from that thread only (record(), frame_complete() and
    // notify_shutdown() are UI/render-thread only).
    void set_record_callback(RecordFn fn) {
        std::lock_guard<std::mutex> lock(m_cb_mutex);
        m_record = std::move(fn);
    }
    // Invoked on the UI/render thread immediately after BamboUI submits the
    // frame's command buffer to the GPU queue (submission issued, not GPU
    // execution completion or display presentation).
    void set_post_submit_callback(PostSubmitFn fn) {
        std::lock_guard<std::mutex> lock(m_cb_mutex);
        m_post_submit = std::move(fn);
    }
    // Invoked on the UI/render thread before BamboUI destroys the shared
    // WGPUDevice or before switching to a new device_generation. Release all
    // user-created GPU buffers, textures, bind groups, and pipelines here.
    void set_shutdown_callback(ShutdownFn fn) {
        std::lock_guard<std::mutex> lock(m_cb_mutex);
        m_shutdown = std::move(fn);
        // A newly registered callback has not been notified yet.
        m_shutdown_notified.store(false, std::memory_order_release);
    }

    void set_animated(bool value) { m_animated.store(value, std::memory_order_release); }
    // Cadence for animated mode; 0 (or any non-positive / non-finite value)
    // means no fixed cadence. Values are capped so the renderer's fixed-grid
    // pacing step (1/hz) can never degenerate to zero or a denormal-tiny
    // interval that would spin its deadline-advance loop.
    void set_paint_hz(float hz) {
        constexpr float kMaxPaintHz = 1000.0f;
        const float clamped = !std::isfinite(hz) || hz <= 0.0f
                                  ? 0.0f
                                  : (hz > kMaxPaintHz ? kMaxPaintHz : hz);
        m_paint_hz.store(clamped, std::memory_order_release);
    }
    // Opt-in Depth32Float attachment (default false so callers not needing depth
    // avoid allocating a depth texture).
    void set_with_depth(bool value) { m_with_depth.store(value, std::memory_order_release); }
    void set_premultiplied(bool value) { m_premultiplied.store(value, std::memory_order_release); }

    // Thread-safe content invalidation; marks the surface dirty for the next frame.
    void invalidate() const { m_generation.fetch_add(1, std::memory_order_release); }
    [[nodiscard]] uint64_t generation() const {
        return m_generation.load(std::memory_order_acquire);
    }

    // Thread-safe wake-up for background worker threads in event-driven mode.
    // Sets a pending atomic flag and posts an empty event to wake the main loop
    // for a paint-only pass without lost wake-ups. Call only while an App::run
    // loop is active.
    static void wake_main_loop() { bamboo_external_dawn_wake_main_loop(); }

    [[nodiscard]] bool with_depth() const { return m_with_depth.load(std::memory_order_acquire); }
    [[nodiscard]] bool premultiplied() const {
        return m_premultiplied.load(std::memory_order_acquire);
    }

    [[nodiscard]] CustomPaintKind kind() const override { return CustomPaintKind::ExternalDawn; }

    [[nodiscard]] uint64_t content_signature(double now_seconds) const override {
        uint64_t sig = m_generation.load(std::memory_order_acquire);
        if (m_animated.load(std::memory_order_acquire)) {
            const uint64_t tick = static_cast<uint64_t>(std::max(0.0, now_seconds) * 1e6);
            sig ^= (tick + 0x9e3779b97f4a7c15ull + (sig << 6) + (sig >> 2));
        }
        return sig;
    }

    [[nodiscard]] float paint_hz() const override {
        return m_paint_hz.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool animated() const override {
        return m_animated.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool failed() const override {
        return m_failed.load(std::memory_order_acquire);
    }
    [[nodiscard]] const std::string& error() const override { return m_error; }

    bool record(const ExternalDawnContext& ctx, std::string* error) const {
        // Recording again means (new) device-owned resources may exist, so a
        // future shutdown must notify the callback again.
        m_shutdown_notified.store(false, std::memory_order_release);
        RecordFn fn;
        {
            std::lock_guard<std::mutex> lock(m_cb_mutex);
            fn = m_record;
        }
        if (!fn) return true;
        std::string local_err;
        const bool ok = fn(ctx, &local_err);
        if (!ok) {
            m_error = local_err;
            m_failed.store(true, std::memory_order_release);
            if (error) *error = std::move(local_err);
        } else {
            m_error.clear();
            m_failed.store(false, std::memory_order_release);
        }
        return ok;
    }

    void frame_complete(double now_seconds) const override {
        PostSubmitFn fn;
        {
            std::lock_guard<std::mutex> lock(m_cb_mutex);
            fn = m_post_submit;
        }
        if (fn) fn(now_seconds);
    }

    // Idempotent: the same surface may be attached to several UI nodes (and
    // seen by several renderer entries on a device switch), but the callback
    // runs at most once until the surface records again or a new callback is
    // registered.
    void notify_shutdown() const {
        if (m_shutdown_notified.exchange(true, std::memory_order_acq_rel)) return;
        ShutdownFn fn;
        {
            std::lock_guard<std::mutex> lock(m_cb_mutex);
            fn = m_shutdown;
        }
        if (fn) fn();
    }

private:
    static uint64_t next_id() {
        static std::atomic<uint64_t> counter{1};
        return counter.fetch_add(1, std::memory_order_relaxed);
    }

    uint64_t m_id = 0;
    mutable std::mutex m_cb_mutex{};
    RecordFn m_record{};
    PostSubmitFn m_post_submit{};
    ShutdownFn m_shutdown{};
    mutable std::atomic<uint64_t> m_generation{1};
    std::atomic<bool> m_animated{false};
    std::atomic<float> m_paint_hz{0.0f};
    std::atomic<bool> m_with_depth{false};
    std::atomic<bool> m_premultiplied{false};
    mutable std::atomic<bool> m_failed{false};
    mutable std::atomic<bool> m_shutdown_notified{false};
    mutable std::string m_error{};
};

} // namespace bamboo::gpu
