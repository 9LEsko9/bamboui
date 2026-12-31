---
title: "Project structure"
group: start
order: 30
summary: "Where everything lives in the repo: public headers, runtime, components as folders, examples, porter, and shaders."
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

> 🌐 [Leer en español](../../es/getting-started/project-structure.md)

# Project structure

The tree reads in layers. If a path is not here, it is probably build output, third-party, or cache, not source.

```text
include/bamboo/        cabeceras públicas (lo que incluyes)
  core/                App, Ui, Embedded, State, eventos, hot-reload, inspector
  ui/                  Element, Style, Theme, Color, Signal, unidades
  component/           manifiesto, Props, registro, macro de entry
  components/<id>/     cabecera pública de un componente (Api/Types/Syntax/Logic)
  anim/                clips, runtime de animación y lift
  devtools/            inspector en segundo proceso
  json/, embedded_c.h  lector JSON mínimo y ABI C
src/                   implementación del core (sin nombres de componentes)
  core/ gpu/ render/ layout/ text/ anim/ input/ devtools/ hot/ component/
components/<id>/       un componente = una carpeta (data/api/syntax/logic/ui)
animations/            clips JSON por scope (global/ y por componente)
shaders/               WGSL: rect, text, image, tri
examples/              apps completas que consumen la librería
apps/devtools/         el binario del inspector
port/                  proyecto separado: HTML/CSS → C++ (CLI bui)
tools/                 bench.py, fairbench.sh, bambobench*.py, bake_glyph_atlas
benchmarks/            comparison harness, competitor examples and archived results
tests/                 text_break, hot_reload, repl_reload
cmake/                 descubrimiento de componentes/anims, Dawn, vendoring, hot
assets/                fuente Inter y recursos de los ejemplos
```

## The two rules that organize everything

1. **The core does not name components.** Nothing in `src/` or `include/bamboo/component/` contains an id. The core knows manifests and generic builders; each component registers itself from its own folder with the C symbol `bamboo_component_entry_<id>`.
2. **A component is a folder.** `cmake/BambooComponents.cmake` discovers `components/*/data/component.json`, validates that `data/ api/ syntax/ logic/ ui/` exist and that the id matches the folder, and generates the registry table. Adding a component does not touch the core.

## The frame, in one sentence per layer

- `include/bamboo/ui/element.hpp` — fluent handles that write into the current frame's arena.
- `src/layout/` — measure and place (flex/block/grid in `src/layout/layout.cpp`).
- `src/render/` — paint to GPU instances (rect, text, image, triangles, and effects).
- `src/gpu/dawn/` — device, surface, and offscreen rendering on Dawn/WebGPU.
- `src/text/` — fonts, shaping, and text layout (FreeType + HarfBuzz + ICU).

The complete path is in [Architecture overview](../architecture/overview.md).

## Examples as living documentation

| Path | What it demonstrates |
| --- | --- |
| `examples/text/` | One card per component in `examples/text/cards/`: it is the gallery that this doc cites on every component page. |
| `examples/discord_example/` | A multi-column app (servers/channel/chat) with its own theme. |
| `examples/border_resize/` | Minimal resize: two panels and a hairline. |
| `examples/font_test/` | Font harness: reads `FONT_FAMILY`/`FONT_FILE`/`FONT_CSS_URL` from the environment, scans system fonts, and shows weight/emoji variants. |
| `examples/random_bench/`, `examples/deep_tree_bench/` | Identical-scene apps paired with the egui/iced/Rune/GPUI examples under `benchmarks/competitors/`. |
| `examples/bench_scene/` | Deterministic BamboBench scenes selected with `BAMBOO_SCENE`; driven by `tools/bambobench.py`. |
| `examples/layout_system/` (**absent in this tree**) | The example IDE that CMake would add (tabs, explorer, settings…) only if `app/main.cpp` existed; today its source is not in the repo and the target is not generated. |

## Next steps

- [Architecture: overview](../architecture/overview.md)
- [Creating a component](../components/creating-a-component.md)
