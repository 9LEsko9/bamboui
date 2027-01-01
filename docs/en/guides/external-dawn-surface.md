---
title: "External Dawn Surface (custom WebGPU rendering)"
group: guides
order: 176
summary: "Embed custom WebGPU/Dawn rendering pipelines inside a BamboUI window by sharing the host device, queue, and per-frame command encoder into an offscreen RGBA8Unorm + optional Depth32Float target with zero CPU readback."
---

<!--
  Copyright 2026 BamboUI Contributors

  Licensed under the Apache License, Version 2.0 (the "License");
  you may not use this file except in compliance with the License.
  You may obtain a copy of the License at

      http://www.apache.org/licenses/LICENSE-2.0

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.

  SPDX-License-Identifier: Apache-2.0
-->

> 🌐 [Leer en español](../../es/guides/external-dawn-surface.md)

# External Dawn Surface

`bamboo::gpu::ExternalDawnSurface` lets an application record custom WebGPU/Dawn render and compute passes directly into a BamboUI-managed offscreen target (`RGBA8Unorm` plus an optional `Depth32Float` attachment) and composite the result into the retained UI tree with **no CPU readback** and **no extra GPU queue submission**.

Unlike [Native Surfaces](native-surfaces.md), which isolate external `.so`/`.dll`/`.dylib` plugins behind a C ABI, `ExternalDawnSurface` is an **in-process C++ API** for applications that link directly against BamboUI and Dawn and need full WebGPU flexibility — custom WGSL shaders, depth testing, compute-to-render pipelines, custom vertex/storage layouts, or high-frequency data uploads.

---

## Header & Dependencies

```cpp
#include <bamboo/gpu/ExternalDawnSurface.hpp>
```

`ExternalDawnSurface.hpp` forward-declares Dawn's opaque C handle structs (`WGPUInstanceImpl`, `WGPUDeviceImpl`, `WGPUQueueImpl`, `WGPUCommandEncoderImpl`, `WGPUTextureViewImpl`). Callers that do not include Dawn headers pay zero compile-time dependency; callers that include `<webgpu/webgpu.h>` or `<dawn/webgpu_cpp.h>` get compile-time type safety on every handle in `ExternalDawnContext`.

---

## Getting Started

The following minimal example clears the offscreen target using BamboUI's shared command encoder and attaches the surface to a normal UI `box()`:

```cpp
#include <bamboo/app.hpp>
#include <bamboo/gpu/ExternalDawnSurface.hpp>
#include <dawn/webgpu_cpp.h>

#include <memory>

int main() {
    using namespace bamboo;

    auto surface = std::make_shared<gpu::ExternalDawnSurface>();
    surface->set_with_depth(true);       // opt-in Depth32Float attachment
    surface->set_animated(true);         // continuous redraw
    surface->set_paint_hz(60.0f);        // fixed-grid 60 Hz pacing

    surface->set_record_callback(
        [](const gpu::ExternalDawnContext& ctx, std::string* /*error*/) -> bool {
            // Transient per-frame borrows: valid ONLY until this callback returns.
            wgpu::CommandEncoder encoder(ctx.command_encoder);
            wgpu::TextureView color_view(ctx.color_view);

            wgpu::RenderPassColorAttachment color{};
            color.view = color_view;
            color.loadOp = wgpu::LoadOp::Clear;
            color.storeOp = wgpu::StoreOp::Store;
            color.clearValue = {0.08, 0.11, 0.18, 1.0};

            wgpu::RenderPassDescriptor rp{};
            rp.colorAttachmentCount = 1;
            rp.colorAttachments = &color;

            wgpu::RenderPassDepthStencilAttachment depth{};
            if (ctx.depth_enabled && ctx.depth_view) {
                depth.view = wgpu::TextureView(ctx.depth_view);
                depth.depthLoadOp = wgpu::LoadOp::Clear;
                depth.depthStoreOp = wgpu::StoreOp::Store;
                depth.depthClearValue = 1.0f;
                rp.depthStencilAttachment = &depth;
            }

            wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&rp);
            // ... bind custom pipelines, vertex/uniform buffers, and draw ...
            pass.End(); // REQUIRED before returning
            return true;
        });

    surface->set_shutdown_callback([]() {
        // Release all user-created wgpu::Buffer, wgpu::Texture,
        // wgpu::BindGroup, and wgpu::RenderPipeline handles here.
    });

    WindowOptions opts;
    opts.title = "ExternalDawnSurface";
    opts.width = 960;
    opts.height = 640;

    return run(opts, [&](Ui& /*ui*/) {
        return box()
            .width_percent(100.0f)
            .height_percent(100.0f)
            .custom_paint(surface);
    });
}
```

A complete interactive example (3D depth-tested rotating cube with custom WGSL shaders, orbit drag, zoom, depth toggle, and animation toggle) is provided in `examples/external_dawn_surface/main.cpp`.

---

## API Reference

### `bamboo::gpu::ExternalDawnContext`

Passed by `const` reference to `RecordFn` on the UI/render thread.

