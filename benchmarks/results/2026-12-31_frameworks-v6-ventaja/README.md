# Framework comparisons — 2026-12-31 (v6, Con ventaja)

Optimized return of the six-framework identical-scene comparison with
**BamboUI, egui, iced, Rune, GPUI and Freya**. This is the **Con ventaja**
(v6) campaign; the earlier
[`2026-12-31_frameworks-v5`](../2026-12-31_frameworks-v5/README.md) archive
is kept untouched as **Sin ventaja** (base/idiomatic implementations).

## Version semantics

- **v5 — Sin ventaja**: the original 2026-12-19 snapshots. The deep-tree
  layout animated gaps/weights on several frameworks and updates were
  coarse-grained (root `cx.notify()`, root `use_state(frame)`, per-tick
  `view()` commits, one shared BamboUI `Signal` for all bindings).
- **v6 — Con ventaja**: the sources in `benchmarks/competitors/` and
  `examples/{random_bench,deep_tree_bench}/` were rewritten to use each
  framework's fine-grained update path, with the same scene and a fixed layout
  in all six apps. The canonical scene contract and the per-framework technique
  table are in
  [`benchmarks/competitors/README.md`](../../competitors/README.md).

## Environment and method

- Linux X11 (`DISPLAY=:1`), Intel Core i3-3240, Intel HD Graphics 2500
  (Mesa 25.2.8 / Vulkan), 15 GiB RAM. Same host/display as v5.
- Release builds for every app. Framework checkouts at the pinned commits
  recorded in `manifest.json`; BamboUI code commit
  `106984d` (benchmark and optimized scene changes) plus
  `eea822e` (iced deep-tree cached-label fix; the iced/deep pair was
  re-measured after that fix).
- Scenes: `random_bench` (25 static cards + 32 live bars + both frame
  labels) and `deep_tree_bench` (12-level recursive tree, 255 internal
  containers, 32 leaves, fixed gaps/weights, 4 active leaf texts, 32 progress
  fills and pill).
- Per framework and scene:
  - startup: 5 runs, spawn → X11 window mapped, plus app-reported
    `FIRST_RENDER_US`;
  - idle: static scene, 3 s settle + 5 s CPU/memory sample, two runs;
  - animated: 60 Hz scene, 3 s settle + 5 s CPU/memory sample, two runs;
  - trace: animated, 3 s settle + 12 × 1 s CPU samples.
- Warm-up: all twelve binaries/scenes were smoke-tested (static and animated)
  before the campaign, so the first pair did not measure a cold page cache.
  No heavy processes ran during the campaign.
- Startup values are medians across the five runs. CPU is `% of one core`;
  memory is RSS/PSS at the end of the sample. BamboUI values in the summary
  tables are medians across the five pair runs for a scene (the paired
  competitor runs sequentially beside it).

## Results

Machine-readable [summary.json](summary.json), generated
[summary.md](summary.md), [manifest.json](manifest.json), and raw per-pair
JSON: [egui random](egui_random_results.json),
[egui deep](egui_deep_results.json), [iced random](iced_random_results.json),
[iced deep](iced_deep_results.json), [rune random](rune_random_results.json),
[rune deep](rune_deep_results.json), [gpui random](gpui_random_results.json),
[gpui deep](gpui_deep_results.json), [freya random](freya_random_results.json),
[freya deep](freya_deep_results.json). Full tables and v5 comparisons live in
`docs/{en,es}/benchmarks/v6-2026-12-31-ventaja.md`.

Key animated CPU medians (v5 → v6):

| Framework | Random | Deep |
| --- | ---: | ---: |
| BamboUI | 11.6 → 11.5% | 10.3 → 10.3% |
| GPUI | 20.2 → 20.5% | 67.0 → 68.5% |
| egui | 12.4 → 12.8% | 25.6 → 22.4% |
| iced | 28.6 → 10.8% | 11.7 → 11.3% |
| Rune | 36.2 → 29.2% | 77.3 → 61.5% |
| Freya | 27.5 → 26.9% | 29.4 → 22.0% |

## BamboUI paint-only A/B (auxiliary)

The default v6 BamboUI path is the recommended automatic retained path with
per-group leaf signals. The keyed manual
`BENCH_UPDATE_MODE=paint_only` variant (`set_paint_update`/`request_paint`/
`find`/`text_value`/`set_bounds`, fixed-width frame labels) was run under
`BAMBOO_PAINT_AUDIT=1` with no `[paint-audit]` warnings. Auxiliary animated
CPU samples (same harness mode: 3 s settle + 5 s sample, two runs, stored in
`bamboui_paint_only_ab.json`):

| Scene | Automatic median CPU % | Paint-only median CPU % | Automatic RSS MiB | Paint-only RSS MiB |
| --- | ---: | ---: | ---: | ---: |
| Random | 12.1 (11.6, 12.6) | 9.8 (9.6, 10.0) | 46.0 | 45.4 |
| Deep | 10.0 (10.4, 9.6) | 10.2 (9.6, 10.8) | 49.5 | 49.0 |

Paint-only helps the flat dashboard slightly but has no consistent gain on the
deep tree, so the default remains the automatic path; the manual mode stays
available and audited for A/B.

## Notes on reading the numbers

- **README/abstraction honesty**: GPUI's split entities remove root rebuilds
  but deep-tree CPU stays close to v5 because layout/paint of the full window
  still dominates; egui remains immediate-mode and iced's Elm `view()` still
  runs the whole deep-tree widget tree each tick (its random canvas cache is
  what produces the large iced dashboard gain). See the technique table and
  per-framework notes.
- **PSS** was lower across the Rust frameworks in this v6 session while RSS was
  nearly unchanged; PSS splits shared pages between processes and is sensitive
  to system shared-page accounting, so compare RSS and CPU across versions
  more strongly than PSS.
- **Freya** renders through Skia/Vulkan; the other frameworks use their own
  wgpu/Vulkan/WebGPU paths. Same scene/data/layout and animation contract;
  pixel-identical text rendering is not a goal.
- Raw process logs are regenerable and not archived; the archived JSONs include
  measured samples, commits, binary sizes and environment fields.
- Absolute timings are tied to this machine and X11 session; compare columns
  from the same run only.
