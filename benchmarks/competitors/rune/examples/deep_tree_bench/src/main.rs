//! Deterministic deep-tree benchmark scene for Rune (anomalyco/rune) — v6 optimized.
//!
//! Same scene as BamboUI, egui, iced, GPUI and Freya deep_tree_bench examples:
//! 1080x760 window, seed 0x5EED1234, a 12-level recursive flex tree with
//! 255 internal containers and 32 animated leaves (383 tree elements); fixed
//! gaps/weights. 4 leaf texts rotate per tick, all 32 progress bars advance and
//! the frame pill changes. Live values (`LiveText` + `Live<f32>`) are driven by
//! `poll` with `Tx::live_only()`, so `view()` is committed once and never
//! re-run per tick. BENCH_ANIM=0 runs event-driven; BENCH_ANIM=1 ticks 60 Hz.

#![forbid(unsafe_code)]

use std::io::Write as _;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Mutex, OnceLock};
use std::time::{Duration, Instant};

use rune::{App, AppSpec, Color, CpuFirst, Cx, El, Live, LiveText, TextStyle, Tx, col, el, region, row, text};

const DEPTH: usize = 12;
const SPLIT_LEVELS: usize = 5;
const LEAVES: usize = 1 << SPLIT_LEVELS;
const PALETTE: [u32; 8] = [
    0x60A5FA, 0xF472B6, 0x34D399, 0xFBBF24, 0xA78BFA, 0xFB7185, 0x22D3EE, 0xFB923C,
];

static START: OnceLock<Instant> = OnceLock::new();
static PRINTED_FIRST_RENDER: AtomicBool = AtomicBool::new(false);
static FPS: Mutex<Option<(u64, Instant)>> = Mutex::new(None);

#[derive(Clone, Copy)]
struct LeafData {
    value: u32,
    progress: u32,
    accent: usize,
}

#[derive(Clone, Copy)]
struct Colors {
    bg: Color,
    surface: Color,
    surface_alt: Color,
    border: Color,
    fg: Color,
    title: Color,
    subtitle: Color,
    pill_bg: Color,
    pill_border: Color,
    pill_fg: Color,
}

impl Colors {
    fn new() -> Self {
        Self {
            bg: Color::srgb(0x0B1018),
            surface: Color::srgb(0x111A24),
            surface_alt: Color::srgb(0x1C2836),
            border: Color::srgb(0x1E2C3B),
            fg: Color::srgb(0xE8F1FA),
            title: Color::srgb(0xF1F5F9),
            subtitle: Color::srgb(0x7C8CA0),
            pill_bg: Color::srgb(0x121B26),
            pill_border: Color::srgb(0x243446),
            pill_fg: Color::srgb(0x9FB3C8),
        }
    }
}

struct State {
    leaves: [LeafData; LEAVES],
    palette: [Color; 8],
    colors: Colors,
    frame: u64,
    animate: bool,
    log_fps: bool,
    next_tick: f64,
    live_leaf_text: [LiveText; LEAVES],
    live_progress: [Live<f32>; LEAVES],
    live_pill: LiveText,
}

fn next_rand(state: &mut u32) -> u32 {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    *state
}

fn animate_enabled() -> bool {
    std::env::var("BENCH_ANIM")
        .map(|value| value != "0")
        .unwrap_or(true)
}

fn advance_leaves(leaves: &mut [LeafData; LEAVES], frame: u64) {
    let active = (frame % 8) as usize;
    for (i, leaf) in leaves.iter_mut().enumerate() {
        if i % 8 == active {
            leaf.value = (leaf.value + 1 + (i % 7) as u32) % 1000;
        }
    }
}

fn progress_fraction(leaf: &LeafData, index: usize, frame: u64) -> f32 {
    (((leaf.progress as u64 + frame * (1 + index % 5) as u64) % 101) as f32) / 100.0
}