| Field | Type | Description |
| --- | --- | --- |
| `struct_size` | `uint32_t` | `sizeof(ExternalDawnContext)` for defensive ABI checks. |
| `abi_version` | `uint32_t` | Currently `kExternalDawnAbiVersion` (`1u`). |
| `instance` | `WGPUInstanceImpl*` | Borrowed Dawn instance. |
| `device` | `WGPUDeviceImpl*` | Borrowed Dawn device shared with BamboUI. |
| `queue` | `WGPUQueueImpl*` | Borrowed Dawn queue shared with BamboUI. |
| `command_encoder` | `WGPUCommandEncoderImpl*` | BamboUI's active per-frame command encoder. |
| `color_view` | `WGPUTextureViewImpl*` | Offscreen color target view (`RGBA8Unorm`). |
| `depth_view` | `WGPUTextureViewImpl*` | Offscreen depth view (`Depth32Float`) when `depth_enabled == true`, otherwise `nullptr`. |
| `width`, `height` | `uint32_t` | Physical pixel dimensions of the offscreen target (clamped to `[1, gpu::GpuLimits::max_offscreen_dimension]`, default 4096 and configurable up to 16384). |
| `color_format` | `TextureFormat` | Color attachment format (`TextureFormat::RGBA8Unorm`). |
| `depth_format` | `TextureFormat` | Depth attachment format (`TextureFormat::Depth32Float`). |
| `sample_count` | `uint32_t` | MSAA sample count (currently `1`). |
| `device_generation` | `uint64_t` | Monotonic identifier for the active `WGPUDevice`. Increments if the device is recreated. |
| `now_seconds` | `double` | Host frame timestamp in seconds. |
| `depth_enabled` | `bool` | `true` when `set_with_depth(true)` was requested and `depth_view` is non-null. |
| `resized` | `bool` | `true` on the first render or whenever the target dimensions or depth attachment changed. |
| `device_changed` | `bool` | `true` on the first render with a device or whenever `device_generation` changed. |

### `bamboo::gpu::ExternalDawnSurface`

Implements `bamboo::CustomPaintSource` (`kind() == CustomPaintKind::ExternalDawn`).

- `uint64_t id() const` — Monotonic unique surface identifier used internally to key GPU offscreen targets (avoids pointer-reuse collisions).
- `void set_record_callback(RecordFn fn)` — Thread-safe. Invoked on the UI/render thread outside internal locks when the surface needs to render. Return `false` and populate `*error` to report a rendering failure (BamboUI paints a danger placeholder until a subsequent render returns `true`).
- `void set_post_submit_callback(PostSubmitFn fn)` — Thread-safe. Invoked on the UI/render thread immediately after BamboUI submits the frame's command buffer to the GPU queue. Note that this marks **queue submission**, not GPU execution completion or display presentation.
- `void set_shutdown_callback(ShutdownFn fn)` — Thread-safe. Invoked on the UI/render thread before BamboUI shuts down its `WGPUDevice`, or immediately before `RecordFn` runs with a new `device_generation`.
- `void set_with_depth(bool value)` — Opt-in `Depth32Float` attachment (default `false`).
- `void set_premultiplied(bool value)` — Whether the rendered color output is premultiplied alpha (default `false`).
- `void set_animated(bool value)` — Continuous redraw mode (`false` = event-driven / on-demand).
- `void set_paint_hz(float hz)` — Maximum redraw rate in Hz when animated (`0` = uncapped). Uses fixed-grid pacing to avoid drift.
- `void invalidate() const` — Lock-free thread-safe content invalidation; marks the surface dirty for the next frame.
- `static void wake_main_loop()` — Thread-safe wake-up for background worker threads in event-driven mode. Sets a pending atomic wake flag and posts an empty GLFW event so the main loop wakes for a paint pass without lost wake-ups. Call it only while an `App::run` loop is active.

---

## Resource Ownership & Lifetime Contract

BamboUI retains full ownership of all host GPU objects. Handles in `ExternalDawnContext` are **non-owning borrows**.

| Resource | Owner | Valid Lifetime | User Rules |
| --- | --- | --- | --- |
| `WGPUInstance` (`instance`) | BamboUI | Until `ShutdownFn` / `device_generation` change | Borrow only; do not destroy. |
| `WGPUDevice` (`device`) | BamboUI | Until `ShutdownFn` / `device_generation` change | Borrow only; create user pipelines/buffers from it; release all user objects in `ShutdownFn`. |
| `WGPUQueue` (`queue`) | BamboUI | Until `ShutdownFn` / `device_generation` change | Borrow only; `WriteBuffer`/`WriteTexture` allowed on UI thread; do not submit BamboUI's encoder. |
| `WGPUCommandEncoder` (`command_encoder`) | BamboUI | **Single `RecordFn` call only** | Record passes only; **never** call `Finish()`, `Release()`, or retain across frames. |
| `WGPUTextureView` (`color_view`, `depth_view`) | BamboUI | **Single `RecordFn` call only** | Use in render passes only; **never** retain across frames (recreated on resize). |
| Offscreen `WGPUTexture` (color & depth) | BamboUI | Managed by `Renderer` | Recreated automatically on resize or `with_depth` change. |
| User pipelines, buffers, textures, bind groups | Application | Created on `device`, released before device teardown | Recreate when `ctx.device_changed` is `true`; release all handles in `ShutdownFn`. |
| `ExternalDawnSurface` instance | Application (`std::shared_ptr`) | Application-controlled | Keep alive while attached to the UI tree. |

