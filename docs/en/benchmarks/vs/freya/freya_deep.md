---
title: "BamboUI vs Freya (deep-tree scene)"
group: benchmarks
order: 27
summary: "December 2026 six-framework run: identical 12-level deep-tree scene (383 elements, 32 animated leaves), BamboUI automatic retained path vs Freya 0.6.0-alpha.6 (Skia)."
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

> 🌐 [Leer en español](../../../../es/benchmarks/vs/freya/freya_deep.md)

# BamboUI vs Freya — deep-tree scene

Same December 2026 six-framework campaign, deep-tree scene: a 12-level
recursive tree (255 internal containers, 32 animated leaves, 383 elements),
1080×760, 60 Hz. Freya commit
`0ee44e37477b1d6198cfeb8ae074bd44dfa9fdf7` (0.6.0-alpha.6, Skia/Vulkan).
Raw data:
`benchmarks/results/2026-12-31_frameworks-v5/freya_deep_results.json`.

| Metric | BamboUI | Freya |
| --- | ---: | ---: |
| Time to visible window (ms, median) | 182.0 | 338.4 |
| Time to first render (ms, median) | 39.9 | 277.4 |
| Startup CPU until visible (s, median) | 0.14 | 0.25 |
| Idle CPU (% of one core) | 0.1 | 0.0 |
| Animated 60 Hz CPU (%) | 10.2 | 29.4 |
| Idle RSS (MiB) | 43.2 | 136.1 |
| Animated RSS (MiB) | 49.3 | 137.4 |
| Animated PSS (MiB) | 35.8 | 102.0 |
| CPU trace median (%) | 11.0 | 29.0 |

See the [v5 six-framework summary](../v5-2026-12.md) and
[v1/freya dashboard page](freya.md).