fn init() -> State {
    let animate = animate_enabled();
    let log_fps = std::env::var("BENCH_FPS")
        .map(|value| value != "0")
        .unwrap_or(false);
    let mut seed: u32 = 0x5EED_1234;
    let leaves = std::array::from_fn(|_| LeafData {
        value: next_rand(&mut seed) % 1000,
        progress: next_rand(&mut seed) % 101,
        accent: (next_rand(&mut seed) % 8) as usize,
    });
    let live_leaf_text =
        std::array::from_fn(|i| LiveText::new(format!("L{i:03} {:03}", leaves[i].value)));
    let live_progress =
        std::array::from_fn(|i| Live::new(progress_fraction(&leaves[i], i, 0)));
    let palette = std::array::from_fn(|i| Color::srgb(PALETTE[i]));
    State {
        leaves,
        palette,
        colors: Colors::new(),
        frame: 0,
        animate,
        log_fps,
        next_tick: 0.0,
        live_leaf_text,
        live_progress,
        live_pill: LiveText::new("FRAME 0000"),
    }
}

fn log_fps_tick(s: &State) {
    if !s.log_fps {
        return;
    }
    let Ok(mut guard) = FPS.lock() else {
        return;
    };
    let state = guard.get_or_insert_with(|| (0, Instant::now()));
    state.0 += 1;
    let elapsed = state.1.elapsed();
    if elapsed.as_millis() >= 1000 {
        println!(
            "BENCH_FPS {:.1}",
            state.0 as f64 * 1000.0 / elapsed.as_millis() as f64
        );
        let _ = std::io::stdout().flush();
        state.0 = 0;
        state.1 = Instant::now();
    }
}

fn publish_live(s: &mut State) {
    let frame = s.frame;
    let active = (frame % 8) as usize;
    for i in (active..LEAVES).step_by(8) {
        s.live_leaf_text[i].set(format!("L{i:03} {:03}", s.leaves[i].value));
    }
    for i in 0..LEAVES {
        s.live_progress[i].set(progress_fraction(&s.leaves[i], i, frame));
    }
    s.live_pill.set(format!("FRAME {frame:04}"));
}

fn poll(s: &mut State, t: f64, tx: &mut Tx) -> bool {
    if !s.animate {
        return false;
    }
    const STEP: f64 = 1.0 / 60.0;
    if s.next_tick <= 0.0 {
        s.next_tick = t + STEP;
        tx.wake_after(Duration::from_secs_f64(STEP));
        return false;
    }
    if t + 1e-9 < s.next_tick {
        tx.wake_after(Duration::from_secs_f64((s.next_tick - t).max(0.0)));
        return false;
    }
    s.frame = s.frame.wrapping_add(1);
    advance_leaves(&mut s.leaves, s.frame);
    publish_live(s);
    log_fps_tick(s);
    let mut next = s.next_tick + STEP;
    if next <= t {
        next = t + STEP;
    }
    s.next_tick = next;
    tx.wake_after(Duration::from_secs_f64((s.next_tick - t).max(0.0)));
    tx.live_only();
    false
}

fn text_style(size: f32, weight: f32) -> TextStyle {
    TextStyle::new(size, weight)
}

fn build_leaf(
    index: usize,
    accent: Color,
    palette: &[Color; 8],
    colors: Colors,
    parent_horizontal: bool,
    live_text: &LiveText,
    live_progress: &Live<f32>,
) -> El {
    let _ = palette;
    let track = row()
        .w_full()
        .h(3.0)
        .fill(colors.surface_alt)
        .child(
            el()
                .key(format!("deep-leaf-fill-{index}"))
                .w_full()
                .h_full()
                .origin(0.0, 0.5)
                .fill(accent)
                .live_w_frac(live_progress),
        );

    let leaf = col()
        .key(format!("deep-leaf-{index}"))
        .padding(1.0)
        .gap(1.0)
        .radius(4.0)
        .fill(colors.surface)
        .border(1.0, accent)
        .grow(1.0)
        .child(
            text(format!("L{index:03} 000"))
                .key(format!("deep-leaf-text-{index}"))
                .font(text_style(8.5, 700.0))
                .color(colors.fg)
                .live_text(live_text),
        )
        .child(track);
    if parent_horizontal {
        leaf.h_full()
    } else {
        leaf.w_full()
    }
}

