#![cfg_attr(
    all(not(debug_assertions), target_os = "windows"),
    windows_subsystem = "windows"
)]

//! Deterministic random dashboard benchmark scene for Freya.
//!
//! Mirrors `examples/random_bench` in BamboUI and the other framework benchmark
//! apps: same seed, 25 cards, palette, 32-bar live footer, 1080x760 window and
//! BENCH_ANIM contract. Set BENCH_ANIM=0 for static; BENCH_ANIM=1 (default) ticks
//! at 60 Hz. Prints FIRST_RENDER_US once on the first paint callback.

use std::{
    env,
    sync::{
        atomic::{AtomicBool, Ordering},
        Mutex, OnceLock,
    },
    time::{Duration, Instant},
};

use async_io::Timer;
use freya::prelude::*;
use futures_lite::stream::StreamExt;

const BG: (u8, u8, u8) = (0x0B, 0x10, 0x18);
const SURFACE: (u8, u8, u8) = (0x11, 0x1A, 0x24);
const SURFACE_ALT: (u8, u8, u8) = (0x1C, 0x28, 0x36);
const BORDER: (u8, u8, u8) = (0x1E, 0x2C, 0x3B);
const FG: (u8, u8, u8) = (0xE8, 0xF1, 0xFA);
const TITLE: (u8, u8, u8) = (0xF1, 0xF5, 0xF9);
const SUBTITLE: (u8, u8, u8) = (0x7C, 0x8C, 0xA0);
const MUTED: (u8, u8, u8) = (0x8F, 0xA3, 0xB8);
const PILL_BG: (u8, u8, u8) = (0x12, 0x1B, 0x26);
const PILL_BORDER: (u8, u8, u8) = (0x24, 0x34, 0x46);
const PILL_FG: (u8, u8, u8) = (0x9F, 0xB3, 0xC8);
const PALETTE: [(u8, u8, u8); 8] = [
    (0x60, 0xA5, 0xFA),
    (0xF4, 0x72, 0xB6),
    (0x34, 0xD3, 0x99),
    (0xFB, 0xBF, 0x24),
    (0xA7, 0x8B, 0xFA),
    (0xFB, 0x71, 0x85),
    (0x22, 0xD3, 0xEE),
    (0xFB, 0x92, 0x3C),
];

static START: OnceLock<Instant> = OnceLock::new();
static FIRST_RENDER: AtomicBool = AtomicBool::new(false);
static FPS: OnceLock<Mutex<(u64, Instant)>> = OnceLock::new();

#[derive(Clone)]
struct CardData {
    value: u32,
    progress: u32,
    accent: usize,
    code: u32,
}

fn env_enabled(name: &str, default: bool) -> bool {
    match env::var(name) {
        Ok(v) => v != "0",
        Err(_) => default,
    }
}

fn next_rand(state: &mut u32) -> u32 {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    *state
}

fn cards() -> Vec<CardData> {
    static CARDS: OnceLock<Vec<CardData>> = OnceLock::new();
    CARDS
        .get_or_init(|| {
            let mut seed = 0x5EED_1234u32;
            (0..25)
                .map(|_| CardData {
                    value: next_rand(&mut seed) % 1000,
                    progress: next_rand(&mut seed) % 101,
                    accent: (next_rand(&mut seed) % 8) as usize,
                    code: next_rand(&mut seed) % 9000 + 1000,
                })
                .collect()
        })
        .clone()
}

fn log_render() {
    if !FIRST_RENDER.swap(true, Ordering::SeqCst) {
        let us = START.get_or_init(Instant::now).elapsed().as_micros();
        println!("FIRST_RENDER_US {us}");
    }
    if env_enabled("BENCH_FPS", false) {
        let state = FPS.get_or_init(|| Mutex::new((0, Instant::now())));
        if let Ok(mut s) = state.lock() {
            s.0 += 1;
            let elapsed = s.1.elapsed().as_secs_f64();
            if elapsed >= 1.0 {
                println!("BENCH_FPS {:.1}", s.0 as f64 / elapsed);
                s.0 = 0;
                s.1 = Instant::now();
            }
        }
    }
}

fn main() {
    let _ = START.get_or_init(Instant::now);
    launch(
        LaunchConfig::new().with_window(
            WindowConfig::new(app)
                .with_size(1080., 760.)
                .with_title("Freya Random Benchmark"),
        ),
    );
}

fn txt(text: impl Into<std::borrow::Cow<'static, str>>, size: f32, color: (u8, u8, u8), weight: FontWeight) -> Label {
    freya::prelude::label()
        .text(text)
        .font_size(size)
        .color(color)
        .font_weight(weight)
}

