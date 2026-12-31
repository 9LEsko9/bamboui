//! Deterministic deep-tree benchmark scene for iced.
//!
//! Same scene as BamboUI, egui, GPUI and Rune deep_tree_bench examples:
//! 1080x760 window, seed 0x5EED1234, a 12-level recursive flex tree with
//! 255 internal containers and 32 animated leaves (383 tree elements); 4 leaf texts rotate per tick.
//! Uses a real recursive widget tree (Container/Row/Column/Text/ProgressBar),
//! not a canvas. BENCH_ANIM=0 runs static; BENCH_ANIM=1 ticks 60 Hz.

use std::io::Write as _;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Mutex;
use std::time::{Duration, Instant};

use iced::backend::{Api, Backend};
use iced::border::{Border, Radius};
use iced::font::Weight;
use iced::widget::{column, container, progress_bar, row, text, Space};
use iced::{
    Alignment, Background, Color, Element, Fill, Font, Length, Pixels, Size, Subscription, Task,
    Theme, Widget,
};

const DEPTH: usize = 12;
const SPLIT_LEVELS: usize = 5;
const LEAVES: usize = 1 << SPLIT_LEVELS;
const PALETTE: [u32; 8] = [
    0x60A5FA, 0xF472B6, 0x34D399, 0xFBBF24, 0xA78BFA, 0xFB7185, 0x22D3EE, 0xFB923C,
];

const fn color(hex: u32) -> Color {
    Color::from_rgb8((hex >> 16) as u8, (hex >> 8) as u8, hex as u8)
}

const BG: Color = color(0x0B1018);
const SURFACE: Color = color(0x111A24);
const SURFACE_ALT: Color = color(0x1C2836);
const BORDER: Color = color(0x1E2C3B);
const FG: Color = color(0xE8F1FA);
const TITLE: Color = color(0xF1F5F9);
const SUBTITLE: Color = color(0x7C8CA0);
const PILL_BG: Color = color(0x121B26);
const PILL_BORDER: Color = color(0x243446);
const PILL_FG: Color = color(0x9FB3C8);

static PRINTED_FIRST_RENDER: AtomicBool = AtomicBool::new(false);

fn font(weight: Weight) -> Font {
    Font {
        weight,
        ..Font::DEFAULT
    }
}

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

#[derive(Debug, Clone, Copy)]
enum Message {
    Tick,
}

struct Bench {
    leaves: [LeafData; LEAVES],
    frame: u64,
    animate: bool,
    static_layout: bool,
    started: Instant,
    log_fps: bool,
    fps: Mutex<(u64, Instant)>,
}

impl Bench {
    fn new(started: Instant) -> Self {
        let animate = std::env::var("BENCH_ANIM")
            .map(|value| value != "0")
            .unwrap_or(true);
        let log_fps = std::env::var("BENCH_FPS")
            .map(|value| value != "0")
            .unwrap_or(false);
        let paint_only = std::env::var("BENCH_PAINT_ONLY")
            .map(|value| value != "0")
            .unwrap_or(false);
        let static_env = std::env::var("BENCH_STATIC_LAYOUT")
            .map(|value| value != "0")
            .unwrap_or(false);
        Self {
            leaves: generate_leaves(),
            frame: 0,
            animate,
            static_layout: paint_only || static_env,
            started,
            log_fps,
            fps: Mutex::new((0, Instant::now())),
        }
    }

    fn update(&mut self, message: Message) -> Task<Message> {
        match message {
            Message::Tick => {
                if self.animate {
                    self.frame = self.frame.wrapping_add(1);
                    advance_leaves(&mut self.leaves, self.frame);
                }
            }
        }
        Task::none()
    }

    fn subscription(&self) -> Subscription<Message> {
        if self.animate {
            iced::time::every(Duration::from_micros(16_667)).map(|_| Message::Tick)
        } else {
            Subscription::none()
        }
    }

    fn leaf(&self, index: usize, width: Length, height: Length) -> Element<'static, Message> {
        let data = self.leaves[index];
        let value = data.value;
        let progress =
            ((data.progress as u64 + self.frame * (1 + index % 5) as u64) % 101) as f32;
        let accent = color(PALETTE[data.accent % PALETTE.len()]);

        let bar = progress_bar(0.0..=100.0, progress)
            .length(Fill)
            .girth(Length::Fixed(3.0))
            .style(move |_| progress_bar::Style {
                background: Background::Color(SURFACE_ALT),
                bar: Background::Color(accent),
                border: Border::default(),
            });

        let content = column![
            text(format!("L{index:03} {value:03}"))
                .size(Pixels(8.5))
                .font(font(Weight::Bold))
                .color(FG),
            bar,
        ]
        .spacing(1.0)
        .width(Fill)
        .height(Fill);

