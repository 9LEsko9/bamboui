# Rune Random Benchmark

Deterministic dashboard scene used to compare Rune (anomalyco/rune) against
BamboUI, GPUI, egui, and iced. Mirrors `BamboUI/examples/random_bench` and the
other benchmark apps: same window, seed, 25 cards, palette, 32-bar live
footer, and `BENCH_ANIM` contract.

- Window: 1080x760, title `Rune Random Benchmark`.
- Backend: Rune's default GPU runtime on Linux (wgpu/Vulkan, with Rune's
  automatic retry for non-conformant Vulkan adapters). `CpuFirst::Off` is set
  explicitly so the first frame and rendering are GPU-direct, like the other
  frameworks, instead of starting on the CPU painter and handing over.
- `BENCH_ANIM=0`: static/event-driven (no `poll` timer).
- `BENCH_ANIM=1` (default): `poll` armed with `Tx::wake_after(16.667 ms)`.
- Prints `FIRST_RENDER_US <microseconds>` once on the first `view` commit,
  then flushes.

Build and run from the rune repo root:

```bash
cargo build --release -p rune_random_bench
BENCH_ANIM=1 ./target/release/rune_random_bench
BENCH_ANIM=0 ./target/release/rune_random_bench
```
