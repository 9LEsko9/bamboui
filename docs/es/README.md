---
title: "BamboUI — Documentación oficial"
group: start
order: 0
summary: "Punto de entrada: qué es BamboUI, cómo empezar y el mapa completo de la documentación."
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

> 🌐 [Read in English](../en/README.md)

# BamboUI — Documentación oficial

**BamboUI** es una librería de UI nativa en **C++20** con una API fluida de sabor Tailwind y un renderer 100% GPU sobre **WebGPU** (Dawn). Sin Rust, sin DOM virtual y sin macros de markup: escribes C++, encadenas llamadas sobre handles por valor y el core pinta rects redondeados, texto, imágenes e iconos en una sola pasada instanciada.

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

> Esta documentación se escribe desde el código, no desde la intención. Cada página cita la ruta real que la justifica (`include/`, `components/<id>/`, `src/`, `examples/` o `cmake/`). Si un ejemplo usa un identificador, ese identificador existe en el árbol.

## Arranque rápido

1. **Instala y compila** — [Instalación](getting-started/install.md): CMake ≥ 3.22, Ninja, compilador C++20, GLFW 3, HarfBuzz, FreeType, ICU y Dawn (en `third_party/dawn` o descargado en la primera configuración).
2. **Primera ventana** — [Quick start](getting-started/quickstart.md): el `main.cpp` mínimo y qué hace cada línea.
3. **Primera app real** — [Tu primera app](getting-started/your-first-app.md): un contador con slider y switch controlados desde el estado del host.
4. **Layout** — [Layout](guides/layout.md): `div()`, `row()`, `col()`, flex, block y grid sin salir de `Element`.
5. **Componentes** — [Índice de componentes](components/README.md): los 39 componentes descubiertos por carpeta, con sus props exactas.

## Mapa de la documentación

### Getting started

| Documento | Qué cubre |
| --- | --- |
| [Instalación](getting-started/install.md) | Dependencias, modos de Dawn, build de ejemplos e instalación con `cmake --install`. |
| [Quick start](getting-started/quickstart.md) | La ventana mínima: `WindowOptions`, `Theme` y `view(Ui&)`. |
| [Estructura del proyecto](getting-started/project-structure.md) | Qué vive en `include/`, `src/`, `components/`, `examples/` y `port/`. |
| [Tu primera app](getting-started/your-first-app.md) | Tutorial completo: contador + slider + switch sobre `Ui::state()`. |

### Guías (por tarea)