        container(content)
            .padding(1.0)
            .width(width)
            .height(height)
            .style(move |_| container::Style {
                background: Some(Background::Color(SURFACE)),
                border: Border {
                    color: accent,
                    width: 1.0,
                    radius: Radius::from(4.0),
                },
                ..Default::default()
            })
            .boxed()
    }

    fn build_node(
        &self,
        depth: usize,
        leaf_index: &mut usize,
        grow_portion: u16,
    ) -> Element<'static, Message> {
        let (width, height) = if depth == 0 {
            (Length::Fill, Length::Fill)
        } else if (depth - 1) % 2 == 0 {
            (Length::FillPortion(grow_portion), Length::Fill)
        } else {
            (Length::Fill, Length::FillPortion(grow_portion))
        };

        if depth == DEPTH {
            let index = *leaf_index;
            *leaf_index += 1;
            return self.leaf(index, width, height);
        }

        let layout_frame = if self.static_layout { 0 } else { self.frame };
        let gap = 2.0 + ((layout_frame + depth as u64) % 3) as f32;
        let horizontal = depth % 2 == 0;
        let styled = depth % 6 == 0;

        let mut kids: Vec<Element<'static, Message>> = Vec::new();
        if depth < SPLIT_LEVELS {
            let w0 = (5 + (layout_frame + depth as u64) % 2) as u16;
            let w1 = (5 + (layout_frame + depth as u64 + 1) % 2) as u16;
            kids.push(self.build_node(depth + 1, leaf_index, w0));
            kids.push(self.build_node(depth + 1, leaf_index, w1));
        } else {
            kids.push(self.build_node(depth + 1, leaf_index, 1));
        }

        if styled {
            let inner: Element<'static, Message> = if horizontal {
                row(kids)
                    .spacing(gap)
                    .width(Fill)
                    .height(Fill)
                    .align_y(Alignment::Center)
                    .boxed()
            } else {
                column(kids)
                    .spacing(gap)
                    .width(Fill)
                    .height(Fill)
                    .align_x(Alignment::Center)
                    .boxed()
            };
            container(inner)
                .padding(1.0)
                .width(width)
                .height(height)
                .style(move |_| container::Style {
                    border: Border {
                        color: BORDER,
                        width: 1.0,
                        radius: Radius::from(4.0),
                    },
                    ..Default::default()
                })
                .boxed()
        } else if horizontal {
            row(kids)
                .spacing(gap)
                .padding(1.0)
                .width(width)
                .height(height)
                .align_y(Alignment::Center)
                .boxed()
        } else {
            column(kids)
                .spacing(gap)
                .padding(1.0)
                .width(width)
                .height(height)
                .align_x(Alignment::Center)
                .boxed()
        }
    }

    fn view(&self) -> Element<'static, Message> {
        if !PRINTED_FIRST_RENDER.swap(true, Ordering::Relaxed) {
            println!("FIRST_RENDER_US {}", self.started.elapsed().as_micros());
            let _ = std::io::stdout().flush();
        }
        if self.log_fps {
            if let Ok(mut guard) = self.fps.lock() {
                guard.0 += 1;
                let elapsed = guard.1.elapsed();
                if elapsed.as_millis() >= 1000 {
                    println!(
                        "BENCH_FPS {:.1}",
                        guard.0 as f64 * 1000.0 / elapsed.as_millis() as f64
                    );
                    let _ = std::io::stdout().flush();
                    guard.0 = 0;
                    guard.1 = Instant::now();
                }
            }
        }

        let title = column![
            text("Deep Tree Benchmark")
                .size(Pixels(20.0))
                .font(font(Weight::Bold))
                .color(TITLE),
            text("seed 0x5EED1234 · depth 12 · 383 nodes · 32 leaves")
                .size(Pixels(10.0))
                .color(SUBTITLE),
        ]
        .spacing(1.0);

        let pill = container(
            text(format!("FRAME {:04}", self.frame))
                .size(Pixels(11.0))
                .font(font(Weight::Semibold))
                .color(PILL_FG),
        )
        .padding([4.0, 10.0])
        .style(|_| container::Style {
            background: Some(Background::Color(PILL_BG)),
            border: Border {
                color: PILL_BORDER,
                width: 1.0,
                radius: Radius::from(8.0),
            },
            ..Default::default()
        });

        let header = row![
            title,
            Space::new().width(Length::Fill).height(Length::Fixed(0.0)),
            pill,
        ]
        .width(Fill)
        .height(Length::Fixed(38.0))
        .align_y(Alignment::Center);

        let mut leaf_index = 0usize;
        let tree = self.build_node(0, &mut leaf_index, 1);

        let body = column![header, tree].spacing(10.0).width(Fill).height(Fill);

        container(body)
            .padding(16.0)
            .width(Fill)
            .height(Fill)
            .style(|_| container::Style {
                background: Some(Background::Color(BG)),
                ..Default::default()
            })
            .boxed()
    }
}

struct StderrLogger;

static LOGGER: StderrLogger = StderrLogger;

impl log::Log for StderrLogger {
    fn enabled(&self, metadata: &log::Metadata<'_>) -> bool {
        metadata.level() <= log::Level::Info
            && (metadata.target().starts_with("iced_wgpu")
                || metadata.target().starts_with("iced_renderer"))
    }

    fn log(&self, record: &log::Record<'_>) {
        if self.enabled(record.metadata()) {
            eprintln!("{}: {}", record.target(), record.args());
        }
    }

    fn flush(&self) {}
}

fn main() -> iced::Result {
    let _ = log::set_logger(&LOGGER);
    log::set_max_level(log::LevelFilter::Info);

    let started = Instant::now();

    iced::application(move || Bench::new(started), Bench::update, Bench::view)
        .title("iced Deep Tree Benchmark")
        .window_size(Size::new(1080.0, 760.0))
        .centered()
        .theme(Theme::Dark)
        .backend(Backend::Hardware(Api::OpenGL))
        .subscription(Bench::subscription)
        .run()
}
