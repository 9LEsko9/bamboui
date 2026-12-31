//! Deterministic deep-tree benchmark scene for egui/eframe — v6 optimized.
//!
//! Same scene as BamboUI, iced, Rune, GPUI and Freya deep_tree_bench examples:
//! 1080x760 window, seed 0x5EED1234, a 12-level recursive flex tree with
//! 255 internal containers and 32 animated leaves (383 tree elements), fixed
//! gaps/weights. 4 leaf texts rotate per tick, all 32 progress bars advance and
//! the frame pill changes. Uses real nested egui layout widgets (Frame, Ui
//! layout, Label, ProgressBar), not a flat painter scene. Text galleys are
//! cached explicitly: static header texts once, leaf label galleys only for
//! the 4 active leaves per tick, and the pill galley per frame.
//! BENCH_ANIM=0 runs static; BENCH_ANIM=1 ticks 60 Hz.

use std::io::Write as _;
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::time::{Duration, Instant};

use eframe::egui::{
    self, Align, Color32, CornerRadius, FontId, Frame, Galley, Label, Layout, Margin,
    ProgressBar, Stroke, Ui, UiBuilder, WidgetText, vec2,
};

const DEPTH: usize = 12;
const SPLIT_LEVELS: usize = 5;
const LEAVES: usize = 1 << SPLIT_LEVELS;
const PALETTE: [u32; 8] = [
    0x60A5FA, 0xF472B6, 0x34D399, 0xFBBF24, 0xA78BFA, 0xFB7185, 0x22D3EE, 0xFB923C,
];

const fn color(hex: u32) -> Color32 {
    Color32::from_rgb((hex >> 16) as u8, (hex >> 8) as u8, hex as u8)
}

