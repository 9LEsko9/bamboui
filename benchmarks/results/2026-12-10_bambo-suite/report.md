# BamboUI benchmark results

_2026-12-10T02:59:23 · Intel(R) Core(TM) i3-3240 CPU @ 3.40GHz_

## startup

### empty

    {"runs": 5, "total_ms": 215.77, "total_p95_ms": 267.26, "build_ms": 0.04, "layout_ms": 0.02, "draw_ms": 8.22, "nodes": 2, "peak_rss_kb": 155392}

### cards

    {"runs": 5, "total_ms": 232.05, "total_p95_ms": 260.25, "build_ms": 12.64, "layout_ms": 22.97, "draw_ms": 25.46, "nodes": 1002, "peak_rss_kb": 162208}

### text

    {"runs": 5, "total_ms": 225.54, "total_p95_ms": 237.21, "build_ms": 5.46, "layout_ms": 5.8, "draw_ms": 25.13, "nodes": 202, "peak_rss_kb": 159196}

### rows

    {"runs": 5, "total_ms": 235.02, "total_p95_ms": 236.56, "build_ms": 8.5, "layout_ms": 20.8, "draw_ms": 25.04, "nodes": 802, "peak_rss_kb": 161360}

### editor

    {"runs": 5, "total_ms": 233.45, "total_p95_ms": 239.07, "build_ms": 5.49, "layout_ms": 13.49, "draw_ms": 24.88, "nodes": 430, "peak_rss_kb": 160192}

### mixed

    {"runs": 5, "total_ms": 234.47, "total_p95_ms": 240.12, "build_ms": 1.34, "layout_ms": 11.03, "draw_ms": 26.56, "nodes": 166, "peak_rss_kb": 158908}

### modal

    {"runs": 5, "total_ms": 236.65, "total_p95_ms": 243.39, "build_ms": 1.08, "layout_ms": 12.53, "draw_ms": 28.14, "nodes": 170, "peak_rss_kb": 159152}

### blur

    {"runs": 5, "total_ms": 232.61, "total_p95_ms": 239.89, "build_ms": 1.89, "layout_ms": 11.97, "draw_ms": 29.77, "nodes": 168, "peak_rss_kb": 159168}

## frame

### mixed

    {"n": 996, "p50": 4.952, "p95": 11.918, "p99": 12.598, "max": 114.839, "mean": 6.111, "overruns": 3, "overrun_pct": 0.3, "build_ms": {"n": 996, "p50": 0.342, "p95": 0.549, "p99": 0.605, "max": 1.39, "mean": 0.366, "overruns": 0, "overrun_pct": 0.0}, "layout_ms": {"n": 996, "p50": 0.231, "p95": 0.388, "p99": 0.47, "max": 0.631, "mean": 0.253, "overruns": 0, "overrun_pct": 0.0}, "paint_ms": {"n": 996, "p50": 0.4, "p95": 0.636, "p99": 0.707, "max": 2.71, "mean": 0.428, "overruns": 0, "overrun_pct": 0.0}, "present_ms": {"n": 996, "p50": 0.078, "p95": 0.116, "p99": 0.14, "max": 0.746, "mean": 0.083, "overruns": 0, "overrun_pct": 0.0}, "overruns_120": 239, "rss_kb": 159128, "nodes": 166, "draws": 5}

### modal

    {"n": 689, "p50": 8.775, "p95": 16.01, "p99": 18.283, "max": 104.843, "mean": 8.857, "overruns": 10, "overrun_pct": 1.5, "build_ms": {"n": 689, "p50": 0.378, "p95": 0.55, "p99": 0.632, "max": 0.713, "mean": 0.398, "overruns": 0, "overrun_pct": 0.0}, "layout_ms": {"n": 689, "p50": 0.336, "p95": 0.494, "p99": 0.664, "max": 0.797, "mean": 0.358, "overruns": 0, "overrun_pct": 0.0}, "paint_ms": {"n": 689, "p50": 0.527, "p95": 0.74, "p99": 0.896, "max": 3.856, "mean": 0.557, "overruns": 0, "overrun_pct": 0.0}, "present_ms": {"n": 689, "p50": 0.101, "p95": 0.142, "p99": 0.186, "max": 0.435, "mean": 0.105, "overruns": 0, "overrun_pct": 0.0}, "overruns_120": 353, "rss_kb": 159420, "nodes": 170, "draws": 7}

### blur

    {"n": 619, "p50": 11.254, "p95": 16.673, "p99": 22.544, "max": 92.454, "mean": 9.811, "overruns": 32, "overrun_pct": 5.2, "build_ms": {"n": 619, "p50": 0.342, "p95": 0.503, "p99": 0.611, "max": 0.665, "mean": 0.358, "overruns": 0, "overrun_pct": 0.0}, "layout_ms": {"n": 619, "p50": 0.234, "p95": 0.324, "p99": 0.46, "max": 0.535, "mean": 0.247, "overruns": 0, "overrun_pct": 0.0}, "paint_ms": {"n": 619, "p50": 0.409, "p95": 0.559, "p99": 0.7, "max": 2.997, "mean": 0.427, "overruns": 0, "overrun_pct": 0.0}, "present_ms": {"n": 619, "p50": 0.08, "p95": 0.115, "p99": 0.145, "max": 0.229, "mean": 0.084, "overruns": 0, "overrun_pct": 0.0}, "overruns_120": 356, "rss_kb": 159468, "nodes": 168, "draws": 7}

