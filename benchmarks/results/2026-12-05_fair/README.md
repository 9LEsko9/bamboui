# Startup / fair benchmark — 2026-12-05

Historical outputs recovered from the ignored `build/bench/` directory:

- `bench_results.json` / `bench_report.md` — direct `tools/bench.py` run;
- `fair_report.md`, `cold_results.json`, `warm_results.json` — output of
  `tools/fairbench.sh` with WGSL and SPIR-V modes.

## Caveats

- These runs predate the current `examples/` layout and include a row for
  `bamboo_layout_system_example`; that example's sources are not present in
  this tree, so a clean checkout cannot reproduce that row.
- The original ctest run recorded failures in `text_break` and `hot_reload`;
  the full ctest log was not archived.
- The host name in the generated report was replaced with a neutral label.
- Treat these numbers as historical baseline data, not as a current regression
  threshold. Use `tools/fairbench.sh` or BamboBench for fresh runs.
