#![cfg_attr(
    all(not(debug_assertions), target_os = "windows"),
    windows_subsystem = "windows"
)]

//! Deterministic deep-tree stress benchmark scene for Freya.
//!
//! Same scene as the BamboUI, egui, iced, GPUI and Rune deep_tree_bench apps:
//! 1080x760 window, seed 0x5EED1234, a 12-level recursive tree (255 internal
//! containers and 32 animated leaves, 383 elements total). BENCH_ANIM=0 runs
//! static; BENCH_ANIM=1 (default) ticks at 60 Hz. Prints FIRST_RENDER_US once.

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

const DEPTH: usize = 12;
const SPLIT_LEVELS: usize = 5;
const LEAVES: usize = 1 << SPLIT_LEVELS;

const BG: (u8, u8, u8) = (0x0B, 0x10, 0x18);
const SURFACE: (u8, u8, u8) = (0x11, 0x1A, 0x24);
const SURFACE_ALT: (u8, u8, u8) = (0x1C, 0x28, 0x36);
const BORDER: (u8, u8, u8) = (0x1E, 0x2C, 0x3B);
const FG: (u8, u8, u8) = (0xE8, 0xF1, 0xFA);
const TITLE: (u8, u8, u8) = (0xF1, 0xF5, 0xF9);
const SUBTITLE: (u8, u8, u8) = (0x7C, 0x8C, 0xA0);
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

#[derive(Clone, Copy)]
struct LeafData {
    value: u32,
    progress: u32,
    accent: usize,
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

fn leaves() -> &'static [LeafData; LEAVES] {
    static LEAF_DATA: OnceLock<[LeafData; LEAVES]> = OnceLock::new();
    LEAF_DATA.get_or_init(|| {
        let mut seed = 0x5EED_1234u32;
        std::array::from_fn(|_| LeafData {
            value: next_rand(&mut seed) % 1000,
            progress: next_rand(&mut seed) % 101,
            accent: (next_rand(&mut seed) % 8) as usize,
        })
    })
}

fn leaf_value(index: usize, base: u32, frame: u64) -> u32 {
    let group = (index % 8) as u64;
    let updates = if group == 0 {
        frame / 8
    } else if frame >= group {
        (frame - group) / 8 + 1
    } else {
        0
    };
    (base + (updates as u32 % 1000) * (1 + (index % 7) as u32)) % 1000
}

fn leaf_progress(index: usize, base: u32, frame: u64) -> u32 {
    ((base as u64 + frame * (1 + index as u64 % 5)) % 101) as u32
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
                .with_title("Freya Deep Tree Benchmark"),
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

fn apply_size(el: Rect, weight: f32, parent_horizontal: bool) -> Rect {
    if parent_horizontal {
        el.width(Size::flex(weight)).height(Size::fill())
    } else {
        el.width(Size::fill()).height(Size::flex(weight))
    }
}

fn make_leaf(index: usize, frame: u64) -> Rect {
    let base = leaves()[index];
    let accent = PALETTE[base.accent % PALETTE.len()];
    let value = leaf_value(index, base.value, frame);
    let progress = leaf_progress(index, base.progress, frame);
    rect()
        .direction(Direction::Vertical)
        .spacing(1.)
        .padding(1.)
        .corner_radius(4.)
        .background(SURFACE)
        .border(
            Border::new()
                .alignment(BorderAlignment::Inner)
                .fill(accent)
                .width(1.),
        )
        .child(
            txt(
                format!("L{index:03} {value:03}"),
                8.5,
                FG,
                FontWeight::BOLD,
            )
            .max_lines(1),
        )
        .child(
            rect()
                .content(Content::Flex)
                .width(Size::fill())
                .height(Size::px(3.))
                .background(SURFACE_ALT)
                .child(
                    rect()
                        .width(Size::percent(progress as f32))
                        .height(Size::fill())
                        .background(accent),
                ),
        )
}

fn make_node(
    depth: usize,
    leaf_index: &mut usize,
    frame: u64,
    weight: f32,
    parent_horizontal: bool,
) -> Element {
    if depth == DEPTH {
        let index = *leaf_index;
        *leaf_index += 1;
        return apply_size(make_leaf(index, frame), weight, parent_horizontal).into();
    }

    let horizontal = depth % 2 == 0;
    let gap = 2.0 + (depth % 3) as f32;
    let mut container = rect()
        .content(Content::Flex)
        .direction(if horizontal {
            Direction::Horizontal
        } else {
            Direction::Vertical
        })
        .padding(1.)
        .spacing(gap);
    if depth % 6 == 0 {
        container = container.corner_radius(4.).border(
            Border::new()
                .alignment(BorderAlignment::Inner)
                .fill(BORDER)
                .width(1.),
        );
    }

    if depth < SPLIT_LEVELS {
        let w0 = 5.0 + ((depth % 2) as f32);
        let w1 = 5.0 + (((depth + 1) % 2) as f32);
        let child0 = make_node(depth + 1, leaf_index, frame, w0, horizontal);
        let child1 = make_node(depth + 1, leaf_index, frame, w1, horizontal);
        container = container.child(child0).child(child1);
    } else {
        let child = make_node(depth + 1, leaf_index, frame, 1.0, horizontal);
        container = container.child(child);
    }

    apply_size(container, weight, parent_horizontal).into()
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

    let callback = RenderCallback::new(|ctx| {
        log_render();
        ctx.set_color(BG);
    });

    let mut leaf_index = 0usize;
    let tree = make_node(0, &mut leaf_index, frame, 1.0, false);

    rect()
        .expanded()
        .background(callback)
        .direction(Direction::Vertical)
        .content(Content::Flex)
        .padding(16.)
        .spacing(10.)
        .child(
            rect()
                .content(Content::Flex)
                .horizontal()
                .width(Size::fill())
                .height(Size::px(38.))
                .main_align(Alignment::space_between())
                .cross_align(Alignment::Center)
                .child(
                    rect()
                        .direction(Direction::Vertical)
                        .spacing(1.)
                        .child(txt("Deep Tree Benchmark", 20., TITLE, FontWeight::BOLD))
                        .child(txt(
                            "seed 0x5EED1234 · depth 12 · 383 nodes · 32 leaves",
                            10.,
                            SUBTITLE,
                            FontWeight::NORMAL,
                        )),
                )
                .child(
                    rect()
                        .height(Size::px(26.))
                        .padding((0., 10.))
                        .corner_radius(8.)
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
                            11.,
                            PILL_FG,
                            FontWeight::SEMI_BOLD,
                        )),
                ),
        )
        .child(
            rect()
                .content(Content::Flex)
                .width(Size::fill())
                .height(Size::flex(1.))
                .child(tree),
        )
}
