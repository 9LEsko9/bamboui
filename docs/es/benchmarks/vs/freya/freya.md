---
title: "BamboUI vs Freya (escena dashboard)"
group: benchmarks
order: 26
summary: "Corrida de seis frameworks de diciembre de 2026: misma escena dashboard de 25 tarjetas, camino retenido automático de BamboUI vs Freya 0.6.0-alpha.6 (Skia). Arranque, CPU idle/animada, RSS/PSS y traza."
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

> 🌐 [Read in English](../../../../en/benchmarks/vs/freya/freya.md)

# BamboUI vs Freya — escena dashboard

Comparativa de la **corrida de seis frameworks del 2026-12-31** (BamboUI, egui,
iced, Rune, GPUI, Freya). Ambas apps dibujan el mismo dashboard determinista de
25 tarjetas y 32 barras animadas a 1080×760 en Linux/X11 (Intel Core i3-3240,
Intel HD Graphics 2500, Mesa 25.2.8). Freya se midió en el commit
`0ee44e37477b1d6198cfeb8ae074bd44dfa9fdf7` (0.6.0-alpha.6, Skia/Vulkan);
BamboUI en `e204896` más los cambios de harness de benchmarks de este árbol.

Método: 5 arranques (spawn → ventana X11 mapeada), 3 s de asentamiento + 5 s de
muestreo en reposo y a 60 Hz (dos corridas cada uno), más una traza de CPU de
12 muestras. El código está en `examples/random_bench/` y
`benchmarks/competitors/freya/examples/random_bench.rs`; los datos crudos en
`benchmarks/results/2026-12-31_frameworks-v5/freya_random_results.json`.

| Métrica | BamboUI | Freya |
| --- | ---: | ---: |
| Tiempo a ventana visible (ms, mediana) | 174,9 | 330,6 |
| Tiempo a primer render (ms, mediana) | 42,3 | 288,2 |
| CPU de arranque hasta visible (s, mediana) | 0,14 | 0,26 |
| CPU en reposo (% de un núcleo) | 0,0 | 0,0 |
| CPU animando a 60 Hz (%) | 11,6 | 27,5 |
| RSS en reposo (MiB) | 42,7 | 138,4 |
| RSS animada (MiB) | 45,9 | 138,8 |
| PSS animada (MiB) | 32,9 | 103,0 |
| Mediana de traza CPU (%) | 11,5 | 31,5 |

Freya renderiza con Skia en vez de wgpu/WebGPU; la estructura de escena, datos,
tamaño de ventana y contrato de animación son idénticos, pero el shaping de
texto y el pipeline de pintado difieren por diseño. Ver
[resumen v5 de seis frameworks](../v5-2026-12.md) para los seis frameworks.
