---
title: "BamboUI — Official documentation"
group: start
order: 0
summary: "Entry point: what BamboUI is, how to get started, and the complete documentation map."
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

> 🌐 [Leer en español](../es/README.md)

# BamboUI — Official documentation

**BamboUI** is a native UI library in **C++20** with a Tailwind-flavored fluent API and a 100% GPU renderer on **WebGPU** (Dawn). No Rust, no virtual DOM, and no markup macros: you write C++, chain calls on by-value handles, and the core paints rounded rects, text, images, and icons in a single instanced pass.

```cpp
#include <bamboo/bamboo.hpp>
using namespace bamboo;

Element view(Ui& ui) {
    return ui.components()
        .create("base", ui, Props{}.set("padding", 32.0).set("gap", 12.0))
        .child(ui.components().create("text", ui,
                   Props{}.set("value", "Hola, **BamboUI**").set("size", 24.0)))
        .child(ui.components().create("text", ui,
                   Props{}.set("value", "Nativo · C++20 · WebGPU")));
}

int main() {
    return App::run(WindowOptions{.title = "Hola"}, Theme::dark(), view);
}
```

> This documentation is written from the code, not from intent. Each page cites the real path that backs it (`include/`, `components/<id>/`, `src/`, `examples/` or `cmake/`). If an example uses an identifier, that identifier exists in the tree.

## Quick start

1. **Install and build** — [Installation](getting-started/install.md): CMake ≥ 3.22, Ninja, a C++20 compiler, GLFW 3, HarfBuzz, FreeType, ICU, and Dawn (in `third_party/dawn` or downloaded on the first configure).
2. **First window** — [Quick start](getting-started/quickstart.md): the minimal `main.cpp` and what each line does.
3. **First real app** — [Your first app](getting-started/your-first-app.md): a counter with a slider and switch driven by host state.
4. **Layout** — [Layout](guides/layout.md): `div()`, `row()`, `col()`, flex, block, and grid without leaving `Element`.
5. **Components** — [Component index](components/README.md): the 39 components discovered by folder, with their exact props.

## Documentation map

### Getting started

| Document | What it covers |
| --- | --- |
| [Installation](getting-started/install.md) | Dependencies, Dawn modes, building examples, and installation with `cmake --install`. |
| [Quick start](getting-started/quickstart.md) | The minimal window: `WindowOptions`, `Theme`, and `view(Ui&)`. |
| [Project structure](getting-started/project-structure.md) | What lives in `include/`, `src/`, `components/`, `examples/`, and `port/`. |
| [Your first app](getting-started/your-first-app.md) | Full tutorial: counter + slider + switch on top of `Ui::state()`. |

### Guides (by task)

