# Informe fair benchmark · BamboUI

Generado: 2026-12-05 20:50:56 -05
Host: local workstation · Linux 6.8.0-134-generic x86_64
CPU: Intel(R) Core(TM) i3-3240 CPU @ 3.40GHz
Load al empezar: 1.03
Procesos cerrados: (desactivado: este script no cierra nada)

```bash
RUNS=5 WARMUP=1 LOAD_TARGET=1.0 COOLDOWN=2 RETRIES=3 CPU_PIN=none ./tools/fairbench.sh
```

## Cold start

## Results (median)

| app | mode | total ms | cpu ms | RSS MB | GPU up MB | nodes | draws | load | desc. |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| bamboo_border_resize_example | wgsl | 177.8 | 174.5 | 131.5 | 0.1 | 9.0 | 2.0 | 0.9 | 0 |
| bamboo_border_resize_example | spirv | 205.9 | 204.8 | 132.9 | 0.1 | 9.0 | 2.0 | 0.7 | 0 |
| bamboo_discord_example | wgsl | 221.0 | 238.3 | 138.6 | 0.9 | 276.0 | 16.0 | 0.7 | 0 |
| bamboo_discord_example | spirv | 236.9 | 257.2 | 140.0 | 0.9 | 276.0 | 16.0 | 0.5 | 0 |
| bamboo_layout_system_example | wgsl | 198.8 | 212.4 | 134.6 | 0.5 | 800.0 | 5.0 | 0.5 | 0 |
| bamboo_layout_system_example | spirv | 211.7 | 227.6 | 154.3 | 0.5 | 800.0 | 5.0 | 0.3 | 0 |
| bamboo_text_example | wgsl | 220.6 | 306.9 | 163.1 | 19.8 | 368.0 | 8.0 | 0.3 | 0 |
| bamboo_text_example | spirv | 234.2 | 327.9 | 164.9 | 19.8 | 368.0 | 8.0 | 0.3 | 0 |

Full percentiles and raw runs are in `results.json`.

## Warm start

## Results (median)

| app | mode | total ms | cpu ms | RSS MB | GPU up MB | nodes | draws | load | desc. |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| bamboo_border_resize_example | wgsl | 179.5 | 176.2 | 131.4 | 0.1 | 9.0 | 2.0 | 0.2 | 0 |
| bamboo_border_resize_example | spirv | 208.8 | 207.3 | 132.8 | 0.1 | 9.0 | 2.0 | 0.4 | 0 |
| bamboo_discord_example | wgsl | 231.8 | 250.3 | 138.5 | 0.9 | 276.0 | 16.0 | 0.3 | 0 |
| bamboo_discord_example | spirv | 237.1 | 256.2 | 139.9 | 0.9 | 276.0 | 16.0 | 0.2 | 0 |
| bamboo_layout_system_example | wgsl | 190.7 | 202.4 | 134.6 | 0.5 | 800.0 | 5.0 | 0.3 | 0 |
| bamboo_layout_system_example | spirv | 213.4 | 226.3 | 136.0 | 0.5 | 800.0 | 5.0 | 0.2 | 0 |
| bamboo_text_example | wgsl | 224.1 | 319.7 | 163.5 | 19.8 | 368.0 | 8.0 | 0.7 | 0 |
| bamboo_text_example | spirv | 238.8 | 328.2 | 164.5 | 19.8 | 368.0 | 8.0 | 0.8 | 1 |

Full percentiles and raw runs are in `results.json`.


## CTest

La salida completa de ctest no se archivó; ver la nota de límites en el README.

```
  ok   saving the example view rebuilds and swaps the module
       gen 2 · total 15394 ms (espera 60 · compilar 0 · enlazar 0 · swap 3.0) · 0 unidad(es)
  FAIL the reload reports where its time went
  ok   the swapped view builds a tree
  ok   the tree contains the edited text
  ok   the app's window and theme come from the module
  ok   editing main.cpp rebuilds and swaps the module
  ok   the edited window size reaches the host
  ok   the theme is still readable after the swap
  ok   editing one card rebuilds and swaps the module
       gen 5 · total 1207 ms (compilar 0 · enlazar 0) · 0 unidad(es)
  FAIL only the edited card is recompiled
  ok   the edited card reaches the frame
  ok   the restore reload ends without error
hot reload tests failed


0% tests passed, 2 tests failed out of 2

Total Test time (real) =  26.83 sec

The following tests FAILED:
	  1 - text_break (Failed)
	  2 - hot_reload (Failed)
Errors while running CTest
```

Los percentiles completos y las corridas crudas están en:
- `build/bench/fair/cold/results.json`
- `build/bench/fair/warm/results.json`
