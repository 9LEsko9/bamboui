---
title: "BamboUI vs Freya (dashboard scene)"
group: benchmarks
order: 26
summary: "December 2026 six-framework run: identical 25-card dashboard scene, BamboUI automatic retained path vs Freya 0.6.0-alpha.6 (Skia). Startup, idle/animated CPU, RSS/PSS and trace."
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

> 🌐 [Leer en español](../../../../es/benchmarks/vs/freya/freya.md)

# BamboUI vs Freya — dashboard scene

Comparison from the **2026-12-31 six-framework run** (BamboUI, egui, iced,
Rune, GPUI, Freya). Both apps draw the same deterministic 25-card dashboard
with 32 animated bars at 1080×760 on Linux/X11 (Intel Core i3-3240, Intel HD
Graphics 2500, Mesa 25.2.8). Freya was measured at commit
`0ee44e37477b1d6198cfeb8ae074bd44dfa9fdf7` (0.6.0-alpha.6, Skia/Vulkan);
BamboUI at `e204896` plus the benchmark harness changes in this tree.

Method: 5 startup runs (spawn → X11 window mapped), 3 s settle + 5 s sample
for idle and 60 Hz animation (two runs each), plus a 12-sample CPU trace.
The app sources are under `examples/random_bench/` and
`benchmarks/competitors/freya/examples/random_bench.rs`; raw data is
`benchmarks/results/2026-12-31_frameworks-v5/freya_random_results.json`.

| Metric | BamboUI | Freya |
| --- | ---: | ---: |
| Time to visible window (ms, median) | 174.9 | 330.6 |
| Time to first render (ms, median) | 42.3 | 288.2 |
| Startup CPU until visible (s, median) | 0.14 | 0.26 |
| Idle CPU (% of one core) | 0.0 | 0.0 |
| Animated 60 Hz CPU (%) | 11.6 | 27.5 |
| Idle RSS (MiB) | 42.7 | 138.4 |
| Animated RSS (MiB) | 45.9 | 138.8 |
| Animated PSS (MiB) | 32.9 | 103.0 |
| CPU trace median (%) | 11.5 | 31.5 |

Freya renders through Skia rather than wgpu/WebGPU; the scene structure, data,
window size and animation contract are identical, but text shaping and paint
pipelines differ by design. See
[v5 six-framework summary](../v5-2026-12.md) for all six frameworks.
