# Framework comparisons — 2026-12-31 (v7)

Six-framework identical-scene comparison with **BamboUI, egui, iced, Rune,
GPUI and Freya** after the startup P0/P1 optimizations (CPU-first first frame,
lazy IME/pipelines, loader trimming and the updated startup measurement).
The earlier [`2026-12-31_frameworks-v6-ventaja`](../2026-12-31_frameworks-v6-ventaja/README.md)
archive is kept untouched. The startup optimization A/B evidence is in
[`2026-12-31_startup-p0-p1`](../2026-12-31_startup-p0-p1/README.md).

## Environment and method

- Linux X11 (`DISPLAY=:1`), Intel Core i3-3240, Intel HD Graphics 2500
  (Mesa 25.2.8 / Vulkan), 15 GiB RAM. Same host/display as v6.
- Release builds for every app. BamboUI commit `f79cbc6`; competitor commits
  are pinned in [manifest.json](manifest.json).
- Scenes: `random_bench` (25 static cards + 32 live bars + both frame labels)
  and `deep_tree_bench` (12-level recursive tree, 255 internal containers,
  32 leaves, fixed gaps/weights, 4 active leaf texts, 32 progress fills and
  pill).
- Per framework and scene: 5 startup runs, two idle runs, two animated runs
  and a 12-sample animated CPU trace.
- Startup now reports two distinct milestones:
  - `mapped`: X11 window mapped (`spawn_to_mapped_ms`);
  - `first content`: first non-blank frame with real scene content captured
    from the mapped window (`spawn_to_first_content_ms`). Uniform/blank/white
    or black windows do not count.
- The harness polls X11 with `_NET_CLIENT_LIST` instead of walking the whole
  window tree, so absolute startup timings are **not directly comparable**
  with the older v6 JSONs (both BamboUI and competitors benefit from the
  measurement fix). Use the `startup-p0-p1` paired A/B for the code-only
  before/after difference.
- BamboUI values below are medians across the five pair runs per scene
  (sequential pair runs); competitor values are medians across their five
  startup runs, two idle/animated runs and paired samples.

## Results

Machine-readable [summary.json](summary.json), generated
[summary.md](summary.md), [manifest.json](manifest.json), and raw per-pair
JSON files.

### Startup (median ms)

| Framework | Random mapped | Random first content | Deep mapped | Deep first content |
| --- | ---: | ---: | ---: | ---: |
| **BamboUI** | 105.3 | **113.8** | 107.5 | **116.0** |
| GPUI | 347.6 | 355.3 | 349.4 | 357.5 |
| egui | 204.7 | 215.7 | 204.3 | 212.4 |
| iced | 147.0 | 153.4 | 405.0 | 413.0 |
| Rune | **93.7** | 159.2 | **98.1** | 139.9 |
| Freya | 255.1 | 264.2 | 254.4 | 260.8 |

Rune maps its X11 window earlier, but the window stays blank until the first
content arrives; on first real content BamboUI leads both scenes. App-reported
`FIRST_RENDER_US` medians (random / deep, ms): BamboUI 31.8 / 32.0,
GPUI 323.8 / 325.5, egui 133.4 / 112.6, iced 146.3 / 143.7, Rune 75.1 / 78.4,
Freya 261.5 / 256.7.

### Animated CPU (median % of one core)

| Framework | Random | Deep |
| --- | ---: | ---: |
| BamboUI | 10.4 | 9.0 |
| GPUI | 19.4 | 66.9 |
| egui | 11.3 | 20.4 |
| iced | 10.1 | 12.8 |
| Rune | 29.0 | 52.0 |
| Freya | 26.8 | 21.1 |

### Memory and threads (median)

| Framework | Idle RSS random/deep MiB | Animated RSS random/deep MiB | Animated PSS random/deep MiB | Animated threads random/deep |
| --- | ---: | ---: | ---: | ---: |
| **BamboUI** | 24.9 / 25.3 | **28.8 / 32.2** | **21.0 / 24.3** | 7 / 6.5 |
| GPUI | 166.4 / 166.6 | 166.2 / 166.6 | 156.8 / 157.2 | 14 / 14 |
| egui | 137.7 / 138.0 | 138.2 / 138.9 | 122.5 / 123.8 | 10 / 10 |
| iced | 127.3 / 126.5 | 127.2 / 126.4 | 118.0 / 117.2 | 12 / 12 |
| Rune | 47.6 / 47.6 | 48.6 / 48.1 | 40.5 / 40.0 | 12 / 12 |
| Freya | 138.1 / 136.0 | 138.4 / 136.7 | 121.5 / 120.3 | 9 / 9 |

- Idle CPU is ~0.0–0.4% for every app.
- `libbamboo.so` is 27.2 MB (26.7 MiB executable+library combined) versus
  34.6 MB in the v6 archive; the loader no longer requires OpenSSL, ICU or
  GIO/GLib for the benchmark app.
- Rune's binary is 34.8 MB; GPUI's app directory is ~163 MB, and the other
  framework sizes are recorded in the raw JSON manifests.
- PSS splits shared pages between processes and is sensitive to system
  shared-page accounting; compare RSS and CPU across runs more strongly.
- Absolute timings are tied to this machine and X11 session; compare columns
  from the same run only.
