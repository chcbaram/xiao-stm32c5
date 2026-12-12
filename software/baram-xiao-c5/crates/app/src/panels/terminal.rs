//! CLI 터미널 위젯 (69, 60 7절). 보드 CDC 0 을 GUI 안에서.
//!
//! - 화면 모델은 `core::term::Term`. 여기서는 보이는 줄만 그리고, 키 · 마우스를 받는다.
//! - 로컬 에코를 하지 않는다. 줄 편집 · 이력은 펌웨어 `cli.c` 가 한다.
//! - 포커스가 있으면 Tab · 화살표 · Esc 도 보드로 (egui 포커스 이동에 쓰지 않는다). GUI 단축키는 macOS `Cmd` 만.
//! - 강조 (baram-term 규칙): 색이 없는 줄의 `[OK]` 초록 · `[E_]` 빨강 · `[W_]` 노랑, 줄 처음 `cli# ` 프롬프트.

use std::sync::mpsc::Sender;
use std::time::{Duration, Instant};

use baram_xiao_c5_core::term::{keys, Attr, Color, Line, Term, SCROLLBACK};
use eframe::egui::{self, text::LayoutJob, Color32, FontId, Stroke, TextFormat};

use crate::theme::{self, Tone};

const PROMPT: &str = "cli# ";
const RECONNECTED: &str = "── reconnected ──";
/// 종(BEL)을 받으면 이만큼 표시.
const BELL_SHOW: Duration = Duration::from_millis(300);

/// 선택 위치: (줄 — 스크롤백에서 버린 줄까지 센 번호, 칸).
type Pos = (u64, usize);

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Port {
    /// 아직 연결하지 않음.
    None,
    Open,
    /// 열지 못했거나 잃었다 (까닭).
    Closed(String),
}

pub struct Terminal {
    term: Term,
    tx: Option<Sender<Vec<u8>>>,
    pub port: Port,
    /// 한 번이라도 열었으면 다음에 열 때 `── reconnected ──` 를 넣는다.
    opened_once: bool,
    /// 화면 맨 위 줄 (None = 맨 아래를 따라간다).
    scroll: Option<u64>,
    sel: Option<(Pos, Pos)>,
    bells: (u32, Option<Instant>),
}

impl Terminal {
    pub fn new() -> Self {
        Self {
            term: Term::new(SCROLLBACK),
            tx: None,
            port: Port::None,
            opened_once: false,
            scroll: None,
            sel: None,
            bells: (0, None),
        }
    }

    pub fn opened(&mut self, tx: Sender<Vec<u8>>) {
        if self.opened_once {
            self.term.mark(RECONNECTED);
        }
        self.opened_once = true;
        self.tx = Some(tx);
        self.port = Port::Open;
    }

    pub fn closed(&mut self, why: String) {
        self.tx = None;
        self.port = Port::Closed(why);
    }

    /// 보드가 끊겼다 (화면이 끊음 · 포트 잃음). 스크롤백은 둔다.
    pub fn detached(&mut self) {
        self.tx = None;
        if self.port == Port::Open {
            self.port = Port::None;
        }
    }

    pub fn feed(&mut self, b: &[u8]) {
        self.term.feed(b);
        if self.term.bells() != self.bells.0 {
            self.bells = (self.term.bells(), Some(Instant::now()));
        }
    }

    pub fn clear(&mut self) {
        self.term.clear();
        self.sel = None;
        self.scroll = None;
    }

    pub fn is_open(&self) -> bool {
        self.tx.is_some()
    }

    /// 해석하지 않고 버린 코드 수 (개발용, 상태 줄 툴팁).
    pub fn unknown(&self) -> u32 {
        self.term.unknown()
    }

    pub fn bell_on(&self) -> bool {
        self.bells.1.is_some_and(|t| t.elapsed() < BELL_SHOW)
    }

    fn send(&mut self, b: &[u8]) {
        if b.is_empty() {
            return;
        }
        if let Some(tx) = &self.tx {
            let _ = tx.send(b.to_vec());
            self.scroll = None;
        }
    }

