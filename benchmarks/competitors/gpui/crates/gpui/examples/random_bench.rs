#![cfg_attr(target_family = "wasm", no_main)]

//! Deterministic random dashboard benchmark scene for GPUI (v6 optimized).
//!
//! Mirrors `examples/random_bench` in BamboUI: same seed, same 25 static cards,
//! same palette, same 32-bar live footer (bar heights + both frame texts change
//! per tick) and same window size. The root renders the static cards once; the
//! frame pill, live frame readout and 32 bars are child entities updated by the
//! 60 Hz timer without calling cx.notify() on the root. BENCH_ANIM=0 runs
//! static; BENCH_ANIM=1 (default) animates.

use std::io::Write as _;
use std::time::{Duration, Instant};

use gpui::{
    App, Bounds, Context, Div, Entity, FontWeight, QuitMode, Render, TaskExt as _, TitlebarOptions,
    WeakEntity, Window, WindowBounds, WindowOptions, div, prelude::*, px, relative, rgb, size,
};
use gpui_platform::application;

const CARDS: usize = 25;
const BARS: usize = 32;
const PALETTE: [u32; 8] = [
    0x60A5FA, 0xF472B6, 0x34D399, 0xFBBF24, 0xA78BFA, 0xFB7185, 0x22D3EE, 0xFB923C,
];

#[derive(Clone, Copy)]
struct CardData {
    value: u32,
    progress: u32,
    accent: usize,
    #[allow(dead_code)]
    code: u32,
}

fn next_rand(state: &mut u32) -> u32 {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    *state
}

fn generate_cards() -> [CardData; CARDS] {
    let mut state: u32 = 0x5EED_1234;
    std::array::from_fn(|_| CardData {
        value: next_rand(&mut state) % 1000,
        progress: next_rand(&mut state) % 101,
        accent: (next_rand(&mut state) % 8) as usize,
        code: next_rand(&mut state) % 9000 + 1000,
    })
}

struct FramePill {
    frame: u64,
}

impl Render for FramePill {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        div()
            .flex()
            .items_center()
            .h(px(30.0))
            .px(px(12.0))
            .rounded(px(9.0))
            .bg(rgb(0x121B26))
            .border_1()
            .border_color(rgb(0x243446))
            .child(
                div()
                    .text_size(px(12.0))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(rgb(0x9FB3C8))
                    .child(format!("FRAME {:04}", self.frame)),
            )
    }
}

struct LiveFrame {
    frame: u64,
}

impl Render for LiveFrame {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        div()
            .text_size(px(11.0))
            .text_color(rgb(0xD7E3EF))
            .child(format!("frame {:04}", self.frame))
    }
}

struct Bars {
    frame: u64,
}

impl Render for Bars {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        let frame = self.frame;
        let bars = (0..BARS).map(|i| {
            let h = 8.0 + (((i * 17 + frame as usize * 7) % 37) as f32);
            div()
                .flex_1()
                .h(px(h))
                .rounded(px(3.0))
                .bg(rgb(PALETTE[i % PALETTE.len()]))
        });
        div()
            .flex()
            .items_end()
            .gap(px(3.0))
            .flex_1()
            .h(px(46.0))
            .overflow_hidden()
            .children(bars)
    }
}

struct RandomBench {
    cards: [CardData; CARDS],
    pill: Entity<FramePill>,
    live_frame: Entity<LiveFrame>,
    bars: Entity<Bars>,
    started: Instant,
    printed_first_render: bool,
}

impl RandomBench {
    fn new(cx: &mut Context<Self>, started: Instant) -> Self {
        let animate = std::env::var("BENCH_ANIM").map(|v| v != "0").unwrap_or(true);
        let log_fps = std::env::var("BENCH_FPS")
            .map(|v| v != "0")
            .unwrap_or(false);
        let cards = generate_cards();
        let pill = cx.new(|_| FramePill { frame: 0 });
        let live_frame = cx.new(|_| LiveFrame { frame: 0 });
        let bars = cx.new(|_| Bars { frame: 0 });
        if animate {
            let pill_weak = pill.downgrade();
            let live_weak = live_frame.downgrade();
            let bars_weak: WeakEntity<Bars> = bars.downgrade();
            cx.spawn(async move |this, cx| {
                let mut frame: u64 = 0;
                let mut fps_frames: u64 = 0;
                let mut fps_start = Instant::now();
                loop {
                    cx.background_executor()
                        .timer(Duration::from_micros(16_667))
                        .await;
                    if this.update(cx, |_, _| ()).is_err() {
                        break;
                    }
                    frame = frame.wrapping_add(1);
                    if pill_weak
                        .update(cx, |pill, cx| {
                            pill.frame = frame;
                            cx.notify();
                        })
                        .is_err()
                        || live_weak
                            .update(cx, |live, cx| {
                                live.frame = frame;
                                cx.notify();
                            })
                            .is_err()
                        || bars_weak
                            .update(cx, |bars, cx| {
                                bars.frame = frame;
                                cx.notify();
                            })
                            .is_err()
                    {
                        return;
                    }
                    if log_fps {
                        fps_frames += 1;
                        let elapsed = fps_start.elapsed();
                        if elapsed.as_millis() >= 1000 {
                            println!(
                                "BENCH_FPS {:.1}",
                                fps_frames as f64 * 1000.0 / elapsed.as_millis() as f64
                            );
                            let _ = std::io::stdout().flush();
                            fps_frames = 0;
                            fps_start = Instant::now();
                        }
                    }
                }
            })
            .detach();
        }
        Self {
            cards,
            pill,
            live_frame,
            bars,
            started,
            printed_first_render: false,
        }
    }