| Documento | Qué cubre |
| --- | --- |
| [Layout](guides/layout.md) | Flex con shrink CSS, block, grid, tamaños y `fit_content`, espaciado, posición absoluta/relativa, relayout por subárboles sucios y diagnóstico de overflow. |
| [Estilo y tema](guides/styling-and-theme.md) | `Theme`, tokens, `Color`, gradientes, radios, bordes y la gramática de colores string. |
| [Texto](guides/text.md) | El nodo primitivo, el componente `text`, markdown inline, wrap/ellipsis/clamp y medición. |
| [Markdown](components/markdown.md) | Documento completo: parser GFM + Obsidian/P2, registro de extensiones, labels/i18n, código con proveedor/caché, tablas con scroll/copia, imágenes con política async, math con callback/fallback nativo, búsqueda/exportación/seguridad, anclas/outline, streaming, edición Live Preview por bloque y virtualización. |
| [Estado](guides/state.md) | `Ui::state()` (del host, sobrevive al hot-reload) frente a `Signal<T>`. Componentes controlados. |
| [Actualizaciones retenidas y bindings](guides/retained-updates.md) | Escena retenida, clasificación paint/layout/estructural/global, layout incremental, `Element::bind_*`, daño explícito y fallbacks. |
| [Guía de decisión: default, bindings y paint-only manual](guides/paint-only-guide.md) | Tres niveles (default automático recomendado, paint-only manual avanzado, legacy rebuild fallback), checklist de seguridad, trazas y qué estadísticas son comparables. |
| [Eventos e input](guides/events.md) | Click, hover, drag, texto editable, atajos, foco y portapapeles vía `Ui`. |
| [Entrada IME](guides/input-ime.md) | Servicio `bamboo::ime`: composición, preedit inline, backends IBus/XIM/fake/none (Windows/macOS preparados), configuración JSON/env, integración con campos/editor y matriz de soporte. |
| [Identidad de app e icono de ventana](guides/app-icon-identity.md) | Manifiesto único `app.bamboo.json`, API `AppIdentity`/`AppIcon`/`Ui::set_window_icon`, backends X11/Wayland/Win32/macOS, tooling `bamboo_iconpack` + `bamboo_app_metadata`, integración XDG de usuario y pilotos IconProbe/LuxuryCam. |
| [Atajos globales](guides/global-shortcuts.md) | Hook de teclado a nivel ventana: handlers en captura, contexto de foco, supresión de texto y caret de superficies. |
| [Scroll](guides/scroll.md) | `ScrollOptions`, barras cápsula, eje horizontal, `auto_bottom` y virtualización. |
| [Sombras](guides/shadows.md) | El sistema único de sombras: presets, dirección, dispersión por eje, intensidad y opacidad. |
| [Overlays, menús y tooltips](guides/overlays-menus-tooltips.md) | `overlay`, `contextmenu`, `select`, `tooltip` y `Ui::show_overlay()`. |
| [Arrastrar y soltar](guides/drag-and-drop.md) | Items, grupos, targets, `DropEvent` y `dragdrop::apply()`. |
| [Animaciones](guides/animations.md) | Clips como datos JSON, easings, canales, roles de manifiesto, hover interpolado opt-in, motion helpers y lift. |
| [Animaciones y transiciones CSS](guides/css-animations.md) | Paridad CSS Animations/Transitions: timing functions, esquema v2, propiedades animables, composición, transiciones opt-in, convertidor CSS→JSON y límites del renderer. |
| [Animaciones de layout, auto y FLIP](guides/css-layout-animations.md) | Canales de layout animables, `auto` con `interpolate_size`, relayout incremental por subárbol y `Element::layout_transition` paint-only. |
| [Transiciones generales, eventos y timelines de scroll](guides/css-timelines-events.md) | `CssTransitionRuntime`, callbacks `animationstart/end/iteration/cancel` y `transitionrun/end`, y timelines `scroll()`/`view()` con `animation-range`. |
| [Efectos de renderer CSS](guides/css-render-effects.md) | Transform 2D/3D proyectado, cadenas `filter`/`backdrop-filter`, `clip-path` SDF y gradientes lineales/radiales animables; incluye `text_gradient` (background-clip:text). |
| [Catálogo de animaciones](guides/animations-catalog.md) | Los 116 clips (13 históricos + 66 nuevos + 37 CSS v2): id, trigger, qué hace, componente que los reproduce e inspiración con enlaces; galería `examples/anim_gallery/`. |
| [Capa GPU pública](guides/gpu-layer.md) | `bamboo::gpu`: Device, recursos, errores WGSL, PipelineCache, límites JSON, render passes custom y offscreen. |
| [Shader surfaces](guides/shader-surfaces.md) | Presets WGSL 1:1 de React Bits (`shaders/surfaces/*.json + .wgsl`), uniform block de 112 floats (16 slots, pointer_smooth/vel, eventos/drag, timing), estado multipase ping-pong (texturas RGBA8/RGBA16F y pases declarativos), muelles de puntero, tiempo override/intro/pausa, alpha_mode premultiplied, componente `shader_surface`, daño local/paint_hz y placeholder de error. |
| [Instancing con AA analítico](guides/instanced-aa.md) | API pública `bamboo::gpu::InstancedShapes`/`AaInstanceList` + `shaders/instanced_shapes.wgsl`: cobertura SDF + `fwidth`, formas (rect redondeado, elipse, cápsula, arco, polígono ≤8, triángulo), gradientes/clip, sin allocs en régimen e integración Canvas2D. |
| [Canvas 2D](guides/canvas-2d.md) | API imperativa `Canvas2D`, compilación al batch SDF / instancing AA analítico / triángulos / glifos / imágenes, presets JSON y componente `canvas`. |
| [Scene 3D](guides/scene-3d.md) | Módulo `scene3d` sobre `bamboo::gpu`: mallas, cámara, luces, depth, materiales custom, instancing y `scenes/*.json`. |
| [Superficies nativas](guides/native-surfaces.md) | Incrusta plugins nativos externos (.so/.dll/.dylib) como nodos: ABI C `bamboo_native_plugin_query`, `NativeModule`/`NativeSurface`, PIXELS, SHARED_TEXTURE (DMA-BUF/EGLImage/DXGI/IOSurface), PRIMITIVES a Canvas2D, API GPU_COMMANDS C, entrada/IME/foco, importación/fallback de texturas compartidas y componente `native_surface`. |
| [Superficies Dawn externas](guides/external-dawn-surface.md) | API `ExternalDawnSurface` en proceso: pases WebGPU render/compute propios sobre el device, la queue y el encoder por frame de Dawn de BamboUI, Depth32Float opcional, invalidación/wake por eventos, ciclo de resize/device y composición sin readback a CPU. |
| [Efectos post-proceso](guides/custom-effects.md) | `shaders/effects/<id>/effect.json`, pases WGSL ping-pong, `PostEffectChain` y CRT/dither/bloom. |
| [Portar React Bits](guides/porting-reactbits.md) | Réplicas 1:1 de 8 fondos y 5 componentes React Bits, fuentes exactas, defaults reales, licencia MIT + Commons Clause v1.0, mapeos y límites. |
| [Imágenes, iconos y formas](guides/images-icons-shapes.md) | `imagecontainer`, `gifviewer`, el pack de iconos SVG, `shapes` y blur de fondo. |
| [Embebido](guides/embedding.md) | `Embedded::offscreen/overlay/attach`, el ABI C y cuándo no usar `App::run()`. |
| [Hot-reload](guides/hot-reload.md) | Editar la vista con la ventana abierta: módulo compartido, REPL en proceso y contrato ABI. |
| [Porter (HTML/CSS → C++)](guides/porter.md) | El CLI `bui`: registro de equivalencias, gaps declarados y cómo ejecutar lo portado. |
| [Devtools](guides/devtools.md) | El inspector en un segundo proceso: árbol, picker, overlay de layout/overflow, consola y formato de cable. |
| [Benchmarks](guides/benchmarks.md) | Warm start, fases de arranque, contadores de trabajo y cómo leer `bench.py` sin engañarte. |

