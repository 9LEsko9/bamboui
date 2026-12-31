//! Deterministic random dashboard benchmark scene for Rune (anomalyco/rune).
//!
//! Mirrors `BamboUI/examples/random_bench`, GPUI's
//! `crates/gpui/examples/random_bench.rs`, `egui/examples/random_bench` and
//! `iced/examples/random_bench`: same seed, 25 cards, palette, 32-bar live
//! footer, window size, and `BENCH_ANIM` contract.
//!
//! `BENCH_ANIM=0` runs without a poll timer (event-driven); `BENCH_ANIM=1`
//! (default) arms `poll` at 16.667 ms with `Tx::wake_after`.

#![forbid(unsafe_code)]

use std::io::Write as _;
use std::sync::OnceLock;
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::{Duration, Instant};

use rune::{App, AppSpec, Color, CpuFirst, Cx, El, TextStyle, Tx, col, el, row, text};

const CARDS: usize = 25;
const BARS: usize = 32;
const PALETTE: [u32; 8] = [
    0x60A5FA, 0xF472B6, 0x34D399, 0xFBBF24, 0xA78BFA, 0xFB7185, 0x22D3EE, 0xFB923C,
];

static START: OnceLock<Instant> = OnceLock::new();
static PRINTED_FIRST_RENDER: AtomicBool = AtomicBool::new(false);

#[derive(Clone, Copy)]
struct CardData {
    value: u32,
    progress: u32,
    accent: usize,
    #[allow(dead_code)]
    code: u32,
}

#[derive(Clone, Copy)]
struct Colors {
    bg: Color,
    surface: Color,
    surface_alt: Color,
    border: Color,
    fg: Color,
    muted: Color,
    title: Color,
    subtitle: Color,
    pill_bg: Color,
    pill_border: Color,
    pill_fg: Color,
    footer_fg: Color,
}

impl Colors {
    fn new() -> Self {
        Self {
            bg: Color::srgb(0x0B1018),
            surface: Color::srgb(0x111A24),
            surface_alt: Color::srgb(0x1C2836),
            border: Color::srgb(0x1E2C3B),
            fg: Color::srgb(0xE8F1FA),
            muted: Color::srgb(0x8FA3B8),
            title: Color::srgb(0xF1F5F9),
            subtitle: Color::srgb(0x7C8CA0),
            pill_bg: Color::srgb(0x121B26),
            pill_border: Color::srgb(0x243446),
            pill_fg: Color::srgb(0x9FB3C8),
            footer_fg: Color::srgb(0xD7E3EF),
        }
    }
}