    /// 남은 자리를 모두 쓴다.
    pub fn ui(&mut self, ui: &mut egui::Ui, tip: &str) {
        let font = egui::TextStyle::Body.resolve(ui.style());
        let row_h = ui.text_style_height(&egui::TextStyle::Body);
        let cw = ui.painter().layout_no_wrap("M".into(), font.clone(), Color32::WHITE).size().x;
        let (rect, resp) = ui.allocate_exact_size(ui.available_size(), egui::Sense::click_and_drag());
        let resp = resp.on_hover_text_at_pointer(tip);
        let id = resp.id;
        let pad = theme::TEXT_INSET;
        let text_rect = rect.shrink2(egui::vec2(pad, 2.0));
        let cols = ((text_rect.width() - 8.0) / cw).floor().max(1.0) as usize;
        let rows = (text_rect.height() / row_h).floor().max(1.0) as usize;
        self.term.resize(cols, rows);

        let len = self.term.len();
        let dropped = self.term.dropped();
        let bottom_first = len.saturating_sub(rows) as u64 + dropped;
        let first = match self.scroll {
            Some(s) if s < bottom_first => s.max(dropped),
            _ => {
                self.scroll = None;
                bottom_first
            }
        };
        let first_idx = (first - dropped) as usize;

        // ── 마우스
        let to_pos = |p: egui::Pos2| -> Pos {
            let r = ((p.y - text_rect.top()) / row_h).floor().max(0.0) as u64;
            let c = ((p.x - text_rect.left()) / cw).round().max(0.0) as usize;
            (first + r, c)
        };
        if resp.clicked() || resp.drag_started() {
            resp.request_focus();
        }
        if resp.drag_started() {
            if let Some(p) = resp.interact_pointer_pos() {
                self.sel = Some((to_pos(p), to_pos(p)));
            }
        } else if resp.dragged() {
            if let (Some(p), Some(s)) = (resp.interact_pointer_pos(), self.sel.as_mut()) {
                s.1 = to_pos(p);
            }
        } else if resp.clicked() {
            self.sel = None;
        }
        if resp.hovered() {
            let dy = ui.input(|i| i.smooth_scroll_delta.y);
            if dy != 0.0 {
                self.scroll_by(-(dy / row_h).round() as i64, first, bottom_first);
            }
        }

        // ── 키
        let focused = resp.has_focus();
        if focused {
            ui.memory_mut(|m| {
                m.set_focus_lock_filter(
                    id,
                    egui::EventFilter { tab: true, horizontal_arrows: true, vertical_arrows: true, escape: true },
                )
            });
            let events = ui.input(|i| i.events.clone());
            for e in events {
                self.event(ui, e, rows, first, bottom_first);
            }
        }

        // ── 그리기
        let painter = ui.painter_at(rect);
        let p = theme::pal(ui);
        painter.rect_filled(rect, 0.0, p.bg);
        if focused {
            painter.rect_stroke(rect.shrink(0.5), 0.0, Stroke::new(1.0, p.border), egui::StrokeKind::Inside);
        }
        let sel = self.sel.map(|(a, b)| if a <= b { (a, b) } else { (b, a) });
        for r in 0..rows {
            let Some(line) = self.term.line(first_idx + r) else { break };
            let g = first + r as u64;
            let job = layout(ui, line, &font, sel, g);
            let galley = painter.layout_job(job);
            painter.galley(egui::pos2(text_rect.left(), text_rect.top() + r as f32 * row_h), galley, p.fg);
        }
        let (crow, ccol) = self.term.cursor();
        let crow_g = crow as u64 + dropped;
        if self.term.cursor_visible() && self.is_open() && crow_g >= first && crow_g < first + rows as u64 {
            let x = text_rect.left() + ccol as f32 * cw;
            let y = text_rect.top() + (crow_g - first) as f32 * row_h;
            let c = egui::Rect::from_min_size(egui::pos2(x, y), egui::vec2(cw, row_h));
            if focused {
                painter.rect_filled(c, 0.0, p.info.gamma_multiply(0.6));
            } else {
                painter.rect_stroke(c, 0.0, Stroke::new(1.0, p.dim), egui::StrokeKind::Inside);
            }
        }
        // 스크롤 위치 표시 (위를 보고 있을 때만)
        if self.scroll.is_some() && len > rows {
            let h = rect.height() * rows as f32 / len as f32;
            let y = rect.top() + rect.height() * first_idx as f32 / len as f32;
            let bar = egui::Rect::from_min_size(egui::pos2(rect.right() - 4.0, y), egui::vec2(3.0, h.max(8.0)));
            painter.rect_filled(bar, 1.0, p.dim);
        }
    }

    fn scroll_by(&mut self, d: i64, first: u64, bottom_first: u64) {
        let to = (first as i64 + d).max(self.term.dropped() as i64) as u64;
        self.scroll = if to >= bottom_first { None } else { Some(to) };
    }

