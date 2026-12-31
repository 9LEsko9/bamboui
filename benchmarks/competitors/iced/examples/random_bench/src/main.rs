//! Deterministic random dashboard benchmark scene for iced — v6 optimized.
//!
//! Mirrors `BamboUI/examples/random_bench`, GPUI's `random_bench` and
//! `egui/examples/random_bench`: same seed, 25 static cards, palette, 32-bar
//! live footer and window size. The canvas splits into a cached static layer
//! (`canvas::Cache`: background, header titles, all 25 cards, footer chrome and
//! LIVE SIGNAL label) and a small dynamic layer (frame pill, live frame text,
//! 32 bars). `BENCH_ANIM=0` runs statically (no timer); `BENCH_ANIM=1`
//! (default) ticks from `window::frames()`.

use std::io::Write as _;
use std::sync::OnceLock;
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Instant;

use iced::advanced::graphics::text::Paragraph as GraphicsParagraph;
use iced::advanced::text::{LineHeight, Paragraph as _, Text as CoreText};
use iced::alignment::Vertical;
use iced::font::Weight;
use iced::mouse;
use iced::widget::canvas;
use iced::widget::text;
use iced::{
    Color, Fill, Font, Pixels, Point, Rectangle, Renderer, Size, Subscription, Task, Theme,
    Widget, window,
};
use iced::backend::{Api, Backend};

const CARDS: usize = 25;
const BARS: usize = 32;
const PALETTE: [u32; 8] = [
    0x60A5FA, 0xF472B6, 0x34D399, 0xFBBF24, 0xA78BFA, 0xFB7185, 0x22D3EE, 0xFB923C,
];

const BG: Color = color(0x0B1018);
const SURFACE: Color = color(0x111A24);
const SURFACE_ALT: Color = color(0x1C2836);
const BORDER: Color = color(0x1E2C3B);
const FG: Color = color(0xE8F1FA);
const MUTED: Color = color(0x8FA3B8);
const TITLE: Color = color(0xF1F5F9);
const SUBTITLE: Color = color(0x7C8CA0);
const PILL_BG: Color = color(0x121B26);
const PILL_BORDER: Color = color(0x243446);
const PILL_FG: Color = color(0x9FB3C8);
const FOOTER_FG: Color = color(0xD7E3EF);

const fn color(hex: u32) -> Color {
    Color::from_rgb8((hex >> 16) as u8, (hex >> 8) as u8, hex as u8)
}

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

fn font(weight: Weight) -> Font {
    Font {
        weight,
        ..Font::DEFAULT
    }
}

struct Metrics {
    title_h: f32,
    subtitle_h: f32,
    card_title_h: f32,
    card_value_h: f32,
    card_progress_h: f32,
    progress_w: [f32; CARDS],
    pill_w: f32,
    live_title_h: f32,
    live_frame_h: f32,
}

fn measure_text(content: &str, size: f32, font: Font) -> Size {
    let paragraph = GraphicsParagraph::with_text(CoreText {
        content,
        bounds: Size::new(f32::INFINITY, f32::INFINITY),
        size: Pixels(size),
        line_height: LineHeight::Relative(1.2),
        font,
        align_x: text::Alignment::Left,
        align_y: Vertical::Top,
        shaping: Default::default(),
        wrapping: Default::default(),
        ellipsis: Default::default(),
        hint_factor: None,
    });
    let bounds = paragraph.min_bounds();
    bounds
}

fn compute_metrics(cards: &[CardData; CARDS]) -> Metrics {
    let regular = font(Weight::Normal);
    let medium = font(Weight::Medium);
    let semibold = font(Weight::Semibold);
    let bold = font(Weight::Bold);

    let title_h = measure_text("Random UI Benchmark", 24.0, bold).height;
    let subtitle_h = measure_text("seed 0x5EED1234 · 25 cards · 32 bars", 11.0, regular).height;
    let card_title_h = measure_text("Item 01", 11.0, medium).height;
    let card_value_h = measure_text("000", 24.0, bold).height;
    let card_progress_h = measure_text("000%", 10.0, regular).height;
    let progress_w = std::array::from_fn(|i| {
        let label = format!("{:03}%", cards[i].progress);
        measure_text(&label, 10.0, regular).width
    });
    let pill_w = measure_text("FRAME 0000", 12.0, semibold).width + 24.0;
    let live_title_h = measure_text("LIVE SIGNAL", 9.5, semibold).height;
    let live_frame_h = measure_text("frame 0000", 11.0, regular).height;

    Metrics {
        title_h,
        subtitle_h,
        card_title_h,
        card_value_h,
        card_progress_h,
        progress_w,
        pill_w,
        live_title_h,
        live_frame_h,
    }
}

