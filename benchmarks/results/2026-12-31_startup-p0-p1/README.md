# Startup P0/P1 — 2026-12-31

Optimización del arranque de BamboUI en la rama `perf/startup-p0-p1`
(creada desde `master` en `b37028e`). El código medido es `c4d061f`;
este archivo y el harness/resultados se añaden en commits posteriores.
No se trabajó sobre `master`, no se hizo merge ni push.

Puntos P0/P1 implementados (sin #8 backend X11/Win32 propio ni #9 renderer
propio/eliminar Dawn, omitidos explícitamente):

1. Instrumentación honesta de fases (`Startup:` ampliado y marcas con
   `BAMBOO_STARTUP_TRACE=1`), con métricas separadas de ventana mapeada y
   primer contenido real.
2. IME fuera del camino crítico: backend perezoso al primer foco editable,
   IBus asíncrono, XIM al primer foco/uso, IMM32 en Windows tras el primer
   frame.
3. Solapado de inicialización GPU con la creación de ventana y compilación
   perezosa de pipelines no rect/texto.
4. `glfwShowWindow` X11 no bloqueante (XMapWindow + XFlush sin esperar
   `VisibilityNotify`) y joystick GLFW Linux compilado fuera.
5. IME perezoso también en el primer foco editable (re-aplica foco/cursor/
   surrounding al pasar a activo).
6. Carga/exportaciones recortadas: version script Linux, `.def` MSVC curado,
   `--strip-all` en Release, OpenSSL/ICU/GIO con `dlopen` perezoso y
   fallback ASCII/Latin-1 para ICU.
7. Primer frame CPU-first (rect+texto) con handover GPU: pixmap de fondo X11
   antes de mapear la ventana (nunca ventana vacía), DIB bajo DWM cloak en
   Windows con desbloqueo sólo con contenido real; el frame GPU reemplaza el
   CPU en cuanto está presentado. Imágenes/iconos/efectos/gradientes/sombras/
   transforms/clip-path y Wayland siguen GPU-first.

## Entorno y método

- Linux X11 `DISPLAY=:1`, Intel Core i3-3240, Intel HD Graphics 2500
  (Mesa/Vulkan), 15 GiB RAM. Builds Release.
- La máquina es un escritorio compartido con carga variable (Spotify,
  tracker, shell, etc.); los ms absolutos varían entre sesiones. Por eso el
  A/B de arranque se midió con **pares alternos AB/BA** (12 pares por escena,
  más 2 de calentamiento): baseline `b37028e` compilado en un worktree
  separado con el mismo harness, y current `c4d061f`, alternando el orden
  en cada par. Mediana, rango y diferencia mediana por par.
- El harness `benchmarks/harness/bench_framework.py` ahora obtiene clientes
  EWMH (`_NET_CLIENT_LIST`) en una sola consulta (~25 ms → ~0.3 ms por poll)
  y conserva los campos JSON anteriores añadiendo
  `spawn_to_mapped_ms`, `spawn_to_first_content_ms`,
  `first_content_stats` y `first_content_seen`. El alias legado
  `spawn_to_visible_ms` sigue existiendo. Por el cambio de polling, los
  tiempos visibles no son directamente comparables con los archivos v6
  antiguos; por eso aquí se reconstruyó el baseline con el harness nuevo.
- `spawn_to_first_content_ms` se detecta con `XGetImage` sobre la ventana
  mapeada y exige escena real (≥8 colores, dominante ≤97%, rango de
  luminancia ≥32), no un frame uniforme/blanco.
- Las comparaciones de CPU/memoria/traza salen de las corridas completas del
  harness (`*_results.json`); para el arranque frente a Rune se usó también
  un experimento pareado alterno de 12 pares (mismo display/sesión).

## Arranque A/B: baseline vs current (pares alternos, ms)

| Escena | Métrica | Baseline `b37028e` med (rango) | Current `c4d061f` med (rango) | Δ mediana | Mejora |
| --- | --- | ---: | ---: | ---: | ---: |
| random | spawn→ventana mapeada | 136.4 (129.4–148.6) | 118.3 (82.9–157.3) | −18.1 ms | −13.3% |
| random | spawn→primer contenido | 144.6 (137.3–158.3) | 126.2 (89.1–164.7) | −18.4 ms | −12.7% |
| random | primer render app (`FIRST_RENDER_US`) | 46.3 (36.2–52.2) | 37.6 (22.3–48.8) | −8.7 ms | −18.8% |
| deep | spawn→ventana mapeada | 137.9 (125.0–206.3) | 120.4 (101.6–153.7) | −17.5 ms | −12.7% |
| deep | spawn→primer contenido | 146.5 (134.2–214.1) | 130.6 (112.3–168.4) | −15.9 ms | −10.9% |
| deep | primer render app (`FIRST_RENDER_US`) | 46.9 (38.8–48.8) | 40.5 (23.8–52.0) | −6.4 ms | −13.6% |

