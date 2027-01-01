# Benchmark harness

All scripts are standalone Python 3 tools. They read `DISPLAY` from the
environment (default `:1`) and write results under `build/bench/frameworks/`
unless `--out` is passed. None of them hardcode a user home directory.

## `bench_framework.py`

Runs the BamboUI app and the selected competitor app back-to-back on the same
X11 display:

- startup: 5 runs, spawn → window mapped (`spawn_to_mapped_ms`, kept as
  the backwards-compatible `spawn_to_visible_ms`), spawn → first real scene
  content in the mapped window (`spawn_to_first_content_ms`) and the
  app-reported `FIRST_RENDER_US`;
- idle and animated wall-clock CPU and memory (two runs each);
- a 12-sample CPU trace.

The content check samples the mapped client window with `XGetImage`. A blank
window (uniform background, white flash or black surface) does not count: a
frame is only accepted when it has at least 8 quantized colours, no colour
dominating more than 97% of the samples and a luminance range of at least 32.
This keeps the old `spawn_to_visible_ms` field compatible while making the
difference between "window mapped" and "real first frame visible" explicit.

```bash
python3 benchmarks/harness/bench_framework.py \
    --framework egui --scene random --framework-repo ../egui
python3 benchmarks/harness/bench_framework.py \
    --framework gpui --scene deep --framework-repo ../gpui
```

Useful flags: `--bamboo-exe`, `--framework-exe`, `--out`, `--log-dir`,
`--startup-runs`, `--display`, `--bamboo-env KEY=VALUE`,
`--framework-env KEY=VALUE`. The last two replace the one-off hardcoded
environments used in the original sessions (for example
`--framework-env BENCH_PAINT_ONLY=1` for an iced fair-comparison run).

Defaults:

- BamboUI binary: `build/bamboo_random_bench_example` or
  `build/bamboo_deep_tree_bench_example`;
- framework checkout: sibling `../<framework>`;
- framework binary: `<repo>/target/release/<framework>_{random,deep_tree}_bench`
  (or `target/release/examples/{random,deep_tree}_bench` for GPUI and Freya,
  and `<repo>/build/bench/blood_{random_bench,deep_tree_bench}` for Blood);
- output: `build/bench/frameworks/<framework>_<scene>_results.json`.

## `verify_framework.py`

Checks that an idle window keeps identical pixels with near-zero CPU, captures
three animated frames, and (with `--fps-seconds > 0`, default 6 s) parses
`BENCH_FPS` samples from the app log. Takes the same arguments as
`bench_framework.py` plus `--out`, `--artifacts-dir` and `--fps-seconds`.

```bash
python3 benchmarks/harness/verify_framework.py \
    --framework rune --scene random --framework-repo ../rune
```

Screenshots and logs go to `build/bench/frameworks/<framework>_<scene>_verify_artifacts/`
and `build/bench/frameworks/logs/<framework>_<scene>/`.

## `run_all.py` and `summarize_campaign.py`

`run_all.py` runs `bench_framework.py` for BamboUI against every selected
competitor (`egui`, `iced`, `rune`, `gpui`, `freya`, `blood`) and scene
(`random`, `deep`), writing one JSON per run plus a manifest with the exact
commands and commits. `summarize_campaign.py` turns that directory into
`summary.json` and a Markdown table:

```bash
python3 benchmarks/harness/run_all.py --out benchmarks/results/my-run
python3 benchmarks/harness/summarize_campaign.py benchmarks/results/my-run
```

## `capture_win.py`

Small helper used by the verifier: finds an X11 window by title substring and
converts its `xwd` dump to PNG with Pillow + numpy.

```bash
python3 benchmarks/harness/capture_win.py "BamboUI Random Benchmark" shot.png
```

## `summarize_framework.py`

Prints medians, ranges and memory summaries from a result JSON:

```bash
python3 benchmarks/harness/summarize_framework.py build/bench/frameworks/iced_random_results.json
```

## Recovering historical runs

The scripts here were reconstructed from the saved OpenCode tool calls of the
December 2026 sessions. The per-framework copies (`bench_egui.py`,
`bench_iced.py`, `bench_rune.py`, `bench_gpui.py`, their deep-tree variants
and the `v1`–`v4` variants) were near-identical transforms of the same two
files; keeping the parameterized versions here avoids drifting copies. Freya
is integrated through the same scene contract (`random_bench.rs` and
`deep_tree_bench.rs` under `benchmarks/competitors/freya/examples/`).
Special one-off measurement scripts from those sessions that are not part of
the documented comparisons were not included.