fn draw_rounded_rect(
    frame: &mut canvas::Frame,
    x: f32,
    y: f32,
    width: f32,
    height: f32,
    radius: f32,
    fill: Color,
    border: Option<Color>,
) {
    if width <= 0.0 || height <= 0.0 {
        return;
    }
    let path = canvas::Path::rounded_rectangle(
        Point::new(x, y),
        Size::new(width, height),
        iced::border::Radius::new(radius),
    );
    frame.fill(&path, fill);

    if let Some(border_color) = border {
        let inset = 0.5;
        let border_path = canvas::Path::rounded_rectangle(
            Point::new(x + inset, y + inset),
            Size::new((width - 1.0).max(0.0), (height - 1.0).max(0.0)),
            iced::border::Radius::new((radius - inset).max(0.0)),
        );
        frame.stroke(
            &border_path,
            canvas::Stroke::default().with_width(1.0).with_color(border_color),
        );
    }
}

#[allow(clippy::too_many_arguments)]
fn draw_text(
    frame: &mut canvas::Frame,
    content: String,
    x: f32,
    y: f32,
    size: f32,
    color: Color,
    weight: Weight,
    align_x: text::Alignment,
    align_y: Vertical,
) {
    frame.fill_text(canvas::Text {
        content,
        position: Point::new(x, y),
        size: Pixels(size),
        color,
        font: font(weight),
        align_x,
        align_y,
        ..canvas::Text::default()
    });
}

fn draw_card(
    frame: &mut canvas::Frame,
    rect: Rectangle,
    index: usize,
    data: CardData,
    metrics: &Metrics,
) {
    let accent = color(PALETTE[data.accent % PALETTE.len()]);
    draw_rounded_rect(
        frame,
        rect.x,
        rect.y,
        rect.width,
        rect.height,
        12.0,
        SURFACE,
        Some(BORDER),
    );
    let inner = Rectangle {
        x: rect.x + 12.0,
        y: rect.y + 12.0,
        width: rect.width - 24.0,
        height: rect.height - 24.0,
    };

    draw_text(
        frame,
        format!("Item {:02}", index + 1),
        inner.x,
        inner.y,
        11.0,
        MUTED,
        Weight::Medium,
        text::Alignment::Left,
        Vertical::Top,
    );
    let dot_center = Point::new(
        inner.x + inner.width - 4.0,
        inner.y + (metrics.card_title_h - 8.0) / 2.0 + 4.0,
    );
    frame.fill(&canvas::Path::circle(dot_center, 4.0), accent);

    let bottom_h = metrics.card_progress_h.max(5.0);
    let free = (inner.height - metrics.card_title_h - metrics.card_value_h - bottom_h).max(0.0);
    let value_y = inner.y + metrics.card_title_h + free / 2.0;
    draw_text(
        frame,
        format!("{:03}", data.value),
        inner.x,
        value_y,
        24.0,
        FG,
        Weight::Bold,
        text::Alignment::Left,
        Vertical::Top,
    );

    let bottom_top = inner.y + inner.height - bottom_h;
    let row_center_y = bottom_top + bottom_h / 2.0;
    let track_y = row_center_y - 2.5;
    let progress_label = format!("{:03}%", data.progress);
    let track_w = (inner.width - metrics.progress_w[index] - 8.0).max(0.0);
    draw_rounded_rect(
        frame,
        inner.x,
        track_y,
        track_w,
        5.0,
        2.5,
        SURFACE_ALT,
        None,
    );

    let fill_w = track_w * (data.progress as f32 / 100.0);
    if fill_w > 0.0 {
        let fill_radius = 2.5_f32.min(fill_w / 2.0);
        draw_rounded_rect(
            frame,
            inner.x,
            track_y,
            fill_w,
            5.0,
            fill_radius,
            accent,
            None,
        );
    }

    draw_text(
        frame,
        progress_label,
        inner.x + inner.width,
        row_center_y,
        10.0,
        MUTED,
        Weight::Normal,
        text::Alignment::Right,
        Vertical::Center,
    );
}

