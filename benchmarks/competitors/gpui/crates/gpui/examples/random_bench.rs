#![cfg_attr(target_family = "wasm", no_main)]

//! Deterministic random dashboard benchmark scene for GPUI.
//!
//! Mirrors `examples/random_bench` in BamboUI: same seed, same 25 cards,
//! same palette, same 32-bar live footer and same window size. Set
//! `BENCH_ANIM=0` for an idle/static run (no 60 Hz timer) or `BENCH_ANIM=1`
//! (default) for the animated run.

use std::io::Write as _;
use std::time::{Duration, Instant};

use gpui::{
    App, Bounds, Context, Div, FontWeight, QuitMode, Render, TaskExt as _, TitlebarOptions,
    Window, WindowBounds, WindowOptions, div, prelude::*, px, relative, rgb, size,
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

struct RandomBench {
    cards: [CardData; CARDS],
    frame: u64,
    started: Instant,
    printed_first_render: bool,
}

impl RandomBench {
    fn new(cx: &mut Context<Self>, started: Instant) -> Self {
        let animate = std::env::var("BENCH_ANIM").map(|v| v != "0").unwrap_or(true);
        if animate {
            cx.spawn(async move |this, cx| {
                loop {
                    cx.background_executor()
                        .timer(Duration::from_micros(16_667))
                        .await;
                    let updated = this.update(cx, |view, cx| {
                        view.frame = view.frame.wrapping_add(1);
                        cx.notify();
                    });
                    if updated.is_err() {
                        break;
                    }
                }
            })
            .detach();
        }
        Self {
            cards: generate_cards(),
            frame: 0,
            started,
            printed_first_render: false,
        }
    }

    fn card(index: usize, data: CardData) -> Div {
        let accent = rgb(PALETTE[data.accent]);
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

        let frame = self.frame;
        let rows = (0..5).map(|row| {
            let cards = (0..5).map(|col| {
                let index = row * 5 + col;
                Self::card(index, self.cards[index])
            });
            div()
                .flex()
                .gap(px(12.0))
                .w_full()
                .children(cards)
        });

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
                    .child(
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
                                    .child(format!("FRAME {frame:04}")),
                            ),
                    ),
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
                            .child(
                                div()
                                    .text_size(px(11.0))
                                    .text_color(rgb(0xD7E3EF))
                                    .child(format!("frame {frame:04}")),
                            ),
                    )
                    .child(
                        div()
                            .flex()
                            .items_end()
                            .gap(px(3.0))
                            .flex_1()
                            .h(px(46.0))
                            .overflow_hidden()
                            .children(bars),
                    ),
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
