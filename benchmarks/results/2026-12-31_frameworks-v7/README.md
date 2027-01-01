# Framework comparisons — 2026-12-31 (v7)

Seven-framework identical-scene comparison after the startup P0/P1
optimizations (CPU-first first frame, lazy IME/pipelines, loader trimming and
the updated startup measurement): the original six **BamboUI, egui, iced,
Rune, GPUI and Freya** run, extended later the same day with **Blood** as a
seventh framework. Only Blood was measured in the extension; the five
existing competitor JSONs were not re-run or modified. The earlier
[`2026-12-31_frameworks-v6-ventaja`](../2026-12-31_frameworks-v6-ventaja/README.md)
archive is kept untouched. The startup optimization A/B evidence is in
[`2026-12-31_startup-p0-p1`](../2026-12-31_startup-p0-p1/README.md).

## Environment and method

- Linux X11 (`DISPLAY=:1`), Intel Core i3-3240 (Ivy Bridge), Intel HD
  Graphics 2500, Mesa 25.2.8 (Vulkan 1.2 anvil incomplete + llvmpipe),
  15 GiB RAM. Same host/display as v6.
- Release builds for every app. Original v7 BamboUI commit `f79cbc6`;
  competitor commits are pinned in [manifest.json](manifest.json). Blood was
  built from Blood v0.0.29 (`e81cbcb1b714fe58b5f7105029795fb684385674`) with
  `BLOOD_CPU=generic` against the paired BamboUI commit `9d5a5bd`.
- Scenes: `random_bench` (25 static cards + 32 live bars + both frame labels)
  and `deep_tree_bench` (12-level recursive tree, 255 internal containers,
  32 leaves, fixed gaps/weights, 4 active leaf texts, 32 progress fills and
  pill).
- Per framework and scene: 5 startup runs, two idle runs, two animated runs
  and a 12-sample animated CPU trace.
- Startup now reports two distinct milestones:
  - `mapped`: X11 window mapped (`spawn_to_mapped_ms`);
  - `first content`: first non-blank frame with real scene content captured
    from the mapped window (`spawn_to_first_content_ms`). Uniform/blank/white
    or black windows do not count.
- The harness polls X11 with `_NET_CLIENT_LIST` instead of walking the whole
  window tree, so absolute startup timings are **not directly comparable**
  with the older v6 JSONs (both BamboUI and competitors benefit from the
  measurement fix). Use the `startup-p0-p1` paired A/B for the code-only
  before/after difference.
- BamboUI values below are medians across the **original five** pair runs per
  scene (sequential pair runs); the extra BamboUI control sample inside the
  Blood pair JSON was not merged into those medians. Competitor values are
  medians across their five startup runs, two idle/animated runs and paired
  samples. The raw Blood pair JSONs contain both the Blood app and a paired
  BamboUI control sample, as every `bench_framework.py` result does.

## Results

Machine-readable [summary.json](summary.json), generated
[summary.md](summary.md), [manifest.json](manifest.json), and raw per-pair
JSON files (the original 10 competitor/BamboUI JSONs untouched, plus
`blood_random_results.json` and `blood_deep_results.json`).

### Startup (median ms)

| Framework | Random mapped | Random first content | Deep mapped | Deep first content |
| --- | ---: | ---: | ---: | ---: |
| **BamboUI** | 105.3 | **113.8** | 107.5 | **116.0** |
| GPUI | 347.6 | 355.3 | 349.4 | 357.5 |
| egui | 204.7 | 215.7 | 204.3 | 212.4 |
| iced | 147.0 | 153.4 | 405.0 | 413.0 |
| Rune | 93.7 | 159.2 | 98.1 | 139.9 |
| Freya | 255.1 | 264.2 | 254.4 | 260.8 |
| Blood v0.0.29 (v7 extension) | **57.4** | 479.3 | **64.6** | 535.2 |

Rune and Blood map their X11 windows earlier than BamboUI (Blood fastest to
map), but both windows stay blank until the first frame arrives; on first real
content BamboUI leads both scenes. App-reported `FIRST_RENDER_US` medians
(random / deep, ms): BamboUI 31.8 / 32.0, GPUI 323.8 / 325.5, egui 133.4 /
112.6, iced 146.3 / 143.7, Rune 75.1 / 78.4, Freya 261.5 / 256.7, Blood
328.3 / 339.6.

### Animated CPU (median % of one core)

| Framework | Random | Deep |
| --- | ---: | ---: |
| BamboUI | 10.4 | 9.0 |
| GPUI | 19.4 | 66.9 |
| egui | 11.3 | 20.4 |
| iced | 10.1 | 12.8 |
| Rune | 29.0 | 52.0 |
| Freya | 26.8 | 21.1 |
| Blood v0.0.29 (v7 extension) | 350.0 | 362.4 |

Blood's animated figure sums all threads (llvmpipe software rendering uses
~350–362% of one core, i.e. ~3.5 cores, across 16 threads); the other apps
stay on a single main thread for most work.

### Memory and threads (median)

| Framework | Idle RSS random/deep MiB | Animated RSS random/deep MiB | Animated PSS random/deep MiB | Animated threads random/deep |
| --- | ---: | ---: | ---: | ---: |
| **BamboUI** | 24.9 / 25.3 | **28.8 / 32.2** | **21.0 / 24.3** | 7 / 6.5 |
| GPUI | 166.4 / 166.6 | 166.2 / 166.6 | 156.8 / 157.2 | 14 / 14 |
| egui | 137.7 / 138.0 | 138.2 / 138.9 | 122.5 / 123.8 | 10 / 10 |
| iced | 127.3 / 126.5 | 127.2 / 126.4 | 118.0 / 117.2 | 12 / 12 |
| Rune | 47.6 / 47.6 | 48.6 / 48.1 | 40.5 / 40.0 | 12 / 12 |
| Freya | 138.1 / 136.0 | 138.4 / 136.7 | 121.5 / 120.3 | 9 / 9 |
| Blood v0.0.29 (v7 extension) | 214.3 / 212.7 | 218.3 / 216.5 | 172.9 / 172.0 | 16 / 16 |

