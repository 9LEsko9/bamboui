# Benchmarks

Everything used to measure BamboUI is versioned here so results can be audited
and reproduced without relying on local temporary files.

## Layout

- `benchmarks/harness/` — measurement and verification scripts for the
  framework comparisons plus helpers. The original per-framework scripts were
  consolidated into `bench_framework.py` and `verify_framework.py`.
- `benchmarks/competitors/` — source snapshots of the identical-scene apps run
  against egui, iced, Rune, GPUI, Freya and Blood, with upstream commits and licenses.
  `install.py` copies the snapshots into sibling framework checkouts.
- `benchmarks/results/` — archived runs with raw JSON, reports and charts.
- `tools/bambobench.py` + `tools/bambobench_charts.py` — BamboBench scene
  runner and chart generator.
- `examples/bench_scene/` — deterministic scenes used by BamboBench
  (`BAMBOO_SCENE`, `BAMBOO_BENCH_FRAMES`).
- `examples/random_bench/`, `examples/deep_tree_bench/` — identical-scene
  BamboUI apps paired with the competitor examples.
- `tools/bench.py`, `tools/fairbench.sh` — startup snapshot runner and fair
  startup/ctest runner.

## Quick start (BamboBench)

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target bamboo_bench_scene -j"$(nproc)"
DISPLAY=:0 python3 tools/bambobench.py --suite all --out build/bench/suites --charts
```

The runner launches `build/bamboo_bench_scene` with `BAMBOO_SCENE`, reads the
per-frame trace via `BAMBOO_BENCH_FRAMES`, samples `/proc/<pid>/`, and sweeps
the pointer with `xdotool` for hover latency.

## Quick start (framework comparisons)

Build the BamboUI comparison app and the matching competitor example (see
`benchmarks/competitors/README.md`), then:

```bash
# random dashboard scene
python3 benchmarks/harness/bench_framework.py \
    --framework iced --scene random --framework-repo ../iced

# deep-tree scene, with the extra screenshot/idle/fps verification
python3 benchmarks/harness/verify_framework.py \
    --framework iced --scene deep --framework-repo ../iced
```

To run all six competitors across both scenes into one results directory:

```bash
python3 benchmarks/harness/run_all.py --out benchmarks/results/2026-12-31_frameworks-v6-ventaja
python3 benchmarks/harness/summarize_campaign.py benchmarks/results/2026-12-31_frameworks-v6-ventaja
```

The archived campaigns are **v5 = Sin ventaja** (base/idiomatic
implementations) and **v6 = Con ventaja** (optimized per-framework update
paths on the same fixed-layout scenes); see
[`competitors/README.md`](competitors/README.md) for the per-framework
techniques and the canonical scene contract.

Results go to `build/bench/frameworks/` by default; pass `--out` to keep a
run under `benchmarks/results/`. See `benchmarks/harness/README.md` for all
options and requirements.

## Results

| Run | Contents |
| --- | --- |
| [`2026-12-05_fair`](results/2026-12-05_fair/README.md) | Historical `tools/bench.py` and `tools/fairbench.sh` startup run. Not fully reproducible from this tree (the old `layout_system` example is absent). |
| [`2026-12-10_bambo-suite`](results/2026-12-10_bambo-suite/README.md) | BamboBench full suite: startup, frame percentiles, memory, hover, scaling, idle, GPU and build, with charts. |
| [`2026-12-19_frameworks`](results/2026-12-19_frameworks/README.md) | Recovered v4 automatic-retained measurements and baseline/after JSON; the narrative tables live in `docs/{en,es}/benchmarks/`. |
| [`2026-12-31_frameworks-v5`](results/2026-12-31_frameworks-v5/README.md) | Six-framework **Sin ventaja** baseline run (BamboUI, egui, iced, Rune, GPUI, Freya) on random + deep-tree scenes; raw JSON, manifest and summary tables. |
| [`2026-12-31_frameworks-v6-ventaja`](results/2026-12-31_frameworks-v6-ventaja/README.md) | Six-framework **Con ventaja** optimized run on the same fixed-layout scenes; raw JSON, manifest, summary tables and BamboUI paint-only A/B. |
| [`2026-12-31_frameworks-v7`](results/2026-12-31_frameworks-v7/README.md) | Six-framework v7 run after the P0/P1 startup optimizations plus a later Blood seventh-framework extension (only Blood re-measured); mapped vs first-real-content startup metrics, CPU/memory, loader and Windows VM evidence. |

## Platform notes

- Framework harness measurement uses Linux/X11 (`libX11`, `xdotool`, `xwd`).
  `verify_framework.py` also needs `numpy` and `Pillow`.
- BamboBench reads `/proc`, so it is Linux-only as well.
- Absolute numbers depend on the machine, GPU and display server. Use the same
  host and display when comparing runs.
