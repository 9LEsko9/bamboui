# Competitor benchmark examples

These are the exact source snapshots of the identical-scene benchmark apps used
against BamboUI on 2026-12-19. They were untracked files in local framework
checkouts; the files are archived here so the comparisons can be rebuilt later.
The framework licenses are kept next to each snapshot.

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

## Build commands

Run from each upstream checkout root:

```bash
# egui
cargo build --release -p egui_random_bench -p egui_deep_tree_bench

# iced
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
