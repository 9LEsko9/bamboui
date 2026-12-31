---
title: "Estructura del proyecto"
group: start
order: 30
summary: "Dónde vive cada cosa en el repo: cabeceras públicas, runtime, componentes como carpetas, ejemplos, porter y shaders."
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

> 🌐 [Read in English](../../en/getting-started/project-structure.md)

# Estructura del proyecto

El árbol se lee por capas. Si una ruta no está aquí, probablemente es build, terceros o caché, no fuente.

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
benchmarks/            harness de comparación, ejemplos de competidores y resultados archivados
tests/                 text_break, hot_reload, repl_reload
cmake/                 descubrimiento de componentes/anims, Dawn, vendoring, hot
assets/                fuente Inter y recursos de los ejemplos
```

## Las dos reglas que ordenan todo

1. **El core no nombra componentes.** Nada en `src/` ni en `include/bamboo/component/` contiene un id. El core conoce manifiestos y builders genéricos; cada componente se registra desde su propia carpeta con el símbolo C `bamboo_component_entry_<id>`.
2. **Un componente es una carpeta.** `cmake/BambooComponents.cmake` descubre `components/*/data/component.json`, valida que existan `data/ api/ syntax/ logic/ ui/` y que el id coincida con la carpeta, y genera la tabla de registro. Añadir un componente no toca el core.

## El frame, en una frase por capa

- `include/bamboo/ui/element.hpp` — handles fluidos que escriben en la arena del frame actual.
- `src/layout/` — mide y coloca (flex/block/grid en `src/layout/layout.cpp`).
- `src/render/` — pinta a instancias GPU (rect, texto, imagen, triángulos y efectos).
- `src/gpu/dawn/` — dispositivo, superficie y render offscreen sobre Dawn/WebGPU.
- `src/text/` — fuentes, shaping y layout de texto (FreeType + HarfBuzz + ICU).

El recorrido completo está en [Resumen de arquitectura](../architecture/overview.md).

## Ejemplos como documentación viva

| Ruta | Qué demuestra |
| --- | --- |
| `examples/text/` | Una card por componente en `examples/text/cards/`: es la galería que esta doc cita en cada página de componente. |
| `examples/discord_example/` | Una app multi-columna (servidores/canal/chat) con tema propio. |
| `examples/border_resize/` | El resize mínimo: dos paneles y una hairline. |
| `examples/font_test/` | Harness de fuentes: lee `FONT_FAMILY`/`FONT_FILE`/`FONT_CSS_URL` del entorno, escanea fuentes del sistema y muestra variantes de peso/emoji. |
| `examples/random_bench/`, `examples/deep_tree_bench/` | Apps de escena idéntica emparejadas con los ejemplos de egui/iced/Rune/GPUI en `benchmarks/competitors/`. |
| `examples/bench_scene/` | Escenas deterministas de BamboBench seleccionadas con `BAMBOO_SCENE`; las ejecuta `tools/bambobench.py`. |
| `examples/layout_system/` (**ausente en este árbol**) | El IDE de ejemplo que CMake añadiría (tabs, explorer, settings…) solo si estuviera `app/main.cpp`; hoy su fuente no está en el repo y el target no se genera. |

## Siguientes pasos

- [Arquitectura: resumen](../architecture/overview.md)
- [Crear un componente](../components/creating-a-component.md)
