# Competitor benchmark examples

These are the source snapshots of the identical-scene benchmark apps used
against BamboUI on 2026-12-19 and re-run on 2026-12-31. The files are archived
here so the comparisons can be rebuilt without relying on local checkouts; the
framework licenses are kept next to each snapshot.

| Framework | Upstream commit | License | Copy into checkout |
| --- | --- | --- | --- |
| egui | `74e4dac7ac472446af76e8e6ec85581bb777fdfb` | MIT / Apache-2.0 | `egui/examples/{random_bench,deep_tree_bench}/` → `<egui>/examples/` |
| iced | `1778a675d3183f40c2e7cc2ab3234fe03cdba734` | MIT | `iced/examples/{random_bench,deep_tree_bench}/` → `<iced>/examples/` |
| Rune | `9c66617ae5b17c481f9f374af51a103c365e9f21` | MIT | `rune/examples/{random_bench,deep_tree_bench}/` → `<rune>/examples/` |
| GPUI | `edf25d5cdbacf1faa3eaf9cd4923fc40fde7d798` | Apache-2.0 | `gpui/crates/gpui/examples/*.rs` → `<gpui>/crates/gpui/examples/` and apply `gpui/examples.patch` |
| Freya | `0ee44e37477b1d6198cfeb8ae074bd44dfa9fdf7` (0.6.0-alpha.6) | MIT | `freya/examples/{random_bench,deep_tree_bench}.rs` → `<freya>/examples/` |

Install all snapshots into sibling framework checkouts:

```bash
python3 benchmarks/competitors/install.py --root ..
# or a single framework
python3 benchmarks/competitors/install.py --framework freya --root ..
```

The script copies the committed snapshots (and adds the GPUI Cargo.toml
example entries if missing); it does not download or modify framework source.

## v5 = "Sin ventaja" and v6 = "Con ventaja"

The two archived campaigns measure the same deterministic scenes with two
different implementation levels:

- **v5 — Sin ventaja** (`benchmarks/results/2026-12-31_frameworks-v5/`):
  base/idiomatic implementations from the 2026-12-19 examples. In this version
  the deep-tree layout animated `gap`/flex weights on some frameworks and the
  UI layer was rebuilt/notified broadly on every tick (e.g. GPUI root
  `cx.notify()`, Freya root `use_state(frame)`, Rune re-committed `view()`,
  BamboUI shared one `Signal` for all bindings).
- **v6 — Con ventaja** (`benchmarks/results/2026-12-31_frameworks-v6-ventaja/`):
  optimized implementations using each framework's documented fine-grained
  update mechanism, with the same visual scene and fixed layout in all six
  apps. The code lives in this repository: BamboUI optimized scenes commit
  `106984d`, plus iced deep-tree cached-label fix `eea822e` (the iced/deep pair
  was re-measured after that fix); exact per-run commits are recorded in the
  v6 `manifest.json`.

### Canonical stable scene contract (identical in both versions for v6)

- **Deep tree**: 12 levels, 5 split levels, 32 leaves (383 logical elements),
  fixed layout: `gap = 2 + (depth % 3)`, split weights `5 + (depth % 2)` and
  `5 + ((depth + 1) % 2)` (leaf grow 1). Per tick: 4 active leaves
  (`index % 8 == frame % 8`) update their value with the
  `advance_leaves` rule, all 32 progress fills update
  `(base + frame * (1 + index % 5)) % 101`, and the pill shows
  `FRAME %04d`.
- **Random dashboard**: 25 static cards, 32 bars with height
  `8 + ((i * 17 + frame * 7) % 37)`, and both frame texts
  `FRAME %04d` / `frame %04d`.
- Every app keeps `BENCH_ANIM=0` (static/event-driven) and
  `BENCH_ANIM=1` (60 Hz ticks, default), prints `FIRST_RENDER_US` once on the
  first frame, supports `BENCH_FPS=1` where implemented, and uses the exact
  window titles expected by the harness (`BamboUI Random Benchmark`,
  `BamboUI Deep Tree Benchmark`, `egui …`, `iced …`, `Rune …`, `GPUI …`,
  `Freya …`).

### Optimization per framework