| Document | What it covers |
| --- | --- |
| [Layout](guides/layout.md) | Flex with CSS shrink, block, grid, sizes and `fit_content`, spacing, absolute/relative positioning, relayout of dirty subtrees, and overflow diagnostics. |
| [Styling and theme](guides/styling-and-theme.md) | `Theme`, tokens, `Color`, gradients, radii, borders, and the string color grammar. |
| [Text](guides/text.md) | The primitive node, the `text` component, inline markdown, wrap/ellipsis/clamp, and measurement. |
| [Markdown](components/markdown.md) | Complete document: GFM + Obsidian/P2 parser, extensions registry, labels/i18n, code provider/cache, tables with scroll/copy, images with async policy, math callbacks/native fallback, search/export/security, anchors/outline, streaming, block-level Live Preview editing, and virtualization. |
| [State](guides/state.md) | `Ui::state()` (host-owned, survives hot-reload) versus `Signal<T>`. Controlled components. |
| [Retained updates and bindings](guides/retained-updates.md) | Retained scene, paint/layout/structural/global classification, incremental layout, `Element::bind_*`, explicit damage, and fallbacks. |
| [Decision guide: default, bindings, and manual paint-only](guides/paint-only-guide.md) | Three tiers (recommended automatic default, advanced manual paint-only, legacy rebuild fallback), safety checklist, traces, and which statistics are comparable. |
| [Events and input](guides/events.md) | Click, hover, drag, editable text, shortcuts, focus, and clipboard via `Ui`. |
| [IME input](guides/input-ime.md) | `bamboo::ime` service: composition, inline preedit, IBus/XIM/fake/none backends (Windows/macOS prepared), JSON/env configuration, field/editor integration, and support matrix. |
| [App identity and window icon](guides/app-icon-identity.md) | Single `app.bamboo.json` manifest, `AppIdentity`/`AppIcon`/`Ui::set_window_icon` API, X11/Wayland/Win32/macOS backends, `bamboo_iconpack` + `bamboo_app_metadata` tooling, XDG user integration, and IconProbe/LuxuryCam pilots. |
| [Global shortcuts](guides/global-shortcuts.md) | Window-level keyboard hook: capture handlers, focus context, text suppression, and surface caret. |
| [Scroll](guides/scroll.md) | `ScrollOptions`, capsule bars, horizontal axis, `auto_bottom`, and virtualization. |
| [Shadows](guides/shadows.md) | The single shadow system: presets, direction, per-axis spread, intensity, and opacity. |
| [Overlays, menus, and tooltips](guides/overlays-menus-tooltips.md) | `overlay`, `contextmenu`, `select`, `tooltip`, and `Ui::show_overlay()`. |
| [Drag and drop](guides/drag-and-drop.md) | Items, groups, targets, `DropEvent`, and `dragdrop::apply()`. |
| [Animations](guides/animations.md) | Clips as JSON data, easings, channels, manifest roles, opt-in interpolated hover, motion helpers, and lift. |
| [CSS animations and transitions](guides/css-animations.md) | CSS Animations/Transitions parity: timing functions, v2 schema, animatable properties, composition, opt-in transitions, CSS→JSON converter, and renderer limits. |
| [Layout, auto, and FLIP animations](guides/css-layout-animations.md) | Animatable layout channels, `auto` with `interpolate_size`, incremental subtree relayout, and paint-only `Element::layout_transition`. |
| [General transitions, events, and scroll timelines](guides/css-timelines-events.md) | `CssTransitionRuntime`, `animationstart/end/iteration/cancel` and `transitionrun/end` callbacks, and `scroll()`/`view()` timelines with `animation-range`. |
| [CSS renderer effects](guides/css-render-effects.md) | Projected 2D/3D transform, `filter`/`backdrop-filter` chains, SDF `clip-path`, and animatable linear/radial gradients; includes `text_gradient` (background-clip:text). |
| [Animation catalog](guides/animations-catalog.md) | The 116 clips (13 historical + 66 new + 37 CSS v2): id, trigger, what it does, the component that plays it, and inspiration with links; `examples/anim_gallery/` gallery. |
| [Public GPU layer](guides/gpu-layer.md) | `bamboo::gpu`: Device, resources, WGSL errors, PipelineCache, JSON limits, custom render passes, and offscreen. |
| [Shader surfaces](guides/shader-surfaces.md) | 1:1 React Bits WGSL presets (`shaders/surfaces/*.json + .wgsl`), 112-float uniform block (16 slots, pointer_smooth/vel, events/drag, timing), multipass ping-pong state (RGBA8/RGBA16F textures and declarative passes), pointer springs, override/intro/pause timing, premultiplied alpha_mode, `shader_surface` component, local damage/paint_hz, and error placeholder. |
| [Instancing with analytic AA](guides/instanced-aa.md) | Public API `bamboo::gpu::InstancedShapes`/`AaInstanceList` + `shaders/instanced_shapes.wgsl`: SDF coverage + `fwidth`, shapes (rounded rect, ellipse, capsule, arc, polygon ≤8, triangle), gradients/clip, zero steady-state allocations, and Canvas2D integration. |
| [Canvas 2D](guides/canvas-2d.md) | Imperative `Canvas2D` API, compilation to the SDF batch / analytic AA instancing / triangles / glyphs / images, JSON presets, and `canvas` component. |
| [Scene 3D](guides/scene-3d.md) | `scene3d` module on `bamboo::gpu`: meshes, camera, lights, depth, custom materials, instancing, and `scenes/*.json`. |
| [Native surfaces](guides/native-surfaces.md) | Embed external native plugins (.so/.dll/.dylib) as nodes: C ABI `bamboo_native_plugin_query`, `NativeModule`/`NativeSurface`, PIXELS, SHARED_TEXTURE (DMA-BUF/EGLImage/DXGI/IOSurface), PRIMITIVES to Canvas2D, GPU_COMMANDS C API, input/IME/focus, shared-texture import/fallback and `native_surface` component. |
| [External Dawn surfaces](guides/external-dawn-surface.md) | In-process `ExternalDawnSurface` API: custom WebGPU render/compute passes on BamboUI's Dawn device, queue and per-frame encoder, optional Depth32Float, event-driven invalidation/wake, resize/device lifecycle and zero-CPU-readback compositing. |
| [Post-process effects](guides/custom-effects.md) | `shaders/effects/<id>/effect.json`, WGSL ping-pong passes, `PostEffectChain`, and CRT/dither/bloom. |
| [Porting React Bits](guides/porting-reactbits.md) | 1:1 replicas of 8 React Bits backgrounds and 5 components, exact sources, real defaults, MIT + Commons Clause v1.0 license, mappings, and limits. |
| [Images, icons, and shapes](guides/images-icons-shapes.md) | `imagecontainer`, `gifviewer`, the SVG icon pack, `shapes`, and background blur. |
| [Embedding](guides/embedding.md) | `Embedded::offscreen/overlay/attach`, the C ABI, and when not to use `App::run()`. |
| [Hot-reload](guides/hot-reload.md) | Edit the view with the window open: shared module, in-process REPL, and ABI contract. |
| [Porter (HTML/CSS → C++)](guides/porter.md) | The `bui` CLI: equivalence registry, declared gaps, and how to run the ported output. |
| [Devtools](guides/devtools.md) | The inspector in a second process: tree, picker, layout/overflow overlay, console, and wire format. |
| [Benchmarks](guides/benchmarks.md) | Warm start, startup phases, work counters, and how to read `bench.py` without fooling yourself. |

