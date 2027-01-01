---
title: "Setup de desarrollo"
group: dev
order: 10
summary: "Compilar el árbol, correr los tests reales de ctest (text_break, layout, retained, hot_reload, repl_reload…) y los targets de benchmark, con las flags que importan."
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

> 🌐 [Read in English](../../en/contributing/setup.md)

# Setup de desarrollo

```bash
cmake -S . -B build -G Ninja
cmake --build build -j8
ctest --test-dir build --output-on-failure
```

## Targets que produce el build

Declarados en `CMakeLists.txt`:

| Target | Qué es |
| --- | --- |
| `bamboo` (alias `BambooUI::bamboo`) | La librería compartida siempre: `libbamboo.so` con todo dentro. |
| `bamboo_text_example` | Galería de componentes (la que esta doc cita). Con hot-reload: su vista compila además como módulo `bamboo_text_example_ui`. |
| `bamboo_discord_example` | Réplica de Discord multi-columna. |
| `bamboo_border_resize_example` | Resize mínimo entre dos paneles. |
| `bamboo_layout_system_example` | IDE de ejemplo completo, **condicional**: solo si existe `examples/layout_system/app/main.cpp` en el árbol (hoy ausente; CMake lo guarda con `if(EXISTS…)`). |
| `bamboo_devtools` | El binario del inspector (proceso propio). |
| `bamboo_icon_probe_example` | Banco de pruebas de identidad de app + icono (`examples/icon_probe/`) con identidad embebida y dos iconos. |
| `bamboo_iconpack` | CLI de metadatos de app (`validate`, `generate`, `install-user`, `remove-user`) compartido por build y runtime. |
| `<target>_install_user` / `install-user` | Instala `.desktop`, iconos y metainfo en `$XDG_DATA_HOME` sin root. |
| `bamboo_layout_tests` | Suite dedicada del motor de layout (también vía `ctest -R layout`). |
| `bamboo_layout_bench` | Microbench de layout (allocations/bytes/ms por pasada); ver [Layout](../guides/layout.md#medir-el-motor). |
| `bamboo_wise_port` | Solo si `BAMBOO_HOT` y existe `BAMBOO_WISE_PAGE`: el ejemplo de porte con reload. |
| `bamboo_bake_glyph_atlas` | Herramienta interna: hornea el atlas de glifos en tiempo de build (no es para usar a mano). |
| `bench` | Corre `tools/bench.py` sobre los binarios construidos (si hay Python 3). |

## Tests

Varios ejecutables, registrados en CTest en `CMakeLists.txt`:

| Test ctest | Fuente | Qué ejercita |
| --- | --- | --- |
| `text_break` | `tests/text_break_test.cpp` | Smoke tests de layout/texto sin ventana ni GPU: construye árboles con un Ui de test, corre el pase de layout real y comprueba rects, quiebres y componentes. |
| `layout` | `tests/layout_test.cpp` | Motor de layout headless: shrink CSS por defecto/`shrink(0)`/scroll exento, grow+basis, min/max, porcentajes, wrap, grid, absoluto/relativo con padding box, aspect-ratio, auto-margins, `fit_content`, memo de measure con `avail_h` y relayout por subárboles sucios. |
| `retained` | `tests/retained_test.cpp` | Escena retenida, clasificación de cambios, layout incremental de cajas fijas y bindings. |
| `hot_reload` | `tests/hot_reload_test.cpp` | Compila módulos reales en tiempo de ejecución, edita la fuente, recompila e intercambia: el mismo camino que una ventana al guardar. |
| `repl_reload` | `tests/repl_reload_test.cpp` | Solo con BAMBOO_HOT y REPL disponibles: abre sesión contra las fuentes reales del ejemplo, edita una declaración y comprueba que solo se re-parseó lo cambiado y que un guardado roto hace rollback. |
| `app_identity` | `tests/app_identity_test.cpp` | Identidad de app: manifiesto/validación, derivación, `.desktop`/metainfo/rc/plist, PNG/ICO/ICNS, XDG/instalación/ownership/empaquetado, backends fake, CLI, identidad embebida y paridad ES/EN de esta guía. |
| `app_metadata_tool` | `tests/app_metadata_test.cmake` | CLI `bamboo_iconpack`, staging CMake, `cmake --install`, `BambooInstallUser.cmake`, `BambooAppDir.cmake` y error de configuración con manifiesto inválido. |

`text_break`, `layout`, `retained` y los tests de efectos/cursor/markdown corren siempre. `hot_reload` y `repl_reload` dependen de `BAMBOO_HOT` (y este último, del compilador en proceso): si tu build los omite, ctest lo dice en la lista en vez de fallar en silencio.

Para iterar rápido sobre texto/layout sin abrir ventana:

```bash
cmake --build build --target bamboo_tests && ./build/bamboo_tests
```

## Flags que querrás a mano

- `-DBAMBOO_DAWN_MODE=system|download` — origen de Dawn (ver [Instalación](../getting-started/install.md)).
- `-DBAMBOO_HOT=OFF` — binarios planos sin módulo recargable.
- `-DBAMBOO_HOT_REPL=OFF` — hot-reload solo por build de módulo.
- `-DBAMBOO_CLANG_ROOT=<ruta>` — instalación LLVM/Clang para el REPL en proceso.
- `-DBAMBOO_LTO=ON` — LTO opcional para `libbamboo` (ver abajo).
- En ejecución: `BAMBOO_DEVTOOLS=1`, `BAMBOO_BENCH=1` y las trazas de
  [Variables de entorno](../reference/environment-variables.md).

## LTO opcional (optimización en tiempo de enlace)

LTO es opcional y está **apagado por defecto**. Se activa en un build Release
así:

```bash
cmake -S . -B build-lto -G Ninja -DCMAKE_BUILD_TYPE=Release -DBAMBOO_LTO=ON
cmake --build build-lto -j8
```

`BAMBOO_LTO` activa la optimización interprocedural de CMake (IPO/LTO) sobre
el target de la librería `bamboo` — LTO de GCC/Clang o LTCG de MSVC cuando el
toolchain lo soporta; si IPO no está soportado, CMake avisa y lo deja
desactivado. En tiempo de enlace el optimizador ve toda la librería compartida,
hace inlining entre unidades de traducción, propaga constantes, desvirtualiza
llamadas y elimina funciones, templates y código sin uso. Complementa
`--gc-sections` y la lista curada de exports. No requiere cambios en el código
de la app.

Medido en Linux x86_64 Release (benchmark random, 12 pares alternos; detalle en
`benchmarks/results/2026-12-31_startup-p0-p1/README.md`):

- `libbamboo.so`: 27.886.368 B → 25.041.728 B (−2.844.640 B, −10,2%);
  ejecutable + librería ~26,7 MiB → ~24,0 MiB.
- Exports dinámicos: 2.980 → 2.412.
- A/B de arranque: mapeo 116,5 → 108,6 ms; primer contenido 127,2 → 119,5 ms
  (−6,1%); primer render 43,7 → 30,3 ms (−30,7%). `bamboo_startup_perf_tests`
  pasa.

LTO sigue **OFF por defecto** porque un build LTO limpio tarda varios minutos
más, cambia el conjunto de exports débiles/COMDAT y la cadena cross-MSVC y todos
los targets no se han revalidado todavía con LTO. Antes de activarlo por
defecto, correr `ctest`, validar el build/tests/VM de Windows MSVC y repetir el
A/B pareado de arranque.

## Porter: su propio build

El porter es un proyecto CMake aparte dentro del árbol:

```bash
cmake -S port -B port/build && cmake --build port/build
port/tests/run.sh        # diff dorado + chequeo de sintaxis en ambos modos
```

Para el sistema de identidad de app, icono de ventana y artefactos de escritorio, ver [Identidad de app e icono de ventana](../guides/app-icon-identity.md).

## Siguientes pasos

- [Reglas de arquitectura](architecture-rules.md) — los invariantes del repo.
- [Benchmarks](../guides/benchmarks.md) — medir el arranque con justicia.