Diferencia mediana por par (current − baseline): random map −18.4 ms /
content −17.3 ms / first −7.3 ms; deep map −15.3 ms / content −12.8 ms /
first −7.2 ms. Datos crudos en
[`paired_baseline_vs_current_random.json`](paired_baseline_vs_current_random.json)
y [`paired_baseline_vs_current_deep.json`](paired_baseline_vs_current_deep.json).

### Fases internas medidas (mediana de los mismos pares, ms)

| Fase | random base | random curr | deep base | deep curr |
| --- | ---: | ---: | ---: | ---: |
| `Startup` total (hasta frame GPU presentado) | 126.2 | 100.5 | 126.4 | 116.8 |
| glfw (init + ventana) | 29.9 | 26.1 | 28.4 | 25.4 |
| texto | 1.1 | 2.4 | 1.1 | 11.4 |
| componentes | 0.2 | 0.2 | 0.2 | 0.6 |
| build | 1.4 | 1.4 | 1.9 | 2.0 |
| layout | 3.7 | 4.3 | 4.0 | 6.3 |
| GPU device ∥ surface | 22.1 ∥ 4.8 | 30.1 ∥ 3.2 | 21.8 ∥ 4.2 | 39.3 ∥ 3.6 |
| pipelines compilados | 45.0 | 37.6 | 48.0 | 40.7 |
| draw | 23.5 | 28.1 | 22.2 | 26.0 |
| gpu_wait | — | 2.3 | — | 2.6 |
| ime | — | 0.0 | — | 0.0 |
| show | — | 0.1 | — | 0.1 |
| cpu_first total (paint / raster / present) | — | 30.3 (3.6 / 13.7 / 8.4) | — | 32.7 (2.5 / 16.3 / 8.8) |

Nota honesta: `Startup` total sigue midiendo hasta el primer frame GPU
presentado; la ventana puede mostrarse antes con el frame CPU-first. En
Linux el GPU llega poco después (`gpu_wait` 2.3/2.6 ms), pero en la VM
Windows tardó 1.37 s y la ventana ya estaba desbloqueada con contenido CPU.
Las fases no son aditivas: device y pipelines corren en el worker GPU en
paralelo con init UI, y esa competencia se ve en `text`/`draw` algo mayores
en deep y en `glfw`/init del worker.

## Frente a Rune (pares alternos, ms)

| Escena | App | spawn→mapeada med (rango) | spawn→primer contenido med (rango) | primer render app |
| --- | --- | ---: | ---: | ---: |
| random | BamboUI current | 110.1 (103.9–137.2) | **118.5 (110.7–145.6)** | 40.9 |
| random | Rune | 105.3 (77.7–131.3) | 162.6 (145.3–241.4) | 87.2 |
| deep | BamboUI current | 117.8 (95.3–139.1) | **123.9 (109.3–150.0)** | 41.5 |
| deep | Rune | 106.6 (81.7–130.7) | 151.7 (112.1–179.9) | 86.2 |

BamboUI tarda 44.1 ms menos en mostrar contenido real en random (−27.1%) y
27.8 ms menos en deep (−18.3%). Rune mapea la ventana 4.8 / 11.2 ms antes,
pero su ventana pasa 57.3 / 45.1 ms mapeada antes de tener contenido real;
BamboUI tiene contenido a los 8.4 / 6.1 ms del mapeo (latencia de captura
del harness). Archivos:
[`paired_current_vs_rune_random.json`](paired_current_vs_rune_random.json),
[`paired_current_vs_rune_deep.json`](paired_current_vs_rune_deep.json).

## Recursos, CPU, memoria y tamaño (corridas completas del harness)

Mediana de las corridas incluidas en `*_results.json`. Los ms de arranque de
esas corridas completas son más ruidosos que los pares (la carga del host
varió durante la sesión); se incluyen para CPU/memoria/traza, no como
sustituto del A/B pareado.

| Escena | App | idle RSS MiB | idle PSS MiB | anim RSS MiB | anim PSS MiB | anim CPU % | traza CPU % | hilos |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| random | BamboUI baseline | 43.0 | 30.2 | 46.1 | 33.3 | 12.8 | 13.0 | 11 |
| random | BamboUI current | **26.3** | **18.5** | **32.0** | **24.2** | **10.4** | **11.0** | **8** |
| random | Rune | 48.0 | 39.9 | 48.6 | 40.5 | 24.0 | 26.0 | 12 |
| deep | BamboUI baseline | 43.5 | 30.7 | 49.5 | 36.7 | 10.7 | 11.0 | 12 |
| deep | BamboUI current | **26.8** | **19.0** | **32.0** | **24.1** | **9.7** | **9.0** | **8** |
| deep | Rune | 47.6 | 39.6 | 48.2 | 40.2 | 59.1 | 61.0 | 12 |

