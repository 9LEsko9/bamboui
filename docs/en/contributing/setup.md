---
title: "Development setup"
group: dev
order: 10
summary: "Build the tree, run the real ctest suites (text_break, layout, retained, hot_reload, repl_reload…) and benchmark targets, with the flags that matter."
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

> 🌐 [Leer en español](../../es/contributing/setup.md)

# Development setup

```bash
cmake -S . -B build -G Ninja
cmake --build build -j8
ctest --test-dir build --output-on-failure
```

## Targets produced by the build

Declared in `CMakeLists.txt`:

| Target | What it is |
| --- | --- |
| `bamboo` (alias `BambooUI::bamboo`) | The shared library itself: `libbamboo.so` with everything inside. |
| `bamboo_text_example` | Component gallery (the one this doc cites). With hot-reload, its view also compiles as the `bamboo_text_example_ui` module. |
| `bamboo_discord_example` | Multi-column Discord replica. |
| `bamboo_border_resize_example` | Minimal resize between two panels. |
| `bamboo_layout_system_example` | Full example IDE, **conditional**: only if `examples/layout_system/app/main.cpp` exists in the tree (absent today; CMake guards it with `if(EXISTS…)`). |
| `bamboo_devtools` | The inspector binary (its own process). |
| `bamboo_icon_probe_example` | App identity + icon test bench (`examples/icon_probe/`) with embedded identity and two icons. |
| `bamboo_iconpack` | App metadata CLI (`validate`, `generate`, `install-user`, `remove-user`) shared by build and runtime. |
| `<target>_install_user` / `install-user` | Installs `.desktop`, icons, and metainfo into `$XDG_DATA_HOME` without root. |
| `bamboo_layout_tests` | Dedicated layout engine suite (also via `ctest -R layout`). |
| `bamboo_layout_bench` | Layout microbench (allocations/bytes/ms per pass); see [Layout](../guides/layout.md#measuring-the-engine). |
| `bamboo_wise_port` | Only if `BAMBOO_HOT` is enabled and `BAMBOO_WISE_PAGE` exists: the port example with reload. |
| `bamboo_bake_glyph_atlas` | Internal tool: bakes the glyph atlas at build time (not meant to be used by hand). |
| `bench` | Runs `tools/bench.py` on the built binaries (if Python 3 is available). |

## Tests

Several executables, registered in CTest in `CMakeLists.txt`:

| ctest test | Source | What it exercises |
| --- | --- | --- |
| `text_break` | `tests/text_break_test.cpp` | Layout/text smoke tests without a window or GPU: builds trees with a test Ui, runs the real layout pass, and checks rects, breaks, and components. |
| `layout` | `tests/layout_test.cpp` | Headless layout engine: CSS shrink default/`shrink(0)`/scroll exempt, grow+basis, min/max, percentages, wrap, grid, absolute/relative with padding box, aspect-ratio, auto-margins, `fit_content`, measure memo with `avail_h`, and relayout of dirty subtrees. |
| `retained` | `tests/retained_test.cpp` | Retained scene, change classification, incremental layout of fixed boxes, and bindings. |
| `hot_reload` | `tests/hot_reload_test.cpp` | Compiles real modules at runtime, edits the source, recompiles, and swaps: the same path as a window on save. |
| `repl_reload` | `tests/repl_reload_test.cpp` | Only with BAMBOO_HOT and REPL available: opens a session against the example's real sources, edits a declaration, and checks that only the changed part was re-parsed and that a broken save rolls back. |
| `app_identity` | `tests/app_identity_test.cpp` | App identity: manifest/validation, derivation, `.desktop`/metainfo/rc/plist, PNG/ICO/ICNS, XDG/install/ownership/packaging, fake backends, CLI, embedded identity, and ES/EN parity of this guide. |
| `app_metadata_tool` | `tests/app_metadata_test.cmake` | `bamboo_iconpack` CLI, CMake staging, `cmake --install`, `BambooInstallUser.cmake`, `BambooAppDir.cmake`, and configure failure on an invalid manifest. |

`text_break`, `layout`, `retained`, and the effects/cursor/markdown tests always run. `hot_reload` and `repl_reload` depend on `BAMBOO_HOT` (and the latter on the in-process compiler): if your build omits them, ctest says so in the list instead of failing silently.

To iterate quickly on text/layout without opening a window:

```bash
cmake --build build --target bamboo_tests && ./build/bamboo_tests
```

## Flags you will want by hand

- `-DBAMBOO_DAWN_MODE=system|download` — Dawn source (see [Installation](../getting-started/install.md)).
- `-DBAMBOO_HOT=OFF` — plain binaries without a reloadable module.
- `-DBAMBOO_HOT_REPL=OFF` — hot-reload only via module build.
- `-DBAMBOO_CLANG_ROOT=<path>` — LLVM/Clang installation for the in-process REPL.
- `-DBAMBOO_LTO=ON` — optional link-time optimization for `libbamboo` (see below).
- At runtime: `BAMBOO_DEVTOOLS=1`, `BAMBOO_BENCH=1`, and the traces in
  [Environment variables](../reference/environment-variables.md).

## Optional LTO (link-time optimization)

LTO is optional and **off by default**. Enable it on a Release build with:

```bash
cmake -S . -B build-lto -G Ninja -DCMAKE_BUILD_TYPE=Release -DBAMBOO_LTO=ON
cmake --build build-lto -j8
```

`BAMBOO_LTO` turns on CMake interprocedural optimization (IPO/LTO) for the
`bamboo` library target — GCC/Clang LTO or MSVC LTCG when the toolchain
supports it; if IPO is unsupported, configure warns and leaves it disabled.
At link time the optimizer sees the whole shared library, inlines across
translation units, propagates constants, devirtualizes calls and removes
unused functions, templates and code. It complements `--gc-sections` and the
curated export list. No application code changes are required.

Measured on Linux x86_64 Release (random benchmark, 12 paired runs; details
in `benchmarks/results/2026-12-31_startup-p0-p1/README.md`):

- `libbamboo.so`: 27,886,368 B → 25,041,728 B (−2,844,640 B, −10.2%);
  executable + library ~26.7 MiB → ~24.0 MiB.
- Dynamic exports: 2,980 → 2,412.
- Startup A/B: mapped 116.5 → 108.6 ms; first content 127.2 → 119.5 ms
  (−6.1%); first render 43.7 → 30.3 ms (−30.7%). `bamboo_startup_perf_tests`
  passes.

LTO remains **OFF by default** because a clean LTO build takes several
minutes longer, it changes the weak/COMDAT export set, and the cross-MSVC
toolchain and all targets have not been fully revalidated with LTO. Before
enabling it by default, run `ctest`, validate the Windows MSVC build/tests/VM
and rerun the paired startup A/B.

## Porter: its own build

The porter is a separate CMake project inside the tree:

```bash
cmake -S port -B port/build && cmake --build port/build
port/tests/run.sh        # diff dorado + chequeo de sintaxis en ambos modos
```

For the app identity, window icon, and desktop artifact system, see [App identity and window icon](../guides/app-icon-identity.md).

## Next steps

- [Architecture rules](architecture-rules.md) — the repo invariants.
- [CI, releases and docs sync](ci-and-releases.md) — GitHub Actions, versioning, changelogs, the `up` CLI and docs sync.
- [Benchmarks](../guides/benchmarks.md) — measuring startup fairly.
