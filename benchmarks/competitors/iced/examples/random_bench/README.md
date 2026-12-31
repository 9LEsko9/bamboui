# iced Random Benchmark

Deterministic dashboard scene used to compare iced against BamboUI, GPUI, and
egui. It mirrors `BamboUI/examples/random_bench` and
`gpui/crates/gpui/examples/random_bench.rs`: same seed, 25 cards, palette,
32-bar live footer, window size, and `BENCH_ANIM` contract.

- Window: 1080x760, title `iced Random Benchmark`.
- Renderer: iced 0.15 (`iced_wgpu`). On this Ivy Bridge machine, Mesa's `hasvk`
  Vulkan driver reports non-conformant and iced_wgpu instantiates wgpu with
  empty `InstanceFlags`, so wgpu's Vulkan backend would only expose llvmpipe
  (software). The app explicitly selects `Backend::Hardware(Api::OpenGL)`,
  which uses the Intel HD Graphics 2500 OpenGL hardware driver.
- `BENCH_ANIM=0`: static/event-driven (no subscription/timer).
- `BENCH_ANIM=1` (default): 60 Hz subscription (`time::every(16.667 ms)`).
- Prints `FIRST_RENDER_US <microseconds>` once on the first canvas draw, then
  flushes.

Build and run from the iced repo root:

```bash
cargo build --release -p iced_random_bench
BENCH_ANIM=1 ./target/release/iced_random_bench
BENCH_ANIM=0 ./target/release/iced_random_bench
```