### Componentes

| Documento | Qué cubre |
| --- | --- |
| [Índice de componentes](components/README.md) | Los 39 ids de `components/*/data/component.json`, su namespace tipado y su página. |
| [Crear un componente](components/creating-a-component.md) | El contrato de carpeta `data/api/syntax/logic/ui`, el manifiesto y el entry C. |
| Una página por componente (`components/<id>.md`) | Props exactas del manifiesto (tipo y default), API tipada mínima y ejemplo real de `examples/text/cards/`. |

### Referencia

| Documento | Qué cubre |
| --- | --- |
| [API C++](reference/cpp-api.md) | Mapa de cabeceras públicas en `include/bamboo/`. |
| [API de `Element`](reference/element-api.md) | Todos los mutadores fluidos, agrupados por familia. |
| [Manifiestos](reference/manifests.md) | Cada campo de `component.json`, clips de animación y manifiestos GPU (`shaders/surfaces`, `shaders/effects`, `scenes`, `canvas`). |
| [Variables de entorno](reference/environment-variables.md) | Cada `BAMBOO_*` que el runtime o CMake lee de verdad, y dónde. |

### Arquitectura

| Documento | Qué cubre |
| --- | --- |
| [Resumen](architecture/overview.md) | Build → layout → paint → GPU: el recorrido de un frame. |
| [Renderer](architecture/renderer.md) | Dawn/WebGPU, shaders WGSL/SPIR-V, atlas horneado y efectos de blur. |
| [Layout y texto](architecture/layout-and-text.md) | El motor flex/block/grid y la pila FreeType + HarfBuzz + ICU. |
| [Sistema de componentes](architecture/component-system.md) | Descubrimiento en CMake, `ComponentRegistry`, defaults y recarga de manifiestos en caliente. |

### Benchmarks

| Documento | Qué cubre |
| --- | --- |
| [BamboUI vs GPUI](benchmarks/vs/gpui/gpui.md) | Comparativa medida con apps idénticas: arranque, CPU, RSS/PSS y desglose completo de RAM. |
| [BamboUI vs egui](benchmarks/vs/egui/egui.md) | Comparativa medida con apps idénticas: arranque, CPU en reposo y a 60 Hz, RSS/PSS y desglose completo de RAM. |
| [BamboUI vs iced](benchmarks/vs/iced/iced.md) | Comparativa medida con apps idénticas: arranque, CPU en reposo y a 60 Hz, RSS/PSS y desglose completo de RAM. |
| [BamboUI v4: tres modos y escenas](benchmarks/v4-modos.md) | Default automático (headline), paint-only manual estático (avanzado) y legacy rebuild (control/fallback): cifras por escena y límites de comparación. |
| [BamboUI vs Rune](benchmarks/vs/rune/rune.md) | Comparativa medida con apps idénticas: arranque, CPU en reposo y a 60 Hz, RSS/PSS y desglose completo de RAM. |
| [Benchmarks v5 (diciembre 2026): seis frameworks](benchmarks/v5-2026-12.md) | Corrida base anterior con BamboUI, egui, iced, Rune, GPUI y Freya en dashboard y árbol profundo. |
| [Benchmarks v6 (diciembre 2026): seis frameworks](benchmarks/v6-2026-12-31-ventaja.md) | Corrida con la ruta de actualización documentada de cada framework en dashboard y árbol profundo con layout fijo. |
| [Benchmarks v7 (diciembre 2026): siete frameworks](benchmarks/v7-2026-12-31.md) | Corrida tras las optimizaciones de arranque P0/P1, con métricas separadas de ventana mapeada y primer contenido real; Blood se añadió como extensión posterior de v7 sin volver a medir los otros cinco. |
| [BamboUI vs Freya (dashboard)](benchmarks/vs/freya/freya.md) | Comparativa de diciembre de 2026 con Freya (Skia): arranque, CPU, RSS/PSS y traza. |
| [BamboUI vs Freya (árbol profundo)](benchmarks/vs/freya/freya_deep.md) | Comparativa deep-tree con Freya sobre la misma escena de 383 elementos. |