La memoria baja ~38% en idle y ~31–36% en animado respecto al baseline: al
no cargar ICU/GIO/OpenSSL hasta que se usan y al recortar símbolos/objetos
locales, el benchmark básico no mapea esas librerías (comprobado con
`/proc/<pid>/maps` y el test `loader_hygiene`). En CPU animada la mejora es
moderada (mismo renderizado, algo menos de sobrecarga/ruido); el listón real
es el arranque y la memoria.

### Loader y tamaño

| Métrica | Baseline `b37028e` | Current `c4d061f` | Cambio |
| --- | ---: | ---: | ---: |
| `libbamboo.so` | 34,569,704 B (33,759.5 KiB) | 27,886,368 B (27,232.8 KiB) | −6,683,336 B (−19.3%) |
| Exports dinámicos definidos (`nm -D`) | 20,791 | **2,980** | −85.7% |
| `DT_NEEDED` de `libbamboo.so` | ssl, crypto, icuuc, gio, gobject, glib + stdc++/m/gcc_s/c/ld | sólo stdc++/m/gcc_s/c/ld | sin libssl/icu/gio enlazadas |
| Exe benchmark + lib (MiB) | 33.0 | **26.7** | −19.2% |
| Rune exe (MiB, binario único) | 34.8 | 34.8 | referencia |

FPS con `BENCH_ANIM=1 BENCH_FPS=1` (X11 60 Hz): BamboUI random 59.6–59.8,
deep 59.6–59.8; Rune random 60.0–60.1, deep 55.1–60.0 (fluctúa). Ambos
sostienen ~60 fps; el benchmark visual no es un test de rendimiento de GPU
pesada.

## Verificación CPU-first en Linux

`benchmarks/harness/verify_cpu_first.py` captura el primer frame con
contenido real y lo compara con el frame final GPU una vez hecho el handover:

| Escena | spawn→mapeada | spawn→primer contenido | diff medio | diff máx | % px >8 | colores / dominante / lum |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| random | 104.1 ms | 144.9 ms | 0.00 | 0 | 0.0% | 41 / 0.584 / 229 |
| deep | 90.2 ms | 118.6 ms | 0.00 | 0 | 0.0% | 40 / 0.597 / 224 |

La comparación es exacta (0 píxeles distintos) para rects/texto; el
handover GPU produce la misma escena. JSON y capturas en `cpu_first/`.

## Builds y tests

- Linux Release: `cmake --build build` OK; `ctest --test-dir build
  --output-on-failure -j2`: **36/36** tests en verde, incluidos
  `startup_perf`, `runtime_symbols`, `ime`, `file_portal`,
  `text_break`, `terminal`, `hot_reload`, `instanced_aa`, etc.
- Cross-build Windows MSVC (`./build.sh --windows --jobs 2`): OK;
  `bamboo.dll`, `bamboo.lib`, `bamboo_startup_perf_tests.exe` y
  `bamboo_tests.exe`. Los dos ejecutables de tests pasan bajo Wine
  (`all startup performance tests passed`, `all text tests passed`).
- El test de pipelines perezosos de `startup_perf` está guardado con
  `#if defined(__linux__)` para no enlazar la API C de Dawn en Windows; el
  resto (raster CPU, loader hygiene) corre también en Windows.

## Windows real (VM QEMU/KVM)

- Windows 11 IoT Enterprise LTSC Evaluation 26100, QEMU 8.2.2 KVM, 2 vCPU,
  5 GiB, disco IDE/AHCI, red e1000e, vídeo QXL 1280×800 sin aceleración 3D,
  teclado/tablet USB, VNC + monitor HMP para `screendump` y `sendkey`.
- Se instaló el **VC++ 2015-2022 Redistributable x64 14.44.35211 genuino**
  (descargado de Microsoft e instalado con UAC) y se copió la app a
  `C:\Temp\bamboo` sin DLLs de runtime locales; los logs no contienen
  avisos de Wine. (Las DLLs de `scrakk-windows.zip` usadas en un primer
  intento resultaron ser `msvcp140/vcruntime140` builtin de Wine; se
  sustituyeron por el runtime real para la validación final.)