    fn card(index: usize, data: CardData) -> Div {
        let accent = rgb(PALETTE[data.accent % PALETTE.len()]);
        div()
            .flex()
            .flex_col()
            .justify_between()
            .flex_1()
            .h(px(100.0))
            .p(px(12.0))
            .rounded(px(12.0))
            .bg(rgb(0x111A24))
            .border_1()
            .border_color(rgb(0x1E2C3B))
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .text_size(px(11.0))
                    .font_weight(FontWeight::MEDIUM)
                    .text_color(rgb(0x8FA3B8))
                    .child(format!("Item {:02}", index + 1))
                    .child(div().size(px(8.0)).rounded_full().bg(accent)),
            )
            .child(
                div()
                    .text_size(px(24.0))
                    .font_weight(FontWeight::BOLD)
                    .text_color(rgb(0xE8F1FA))
                    .child(format!("{:03}", data.value)),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .w_full()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .flex_1()
                            .h(px(5.0))
                            .rounded_full()
                            .bg(rgb(0x1C2836))
                            .overflow_hidden()
                            .child(
                                div()
                                    .h_full()
                                    .w(relative(data.progress as f32 / 100.0))
                                    .rounded_full()
                                    .bg(accent),
                            ),
                    )
                    .child(
                        div()
                            .text_size(px(10.0))
                            .text_color(rgb(0x8FA3B8))
                            .child(format!("{:03}%", data.progress)),
                    ),
            )
    }
}

impl Render for RandomBench {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        if !self.printed_first_render {
            self.printed_first_render = true;
            println!("FIRST_RENDER_US {}", self.started.elapsed().as_micros());
            let _ = std::io::stdout().flush();
        }

        let rows = (0..5).map(|row| {
            let cards = (0..5).map(|col| {
                let index = row * 5 + col;
                Self::card(index, self.cards[index])
            });
            div().flex().gap(px(12.0)).w_full().children(cards)
        });

        div()
            .flex()
            .flex_col()
            .size_full()
            .p(px(24.0))
            .gap(px(14.0))
            .bg(rgb(0x0B1018))
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_between()
                    .h(px(46.0))
                    .w_full()
                    .child(
                        div()
                            .flex()
                            .flex_col()
                            .gap(px(2.0))
                            .child(
                                div()
                                    .text_size(px(24.0))
                                    .font_weight(FontWeight::BOLD)
                                    .text_color(rgb(0xF1F5F9))
                                    .child("Random UI Benchmark"),
                            )
                            .child(
                                div()
                                    .text_size(px(11.0))
                                    .text_color(rgb(0x7C8CA0))
                                    .child("seed 0x5EED1234 · 25 cards · 32 bars"),
                            ),
                    )
                    .child(self.pill.clone()),
            )
            .child(
                div()
                    .flex()
                    .flex_col()
                    .gap(px(12.0))
                    .w_full()
                    .children(rows),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(14.0))
                    .h(px(78.0))
                    .p(px(14.0))
                    .rounded(px(14.0))
                    .bg(rgb(0x111A24))
                    .border_1()
                    .border_color(rgb(0x1E2C3B))
                    .child(
                        div()
                            .flex()
                            .flex_col()
                            .gap(px(2.0))
                            .w(px(118.0))
                            .child(
                                div()
                                    .text_size(px(9.5))
                                    .font_weight(FontWeight::SEMIBOLD)
                                    .text_color(rgb(0x8FA3B8))
                                    .child("LIVE SIGNAL"),
                            )
                            .child(self.live_frame.clone()),
                    )
                    .child(self.bars.clone()),
            )
    }
}

fn main() {
    let started = Instant::now();
    application()
        .with_quit_mode(QuitMode::LastWindowClosed)
        .run(move |cx: &mut App| {
            let bounds = Bounds::centered(None, size(px(1080.0), px(760.0)), cx);
            cx.open_window(
                WindowOptions {
                    window_bounds: Some(WindowBounds::Windowed(bounds)),
                    titlebar: Some(TitlebarOptions {
                        title: Some("GPUI Random Benchmark".into()),
                        ..Default::default()
                    }),
                    app_id: Some("gpui-random-bench".to_string()),
                    ..Default::default()
                },
                move |_window, cx| cx.new(|cx| RandomBench::new(cx, started)),
            )
            .detach_and_log_err(cx);
            cx.activate(true);
        });
}

#[cfg(target_family = "wasm")]
#[wasm_bindgen::prelude::wasm_bindgen(start)]
pub fn start() {
    gpui_platform::web_init();
}