### Desarrollo

| Documento | Qué cubre |
| --- | --- |
| [Setup de desarrollo](contributing/setup.md) | Build, tests (`ctest`), ejemplos y la herramienta de benchmarks. |
| [Reglas de arquitectura](contributing/architecture-rules.md) | Los invariantes que mantienen el core genérico y los componentes como carpetas. |

## Rutas de lectura

- **Primera vez** → [Quick start](getting-started/quickstart.md) → [Tu primera app](getting-started/your-first-app.md) → [Layout](guides/layout.md).
- **Diseñar una pantalla** → [Estilo y tema](guides/styling-and-theme.md) → [Texto](guides/text.md) → el componente que necesites en [Índice de componentes](components/README.md).
- **Estado en serio** (sliders, switches, filtros) → [Estado](guides/state.md) → [Eventos e input](guides/events.md); con la ventana abierta mientras programas → [Hot-reload](guides/hot-reload.md).
- **Usarlo dentro de otro motor/app** → [Embebido](guides/embedding.md).
- **Traer una web existente** → [Porter](guides/porter.md).
- **Contribuir al framework** → [Sistema de componentes](architecture/component-system.md) → [Crear un componente](components/creating-a-component.md) → [Reglas de arquitectura](contributing/architecture-rules.md).

## De un vistazo

```text
main.cpp ──App::run(options, theme, view)──▶ ventana GLFW + superficie Dawn
   view(Ui&) ──▶ Frame (arena por frame) ──▶ layout ──▶ paint ──▶ WebGPU
                    ▲                              │
        componentes por carpeta            shaders WGSL/SPIR-V
        (registry + manifiesto)            atlas de glifos horneado
```

- **Vista** — una función `Element(Ui&)` que se llama en cada rebuild. El host mantiene una escena retenida compacta (firmas de layout + geometría): los rebuilds de solo pintura se saltan layout y los bindings vivos actualizan nodos sin rebuild.
- **Componentes** — carpetas en `components/<id>/` descubiertas por CMake. El core no nombra ningún id; añadir uno no toca ningún fichero del core.
- **Estado** — lo que debe sobrevivir a un rebuild (o a un hot-reload) vive en `Ui::state()` o en tu modelo, nunca en un `static` de la vista.

## Límites honestos

Están en el código y en el `README.md` del repo; se repiten donde importan:

- La ventana y el contexto GPU probados en este árbol son **Linux** (GLFW X11/Wayland + Dawn/Vulkan).
- Sin MSAA: el anti-aliasing es analítico (SDF en los shaders), no multisampling.
- El porter traduce **UI**, no comportamiento JS, y declara cada gap CSS en voz alta en vez de descartarlo en silencio.
- Las animaciones CSS cubren keyframes, timing functions, composición, delays, fills, direcciones, transiciones generales, eventos, timelines de scroll, layout animable con relayout incremental, FLIP, transform 2D/3D proyectado, cadenas de filtros, clip-path y gradientes animables (ver [Animaciones y transiciones CSS](guides/css-animations.md), [Animaciones de layout, auto y FLIP](guides/css-layout-animations.md), [Transiciones generales, eventos y timelines de scroll](guides/css-timelines-events.md) y [Efectos de renderer CSS](guides/css-render-effects.md)).

## Cómo se mantiene esta documentación

Estas páginas son la fuente de verdad en `docs/es/` del propio repo. Las tablas de props de `components/<id>.md` se generan desde `components/<id>/data/component.json`, así que un default cambiado en el manifiesto y la doc divergen de forma visible en el diff en vez de pudrirse en silencio. Si añades un componente, añade también su página siguiendo [Crear un componente](components/creating-a-component.md).

## Siguientes pasos

- [Instalación](getting-started/install.md) — compila tu primer ejemplo.
- [Quick start](getting-started/quickstart.md) — la ventana mínima explicada.
- [Índice de componentes](components/README.md) — qué puedes crear hoy, con qué props.