struct State {
    cards: [CardData; CARDS],
    palette: [Color; 8],
    colors: Colors,
    frame: u64,
    animate: bool,
    next_tick: f64,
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

fn init() -> State {
    let animate = animate_enabled();
    let mut seed: u32 = 0x5EED_1234;
    let cards = std::array::from_fn(|_| CardData {
        value: next_rand(&mut seed) % 1000,
        progress: next_rand(&mut seed) % 101,
        accent: (next_rand(&mut seed) % 8) as usize,
        code: next_rand(&mut seed) % 9000 + 1000,
    });
    let palette = std::array::from_fn(|i| Color::srgb(PALETTE[i]));
    State {
        cards,
        palette,
        colors: Colors::new(),
        frame: 0,
        animate,
        next_tick: 0.0,
    }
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
    let mut next = s.next_tick + STEP;
    if next <= t {
        next = t + STEP;
    }
    s.next_tick = next;
    tx.wake_after(Duration::from_secs_f64((s.next_tick - t).max(0.0)));
    true
}

fn text_style(size: f32, weight: f32) -> TextStyle {
    TextStyle::new(size, weight)
}

fn make_card(index: usize, data: CardData, palette: &[Color; 8], c: Colors) -> El {
    let accent = palette[data.accent % palette.len()];
    let top = row()
        .w_full()
        .items_center()
        .justify_between()
        .child(
            text(format!("Item {:02}", index + 1))
                .font(text_style(11.0, 500.0))
                .color(c.muted),
        )
        .child(el().size(8.0, 8.0).radius(4.0).fill(accent));

    let value = text(format!("{:03}", data.value))
        .font(text_style(24.0, 700.0))
        .color(c.fg);

    let track = row()
        .grow(1.0)
        .h(5.0)
        .radius(2.5)
        .fill(c.surface_alt)
        .clip_rounded(2.5)
        .child(
            el()
                .h_full()
                .w_frac(data.progress as f32 / 100.0)
                .radius(2.5)
                .fill(accent),
        );
    let progress = text(format!("{:03}%", data.progress))
        .font(text_style(10.0, 400.0))
        .color(c.muted);
    let bottom = row()
        .w_full()
        .items_center()
        .gap(8.0)
        .child(track)
        .child(progress);

    col()
        .grow(1.0)
        .h(100.0)
        .padding(12.0)
        .radius(12.0)
        .fill(c.surface)
        .border(1.0, c.border)
        .justify_between()
        .child(top)
        .child(value)
        .child(bottom)
}

fn view(s: &State, _: &mut Cx<State>) -> El {
    if !PRINTED_FIRST_RENDER.swap(true, Ordering::Relaxed) {
        let elapsed = START.get().map_or(0, |start| start.elapsed().as_micros());
        println!("FIRST_RENDER_US {elapsed}");
        let _ = std::io::stdout().flush();
    }

    let c = s.colors;
    let frame = s.frame;

    let header = row()
        .w_full()
        .h(46.0)
        .items_center()
        .justify_between()
        .child(
            col()
                .gap(2.0)
                .child(
                    text("Random UI Benchmark")
                        .font(text_style(24.0, 700.0))
                        .color(c.title),
                )
                .child(
                    text("seed 0x5EED1234 · 25 cards · 32 bars")
                        .font(text_style(11.0, 400.0))
                        .color(c.subtitle),
                ),
        )
        .child(
            row()
                .h(30.0)
                .px(12.0)
                .items_center()
                .radius(9.0)
                .fill(c.pill_bg)
                .border(1.0, c.pill_border)
                .child(
                    text(format!("FRAME {frame:04}"))
                        .font(text_style(12.0, 600.0))
                        .color(c.pill_fg),
                ),
        );

    let mut grid = col().w_full().gap(12.0);
    for row_index in 0..5 {
        let mut line = row().w_full().gap(12.0);
        for col_index in 0..5 {
            let index = row_index * 5 + col_index;
            line = line.child(make_card(index, s.cards[index], &s.palette, c));
        }
        grid = grid.child(line);
    }

    let left = col()
        .w(118.0)
        .gap(2.0)
        .child(
            text("LIVE SIGNAL")
                .font(text_style(9.5, 600.0))
                .color(c.muted),
        )
        .child(
            text(format!("frame {frame:04}"))
                .font(text_style(11.0, 400.0))
                .color(c.footer_fg),
        );

    let mut bars = row().grow(1.0).h(46.0).items_end().gap(3.0);
    for i in 0..BARS {
        let height = 8.0 + ((i * 17 + frame as usize * 7) % 37) as f32;
        bars = bars.child(
            el()
                .grow(1.0)
                .h(height)
                .radius(3.0)
                .fill(s.palette[i % s.palette.len()]),
        );
    }

    let footer = row()
        .w_full()
        .h(78.0)
        .padding(14.0)
        .items_center()
        .gap(14.0)
        .radius(14.0)
        .fill(c.surface)
        .border(1.0, c.border)
        .child(left)
        .child(bars);

    col()
        .w_full()
        .h_full()
        .padding(24.0)
        .gap(14.0)
        .fill(c.bg)
        .child(header)
        .child(grid)
        .child(footer)
}

fn main() {
    let _ = START.set(Instant::now());
    let animate = animate_enabled();
    let spec = AppSpec {
        poll: animate.then_some(poll as fn(&mut State, f64, &mut Tx) -> bool),
        ..AppSpec::new("Rune Random Benchmark", (1080.0, 760.0), init, view)
    };
    App::new(spec).cpu_first(CpuFirst::Off).run();
}