### Dawn C++ Wrapper Refcounting (`wgpu::ObjectBase` vs `Acquire`)

When wrapping a borrowed C handle from `ExternalDawnContext` into Dawn's C++ bindings (`<dawn/webgpu_cpp.h>`):

```cpp
// CORRECT: ObjectBase(CType) calls AddRef on construction and Release on destruction.
wgpu::Device device(ctx.device);
wgpu::CommandEncoder encoder(ctx.command_encoder);
wgpu::TextureView color(ctx.color_view);

// INCORRECT — DO NOT DO THIS:
// Acquire() adopts the handle WITHOUT calling AddRef, causing a double-release
// and use-after-free when the wrapper goes out of scope!
// wgpu::Device broken = wgpu::Device::Acquire(ctx.device); // BUG!
```

Always use the converting constructor (`wgpu::Device(ctx.device)`), never `Acquire()`, for borrowed handles.

---

## Synchronization & Command Encoder Safety

1. **Shared Command Encoder:** `RecordFn` receives BamboUI's active per-frame `WGPUCommandEncoder`. All compute and render passes recorded inside `RecordFn` are ordered before BamboUI's UI compositing pass within the **same command buffer** and submitted in a single `wgpuQueueSubmit`.
2. **Pass Closure Invariant:** Every `BeginRenderPass` or `BeginComputePass` opened inside `RecordFn` **must** have its matching `End()` called before `RecordFn` returns (including on error paths). Leaving an open pass invalidates the shared encoder for the rest of the frame.
3. **Compute-to-Render Ordering:** You may record a compute pass followed by a render pass on `ctx.command_encoder` within the same `RecordFn`; WebGPU guarantees visibility of storage buffer writes between passes in the same encoder.
4. **Thread Affinity:** `RecordFn`, `PostSubmitFn`, and `ShutdownFn` are always invoked on BamboUI's UI/render thread. Background threads may safely call `set_*_callback()`, `invalidate()`, and `ExternalDawnSurface::wake_main_loop()`, but must **not** call `RecordFn`, read `error()`/`failed()`, or touch `command_encoder` directly. `error()` returns a reference to the UI-thread-owned error string; read it on the UI/render thread only.
5. **Event-Driven Updates from Worker Threads:** To push new data from a background thread without spinning at 60 Hz:
   ```cpp
   // On worker thread after publishing new thread-safe data:
   surface->invalidate();
   bamboo::gpu::ExternalDawnSurface::wake_main_loop();
   ```

---

## Memory and soak testing

The API keeps no per-frame CPU allocations: offscreen color/depth targets are
cached per surface and reused until resize/device change. The example supports
a control mode for memory soak runs:

```bash
build/bamboo_external_dawn_surface_example --max-runtime 90 --fixed-info
```

With `--fixed-info` the sidebar text stays constant while the 3D surface keeps
rendering; RSS stays flat (~25.7 MiB, +0.02 MiB over 70 s in the Linux control).
Without it the example updates `Frames: N` twice per second, which introduces
new strings into BamboUI's bounded text/layout caches (~+1.7 MiB over 70 s) —
expected cache fill, not a resource leak in `ExternalDawnSurface`.

## Known Limitations

- **Single-sample offscreen target:** `sample_count` is currently fixed at `1` (no host-managed MSAA resolve target). Applications needing MSAA can manage an internal multisampled texture and resolve into `ctx.color_view`.
- **Fixed color/depth formats:** The offscreen color target is `RGBA8Unorm` and the optional depth target is `Depth32Float`.
- **Host device limits and features:** External renderers inherit the Dawn limits and features enabled by BamboUI's `gpu::Device`. Applications requiring optional WebGPU features (such as `TimestampQuery`) should probe `wgpu::Device::HasFeature()` at runtime rather than assuming availability.
- **No external swapchain ownership:** BamboUI always owns the window swapchain and presentation timing. `PostSubmitFn` fires after queue submission, not after GPU execution completion or vsync presentation.
- **Validation status:** tested on Linux/X11 with Vulkan; Windows MSVC cross-build links the DLL, tests and example (Wine runs the test suite and skips GPU cases when no adapter is available); macOS not yet tested.
- **Detached surface shutdown notification:** the renderer remembers every `ExternalDawnSurface` painted at least once (as a weak reference, without extending its lifetime). On application exit `ShutdownFn` is invoked even if the surface was detached from the UI tree after being painted. A surface that was never painted never recorded, so you still own any resources created before its first frame; release those yourself. On a `device_generation` change, attached surfaces are notified immediately and recreate resources on the next recorded frame.
