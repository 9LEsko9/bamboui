#![cfg_attr(target_family = "wasm", no_main)]

//! Deterministic deep-tree benchmark scene for GPUI (v6 optimized).
//!
//! Same scene as BamboUI, egui, iced, Rune and Freya deep_tree_bench examples:
//! 1080x760 window, seed 0x5EED1234, a 12-level recursive flex tree with
//! 255 internal containers and 32 animated leaves (383 tree elements); fixed
//! gaps/weights. 4 leaf texts rotate per tick, all 32 progress bars advance and
//! the frame pill changes. The root builds the static tree once; leaf texts,
//! progress fills and the pill are child entities updated in place by the
//! timer without calling cx.notify() on the root. BENCH_ANIM=0 runs static;
//! BENCH_ANIM=1 ticks at 60 Hz.

use std::io::Write as _;
use std::time::{Duration, Instant};

use gpui::{
    AnyElement, App, Bounds, Context, Entity, FontWeight, QuitMode, Render, TaskExt as _,
    TitlebarOptions, WeakEntity, Window, WindowBounds, WindowOptions, div, prelude::*, px,
    relative, rgb, size,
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

struct FillBar {
    index: usize,
    base_progress: u32,
    accent: usize,
    progress: f32,
}

impl FillBar {
    fn new(index: usize, base_progress: u32, accent: usize) -> Self {
        Self {
            index,
            base_progress,
            accent,
            progress: (base_progress % 101) as f32,
        }
    }
}

impl Render for FillBar {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        div()
            .h_full()
            .w(relative(self.progress / 100.0))
            .bg(rgb(PALETTE[self.accent % PALETTE.len()]))
    }
}

struct Leaf {
    index: usize,
    value: u32,
    accent: usize,
    parent_horizontal: bool,
    grow: f32,
    bar: Entity<FillBar>,
}

impl Render for Leaf {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        let accent = rgb(PALETTE[self.accent % PALETTE.len()]);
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
            .flex_grow(self.grow)
            .child(
                div()
                    .text_size(px(8.5))
                    .font_weight(FontWeight::BOLD)
                    .text_color(rgb(0xE8F1FA))
                    .whitespace_nowrap()
                    .child(format!("L{:03} {:03}", self.index, self.value)),
            )
            .child(
                div()
                    .w_full()
                    .h(px(3.0))
                    .bg(rgb(0x1C2836))
                    .overflow_hidden()
                    .child(self.bar.clone()),
            );
        if self.parent_horizontal {
            leaf = leaf.h_full();
        } else {
            leaf = leaf.w_full();
        }
        leaf
    }
}

struct FramePill {
    frame: u64,
}

impl Render for FramePill {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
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
                    .child(format!("FRAME {:04}", self.frame)),
            )
    }
}

struct DeepTreeBench {
    leaf_views: Vec<Entity<Leaf>>,
    pill: Entity<FramePill>,
    started: Instant,
    printed_first_render: bool,
}

impl DeepTreeBench {
    fn new(cx: &mut Context<Self>, started: Instant) -> Self {
        let animate = std::env::var("BENCH_ANIM").map(|v| v != "0").unwrap_or(true);
        let log_fps = std::env::var("BENCH_FPS")
            .map(|v| v != "0")
            .unwrap_or(false);
        let data = generate_leaves();
        let bars: Vec<Entity<FillBar>> = data
            .iter()
            .enumerate()
            .map(|(index, leaf)| {
                let base = leaf.progress;
                let accent = leaf.accent;
                cx.new(|_| FillBar::new(index, base, accent))
            })
            .collect();
        let leaf_views: Vec<Entity<Leaf>> = data
            .iter()
            .enumerate()
            .map(|(index, leaf)| {
                let parent_horizontal = DEPTH > 0 && (DEPTH - 1) % 2 == 0;
                let bar = bars[index].clone();
                cx.new(|_| Leaf {
                    index,
                    value: leaf.value,
                    accent: leaf.accent,
                    parent_horizontal,
                    grow: 1.0,
                    bar,
                })
            })
            .collect();
        let pill = cx.new(|_| FramePill { frame: 0 });

        if animate {
            let leaf_weak: Vec<WeakEntity<Leaf>> =
                leaf_views.iter().map(|e| e.downgrade()).collect();
            let bar_weak: Vec<WeakEntity<FillBar>> = bars.iter().map(|e| e.downgrade()).collect();
            let pill_weak = pill.downgrade();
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
                    let active = (frame % 8) as usize;
                    for i in (active..LEAVES).step_by(8) {
                        let delta = 1 + (i % 7) as u32;
                        if leaf_weak[i]
                            .update(cx, |leaf, cx| {
                                leaf.value = (leaf.value + delta) % 1000;
                                cx.notify();
                            })
                            .is_err()
                        {
                            return;
                        }
                    }
                    for weak in &bar_weak {
                        if weak
                            .update(cx, |bar, cx| {
                                bar.progress = ((bar.base_progress as u64
                                    + frame * (1 + (bar.index % 5)) as u64)
                                    % 101) as f32;
                                cx.notify();
                            })
                            .is_err()
                        {
                            return;
                        }
                    }
                    if pill_weak
                        .update(cx, |pill, cx| {
                            pill.frame = frame;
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
            leaf_views,
            pill,
            started,
            printed_first_render: false,
        }
    }

    fn build_node(
        &self,
        depth: usize,
        leaf_index: &mut usize,
        grow: f32,
        parent_horizontal: bool,
    ) -> AnyElement {
        if depth == DEPTH {
            let index = *leaf_index;
            *leaf_index += 1;
            return self.leaf_views[index].clone().into_any_element();
        }

        let horizontal = depth % 2 == 0;
        let gap = 2.0 + (depth % 3) as f32;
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
            let w0 = (5 + depth % 2) as f32;
            let w1 = (5 + (depth + 1) % 2) as f32;
            node = node
                .child(self.build_node(depth + 1, leaf_index, w0, horizontal))
                .child(self.build_node(depth + 1, leaf_index, w1, horizontal));
        } else {
            node = node.child(self.build_node(depth + 1, leaf_index, 1.0, horizontal));
        }
        if depth == 0 {
            node.flex_grow(1.0).w_full().into_any_element()
        } else {
            let node = node.flex_grow(grow);
            if parent_horizontal {
                node.h_full().into_any_element()
            } else {
                node.w_full().into_any_element()
            }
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
            .child(self.pill.clone());

        let mut leaf_index = 0usize;
        let tree = self.build_node(0, &mut leaf_index, 1.0, false);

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