    fn event(&mut self, ui: &egui::Ui, e: egui::Event, rows: usize, first: u64, bottom_first: u64) {
        use keys::Key as K;
        match e {
            egui::Event::Text(s) | egui::Event::Ime(egui::ImeEvent::Commit(s)) => {
                let mut out = String::new();
                keys::typed(&s, &mut out);
                self.send(out.as_bytes());
            }
            egui::Event::Paste(s) => self.send(&keys::paste(&s)),
            egui::Event::Copy | egui::Event::Cut => match self.selected_text() {
                Some(s) => ui.ctx().copy_text(s),
                // macOS 밖에서는 Ctrl+C 가 Copy 로 온다: 선택이 없으면 보드로
                None => self.send(&[0x03]),
            },
            egui::Event::Key { key, pressed: true, modifiers, .. } => {
                if modifiers.mac_cmd {
                    return;
                }
                let k = match key {
                    egui::Key::Enter => Some(K::Enter),
                    egui::Key::Backspace => Some(K::Backspace),
                    egui::Key::Delete => Some(K::Delete),
                    egui::Key::ArrowLeft => Some(K::Left),
                    egui::Key::ArrowRight => Some(K::Right),
                    egui::Key::ArrowUp => Some(K::Up),
                    egui::Key::ArrowDown => Some(K::Down),
                    egui::Key::Home => Some(K::Home),
                    egui::Key::End => Some(K::End),
                    egui::Key::Tab => Some(K::Tab),
                    egui::Key::Escape => Some(K::Escape),
                    egui::Key::PageUp => {
                        self.scroll_by(-(rows as i64 - 1), first, bottom_first);
                        None
                    }
                    egui::Key::PageDown => {
                        self.scroll_by(rows as i64 - 1, first, bottom_first);
                        None
                    }
                    _ => None,
                };
                if let Some(k) = k {
                    self.send(keys::bytes(k));
                } else if modifiers.ctrl {
                    if let Some(b) = key.name().chars().next().filter(|_| key.name().len() == 1).and_then(keys::ctrl) {
                        self.send(&[b]);
                    }
                }
            }
            _ => {}
        }
    }

    fn selected_text(&self) -> Option<String> {
        let ((l0, c0), (l1, c1)) = self.sel.map(|(a, b)| if a <= b { (a, b) } else { (b, a) })?;
        if (l0, c0) == (l1, c1) {
            return None;
        }
        let dropped = self.term.dropped();
        let mut out = String::new();
        for g in l0.max(dropped)..=l1 {
            let Some(line) = self.term.line((g - dropped) as usize) else { break };
            let t: Vec<char> = line.cells.iter().map(|c| c.ch).collect();
            let a = if g == l0 { c0.min(t.len()) } else { 0 };
            let b = if g == l1 { c1.min(t.len()) } else { t.len() };
            out.extend(t[a..b.max(a)].iter());
            if g != l1 {
                out.push('\n');
            }
        }
        Some(out)
    }
}

/// 줄 하나 → 글자 모양 묶음. 색 없는 줄에는 강조 규칙을 입힌다.
fn layout(ui: &egui::Ui, line: &Line, font: &FontId, sel: Option<(Pos, Pos)>, g: u64) -> LayoutJob {
    let p = theme::pal(ui);
    let text = line.text();
    let base = if line.mark {
        Tone::Dim
    } else if line.styled() {
        Tone::Normal
    } else if text.trim_start().starts_with("[OK]") {
        Tone::Ok
    } else if text.trim_start().starts_with("[E_]") {
        Tone::Err
    } else if text.trim_start().starts_with("[W_]") {
        Tone::Warn
    } else {
        Tone::Normal
    };
    let prompt = !line.styled() && text.starts_with(PROMPT);
    let in_sel = |c: usize| match sel {
        Some(((l0, c0), (l1, c1))) => (g > l0 || (g == l0 && c >= c0)) && (g < l1 || (g == l1 && c < c1)),
        None => false,
    };
    let fmt = |i: usize, a: Attr| -> TextFormat {
        let tone = if prompt && i < PROMPT.len() { Tone::Info } else { base };
        let mut fg = match a.fg {
            Color::Default if a.bold => theme::tone(ui, Tone::Head),
            Color::Default => theme::tone(ui, tone),
            Color::Idx(n) if a.bold && n < 8 => theme::term_color(ui, n + 8),
            Color::Idx(n) => theme::term_color(ui, n),
            Color::Rgb(r, g, b) => theme::rgb(r, g, b),
        };
        let mut bg = match a.bg {
            Color::Default => Color32::TRANSPARENT,
            Color::Idx(n) => theme::term_color(ui, n),
            Color::Rgb(r, g, b) => theme::rgb(r, g, b),
        };
        if a.reverse {
            (fg, bg) = (if bg == Color32::TRANSPARENT { p.bg } else { bg }, fg);
        }
        if in_sel(i) {
            (fg, bg) = (p.sel_fg, p.sel_bg);
        }
        TextFormat {
            font_id: font.clone(),
            color: fg,
            background: bg,
            underline: if a.underline { Stroke::new(1.0, fg) } else { Stroke::NONE },
            ..Default::default()
        }
    };
    let mut job = LayoutJob::default();
    let mut run = String::new();
    let mut cur: Option<TextFormat> = None;
    for (i, c) in line.cells.iter().enumerate() {
        let f = fmt(i, c.attr);
        if cur.as_ref().is_some_and(|x| *x != f) {
            job.append(&std::mem::take(&mut run), 0.0, cur.take().unwrap());
        }
        cur = Some(f);
        run.push(c.ch);
    }
    if let Some(f) = cur {
        job.append(&run, 0.0, f);
    }
    job
}