fn footer_geometry(screen_w: f32, metrics: &Metrics) -> (Rectangle, Rectangle) {
    let content_x = 24.0;
    let content_y = 24.0;
    let content_w = (screen_w - 48.0).max(0.0);
    let grid_y = content_y + 46.0 + 14.0;
    let gap = 12.0;
    let card_h = 100.0;
    let footer_y = grid_y + 5.0 * card_h + 4.0 * gap + 14.0;
    let footer = Rectangle {
        x: content_x,
        y: footer_y,
        width: content_w,
        height: 78.0,
    };
    let inner = Rectangle {
        x: footer.x + 14.0,
        y: footer.y + 14.0,
        width: footer.width - 28.0,
        height: footer.height - 28.0,
    };
    let _ = metrics;
    (footer, inner)
}

fn draw_static_scene(
    frame: &mut canvas::Frame,
    cards: &[CardData; CARDS],
    metrics: &Metrics,
    screen_w: f32,
    screen_h: f32,
) {
    frame.fill_rectangle(Point::ORIGIN, Size::new(screen_w, screen_h), BG);

    let content_x = 24.0;
    let content_y = 24.0;
    let content_w = (screen_w - 48.0).max(0.0);
    let _ = screen_h;

    let header_y = content_y;
    let title = "Random UI Benchmark";
    let subtitle = "seed 0x5EED1234 · 25 cards · 32 bars";
    let title_col_h = metrics.title_h + 2.0 + metrics.subtitle_h;
    let title_col_y = header_y + (46.0 - title_col_h) / 2.0;
    draw_text(
        frame,
        title.to_owned(),
        content_x,
        title_col_y,
        24.0,
        TITLE,
        Weight::Bold,
        text::Alignment::Left,
        Vertical::Top,
    );
    draw_text(
        frame,
        subtitle.to_owned(),
        content_x,
        title_col_y + metrics.title_h + 2.0,
        11.0,
        SUBTITLE,
        Weight::Normal,
        text::Alignment::Left,
        Vertical::Top,
    );

    let grid_y = header_y + 46.0 + 14.0;
    let gap = 12.0;
    let card_h = 100.0;
    let card_w = ((content_w - 4.0 * gap) / 5.0).max(0.0);
    for row in 0..5 {
        for col in 0..5 {
            let index = row * 5 + col;
            let card_rect = Rectangle {
                x: content_x + col as f32 * (card_w + gap),
                y: grid_y + row as f32 * (card_h + gap),
                width: card_w,
                height: card_h,
            };
            draw_card(frame, card_rect, index, cards[index], metrics);
        }
    }

    let (footer, inner) = footer_geometry(screen_w, metrics);
    draw_rounded_rect(
        frame,
        footer.x,
        footer.y,
        footer.width,
        footer.height,
        14.0,
        SURFACE,
        Some(BORDER),
    );

    let live_title = "LIVE SIGNAL";
    let live_h = metrics.live_title_h + 2.0 + metrics.live_frame_h;
    let live_y = inner.y + (inner.height - live_h) / 2.0;
    draw_text(
        frame,
        live_title.to_owned(),
        inner.x,
        live_y,
        9.5,
        MUTED,
        Weight::Semibold,
        text::Alignment::Left,
        Vertical::Top,
    );
}