- Idle CPU is ~0.0–0.4% for every app (Blood 0.0% in both scenes).
- `libbamboo.so` is 27.2 MB (26.7 MiB executable+library combined) versus
  34.6 MB in the v6 archive; the loader no longer requires OpenSSL, ICU or
  GIO/GLib for the benchmark app.
- Rune's binary is 34.8 MB; GPUI's app directory is ~163 MB, and the other
  framework sizes are recorded in the raw JSON manifests. Blood's app binary
  is 1.50 MiB (random) / 1.51 MiB (deep) plus the separately installed
  `libwgpu_native.so` 8.90 MiB, ~10.4 MiB combined; its RSS includes
  wgpu-native v29's default 128 MiB device / 64 MiB CPU-visible reservation
  blocks (stock release, no memory-hint patch).
- PSS splits shared pages between processes and is sensitive to system
  shared-page accounting; compare RSS and CPU across runs more strongly.
- Absolute timings are tied to this machine and X11 session; compare columns
  from the same run only.

## Blood extension — seventh framework (measured 2026-12-31)

Blood upstream is [anomalyco/blood](https://github.com/anomalyco/blood),
MIT, pre-alpha, pinned to release **v0.0.29**
(`e81cbcb1b714fe58b5f7105029795fb684385674`). Only the Blood pair runs were
executed; the five original competitor result JSONs and the original BamboUI
v7 medians are unchanged. Snapshot source and build notes live in
[`benchmarks/competitors/blood/`](../../competitors/blood/README.md).

- Commands (same flags as the other frameworks):
  ```sh
  python3 benchmarks/harness/bench_framework.py --framework blood --scene random \
    --framework-repo /home/julian/Documentos/Proyectos/blood --display :1 \
    --startup-runs 5 \
    --out benchmarks/results/2026-12-31_frameworks-v7/blood_random_results.json \
    --log-dir build/bench/frameworks/logs/blood_random
  python3 benchmarks/harness/bench_framework.py --framework blood --scene deep \
    --framework-repo /home/julian/Documentos/Proyectos/blood --display :1 \
    --startup-runs 5 \
    --out benchmarks/results/2026-12-31_frameworks-v7/blood_deep_results.json \
    --log-dir build/bench/frameworks/logs/blood_deep
  ```
- Toolchain/build on this host: Blood `blood 0.0.29`, Clang 19.1.7 via the
  documented `BLOOD_CC` wrapper with wgpu-native `v29.0.1.1`, apps built in
  Release with `BLOOD_CPU=generic`. The prebuilt x86-64-v3 compiler cannot
  execute on Ivy Bridge (no AVX2), so it was run under QEMU user-mode
  `qemu-x86_64-static -cpu Haswell,-hle,-rtm` **only for compilation**; the
  resulting binaries are baseline x86-64 and run natively. Both apps opened
  real 1080×760 X11 windows on `DISPLAY=:1` and rendered non-blank content
  (harness content captures and verification artifacts are kept under
  `build/bench/frameworks/`).
- Verified renders:
  - `verify_framework.py` idle screenshots identical, idle CPU 0.0%,
    animated screenshots captured; FPS (`BENCH_FPS=1`) median **25.25 fps**
    random / **14.55 fps** deep (BamboUI 59.7 / 59.8 fps).
  - The 60 Hz tick timer is requested; Blood's `ui.app.Runner` skips missed
    ticks, so the achieved cadence is limited by llvmpipe rendering on this
    host. wgpu-native selected the CPU llvmpipe ICD (Vulkan 1.4 CPU) because
    the Ivy Bridge anvil driver only exposes Vulkan 1.2; this explains the
    ~3.5-core animated CPU and the lower FPS. It is reported honestly, not
    treated as a 60 fps run for CPU comparison.
- Technique/limits (also in `benchmarks/competitors/README.md`):
  - `pkg/ui` is Elm-style: `draw` redeclares the whole `ui.View` each tick;
    the documented API exposes no fine-grained per-leaf bindings. Stable keys,
    fixed layout, preformatted static card strings and cached per-frame
    `StyleId`s reduce work; the deep tree precomputes leaf strings and only
    rewrites the 4 active leaves per tick.
  - `ui.Box` has no flex-grow weights; the deep-tree 5/6 split weights are
    resolved analytically for the fixed 1080×760 scene (no resize) so all 383
    logical elements and fixed geometry are laid out.
  - 32 progress fills use two-column `Fr` grids; text/buttons/canvas are the
    documented `pkg/ui` primitives. Window titles are
    `Blood Random Benchmark` / `Blood Deep Tree Benchmark`.
  - Blood is pre-alpha: APIs change between releases, so the snapshot and
    commit are pinned. Linux native rendering needs Clang 19+, wgpu-native
    v29 and Wayland/XCB/xkbcommon/FreeType/HarfBuzz/Fontconfig development
    packages (present on the host).
  - wgpu-native v29 default memory behavior reserves 128 MiB device and
    64 MiB CPU-visible blocks; the stock release is used without patching or
    hiding that memory cost.
- `summary.json` keeps the original 20 rows untouched and appends only the
  two Blood rows (22 rows); `summarize_campaign.py` also reads Blood result
  JSONs directly because it derives the framework from metadata.