- **CPU-first por defecto** (`windows/windows_cpu_first.log`):
  `FIRST_RENDER_US 120698`; `cpu_first ok=1 total=111.12 paint=6.28
  raster=35.05 present=15.97`; `Startup: 1744.2 ms` con
  `gpu_wait 1371.2` (device 1317.8, pipelines 269.4, D3D12 software de la
  VM). El DWM cloak se retira tras el DIB CPU (marcas: layout 134.8 +
  cpu_first 111.1 ≈ 246 ms desde el inicio) y el frame GPU llega a 1744 ms;
  la captura final muestra la escena correcta (`windows/windows_cpu_first.png`).
- **GPU-only** (`BAMBOO_CPU_FIRST=0`, `windows/windows_gpu_only.log`):
  `Startup: 733.2 ms`, `gpu_wait 94.7`, `after_present=733.75`; el
  desbloqueo espera `Context::wait_presented()` (OnSubmittedWorkDone +
  Instance.WaitAny + DwmFlush) y la ventana aparece con contenido real.
  `Win+↑` maximiza y repinta correctamente la escena a 1280×800
  (`windows/windows_gpu_only_maximized.png`). Cierre limpio con Alt+F4 y
  subida del log por HTTP a `10.0.2.2`.
- Pruebas Windows compiladas con `./build.sh --windows --jobs 2` (MSVC/clang
  + lld-link): `bamboo.dll` 24 MB, `bamboo.lib` 3.7 MB, 4,279 exports en
  `cmake/bamboo_exports_msvc.def`. `bamboo_startup_perf_tests.exe` y
  `bamboo_tests.exe` pasan bajo Wine (`all startup performance tests
  passed`, `all text tests passed`).
- No probado en la VM: escritura/IME real en un campo editable (la escena
  random no tiene inputs), multi-monitor/DPI alto, resize con arrastre de
  ratón (se probó maximizar con teclado), GPU hardware Windows real (la VM no
  tiene 3D acelerado). El teclado USB sí se ejercitó en Windows para comandos
  del shell y el layout US/ES.

## RELR (evaluación, no activado por defecto)

Relink temporal de la misma lib con `-Wl,-z,pack-relative-relocs`:
`27,886,368 → 27,161,448 B` (−724,920 B, −2.60%); `.rela.dyn`
42,456 B → `.relr.dyn` 5,864 B. Pares alternos 16× random
([`relr_eval.json`](relr_eval.json)): contenido 166.86 → 164.94 ms,
primer render 56.8 → 55.0 ms, mapeo 150.4 → 154.2 ms (diferencias dentro
del ruido). Ganancia de tamaño clara, arranque neutro; se deja fuera por
compatibilidad con glibc < 2.36 (no cambia el default).

## LTO (evaluación, no activado por defecto)

Build Release con `-DBAMBOO_LTO=ON` (GCC IPO/LTO, trabajo real de ~7 min
desde limpio): `libbamboo.so` 25,041,728 B vs 27,886,368 B (−2,844,640 B,
−10.2%); exports dinámicos 2,412 vs 2,980; `bamboo_startup_perf_tests`
compila y pasa. Pares alternos 12× random
([`lto_eval.json`](lto_eval.json)): mapeo 116.5 → 108.6 ms, primer
contenido 127.2 → 119.5 ms (−6.1%), primer render 43.7 → 30.3 ms (−30.7%).
Es una mejora real y reproducible, pero se deja **opt-in OFF**: el enlace
LTO añade minutos de build, cambia el conjunto de exports débiles/COMDAT y
no se revalidó la cadena cross-MSVC ni todos los targets con LTO; activarlo
por defecto requiere esa validación adicional.

## Cómo reproducir

```bash
# verificación CPU-first
python3 benchmarks/harness/verify_cpu_first.py --exe build/bamboo_random_bench_example --scene random --out-dir /tmp/cf
python3 benchmarks/harness/verify_cpu_first.py --exe build/bamboo_deep_tree_bench_example --scene deep --title 'BamboUI Deep Tree Benchmark' --out-dir /tmp/cf

# harness completo contra Rune
python3 benchmarks/harness/bench_framework.py --framework rune --scene random --framework-repo ../rune --startup-runs 7 --bamboo-env BAMBOO_STARTUP_TRACE=1

# tests
ctest --test-dir build --output-on-failure -j2
```

## Archivos

- `current_{random,deep}_results.json`: harness completo actual vs Rune.
- `baseline_{random,deep}_results.json`: harness completo baseline vs Rune.
- `paired_baseline_vs_current_{random,deep}.json`: A/B pareado de arranque.
- `paired_current_vs_rune_{random,deep}.json`: comparación pareada vs Rune.
- `relr_eval.json`: pares normal vs RELR.
- `lto_eval.json`: pares normal vs build `BAMBOO_LTO=ON`.
- `cpu_first/`: verificación CPU-first (JSON, log, PNG first/final).
- `logs/`: logs de arranque y traza de las corridas completas
  baseline/current.
- `windows/`: logs y capturas de la VM Windows real.