fn draw_dynamic_scene(
    frame: &mut canvas::Frame,
    frame_idx: u64,
    metrics: &Metrics,
    screen_w: f32,
) {
    let content_x = 24.0;
    let content_y = 24.0;
    let content_w = (screen_w - 48.0).max(0.0);
    let header_y = content_y;

    let pill_w = metrics.pill_w;
    let pill_h = 30.0;
    let pill_x = content_x + content_w - pill_w;
    let pill_y = header_y + (46.0 - pill_h) / 2.0;
    draw_rounded_rect(
        frame,
        pill_x,
        pill_y,
        pill_w,
        pill_h,
        9.0,
        PILL_BG,
        Some(PILL_BORDER),
    );
    draw_text(
        frame,
        format!("FRAME {frame_idx:04}"),
        pill_x + pill_w / 2.0,
        pill_y + pill_h / 2.0,
        12.0,
        PILL_FG,
        Weight::Semibold,
        text::Alignment::Center,
        Vertical::Center,
    );

    let (_footer, inner) = footer_geometry(screen_w, metrics);
    let live_title_h = metrics.live_title_h;
    let live_h = live_title_h + 2.0 + metrics.live_frame_h;
    let live_y = inner.y + (inner.height - live_h) / 2.0;
    draw_text(
        frame,
        format!("frame {frame_idx:04}"),
        inner.x,
        live_y + live_title_h + 2.0,
        11.0,
        FOOTER_FG,
        Weight::Normal,
        text::Alignment::Left,
        Vertical::Top,
    );

    let bars_x = inner.x + 118.0 + 14.0;
    let bars_w = (inner.width - 118.0 - 14.0).max(0.0);
    let bars_h = 46.0;
    let bars_y = inner.y + (inner.height - bars_h) / 2.0;
    let bar_gap = 3.0;
    let bar_w = ((bars_w - (BARS as f32 - 1.0) * bar_gap) / BARS as f32).max(0.0);
    for i in 0..BARS {
        let h = 8.0 + ((i * 17 + frame_idx as usize * 7) % 37) as f32;
        let bar_rect = Rectangle {
            x: bars_x + i as f32 * (bar_w + bar_gap),
            y: bars_y + bars_h - h,
            width: bar_w,
            height: h,
        };
        draw_rounded_rect(
            frame,
            bar_rect.x,
            bar_rect.y,
            bar_rect.width,
            bar_rect.height,
            3.0,
            color(PALETTE[i % PALETTE.len()]),
            None,
        );
    }
}

struct Bench {
    cards: [CardData; CARDS],
    frame: u64,
    animate: bool,
    started: Instant,
    printed_first_render: AtomicBool,
    metrics: OnceLock<Metrics>,
    static_cache: canvas::Cache,
}

#[derive(Debug, Clone, Copy)]
enum Message {
    Tick,
}

impl Bench {
    fn new(started: Instant) -> Self {
        let animate = std::env::var("BENCH_ANIM")
            .map(|value| value != "0")
            .unwrap_or(true);
        Self {
            cards: generate_cards(),
            frame: 0,
            animate,
            started,
            printed_first_render: AtomicBool::new(false),
            metrics: OnceLock::new(),
            static_cache: canvas::Cache::new(),
        }
    }

    fn update(&mut self, message: Message) -> Task<Message> {
        match message {
            Message::Tick => {
                if self.animate {
                    self.frame = self.frame.wrapping_add(1);
                }
            }
        }
        Task::none()
    }

    fn subscription(&self) -> Subscription<Message> {
        if self.animate {
            window::frames().map(|_| Message::Tick)
        } else {
            Subscription::none()
        }
    }

    fn view(&self) -> impl Widget<Message> {
        canvas(self).width(Fill).height(Fill)
    }
}

impl canvas::Program<Message> for Bench {
    type State = ();

    fn draw(
        &self,
        _state: &Self::State,
        renderer: &Renderer,
        _theme: &Theme,
        bounds: Rectangle,
        _cursor: mouse::Cursor,
    ) -> Vec<canvas::Geometry> {
        if !self.printed_first_render.swap(true, Ordering::Relaxed) {
            println!("FIRST_RENDER_US {}", self.started.elapsed().as_micros());
            let _ = std::io::stdout().flush();
        }

        let metrics = self.metrics.get_or_init(|| compute_metrics(&self.cards));
        let size = bounds.size();
        let cards = &self.cards;
        let static_geometry = self.static_cache.draw(renderer, size, |frame| {
            draw_static_scene(frame, cards, metrics, size.width, size.height);
        });
        let mut frame = canvas::Frame::new(renderer, size);
        draw_dynamic_scene(&mut frame, self.frame, metrics, size.width);
        vec![static_geometry, frame.into_geometry()]
    }
}

struct StderrLogger;

static LOGGER: StderrLogger = StderrLogger;

impl log::Log for StderrLogger {
    fn enabled(&self, metadata: &log::Metadata<'_>) -> bool {
        metadata.level() <= log::Level::Info && metadata.target().starts_with("iced_wgpu")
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
        .title("iced Random Benchmark")
        .window_size(Size::new(1080.0, 760.0))
        .centered()
        .theme(Theme::Dark)
        .backend(Backend::Hardware(Api::OpenGL))
        .subscription(Bench::subscription)
        .run()
}
