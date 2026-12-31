---
title: "BamboUI vs Freya (escena árbol profundo)"
group: benchmarks
order: 27
summary: "Corrida de seis frameworks de diciembre de 2026: misma escena de árbol profundo de 12 niveles (383 elementos, 32 hojas animadas), camino retenido automático de BamboUI vs Freya 0.6.0-alpha.6 (Skia)."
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

> 🌐 [Read in English](../../../../en/benchmarks/vs/freya/freya_deep.md)

# BamboUI vs Freya — escena árbol profundo

Misma campaña de seis frameworks de diciembre de 2026, escena de árbol
profundo: árbol recursivo de 12 niveles (255 contenedores internos, 32 hojas
animadas, 383 elementos), 1080×760, 60 Hz. Freya en el commit
`0ee44e37477b1d6198cfeb8ae074bd44dfa9fdf7` (0.6.0-alpha.6, Skia/Vulkan).
Datos crudos:
`benchmarks/results/2026-12-31_frameworks-v5/freya_deep_results.json`.

| Métrica | BamboUI | Freya |
| --- | ---: | ---: |
| Tiempo a ventana visible (ms, mediana) | 182,0 | 338,4 |
| Tiempo a primer render (ms, mediana) | 39,9 | 277,4 |
| CPU de arranque hasta visible (s, mediana) | 0,14 | 0,25 |
| CPU en reposo (% de un núcleo) | 0,1 | 0,0 |
| CPU animando a 60 Hz (%) | 10,2 | 29,4 |
| RSS en reposo (MiB) | 43,2 | 136,1 |
| RSS animada (MiB) | 49,3 | 137,4 |
| PSS animada (MiB) | 35,8 | 102,0 |
| Mediana de traza CPU (%) | 11,0 | 29,0 |

Ver [resumen v5 de seis frameworks](../v5-2026-12.md) y
[página dashboard de Freya](freya.md).
