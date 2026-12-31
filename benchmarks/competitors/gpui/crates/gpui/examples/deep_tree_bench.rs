#![cfg_attr(target_family = "wasm", no_main)]

//! Deterministic deep-tree benchmark scene for GPUI.
//!
//! Same scene as BamboUI, egui, iced and Rune deep_tree_bench examples:
//! 1080x760 window, seed 0x5EED1234, a 12-level recursive flex tree with
//! 255 internal containers and 32 animated leaves (383 tree elements); 4 leaf texts rotate per tick.
//! BENCH_ANIM=0 runs static; BENCH_ANIM=1 ticks the tree at 60 Hz.

use std::io::Write as _;
use std::time::{Duration, Instant};

use gpui::{
    App, Bounds, Context, Div, FontWeight, QuitMode, Render, TaskExt as _, TitlebarOptions,
    Window, WindowBounds, WindowOptions, div, prelude::*, px, relative, rgb, size,
};
use gpui_platform::application;

const DEPTH: usize = 12;
const SPLIT_LEVELS: usize = 5;
const LEAVES: usize = 1 << SPLIT_LEVELS;
const PALETTE: [u32; 8] = [
    0x60A5FA, 0xF472B6, 0x34D399, 0xFBBF24, 0xA78BFA, 0xFB7185, 0x22D3EE, 0xFB923C,
];

#[derive(Clone, Copy)]
struct LeafData {
    value: u32,
    progress: u32,
    accent: usize,
}

fn next_rand(state: &mut u32) -> u32 {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    *state
}

fn generate_leaves() -> [LeafData; LEAVES] {
    let mut state: u32 = 0x5EED_1234;
    std::array::from_fn(|_| LeafData {
        value: next_rand(&mut state) % 1000,
        progress: next_rand(&mut state) % 101,
        accent: (next_rand(&mut state) % 8) as usize,
    })
}

fn advance_leaves(leaves: &mut [LeafData; LEAVES], frame: u64) {
    let active = (frame % 8) as usize;
    for (i, leaf) in leaves.iter_mut().enumerate() {
        if i % 8 == active {
            leaf.value = (leaf.value + 1 + (i % 7) as u32) % 1000;
        }
    }
}

fn build_leaf(index: usize, data: LeafData, frame: u64, parent_horizontal: bool, grow: f32) -> Div {
    let value = data.value;
    let progress = ((data.progress as u64 + frame * (1 + index % 5) as u64) % 101) as f32;
    let accent = rgb(PALETTE[data.accent % PALETTE.len()]);

    let mut leaf = div()
        .flex()
        .flex_col()
        .gap(px(1.0))
        .p(px(1.0))
        .rounded(px(4.0))
        .bg(rgb(0x111A24))
        .border_1()
        .border_color(accent)
        .overflow_hidden()
        .flex_grow(grow)
        .child(
            div()
                .text_size(px(8.5))
                .font_weight(FontWeight::BOLD)
                .text_color(rgb(0xE8F1FA))
                .whitespace_nowrap()
                .child(format!("L{index:03} {value:03}")),
        )
        .child(
            div()
                .w_full()
                .h(px(3.0))
                .bg(rgb(0x1C2836))
                .overflow_hidden()
                .child(
                    div()
                        .h_full()
                        .w(relative(progress / 100.0))
                        .bg(accent),
                ),
        );
    if parent_horizontal {
        leaf = leaf.h_full();
    } else {
        leaf = leaf.w_full();
    }
    leaf
}

fn build_node(
    depth: usize,
    leaf_index: &mut usize,
    frame: u64,
    grow: f32,
    leaves: &[LeafData; LEAVES],
) -> Div {
    let parent_horizontal = depth > 0 && (depth - 1) % 2 == 0;
    if depth == DEPTH {
        let index = *leaf_index;
        *leaf_index += 1;
        return build_leaf(index, leaves[index], frame, parent_horizontal, grow);
    }

    let gap = 2.0 + ((frame + depth as u64) % 3) as f32;
    let horizontal = depth % 2 == 0;
    let mut node = if horizontal {
        div().flex().flex_row()
    } else {
        div().flex().flex_col()
    };
    node = node.p(px(1.0)).gap(px(gap));
    if depth % 6 == 0 {
        node = node.rounded(px(4.0)).border_1().border_color(rgb(0x1E2C3B));
    }

    if depth < SPLIT_LEVELS {
        let w0 = (5 + (frame + depth as u64) % 2) as f32;
        let w1 = (5 + (frame + depth as u64 + 1) % 2) as f32;
        node = node
            .child(build_node(depth + 1, leaf_index, frame, w0, leaves))
            .child(build_node(depth + 1, leaf_index, frame, w1, leaves));
    } else {
        node = node.child(build_node(depth + 1, leaf_index, frame, 1.0, leaves));
    }

    if depth == 0 {
        node.flex_grow(1.0).w_full()
    } else {
        let node = node.flex_grow(grow);
        if parent_horizontal {
            node.h_full()
        } else {
            node.w_full()
        }
    }
}