fn card(index: usize, data: &CardData) -> Element {
    let accent = PALETTE[data.accent % PALETTE.len()];
    rect()
        .width(Size::flex(1.))
        .height(Size::px(100.))
        .padding(12.)
        .corner_radius(12.)
        .background(SURFACE)
        .border(
            Border::new()
                .alignment(BorderAlignment::Inner)
                .fill(BORDER)
                .width(1.),
        )
        .direction(Direction::Vertical)
        .content(Content::Flex)
        .main_align(Alignment::space_between())
        .child(
            rect()
                .content(Content::Flex)
                .horizontal()
                .width(Size::fill())
                .main_align(Alignment::space_between())
                .cross_align(Alignment::Center)
                .child(txt(
                    format!("Item {:02}", index + 1),
                    11.,
                    MUTED,
                    FontWeight::MEDIUM,
                ))
                .child(
                    rect()
                        .width(Size::px(8.))
                        .height(Size::px(8.))
                        .corner_radius(99.)
                        .background(accent),
                ),
        )
        .child(txt(
            format!("{:03}", data.value),
            24.,
            FG,
            FontWeight::BOLD,
        ))
        .child(
            rect()
                .content(Content::Flex)
                .horizontal()
                .width(Size::fill())
                .cross_align(Alignment::Center)
                .spacing(8.)
                .child(
                    rect()
                        .content(Content::Flex)
                        .width(Size::flex(1.))
                        .height(Size::px(5.))
                        .corner_radius(99.)
                        .background(SURFACE_ALT)
                        .child(
                            rect()
                                .width(Size::percent(data.progress as f32))
                                .height(Size::fill())
                                .corner_radius(99.)
                                .background(accent),
                        ),
                )
                .child(txt(
                    format!("{:03}%", data.progress),
                    10.,
                    MUTED,
                    FontWeight::NORMAL,
                )),
        )
        .into()
}

fn app() -> impl IntoElement {
    let mut frame_state = use_state(|| 0u64);
    let frame = frame_state();
    let animate = env_enabled("BENCH_ANIM", true);

    use_hook(move || {
        if animate {
            spawn(async move {
                let mut interval = Timer::interval(Duration::from_nanos(16_666_667));
                loop {
                    interval.next().await;
                    frame_state.set(frame_state() + 1);
                }
            });
        }
    });

    let data = use_hook(cards);
    let callback = RenderCallback::new(|ctx| {
        log_render();
        ctx.set_color(BG);
    });

    let mut grid = rect()
        .direction(Direction::Vertical)
        .content(Content::Flex)
        .width(Size::fill())
        .spacing(12.);
    for row in 0..5 {
        let mut row_el = rect()
            .content(Content::Flex)
            .horizontal()
            .width(Size::fill())
            .height(Size::px(100.))
            .spacing(12.);
        for col in 0..5 {
            let index = row * 5 + col;
            row_el = row_el.child(card(index, &data[index]));
        }
        grid = grid.child(row_el);
    }

    let mut bars = rect()
        .content(Content::Flex)
        .horizontal()
        .width(Size::flex(1.))
        .height(Size::px(46.))
        .spacing(3.)
        .cross_align(Alignment::End);
    for i in 0..32usize {
        let h = 8.0 + ((i as u64 * 17 + frame * 7) % 37) as f32;
        bars = bars.child(
            rect()
                .width(Size::flex(1.))
                .height(Size::px(h))
                .corner_radius(3.)
                .background(PALETTE[i % PALETTE.len()]),
        );
    }

    let footer = rect()
        .content(Content::Flex)
        .horizontal()
        .width(Size::fill())
        .height(Size::px(78.))
        .padding(14.)
        .corner_radius(14.)
        .background(SURFACE)
        .border(
            Border::new()
                .alignment(BorderAlignment::Inner)
                .fill(BORDER)
                .width(1.),
        )
        .cross_align(Alignment::Center)
        .spacing(14.)
        .child(
            rect()
                .direction(Direction::Vertical)
                .width(Size::px(118.))
                .spacing(2.)
                .child(txt("LIVE SIGNAL", 9.5, MUTED, FontWeight::SEMI_BOLD))
                .child(txt(
                    format!("frame {frame:04}"),
                    11.,
                    (0xD7, 0xE3, 0xEF),
                    FontWeight::NORMAL,
                )),
        )
        .child(bars);

    rect()
        .expanded()
        .background(callback)
        .direction(Direction::Vertical)
        .content(Content::Flex)
        .padding(24.)
        .spacing(14.)
        .child(
            rect()
                .content(Content::Flex)
                .horizontal()
                .width(Size::fill())
                .height(Size::px(46.))
                .main_align(Alignment::space_between())
                .cross_align(Alignment::Center)
                .child(
                    rect()
                        .direction(Direction::Vertical)
                        .spacing(2.)
                        .child(txt("Random UI Benchmark", 24., TITLE, FontWeight::BOLD))
                        .child(txt(
                            "seed 0x5EED1234 · 25 cards · 32 bars",
                            11.,
                            SUBTITLE,
                            FontWeight::NORMAL,
                        )),
                )
                .child(
                    rect()
                        .height(Size::px(30.))
                        .padding((0., 12.))
                        .corner_radius(9.)
                        .background(PILL_BG)
                        .border(
                            Border::new()
                                .alignment(BorderAlignment::Inner)
                                .fill(PILL_BORDER)
                                .width(1.),
                        )
                        .center()
                        .child(txt(
                            format!("FRAME {frame:04}"),
                            12.,
                            PILL_FG,
                            FontWeight::SEMI_BOLD,
                        )),
                ),
        )
        .child(grid)
        .child(footer)
}
