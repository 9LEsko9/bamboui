# egui Random Benchmark

Deterministic dashboard scene used to compare egui/eframe against BamboUI and
GPUI. It mirrors the scene, seed, palette, layout, and `BENCH_ANIM` contract of
`BamboUI/examples/random_bench` and `gpui/crates/gpui/examples/random_bench.rs`.

- Window: 1080×760, title `egui Random Benchmark`.
- Backend: eframe with the default `wgpu` renderer (Vulkan on this Linux box).
- `BENCH_ANIM=0`: static/event-driven (no periodic repaint timer).
- `BENCH_ANIM=1` (default): 60 Hz timer (16.667 ms), continuous repaint.
- Prints `FIRST_RENDER_US <microseconds>` once on the first render, then flushes.

Build and run from the egui repo root:

```bash
cargo build --release -p egui_random_bench
BENCH_ANIM=1 ./target/release/egui_random_bench
BENCH_ANIM=0 ./target/release/egui_random_bench
```