struct DeepTreeBench {
    leaves: [LeafData; LEAVES],
    frame: u64,
    started: Instant,
    printed_first_render: bool,
    log_fps: bool,
    fps_frames: u64,
    fps_start: Instant,
}

impl DeepTreeBench {
    fn new(cx: &mut Context<Self>, started: Instant) -> Self {
        let animate = std::env::var("BENCH_ANIM").map(|v| v != "0").unwrap_or(true);
        let log_fps = std::env::var("BENCH_FPS")
            .map(|v| v != "0")
            .unwrap_or(false);
        if animate {
            cx.spawn(async move |this, cx| {
                loop {
                    cx.background_executor()
                        .timer(Duration::from_micros(16_667))
                        .await;
                    let updated = this.update(cx, |view, cx| {
                        view.frame = view.frame.wrapping_add(1);
                        advance_leaves(&mut view.leaves, view.frame);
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
            leaves: generate_leaves(),
            frame: 0,
            started,
            printed_first_render: false,
            log_fps,
            fps_frames: 0,
            fps_start: Instant::now(),
        }
    }
}

impl Render for DeepTreeBench {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        if !self.printed_first_render {
            self.printed_first_render = true;
            println!("FIRST_RENDER_US {}", self.started.elapsed().as_micros());
            let _ = std::io::stdout().flush();
        }
        if self.log_fps {
            self.fps_frames += 1;
            let elapsed = self.fps_start.elapsed();
            if elapsed.as_millis() >= 1000 {
                println!(
                    "BENCH_FPS {:.1}",
                    self.fps_frames as f64 * 1000.0 / elapsed.as_millis() as f64
                );
                let _ = std::io::stdout().flush();
                self.fps_frames = 0;
                self.fps_start = Instant::now();
            }
        }

        let frame = self.frame;
        let header = div()
            .flex()
            .items_center()
            .justify_between()
            .h(px(38.0))
            .w_full()
            .child(
                div()
                    .flex()
                    .flex_col()
                    .gap(px(1.0))
                    .child(
                        div()
                            .text_size(px(20.0))
                            .font_weight(FontWeight::BOLD)
                            .text_color(rgb(0xF1F5F9))
                            .child("Deep Tree Benchmark"),
                    )
                    .child(
                        div()
                            .text_size(px(10.0))
                            .text_color(rgb(0x7C8CA0))
                            .child("seed 0x5EED1234 · depth 12 · 383 nodes · 32 leaves"),
                    ),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .h(px(26.0))
                    .px(px(10.0))
                    .rounded(px(8.0))
                    .bg(rgb(0x121B26))
                    .border_1()
                    .border_color(rgb(0x243446))
                    .child(
                        div()
                            .text_size(px(11.0))
                            .font_weight(FontWeight::SEMIBOLD)
                            .text_color(rgb(0x9FB3C8))
                            .child(format!("FRAME {frame:04}")),
                    ),
            );

        let mut leaf_index = 0usize;
        let tree = build_node(0, &mut leaf_index, frame, 1.0, &self.leaves);

        div()
            .flex()
            .flex_col()
            .size_full()
            .p(px(16.0))
            .gap(px(10.0))
            .bg(rgb(0x0B1018))
            .child(header)
            .child(tree)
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
                        title: Some("GPUI Deep Tree Benchmark".into()),
                        ..Default::default()
                    }),
                    app_id: Some("gpui-deep-tree-bench".to_string()),
                    ..Default::default()
                },
                move |_window, cx| cx.new(|cx| DeepTreeBench::new(cx, started)),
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