| Framework | v6 "Con ventaja" technique | Honest limit |
| --- | --- | --- |
| BamboUI | Retained automatic path: deep-tree leaf text bindings use 8 per-group `Signal`s (only the 4 active leaf texts re-evaluate); progress fills and pill share the tick signal; static layout. Optional `BENCH_UPDATE_MODE=paint_only` uses `set_paint_update`/`request_paint`/`find`/`text_value`/`set_bounds` with stable keys and fixed-width frame labels (passes `BAMBOO_PAINT_AUDIT=1`). | Manual paint-only requires fixed boxes and a safe text metric; the automatic retained path is the default. |
| GPUI | Root builds the static tree once and never calls `cx.notify()` per tick. Children are `Entity` views: `Entity<Leaf>` (text, updated only for the 4 active leaves), `Entity<FillBar>` (32 progress fills) and `Entity<FramePill>`; random uses static cards plus `FramePill`, `LiveFrame` and `Bars` entities. Timer updates only those entities. | Entity layout still runs inside GPUI's retained frame pipeline; the root entity is not re-rendered per tick. |
| Freya | Root is static and does not read `frame`. Fine-grained `Component`s subscribe to Freya Radio channels: `LeafGroup(g)` (4 leaf texts), `Bars` (progress fills/bar row), `Pill` and `LiveFrame`. The 60 Hz ticker updates state and notifies only derived channels. | Freya relayouts affected component subtrees; each changed bar/text component still renders. |
| Rune | Static tree with `key`s, `region`s and `memo`-friendly structure; values are `LiveText` / `Live<f32>` bound with `live_text`, `live_w_frac` and `live_h_frac`. `poll` publishes live values, schedules the next tick and calls `Tx::live_only()` returning `false`, so `view()` commits once at mount and never per tick. | Live bindings target fixed boxes/fractions; changing layout still needs a normal commit. |
| iced | Random: `canvas::Cache` caches all static cards/chrome/header text; only pill, live frame and 32 bars redraw. Both scenes tick through `window::frames()`. Deep: fixed layout, cached leaf/pill strings (only 4 active labels rewritten), no per-node `Vec` allocations; real widget tree (`Container`/`Row`/`Column`/`Text`/`ProgressBar`). | iced's Elm `view()` still runs for the whole deep-tree widget tree each tick; `lazy`/own reactive regions are not exposed for independent leaf subscriptions, so per-leaf isolation is not possible without changing the scene. |
| egui | Immediate-mode widgets kept for the deep tree (`Frame`/`Ui` layout/`Label`/`ProgressBar`): fixed layout, explicitly cached `Galley`s for static header, leaf labels (only 4 active leaves refreshed) and pill. Random uses the `Painter` with cached `Galley`s for all 25 static cards and header/footer labels plus cached card geometry; only the two frame texts and 32 bars are laid out per tick. | egui is immediate-mode: the UI tree is still traversed every frame; there is no fine-grained reactivity in either scene. |

## Build commands

Run from each upstream checkout root:

```bash
# egui
cargo build --release -p egui_random_bench -p egui_deep_tree_bench

# iced (needs the iced workspace Cargo.toml example entries)
cargo build --release -p iced_random_bench -p iced_deep_tree_bench

# Rune
cargo build --release -p rune_random_bench -p rune_deep_tree_bench

# GPUI (after applying examples.patch)
cargo build --release -p gpui --example random_bench
cargo build --release -p gpui --example deep_tree_bench

# Freya
cargo build --release --example random_bench --example deep_tree_bench
```

The BamboUI binaries are built from this repository:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target bamboo_random_bench_example bamboo_deep_tree_bench_example -j"$(nproc)"
```

Each example accepts `BENCH_ANIM=0` (static/event-driven) and
`BENCH_ANIM=1` (60 Hz animation, default), and prints `FIRST_RENDER_US` on
its first frame. The BamboUI apps use `BENCH_FPS=1` to log
`BENCH_FPS <value>` samples for `verify_framework.py --fps-seconds`.

The example source files were written for these comparisons; the copied
`LICENSE`/`LICENSE-*` files belong to their respective upstream projects.

## Raw results

- v5 (Sin ventaja): `benchmarks/results/2026-12-31_frameworks-v5/`
  (`summary.json`, `summary.md`, `manifest.json`, six per-scene JSON files).
- v6 (Con ventaja): `benchmarks/results/2026-12-31_frameworks-v6-ventaja/`
  (same layout plus README).