const BG: Color32 = color(0x0B1018);
const SURFACE: Color32 = color(0x111A24);
const SURFACE_ALT: Color32 = color(0x1C2836);
const BORDER: Color32 = color(0x1E2C3B);
const FG: Color32 = color(0xE8F1FA);
const TITLE: Color32 = color(0xF1F5F9);
const SUBTITLE: Color32 = color(0x7C8CA0);
const PILL_BG: Color32 = color(0x121B26);
const PILL_BORDER: Color32 = color(0x243446);
const PILL_FG: Color32 = color(0x9FB3C8);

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
    let mut seed: u32 = 0x5EED_1234;
    std::array::from_fn(|_| LeafData {
        value: next_rand(&mut seed) % 1000,
        progress: next_rand(&mut seed) % 101,
        accent: (next_rand(&mut seed) % 8) as usize,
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

fn layout_text(ctx: &egui::Context, text: &str, size: f32, color: Color32) -> Arc<Galley> {
    let owned = text.to_owned();
    ctx.fonts_mut(|fonts| fonts.layout_no_wrap(owned, FontId::proportional(size), color))
}

struct DeepTreeBench {
    leaves: [LeafData; LEAVES],
    ticks: Arc<AtomicU64>,
    stop: Arc<AtomicBool>,
    animate: bool,
    timer_started: bool,
    log_fps: bool,
    fps_frames: u64,
    fps_start: Instant,
    started: Instant,
    last_frame: u64,
    printed_first_render: bool,
    printed_backend: bool,
    galleys_ready: bool,
    title_galley: Option<Arc<Galley>>,
    subtitle_galley: Option<Arc<Galley>>,
    pill_galley: Option<Arc<Galley>>,
    pill_frame: Option<u64>,
    leaf_galleys: Vec<Option<Arc<Galley>>>,
}

impl DeepTreeBench {
    fn new(started: Instant) -> Self {
        let animate = std::env::var("BENCH_ANIM")
            .map(|v| v != "0")
            .unwrap_or(true);
        let log_fps = std::env::var("BENCH_FPS")
            .map(|v| v != "0")
            .unwrap_or(false);
        Self {
            leaves: generate_leaves(),
            ticks: Arc::new(AtomicU64::new(0)),
            stop: Arc::new(AtomicBool::new(false)),
            animate,
            timer_started: false,
            log_fps,
            fps_frames: 0,
            fps_start: Instant::now(),
            started,
            last_frame: 0,
            printed_first_render: false,
            printed_backend: false,
            galleys_ready: false,
            title_galley: None,
            subtitle_galley: None,
            pill_galley: None,
            pill_frame: None,
            leaf_galleys: vec![None; LEAVES],
        }
    }

    fn start_timer(&mut self, ctx: egui::Context) {
        if !self.animate || self.timer_started {
            return;
        }
        self.timer_started = true;
        let ticks = Arc::clone(&self.ticks);
        let stop = Arc::clone(&self.stop);
        std::thread::spawn(move || {
            while !stop.load(Ordering::Relaxed) {
                std::thread::sleep(Duration::from_micros(16_667));
                if stop.load(Ordering::Relaxed) {
                    break;
                }
                ticks.fetch_add(1, Ordering::Relaxed);
                ctx.request_repaint();
            }
        });
    }

    fn log_fps_if_needed(&mut self) {
        if !self.log_fps {
            return;
        }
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

    fn ensure_galleys(
        &mut self,
        ctx: &egui::Context,
        frame_idx: u64,
        dirty: &[bool; LEAVES],
    ) {
        if !self.galleys_ready {
            self.title_galley =
                Some(layout_text(ctx, "Deep Tree Benchmark", 20.0, TITLE));
            self.subtitle_galley = Some(layout_text(
                ctx,
                "seed 0x5EED1234 · depth 12 · 383 nodes · 32 leaves",
                10.0,
                SUBTITLE,
            ));
        }
        if !self.galleys_ready || self.pill_frame != Some(frame_idx) {
            self.pill_galley = Some(layout_text(
                ctx,
                &format!("FRAME {frame_idx:04}"),
                11.0,
                PILL_FG,
            ));
            self.pill_frame = Some(frame_idx);
        }
        for i in 0..LEAVES {
            if !self.galleys_ready || dirty[i] {
                let text = format!("L{i:03} {:03}", self.leaves[i].value);
                self.leaf_galleys[i] = Some(layout_text(ctx, &text, 8.5, FG));
            }
        }
        self.galleys_ready = true;
    }

    fn make_leaf(&self, ui: &mut Ui, index: usize, frame: u64) {
        let data = self.leaves[index];
        let progress =
            ((data.progress as u64 + frame * (1 + index % 5) as u64) % 101) as f32;
        let accent = color(PALETTE[data.accent % PALETTE.len()]);
        let galley = self.leaf_galleys[index]
            .as_ref()
            .expect("leaf galley cached")
            .clone();

        Frame::new()
            .fill(SURFACE)
            .stroke(Stroke::new(1.0, accent))
            .corner_radius(CornerRadius::same(4))
            .inner_margin(Margin::same(1))
            .show(ui, |ui| {
                ui.set_min_size(ui.available_size());
                ui.spacing_mut().item_spacing = vec2(0.0, 1.0);
                ui.visuals_mut().extreme_bg_color = SURFACE_ALT;
                ui.add(Label::new(WidgetText::Galley(galley)));
                let bar_w = ui.available_width().max(1.0);
                ui.add(
                    ProgressBar::new(progress / 100.0)
                        .desired_width(bar_w)
                        .desired_height(3.0)
                        .fill(accent)
                        .corner_radius(0.0)
                        .animate(false),
                );
            });
    }

    fn make_node(
        &self,
        ui: &mut Ui,
        depth: usize,
        leaf_index: &mut usize,
        frame: u64,
    ) {
        if depth == DEPTH {
            let index = *leaf_index;
            *leaf_index += 1;
            self.make_leaf(ui, index, frame);
            return;
        }

        let gap = 2.0 + (depth % 3) as f32;
        let horizontal = depth % 2 == 0;
        let mut frame_style = Frame::new().inner_margin(Margin::same(1));
        if depth % 6 == 0 {
            frame_style = frame_style
                .stroke(Stroke::new(1.0, BORDER))
                .corner_radius(CornerRadius::same(4));
        }

        frame_style.show(ui, |ui| {
            ui.set_min_size(ui.available_size());
            let avail = ui.available_size();
            ui.spacing_mut().item_spacing = vec2(0.0, 0.0);

            if depth < SPLIT_LEVELS {
                let w0 = (5 + depth % 2) as f32;
                let w1 = (5 + (depth + 1) % 2) as f32;
                let total = w0 + w1;
                if horizontal {
                    let usable = (avail.x - gap).max(0.0);
                    let width0 = usable * w0 / total;
                    let width1 = (usable - width0).max(0.0);
                    ui.allocate_ui_with_layout(
                        vec2(avail.x, avail.y),
                        Layout::left_to_right(Align::Min),
                        |ui| {
                            ui.spacing_mut().item_spacing = vec2(0.0, 0.0);
                            let child0 = vec2(width0, avail.y);
                            ui.allocate_ui_with_layout(
                                child0,
                                Layout::top_down(Align::Min),
                                |ui| {
                                    ui.set_min_size(child0);
                                    self.make_node(ui, depth + 1, leaf_index, frame);
                                },
                            );
                            ui.add_space(gap);
                            let child1 = vec2(width1, avail.y);
                            ui.allocate_ui_with_layout(
                                child1,
                                Layout::top_down(Align::Min),
                                |ui| {
                                    ui.set_min_size(child1);
                                    self.make_node(ui, depth + 1, leaf_index, frame);
                                },
                            );
                        },
                    );
                } else {
                    let usable = (avail.y - gap).max(0.0);
                    let height0 = usable * w0 / total;
                    let height1 = (usable - height0).max(0.0);
                    ui.allocate_ui_with_layout(
                        vec2(avail.x, avail.y),
                        Layout::top_down(Align::Min),
                        |ui| {
                            ui.spacing_mut().item_spacing = vec2(0.0, 0.0);
                            let child0 = vec2(avail.x, height0);
                            ui.allocate_ui_with_layout(
                                child0,
                                Layout::top_down(Align::Min),
                                |ui| {
                                    ui.set_min_size(child0);
                                    self.make_node(ui, depth + 1, leaf_index, frame);
                                },
                            );
                            ui.add_space(gap);
                            let child1 = vec2(avail.x, height1);
                            ui.allocate_ui_with_layout(
                                child1,
                                Layout::top_down(Align::Min),
                                |ui| {
                                    ui.set_min_size(child1);
                                    self.make_node(ui, depth + 1, leaf_index, frame);
                                },
                            );
                        },
                    );
                }
            } else {
                let child_size = vec2(avail.x, avail.y);
                ui.allocate_ui_with_layout(
                    vec2(avail.x, avail.y),
                    Layout::top_down(Align::Min),
                    |ui| {
                        ui.set_min_size(child_size);
                        self.make_node(ui, depth + 1, leaf_index, frame);
                    },
                );
            }
        });
    }

    fn draw_scene(&mut self, ui: &mut Ui, frame: u64) {
        let full = ui.max_rect();
        ui.painter().rect_filled(full, 0.0, BG);

        let mut content = ui.new_child(
            UiBuilder::new()
                .max_rect(full.shrink(16.0))
                .layout(Layout::top_down(Align::Min)),
        );
        content.spacing_mut().item_spacing = vec2(0.0, 10.0);
        let width = content.available_width().max(0.0);

        content.allocate_ui_with_layout(
            vec2(width, 38.0),
            Layout::left_to_right(Align::Center),
            |ui| {
                ui.spacing_mut().item_spacing = vec2(0.0, 0.0);
                ui.vertical(|ui| {
                    ui.spacing_mut().item_spacing = vec2(0.0, 1.0);
                    let title = self.title_galley.as_ref().expect("title galley").clone();
                    let subtitle = self
                        .subtitle_galley
                        .as_ref()
                        .expect("subtitle galley")
                        .clone();
                    ui.add(Label::new(WidgetText::Galley(title)));
                    ui.add(Label::new(WidgetText::Galley(subtitle)));
                });
                ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
                    let pill = self.pill_galley.as_ref().expect("pill galley").clone();
                    Frame::new()
                        .fill(PILL_BG)
                        .stroke(Stroke::new(1.0, PILL_BORDER))
                        .corner_radius(CornerRadius::same(8))
                        .inner_margin(Margin::symmetric(10, 4))
                        .show(ui, |ui| {
                            ui.add(Label::new(WidgetText::Galley(pill)));
                        });
                });
            },
        );

        let tree_size = content.available_size();
        content.allocate_ui_with_layout(
            vec2(tree_size.x, tree_size.y),
            Layout::top_down(Align::Min),
            |ui| {
                ui.set_min_size(tree_size);
                let mut leaf_index = 0usize;
                self.make_node(ui, 0, &mut leaf_index, frame);
            },
        );
    }
}

impl eframe::App for DeepTreeBench {
    fn ui(&mut self, ui: &mut egui::Ui, frame: &mut eframe::Frame) {
        if !self.printed_first_render {
            self.printed_first_render = true;
            println!("FIRST_RENDER_US {}", self.started.elapsed().as_micros());
            let _ = std::io::stdout().flush();
        }
        if !self.printed_backend {
            self.printed_backend = true;
            if let Some(render_state) = frame.wgpu_render_state() {
                eprintln!("BENCH_BACKEND {:?}", render_state.adapter.get_info());
            }
        }

        self.start_timer(ui.ctx().clone());
        self.log_fps_if_needed();
        let frame_idx = self.ticks.load(Ordering::Relaxed);
        let mut dirty = [false; LEAVES];
        while self.last_frame < frame_idx {
            self.last_frame += 1;
            advance_leaves(&mut self.leaves, self.last_frame);
            let active = (self.last_frame % 8) as usize;
            for i in (active..LEAVES).step_by(8) {
                dirty[i] = true;
            }
        }
        let ctx = ui.ctx().clone();
        self.ensure_galleys(&ctx, frame_idx, &dirty);
        self.draw_scene(ui, frame_idx);
    }

    fn clear_color(&self, _visuals: &egui::Visuals) -> [f32; 4] {
        BG.to_normalized_gamma_f32()
    }

    fn on_exit(&mut self) {
        self.stop.store(true, Ordering::Relaxed);
    }
}

fn main() -> eframe::Result {
    let started = Instant::now();
    let mut wgpu_options = eframe::WgpuConfiguration::default();
    if let eframe::egui_wgpu::WgpuSetup::CreateNew(ref mut setup) = wgpu_options.wgpu_setup {
        setup.instance_descriptor.backends = eframe::wgpu::Backends::VULKAN;
        setup.instance_descriptor.flags |=
            eframe::wgpu::InstanceFlags::ALLOW_UNDERLYING_NONCOMPLIANT_ADAPTER;
    }
    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_title("egui Deep Tree Benchmark")
            .with_inner_size([1080.0, 760.0]),
        centered: true,
        wgpu_options,
        ..Default::default()
    };
    eframe::run_native(
        "egui Deep Tree Benchmark",
        options,
        Box::new(move |cc| {
            cc.egui_ctx.set_zoom_factor(1.0);
            Ok(Box::new(DeepTreeBench::new(started)))
        }),
    )
}
