# Framework comparisons — 2026-12-19

These JSON files were recovered from the OpenCode session history after the
original temporary working files were lost. The full per-framework
result JSONs for the v1–v4 runs were not preserved as standalone files; their
tables are in `docs/{en,es}/benchmarks/vs/` and `docs/{en,es}/benchmarks/v4-modos.md`.
The harness that produced them is now versioned and parameterized in
`benchmarks/harness/`.

## Files

- `bench_final_auto.json` — complete v4 run after the automatic retained
  update path landed (`BENCH_ANIM=1`, random/deep default, legacy, full and
  idle runs). Keys: `visible_ms`, `cpu_percent`, `rss_kb`,
  `bench_fps`.
- `bench_baseline.json` — seven-entry baseline before the automatic path.
- `bench_after_auto.json` — the same seven-entry comparison run after it.

## Environment

The measurements were taken on the Linux X11 workstation used for the
December 2026 comparisons (Intel Core i3-3240, Intel HD Graphics 2500, Mesa
25.x, kernel 6.8). Absolute timings are only comparable on the same host.
See `docs/en/guides/benchmarks.md` and the per-framework pages for the full
methodology, hardware notes and caveats.
