# 0.0.3 — External Dawn surfaces and Blood in the v7 benchmark

## Summary of changes
- Added `bamboo::gpu::ExternalDawnSurface`: an in-process C++ API to record custom WebGPU/Dawn render and compute passes on BamboUI's shared device, queue and per-frame command encoder, compositing an offscreen RGBA8Unorm target (with optional Depth32Float) into the retained UI tree with no CPU readback and a single queue submission per frame.
- Added event-driven invalidation, thread-safe wake-up, fixed-grid animation pacing, resize/device-generation notifications and idempotent shutdown callbacks; the renderer now notifies every painted external surface on shutdown even after it is detached from the UI tree.
- Added an interactive depth-tested rotating-cube example, a bilingual EN/ES guide, and an extensive test suite covering GPU readback, compute-to-render ordering, depth, resize, multi-surface isolation, pacing, concurrency, stress and detached-surface shutdown. Linux `ctest` passes 37/37; Windows MSVC cross-build links the DLL, tests and example.
- Extended the v7 six-framework benchmark campaign with Blood v0.0.29 as a seventh framework (random and deep-tree scenes) without rerunning the other five benchmarks; added the snapshot/build recipe, harness support, raw results and updated v7 docs and website tables (including Blood's version label).
- Corrected the ExternalDawnSurface guide navigation, dimension-clamp wording and thread-affinity notes.

## Bugs fixed / PRs accepted
- Accepted PR [#32](https://github.com/Scrakk-Team/bamboui/pull/32): `ExternalDawnSurface` for custom WebGPU rendering, with tests, example and docs; thanks [myeongw002](https://github.com/myeongw002). Follow-up hardening in [751e765](https://github.com/Scrakk-Team/bamboui/commit/751e765) added detached-surface shutdown notifications, the Windows MSVC export, documentation index/order fixes and the soak-test control mode.
- Fixed External Dawn pacing against non-finite or extreme `paint_hz` values, made shutdown notification idempotent across surfaces attached to multiple nodes, and hardened create/destroy/animation-toggle stress behavior.
- Confirmed the reported 30-minute soak-test RSS growth was bounded text/layout cache fill from the example's 2 Hz frame-counter text, not an `ExternalDawnSurface` leak: `--fixed-info` keeps RSS flat (+0.02 MiB over 70 s) while the dynamic control grew ~1.7 MiB over 70 s.
- Fixed the v7 benchmark tables and website to show Blood's version alongside its title and added the Blood/macOS/Windows validation notes to the External Dawn Surface guide.

<!-- extended -->
## Extended version

### External Dawn surfaces
- `include/bamboo/gpu/ExternalDawnSurface.hpp` adds the public `bamboo::gpu::ExternalDawnSurface` and `ExternalDawnContext` API. It exposes borrowed Dawn handles (instance, device, queue, per-frame command encoder, color/depth views), physical dimensions, `device_generation`, `now_seconds`, `resized` and `device_changed` flags, and supports custom WGSL render/compute pipelines with `RGBA8Unorm` color and optional `Depth32Float` attachments.
- The renderer records user passes into BamboUI's existing per-frame command encoder and composites the offscreen target as a regular retained-tree surface, preserving tree order, clipping, opacity, transforms and premultiplied alpha while avoiding extra queue submissions and GPU→CPU readback.
- Added `CustomPaintKind::ExternalDawn`, device/resize target caching, fixed-grid pacing for 30/60/120 Hz usage, `set_animated`/`set_paint_hz` (non-finite/extreme values rejected or capped at 1000 Hz), `invalidate()`, `wake_main_loop()`, post-submit and shutdown callbacks.
- Ownership and threading contracts are documented in the header and guide: callback registration, invalidation and wake-up are thread-safe; `RecordFn`, `PostSubmitFn` and `ShutdownFn` run on the UI/render thread; `error()`/`failed()` are UI/render-thread state; borrowed handles must not be retained across frames or released with `Acquire()`.
- The renderer keeps weak references to every external surface painted at least once and invokes `notify_external_dawn_shutdown()` before device teardown, covering surfaces later removed from the UI tree without extending their lifetime. Surfaces that were never painted must still release their own pre-paint resources.
- Added `examples/external_dawn_surface/` (rotating depth-tested cube with orbit/zoom controls, depth and animation toggles, `--smoke-frames`, `--max-runtime` and `--fixed-info` soak control), bilingual docs `docs/{en,es}/guides/external-dawn-surface.md` linked from both docs indexes, and the Windows export `bamboo_external_dawn_wake_main_loop` plus `Renderer::notify_external_dawn_shutdown` in `cmake/bamboo_exports_msvc.def`.
- `tests/external_dawn_surface_test.cpp` covers API defaults and callbacks, headless GPU draw/pixel readback, compute-to-render ordering, depth occlusion, resize and zero-size nodes, multi-surface isolation, 30/60/120 Hz scheduling, concurrent invalidation/registration, 100-cycle create/destroy and animation-toggle stress, 500 random resizes, and detached-surface shutdown notification. Linux `ctest` passes all 37 tests; Windows MSVC cross-build produces `bamboo.dll`, the test and example, and the Wine test run passes (skipping GPU cases when no adapter is available). Known limits: single-sample targets, fixed color/depth formats, no swapchain ownership and macOS not yet tested.

### Benchmarks
- Added Blood [v0.0.29](https://github.com/anomalyco/blood/tree/e81cbcb1b714fe58b5f7105029795fb684385674) (MIT, pre-alpha, commit `e81cbcb`) as the seventh framework of `benchmarks/results/2026-12-31_frameworks-v7/`, with source snapshots in `benchmarks/competitors/blood/`, a reproducible build script and harness support (`--framework blood`). Only Blood's pair was measured; the original five competitor JSONs and BamboUI v7 medians were left intact.
- Blood v7 medians (random / deep tree): mapped 57.4 / 64.6 ms, first real content 479.3 / 535.2 ms, animated CPU 350.0 / 362.4%, animated RSS 218.3 / 216.5 MiB, animated PSS 172.9 / 172.0 MiB and 10.4 MiB footprint. On this Ivy Bridge host wgpu-native selected the llvmpipe CPU Vulkan driver, so the animated cadence was 25.3 / 14.6 fps; the comparison is recorded as-is and documented in the v7 README, bilingual docs and website (seven-framework tables, proof chart and screenshot tab, with Blood's version shown next to its title).

### Documentation follow-ups
- Fixed documentation navigation for external Dawn surfaces (both README indexes and a unique guide order), corrected the target-size clamp description to `gpu::GpuLimits::max_offscreen_dimension` (default 4096, configurable to 16384), and documented thread affinity, wake-up scope, memory/soak expectations and platform validation status.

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