### Components

| Document | What it covers |
| --- | --- |
| [Component index](components/README.md) | The 39 ids in `components/*/data/component.json`, their typed namespace, and their page. |
| [Creating a component](components/creating-a-component.md) | The `data/api/syntax/logic/ui` folder contract, the manifest, and the C entry point. |
| One page per component (`components/<id>.md`) | Exact manifest props (type and default), minimal typed API, and a real example from `examples/text/cards/`. |

### Reference

| Document | What it covers |
| --- | --- |
| [C++ API](reference/cpp-api.md) | Map of public headers in `include/bamboo/`. |
| [`Element` API](reference/element-api.md) | All fluent mutators, grouped by family. |
| [Manifests](reference/manifests.md) | Every field in `component.json`, animation clips, and GPU manifests (`shaders/surfaces`, `shaders/effects`, `scenes`, `canvas`). |
| [Environment variables](reference/environment-variables.md) | Every `BAMBOO_*` the runtime or CMake actually reads, and where. |

### Architecture

| Document | What it covers |
| --- | --- |
| [Overview](architecture/overview.md) | Build → layout → paint → GPU: the path through a frame. |
| [Renderer](architecture/renderer.md) | Dawn/WebGPU, WGSL/SPIR-V shaders, baked atlas, and blur effects. |
| [Layout and text](architecture/layout-and-text.md) | The flex/block/grid engine and the FreeType + HarfBuzz + ICU stack. |
| [Component system](architecture/component-system.md) | CMake discovery, `ComponentRegistry`, defaults, and hot manifest reload. |

### Benchmarks

| Document | What it covers |
| --- | --- |
| [BamboUI vs GPUI](benchmarks/vs/gpui/gpui.md) | Measured comparison with identical apps: startup, CPU, RSS/PSS, and full RAM breakdown. |
| [BamboUI vs egui](benchmarks/vs/egui/egui.md) | Measured comparison with identical apps: startup, idle and 60 Hz CPU, RSS/PSS, and full RAM breakdown. |
| [BamboUI vs iced](benchmarks/vs/iced/iced.md) | Measured comparison with identical apps: startup, idle and 60 Hz CPU, RSS/PSS, and full RAM breakdown. |
| [BamboUI v4: three modes and scenes](benchmarks/v4-modos.md) | Automatic default (headline), manual static paint-only (advanced), and legacy rebuild (control/fallback): per-scene numbers and comparison limits. |
| [BamboUI vs Rune](benchmarks/vs/rune/rune.md) | Measured comparison with identical apps: startup, idle and 60 Hz CPU, RSS/PSS, and full RAM breakdown. |
| [Benchmarks v5 (December 2026): six frameworks](benchmarks/v5-2026-12.md) | Earlier baseline run with BamboUI, egui, iced, Rune, GPUI and Freya on the dashboard and deep-tree scenes. |
| [Benchmarks v6 (December 2026): six frameworks](benchmarks/v6-2026-12-31-ventaja.md) | Six-framework run using each framework's documented update path on the fixed-layout dashboard and deep-tree scenes. |
| [Benchmarks v7 (December 2026): seven frameworks](benchmarks/v7-2026-12-31.md) | Seven-framework run after the P0/P1 startup optimizations, with separate mapped-window and first-real-content metrics; Blood was added as a later v7 extension without re-running the other five. |
| [BamboUI vs Freya (dashboard)](benchmarks/vs/freya/freya.md) | December 2026 identical-scene comparison with Freya (Skia): startup, CPU, RSS/PSS and trace. |
| [BamboUI vs Freya (deep tree)](benchmarks/vs/freya/freya_deep.md) | Freya deep-tree comparison with the same 383-element scene. |