### rows

    {"n": 690, "p50": 8.47, "p95": 10.388, "p99": 12.362, "max": 107.135, "mean": 8.839, "overruns": 1, "overrun_pct": 0.1, "build_ms": {"n": 690, "p50": 3.044, "p95": 3.905, "p99": 4.894, "max": 5.477, "mean": 3.164, "overruns": 0, "overrun_pct": 0.0}, "layout_ms": {"n": 690, "p50": 3.344, "p95": 4.463, "p99": 5.278, "max": 6.929, "mean": 3.432, "overruns": 0, "overrun_pct": 0.0}, "paint_ms": {"n": 690, "p50": 0.115, "p95": 0.187, "p99": 0.207, "max": 1.01, "mean": 0.125, "overruns": 0, "overrun_pct": 0.0}, "present_ms": {"n": 690, "p50": 0.082, "p95": 0.111, "p99": 0.128, "max": 0.431, "mean": 0.087, "overruns": 0, "overrun_pct": 0.0}, "overruns_120": 425, "rss_kb": 167476, "nodes": 2002, "draws": 3}

### cards

    {"n": 409, "p50": 14.379, "p95": 16.475, "p99": 20.147, "max": 131.951, "mean": 14.957, "overruns": 17, "overrun_pct": 4.2, "build_ms": {"n": 409, "p50": 4.573, "p95": 6.276, "p99": 7.142, "max": 8.156, "mean": 4.762, "overruns": 0, "overrun_pct": 0.0}, "layout_ms": {"n": 409, "p50": 4.296, "p95": 5.652, "p99": 6.47, "max": 7.68, "mean": 4.4, "overruns": 0, "overrun_pct": 0.0}, "paint_ms": {"n": 409, "p50": 3.056, "p95": 4.045, "p99": 4.889, "max": 13.705, "mean": 3.169, "overruns": 0, "overrun_pct": 0.0}, "present_ms": {"n": 409, "p50": 0.087, "p95": 0.114, "p99": 0.134, "max": 0.348, "mean": 0.091, "overruns": 0, "overrun_pct": 0.0}, "overruns_120": 409, "rss_kb": 172100, "nodes": 2502, "draws": 2}

### text

    {"n": 1865, "p50": 2.885, "p95": 4.496, "p99": 5.843, "max": 79.755, "mean": 3.213, "overruns": 2, "overrun_pct": 0.1, "build_ms": {"n": 1865, "p50": 0.919, "p95": 1.424, "p99": 1.511, "max": 1.682, "mean": 0.966, "overruns": 0, "overrun_pct": 0.0}, "layout_ms": {"n": 1865, "p50": 0.484, "p95": 0.815, "p99": 0.908, "max": 1.068, "mean": 0.521, "overruns": 0, "overrun_pct": 0.0}, "paint_ms": {"n": 1865, "p50": 0.502, "p95": 0.728, "p99": 0.779, "max": 2.34, "mean": 0.532, "overruns": 0, "overrun_pct": 0.0}, "present_ms": {"n": 1865, "p50": 0.076, "p95": 0.11, "p99": 0.129, "max": 0.704, "mean": 0.082, "overruns": 0, "overrun_pct": 0.0}, "overruns_120": 8, "rss_kb": 159224, "nodes": 202, "draws": 2}

## hover

### geometry

    {"X": 367, "Y": 247, "WIDTH": 1280, "HEIGHT": 800}

### frames

    202

### hover_events

    201

### hover

    {"n": 201, "p50": 1.09, "p95": 1.392, "p99": 2.181, "max": 14.863, "mean": 1.184, "overruns": 0, "overrun_pct": 0.0}

### move_to_present

    {"n": 201, "p50": 150.441, "p95": 155.261, "p99": 155.978, "max": 156.302, "mean": 132.461, "overruns": 196, "overrun_pct": 97.5}

## memory

### empty

    {"rss_kb": 155552, "pss_kb": 143243, "uss_kb": 140024, "rss_anon_kb": 31160, "peak_kb": 155552, "swap_kb": 0, "nodes": 2}

### cards

    {"rss_kb": 162644, "pss_kb": 149750, "uss_kb": 146000, "rss_anon_kb": 36020, "peak_kb": 162644, "swap_kb": 0, "nodes": 1002}

### text

    {"rss_kb": 159400, "pss_kb": 146558, "uss_kb": 142812, "rss_anon_kb": 32728, "peak_kb": 159400, "swap_kb": 0, "nodes": 202}

### rows

    {"rss_kb": 161632, "pss_kb": 148773, "uss_kb": 145028, "rss_anon_kb": 35012, "peak_kb": 161632, "swap_kb": 0, "nodes": 802}

### editor

    {"rss_kb": 160396, "pss_kb": 147535, "uss_kb": 143812, "rss_anon_kb": 33744, "peak_kb": 160396, "swap_kb": 0, "nodes": 430}

