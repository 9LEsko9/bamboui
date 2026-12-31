> Archived from the `bench/suites` branch (commit e2e17d6). The curated tables below are the original run summary; `report.md` and `results.json` contain the raw generated report/data.

# Resultados de benchmarks (BamboBench)

Corrida completa del 2026-12-10T02:59:23 en una sola máquina:

- **CPU:** Intel(R) Core(TM) i3-3240 CPU @ 3.40GHz
- **GPU/renderer:** Intel(R) HD Graphics 2500 (IVB GT1) · Mesa 25.2.8 (ANV)
- **Kernel:** 6.8.0-134-generic
- **Binario:** `bamboo_bench_scene` (Release)
- **5672 frames** trazados en total.

> Los absolutos son de esta máquina (Ivy Bridge, Vulkan ANV incompleto). Sirven
> para comparar escenas entre sí y detectar regresiones, no como objetivo.

## Imagen unificada

![Todos los benchmarks](charts/00_bambo_benchmarks.png)

## Cómo reproducirlo

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target bamboo_bench_scene -j8
DISPLAY=:0 python3 tools/bambobench.py --suite all --out build/bench/suites --charts
```

El runner (`tools/bambobench.py`) lanza `examples/bench_scene` con `BAMBOO_SCENE`, lee la traza por frame
(`BAMBOO_BENCH_FRAMES`, parte de la capa `bamboo::bench`), muestrea `/proc/<pid>/status` y
`smaps_rollup`, y barre el puntero con `xdotool` para el hover.

## Arranque

| Escena | Arranque (ms) | p95 (ms) | build (ms) | layout (ms) | draw (ms) | nodos | RSS pico (MB) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| empty | 215.77 | 267.26 | 0.04 | 0.02 | 8.22 | 2 | 152 |
| cards | 232.05 | 260.25 | 12.64 | 22.97 | 25.46 | 1002 | 158 |
| text | 225.54 | 237.21 | 5.46 | 5.8 | 25.13 | 202 | 155 |
| rows | 235.02 | 236.56 | 8.5 | 20.8 | 25.04 | 802 | 158 |
| editor | 233.45 | 239.07 | 5.49 | 13.49 | 24.88 | 430 | 156 |
| mixed | 234.47 | 240.12 | 1.34 | 11.03 | 26.56 | 166 | 155 |
| modal | 236.65 | 243.39 | 1.08 | 12.53 | 28.14 | 170 | 155 |
| blur | 232.61 | 239.89 | 1.89 | 11.97 | 29.77 | 168 | 155 |

![Arranque](charts/01_startup.png)

## Frame completo

Estrés continuo: rebuild + layout + paint en cada frame, con `BAMBOO_PARTIAL=0`
(peor caso, sin damage culling).

| Escena | p50 (ms) | p95 (ms) | p99 (ms) | max (ms) | n | overruns 60 fps | overruns 120 fps |
| --- | --- | --- | --- | --- | --- | --- | --- |
| mixed | 4.952 | 11.918 | 12.598 | 114.839 | 996 | 3 | 239 |
| modal | 8.775 | 16.01 | 18.283 | 104.843 | 689 | 10 | 353 |
| blur | 11.254 | 16.673 | 22.544 | 92.454 | 619 | 32 | 356 |
| rows | 8.47 | 10.388 | 12.362 | 107.135 | 690 | 1 | 425 |
| cards | 14.379 | 16.475 | 20.147 | 131.951 | 409 | 17 | 409 |
| text | 2.885 | 4.496 | 5.843 | 79.755 | 1865 | 2 | 8 |

![Frame](charts/02_frame.png)

## Memoria

RSS/PSS/USS incluyen la `.so` y mapeos compartidos; **RssAnon** es el heap real
de la aplicación.

| Escena | RSS (MB) | PSS (MB) | USS (MB) | RssAnon (MB) | pico (MB) |
| --- | --- | --- | --- | --- | --- |
| empty | 152 | 140 | 137 | 30 | 152 |
| cards | 159 | 146 | 143 | 35 | 159 |
| text | 156 | 143 | 139 | 32 | 156 |
| rows | 158 | 145 | 142 | 34 | 158 |
| editor | 157 | 144 | 140 | 33 | 157 |
| mixed | 155 | 143 | 139 | 32 | 155 |

![Memoria](charts/03_memory.png)

## Hover (input → paint)

Barrido real con `xdotool` sobre 30 filas con `hover_style`:

- p50 **1.09 ms**, p95 **1.392 ms**, p99 **2.181 ms**, max **14.863 ms**
- 201 eventos de hover sobre 202 frames.

![Hover](charts/04_hover.png)

## Escalado

Una dimensión a la vez, con rebuild continuo:

| Escena | Conteo | Nodos | p50 (ms) | p95 (ms) | RSS (MB) |
| --- | --- | --- | --- | --- | --- |
| cards | 100 | 502 | 3.987 | 6.203 | 157 |
| cards | 500 | 2502 | 14.39 | 16.081 | 168 |
| cards | 2000 | 10002 | 59.003 | 62.053 | 254 |
| rows | 100 | 402 | 2.222 | 4.56 | 156 |
| rows | 1000 | 4002 | 17.449 | 21.002 | 171 |
| rows | 3000 | 12002 | 57.984 | 70.421 | 246 |
| text | 100 | 102 | 2.96 | 5.561 | 155 |
| text | 500 | 502 | 5.485 | 8.447 | 157 |
| text | 2000 | 2002 | 22.982 | 36.497 | 164 |

![Escalado](charts/05_scaling.png)

## Reposo y fuga

- **Idle:** 0 frames presentados en 15.0 s,
  CPU **0.13%**, ΔRSS **+0.0 MB**.
- **Fuga:** +3.33 KB/min de `RssAnon` sobre
  58.1 s de churn (4 KB en total).

![Reposo](charts/07_idle.png)

## GPU y build

| Escena | draw calls | rects | glifos | imágenes | subido (KiB) | pipelines |
| --- | --- | --- | --- | --- | --- | --- |
| empty | 1 | 1 | 0 | 0 | 0 | 4 |
| cards | 2 | 42 | 1358 | 0 | 27 | 4 |
| text | 1 | 0 | 5412 | 0 | 28 | 4 |
| rows | 2 | 31 | 252 | 0 | 18 | 4 |
| mixed | 5 | 20 | 2967 | 0 | 78 | 4 |
| blur | 7 | 21 | 3298 | 0 | 84 | 4 |

- `libbamboo.so`: **26.0 MB**, **129** dependencias dinámicas.
- Binario de escenas: **71 KB**.

![GPU y build](charts/06_gpu_build.png)

## Testing

- `ctest`: **2/2** suites
  (`text_break` 1.92 s, `hot_reload` 8.35 s).
- `bamboo_text_example`: arranque **285.42 ms**, 366 nodos,
  pico 180 MB.

![Testing](charts/08_testing.png)

## Imágenes individuales

| Imagen | Contenido |
| --- | --- |
| `charts/00_bambo_benchmarks.png` | Todas las suites en una sola imagen (2560×1600). |
| `charts/01_startup.png` | Fases del primer frame por escena. |
| `charts/02_frame.png` | Percentiles p50/p95/p99 con líneas de 60 y 120 fps. |
| `charts/03_memory.png` | RSS/PSS/USS/RssAnon por escena. |
| `charts/04_hover.png` | Percentiles y ECDF de hover. |
| `charts/05_scaling.png` | Coste por nodo en cards/rows/text. |
| `charts/06_gpu_build.png` | Draw calls por escena y tamaño de la librería. |
| `charts/07_idle.png` | Frames en reposo, CPU, ΔRSS y PSS. |
| `charts/08_testing.png` | ctest y app real. |

## Límites

- Una sola máquina; sin comparación entre revisiones todavía (el runner está
  listo para A/B: mismo binario, mismas escenas).
- El hover mide evento→frame presentado en X11, no fotón.
- La fuga es una pendiente de 60 s; para concluir sobre fugas reales hay que
  correr 10–30 min.