### Development

| Document | What it covers |
| --- | --- |
| [Development setup](contributing/setup.md) | Build, tests (`ctest`), examples, and the benchmark tool. |
| [CI, releases and docs sync](contributing/ci-and-releases.md) | GitHub Actions CI (Linux/Windows), odometer versioning, changelog protocol, the `up` command pack, release artifacts, forks and the Cloudflare Pages docs sync toggle. |
| [Changelog format](../changelog/README.md) | Changelog file protocol: short release body vs extended website content, validation and extraction commands. |
| [Architecture rules](contributing/architecture-rules.md) | The invariants that keep the core generic and components as folders. |

## Reading paths

- **First time** → [Quick start](getting-started/quickstart.md) → [Your first app](getting-started/your-first-app.md) → [Layout](guides/layout.md).
- **Designing a screen** → [Styling and theme](guides/styling-and-theme.md) → [Text](guides/text.md) → whichever component you need in the [Component index](components/README.md).
- **State in earnest** (sliders, switches, filters) → [State](guides/state.md) → [Events and input](guides/events.md); with the window open while you code → [Hot-reload](guides/hot-reload.md).
- **Use it inside another engine/app** → [Embedding](guides/embedding.md).
- **Bring an existing web page over** → [Porter](guides/porter.md).
- **Contribute to the framework** → [Component system](architecture/component-system.md) → [Creating a component](components/creating-a-component.md) → [Architecture rules](contributing/architecture-rules.md).

## At a glance

```text
main.cpp ──App::run(options, theme, view)──▶ ventana GLFW + superficie Dawn
   view(Ui&) ──▶ Frame (arena por frame) ──▶ layout ──▶ paint ──▶ WebGPU
                    ▲                              │
        componentes por carpeta            shaders WGSL/SPIR-V
        (registry + manifiesto)            atlas de glifos horneado
```

- **View** — an `Element(Ui&)` function called on every rebuild. The host keeps a compact retained scene (layout signatures + geometry): paint-only rebuilds skip layout, and live bindings update nodes without a rebuild.
- **Components** — folders in `components/<id>/` discovered by CMake. The core names no id; adding one touches no core file.
- **State** — anything that must survive a rebuild (or a hot-reload) lives in `Ui::state()` or in your model, never in a `static` inside the view.

## Honest limits

They are in the code and in the repo's `README.md`; they are repeated where they matter:

- The window and GPU context tested in this tree are **Linux** (GLFW X11/Wayland + Dawn/Vulkan).
- No MSAA: anti-aliasing is analytic (SDF in the shaders), not multisampling.
- The porter translates **UI**, not JS behavior, and declares every CSS gap out loud instead of silently dropping it.
- CSS animations cover keyframes, timing functions, composition, delays, fills, directions, general transitions, events, scroll timelines, animatable layout with incremental relayout, FLIP, projected 2D/3D transform, filter chains, clip-path, and animatable gradients (see [CSS animations and transitions](guides/css-animations.md), [Layout, auto, and FLIP animations](guides/css-layout-animations.md), [General transitions, events, and scroll timelines](guides/css-timelines-events.md), and [CSS renderer effects](guides/css-render-effects.md)).

## How this documentation is maintained

These pages are the source of truth in `docs/en/` in the repo itself. The prop tables in `components/<id>.md` are generated from `components/<id>/data/component.json`, so a default changed in the manifest and the docs diverge visibly in the diff instead of rotting silently. If you add a component, also add its page following [Creating a component](components/creating-a-component.md).

## Next steps

- [Installation](getting-started/install.md) — build your first example.
- [Quick start](getting-started/quickstart.md) — the minimal window explained.
- [Component index](components/README.md) — what you can create today, and with which props.