### mixed

    {"rss_kb": 158940, "pss_kb": 146067, "uss_kb": 142336, "rss_anon_kb": 32428, "peak_kb": 158940, "swap_kb": 0, "nodes": 166}

## idle

### seconds

    15.0

### frames

    0

### frames_per_sec

    0.0

### cpu_pct

    0.13

### rss_kb

    158924

### rss_delta_kb

    0

### pss_kb

    146073

## leak

### seconds

    58.1

### samples

    [{"t": 0.0, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 2.01, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 4.01, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 6.02, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 8.02, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 10.03, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 12.03, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 14.04, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 16.04, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 18.05, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 20.05, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 22.05, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 24.06, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 26.06, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 28.07, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 30.07, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 32.08, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 34.08, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 36.09, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 38.09, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 40.1, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 42.1, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 44.11, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 46.11, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 48.12, "rss_kb": 159156, "pss_kb": 146294, "anon_kb": 32472}, {"t": 50.12, "rss_kb": 159160, "pss_kb": 146298, "anon_kb": 32476}, {"t": 52.13, "rss_kb": 159160, "pss_kb": 146298, "anon_kb": 32476}, {"t": 54.13, "rss_kb": 159160, "pss_kb": 146298, "anon_kb": 32476}, {"t": 56.14, "rss_kb": 159160, "pss_kb": 146298, "anon_kb": 32476}, {"t": 58.14, "rss_kb": 159160, "pss_kb": 146298, "anon_kb": 32476}]

### slope_kb_per_min

    3.33

### delta_kb

    4

## scaling

    [{"scene": "cards", "count": 100, "nodes": 502, "p50_ms": 3.987, "p95_ms": 6.203, "rss_kb": 160432}, {"scene": "cards", "count": 500, "nodes": 2502, "p50_ms": 14.39, "p95_ms": 16.081, "rss_kb": 172200}, {"scene": "cards", "count": 2000, "nodes": 10002, "p50_ms": 59.003, "p95_ms": 62.053, "rss_kb": 259744}, {"scene": "rows", "count": 100, "nodes": 402, "p50_ms": 2.222, "p95_ms": 4.56, "rss_kb": 159512}, {"scene": "rows", "count": 1000, "nodes": 4002, "p50_ms": 17.449, "p95_ms": 21.002, "rss_kb": 174752}, {"scene": "rows", "count": 3000, "nodes": 12002, "p50_ms": 57.984, "p95_ms": 70.421, "rss_kb": 252368}, {"scene": "text", "count": 100, "nodes": 102, "p50_ms": 2.96, "p95_ms": 5.561, "rss_kb": 158812}, {"scene": "text", "count": 500, "nodes": 502, "p50_ms": 5.485, "p95_ms": 8.447, "rss_kb": 160432}, {"scene": "text", "count": 2000, "nodes": 2002, "p50_ms": 22.982, "p95_ms": 36.497, "rss_kb": 168056}]

## gpu

### empty

    {"draw_calls": 1, "rects": 1, "glyphs": 0, "images": 0, "gpu_bytes_uploaded": 0, "gpu_textures": 1, "gpu_pipelines": 4, "gpu_shader_modules": 4, "paint_ms": 0.01, "upload_ms": 0.0, "present_ms": 0.35}

### cards

    {"draw_calls": 2, "rects": 42, "glyphs": 1358, "images": 0, "gpu_bytes_uploaded": 27648, "gpu_textures": 1, "gpu_pipelines": 4, "gpu_shader_modules": 4, "paint_ms": 1.28, "upload_ms": 15.62, "present_ms": 0.36}

### text

    {"draw_calls": 1, "rects": 0, "glyphs": 5412, "images": 0, "gpu_bytes_uploaded": 28160, "gpu_textures": 1, "gpu_pipelines": 4, "gpu_shader_modules": 4, "paint_ms": 1.8, "upload_ms": 19.22, "present_ms": 0.37}

### rows

    {"draw_calls": 2, "rects": 31, "glyphs": 252, "images": 0, "gpu_bytes_uploaded": 17920, "gpu_textures": 1, "gpu_pipelines": 4, "gpu_shader_modules": 4, "paint_ms": 1.04, "upload_ms": 18.95, "present_ms": 0.35}

### mixed

    {"draw_calls": 5, "rects": 20, "glyphs": 2967, "images": 0, "gpu_bytes_uploaded": 79872, "gpu_textures": 1, "gpu_pipelines": 4, "gpu_shader_modules": 4, "paint_ms": 2.37, "upload_ms": 20.89, "present_ms": 0.43}

### blur

    {"draw_calls": 7, "rects": 21, "glyphs": 3298, "images": 0, "gpu_bytes_uploaded": 86528, "gpu_textures": 1, "gpu_pipelines": 4, "gpu_shader_modules": 4, "paint_ms": 1.99, "upload_ms": 18.53, "present_ms": 0.28}

## build

### lib_bytes

    27304864

### lib_path

    "build/libbamboo.so"

### dynamic_deps

    129

### binary_bytes

    72352
