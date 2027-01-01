# Blood benchmark snapshot (v7 extension, seventh framework)

Blood upstream: <https://github.com/anomalyco/blood> (MIT, pre-alpha).
Pinned release/commit: **v0.0.29** at
`e81cbcb1b714fe58b5f7105029795fb684385674` (2026-12-31).

This folder is the committed source snapshot of the two Blood benchmark apps
used in the v7 campaign extension:

- `examples/random_bench/{package.blood,main.blood}` — dashboard scene
  (`Blood Random Benchmark`), 25 cards + 32 live bars.
- `examples/deep_tree_bench/{package.blood,main.blood}` — deep-tree scene
  (`Blood Deep Tree Benchmark`), 12 levels, 255 internal containers, 32 leaves
  (383 logical elements), fixed weights/gaps.
- `LICENSE` — Blood upstream MIT license.

Both apps use `pkg/ui` (`ui.View<Msg>`, `ui.app.Runner`, `ui.Style`,
`ui.Box`, `ui.grid`, `sh.every` timers), print `FIRST_RENDER_US` on the first
frame, honor `BENCH_ANIM=0|1` (default 1 = 60 Hz) and `BENCH_FPS=1`.

## Build from a Blood checkout

1. Install Blood's toolchain (official installer
   `https://blood-lang.org/install.sh`, release v0.0.29) and unpack
   wgpu-native v29 (tested with `v29.0.1.1`, `wgpu-linux-x86_64-release.zip`)
   into e.g. `$HOME/.local/wgpu-native` with `include/webgpu/` and
   `lib/libwgpu_native.so`.
2. Create the Clang wrapper `$HOME/.local/wgpu-native/bin/wgpu-clang` exactly
   as documented in Blood's `pkg/ui/README.md`:
   ```sh
   #!/bin/sh
   prefix="$HOME/.local/wgpu-native"
   exec clang -DUI_LINUX_HAS_WGPU=1 -I"$prefix/include" -L"$prefix/lib" -Wl,-rpath,"$prefix/lib" "$@"
   ```
   Use Clang 19+ (the host has `/usr/bin/clang-19`).
   Export `BLOOD_CC="$HOME/.local/wgpu-native/bin/wgpu-clang"`.
3. Install the snapshot into the sibling checkout with
   `python3 benchmarks/competitors/install.py --framework blood --root ..`
   (copies both packages to `<blood>/pkg/bench_blood_random_bench` and
   `<blood>/pkg/bench_blood_deep_tree_bench`, which the upstream workspace
   `members: [..., "pkg/**"]` picks up without editing any tracked file).
4. Build Release binaries into the stable harness paths:
   ```sh
   cd ../blood
   BLOOD_CPU=generic BLOOD_CC="$HOME/.local/wgpu-native/bin/wgpu-clang" \
     blood build blood_random_bench.main -o build/bench/blood_random_bench
   BLOOD_CPU=generic BLOOD_CC="$HOME/.local/wgpu-native/bin/wgpu-clang" \
     blood build blood_deep_tree_bench.main -o build/bench/blood_deep_tree_bench
   ```
   Or run `benchmarks/competitors/blood/build.sh ../blood`.
5. Run the harness:
   ```sh
   python3 benchmarks/harness/bench_framework.py --framework blood --scene random \
     --framework-repo ../blood --display :1 --startup-runs 5 \
     --out benchmarks/results/2026-12-31_frameworks-v7/blood_random_results.json
   ```

### Host note (Intel Core i3-3240 / Ivy Bridge, no AVX2)

The prebuilt v0.0.29 compiler and `blood-dev` binaries are linked with
`x86-64-v3` requirements and fail with `CPU ISA level is lower than required`
on Ivy Bridge. They were run through QEMU user-mode
(`qemu-x86_64-static -cpu Haswell,-hle,-rtm`, host QEMU 8.2.2) only to compile;
the produced apps were compiled with `BLOOD_CPU=generic`, contain no AVX2,
and run natively. A small wrapper script named `blood` can call
`qemu-x86_64-static -cpu Haswell,-hle,-rtm /path/to/blood "$@"` and be passed
as `BLOOD=...`. The compiler is not part of this repository.

### Known limits / notes

- Pre-alpha language/APIs: the snapshot is pinned to v0.0.29 because Blood
  APIs change between releases.
- `pkg/ui` is Elm-style: `draw` redeclares the whole view every frame/tick;
  no documented fine-grained per-leaf binding API is exposed to apps. Both
  apps keep stable keys and fixed layout, and the random scene preformats all
  static card strings. Deep-tree leaf strings are precomputed and only the 4
  active leaves are rewritten per tick.
- `ui.Box` has no flex-grow weights; the deep-tree 5/6 split weights are
  resolved analytically for the fixed 1080×760 scene (no resize) so the same
  383 logical elements and geometry are laid out.
- Linux `pkg/ui` uses Vulkan + X11/Wayland with wgpu-native v29. The stock
  release reserves large blocks (128 MiB device / 64 MiB CPU visible) per
  Blood's own README; no memory-hint patch is applied.