fn build_node(
    depth: usize,
    leaf_index: &mut usize,
    s: &State,
    grow: f32,
    parent_horizontal: bool,
) -> El {
    let c = s.colors;
    if depth == DEPTH {
        let index = *leaf_index;
        *leaf_index += 1;
        let accent = s.palette[s.leaves[index].accent % s.palette.len()];
        return build_leaf(
            index,
            accent,
            &s.palette,
            c,
            parent_horizontal,
            &s.live_leaf_text[index],
            &s.live_progress[index],
        );
    }

    let horizontal = depth % 2 == 0;
    let gap = 2.0 + (depth % 3) as f32;
    let mut node = if horizontal { row() } else { col() };
    node = node.key(format!("deep-node-{depth}-{leaf_index}")).padding(1.0).gap(gap);
    if depth % 6 == 0 {
        node = node.radius(4.0).border(1.0, c.border);
    }

    if depth < SPLIT_LEVELS {
        let w0 = (5 + depth % 2) as f32;
        let w1 = (5 + (depth + 1) % 2) as f32;
        node = node
            .child(build_node(depth + 1, leaf_index, s, w0, horizontal))
            .child(build_node(depth + 1, leaf_index, s, w1, horizontal));
    } else {
        node = node.child(build_node(depth + 1, leaf_index, s, 1.0, horizontal));
    }

    if depth == 0 {
        node.w_full().grow(1.0)
    } else {
        let node = node.grow(grow);
        if parent_horizontal {
            node.h_full()
        } else {
            node.w_full()
        }
    }
}

fn view(s: &State, _: &mut Cx<State>) -> El {
    if !PRINTED_FIRST_RENDER.swap(true, Ordering::Relaxed) {
        let elapsed = START.get().map_or(0, |start| start.elapsed().as_micros());
        println!("FIRST_RENDER_US {elapsed}");
        let _ = std::io::stdout().flush();
    }

    let c = s.colors;
    let pill = row()
        .key("deep-pill")
        .h(26.0)
        .px(10.0)
        .items_center()
        .radius(8.0)
        .fill(c.pill_bg)
        .border(1.0, c.pill_border)
        .child(
            text("FRAME 0000")
                .key("deep-pill-text")
                .font(text_style(11.0, 600.0))
                .color(c.pill_fg)
                .live_text(&s.live_pill),
        );

    let header = region("deep-header", || {
        row()
            .w_full()
            .h(38.0)
            .items_center()
            .justify_between()
            .child(
                col()
                    .gap(1.0)
                    .child(
                        text("Deep Tree Benchmark")
                            .font(text_style(20.0, 700.0))
                            .color(c.title),
                    )
                    .child(
                        text("seed 0x5EED1234 · depth 12 · 383 nodes · 32 leaves")
                            .font(text_style(10.0, 400.0))
                            .color(c.subtitle),
                    ),
            )
            .child(pill)
    });

    let tree = region("deep-tree", || {
        let mut leaf_index = 0usize;
        build_node(0, &mut leaf_index, s, 1.0, false)
    });

    col()
        .w_full()
        .h_full()
        .padding(16.0)
        .gap(10.0)
        .fill(c.bg)
        .child(header)
        .child(tree)
}

fn main() {
    let _ = START.set(Instant::now());
    let animate = animate_enabled();
    let spec = AppSpec {
        poll: animate.then_some(poll as fn(&mut State, f64, &mut Tx) -> bool),
        ..AppSpec::new("Rune Deep Tree Benchmark", (1080.0, 760.0), init, view)
    };
    App::new(spec).cpu_first(CpuFirst::Off).run();
}
