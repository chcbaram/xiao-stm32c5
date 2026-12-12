//! 범용 스트림 그래프 패널 (64, 60 4절 1 단계). 모듈 종류를 모르고 `STREAM_DESC` 만 보고 그린다.
//!
//! - 같은 단위의 채널끼리 한 그래프 (IMU: g · dps · °C 세 띠).
//! - 가로축은 보드 시각 (받은 때가 아니라 표본 시각, core `series`). 끝 = 마지막 표본, 0 s.
//! - 그리기는 painter 로 직접 (baram-can-studio `graph.rs` 와 같은 방식). 픽셀 칸마다 최소 · 최대.

use std::time::Instant;

use baram_xiao_c5_core::series::Series;
use baram_xiao_c5_proto::stream::{ChDesc, SampleType, StreamData, StreamDesc};
use eframe::egui::{self, Color32, Pos2, Rect, Stroke, Vec2};

use crate::i18n::Tr;
use crate::theme::{self, Tone};

/// 시간 창 (s).
pub const WINDOWS: [f64; 3] = [2.0, 5.0, 10.0];
/// 버퍼에 남기는 시간 (멈추고 뒤로 볼 수 있게, 가장 긴 창보다 길게).
const KEEP_S: f64 = 30.0;

/// 패널이 화면에 바라는 것.
pub enum Action {
    Start(u8),
    Stop(u8),
}

pub struct StreamPanel {
    pub desc: StreamDesc,
    /// 모듈 이름 (MOD_LIST).
    pub title: String,
    series: Series,
    /// 보드가 켜졌다고 답했다.
    pub on: bool,
    /// 사용자가 켜 두었다 (다시 연결되면 다시 켠다, 60 5절).
    pub want_on: bool,
    paused: Option<f64>,
    win: usize,
    groups: Vec<Group>,
}

/// 같은 단위 채널 묶음 = 그래프 띠 하나.
struct Group {
    unit: String,
    ch: Vec<usize>,
    auto: AutoRange,
}

impl StreamPanel {
    pub fn new(desc: StreamDesc, title: String) -> Self {
        let mut p = Self {
            series: Series::new(desc.ch_count as usize, KEEP_S),
            desc,
            title,
            on: false,
            want_on: false,
            paused: None,
            win: 1,
            groups: Vec::new(),
        };
        p.regroup();
        p
    }

    /// 설명이 바뀌었다 (켜기 직전에 다시 읽음). 버퍼를 비운다 — 보드 시각이 다시 시작할 수 있다.
    pub fn set_desc(&mut self, desc: StreamDesc) {
        self.desc = desc;
        self.series.reset(desc.ch_count as usize);
        self.paused = None;
        self.regroup();
    }

    fn regroup(&mut self) {
        self.groups.clear();
        for (i, c) in self.desc.channels().iter().enumerate() {
            let unit = c.unit.as_str().to_string();
            match self.groups.iter_mut().find(|g| g.unit == unit) {
                Some(g) => g.ch.push(i),
                None => self.groups.push(Group { unit, ch: vec![i], auto: AutoRange::default() }),
            }
        }
    }

    /// STREAM 패킷 DATA 하나.
    pub fn feed(&mut self, data: &[u8]) -> Result<(), String> {
        let d = StreamData::decode(data, self.desc.sample_len()).map_err(|e| format!("{e:?}"))?;
        let desc = self.desc;
        self.series.push(d.seq, d.t0_us, d.dt_us, d.n as usize, |k, c| d.value(&desc, k, c));
        Ok(())
    }

    /// 머리 줄 + 그래프 (범용 패널 전체).
    pub fn ui(&mut self, ui: &mut egui::Ui, t: &Tr, online: bool) -> Option<Action> {
        let act = self.header(ui, t, online);
        self.graphs(ui, t);
        act
    }

    /// 머리 줄: 켜기 · 창 · 멈춤 · 받은 수.
    pub fn header(&mut self, ui: &mut egui::Ui, t: &Tr, online: bool) -> Option<Action> {
        let mut act = None;
        let st = self.series.stats();
        // 머리 줄: 켜기 · 창 · 멈춤 · 받은 수
        ui.horizontal(|ui| {
            ui.label(theme::text(ui, format!("{}  #{}", self.title, self.desc.id), Tone::Head));
            theme::dot(ui, self.on, if self.on { Tone::Ok } else { Tone::Dim });
            let label = if self.on { t.stream_stop } else { t.stream_start };
            // 켜기 ↔ 끄기로 글자가 바뀌어도 폭이 같게 (옆 것들이 밀리지 않는다)
            let clicked = ui
                .add_enabled_ui(online, |ui| theme::fixed_button(ui, label, &[t.stream_start, t.stream_stop]))
                .inner
                .clicked();
            if clicked {
                act = Some(if self.on { Action::Stop(self.desc.id) } else { Action::Start(self.desc.id) });
            }
            theme::sep(ui);
            for (i, w) in WINDOWS.iter().enumerate() {
                ui.selectable_value(&mut self.win, i, format!("{w} s"));
            }
            theme::sep(ui);
            let pl = if self.paused.is_some() { t.resume } else { t.pause };
            if theme::fixed_button(ui, pl, &[t.pause, t.resume]).clicked() {
                self.paused = match self.paused {
                    Some(_) => None,
                    None => self.series.last_t(),
                };
            }
            theme::sep(ui);
            let rate = if st.rate_hz > 0.0 { format!("{:.1} Hz", st.rate_hz) } else { "-".into() };
            ui.label(theme::text(ui, format!("{rate}  ({:.0} Hz)", self.desc.rate_hz), Tone::Dim))
                .on_hover_text(t.stream_rate_tip);
            ui.label(theme::text(ui, format!("{} {}", t.stream_samples, st.samples), Tone::Dim));
            let miss_tone = if st.missed > 0 || st.gaps > 0 { Tone::Warn } else { Tone::Dim };
            ui.label(theme::text(
                ui,
                format!("{} {}  {} {}", t.stream_missed, st.missed, t.stream_gaps, st.gaps),
                miss_tone,
            ))
            .on_hover_text(t.stream_missed_tip);
        });
        act
    }

    /// 단위별 그래프 띠. 남은 높이를 모두 쓴다.
    pub fn graphs(&mut self, ui: &mut egui::Ui, t: &Tr) {
        let Some(last) = self.paused.or(self.series.last_t()) else {
            theme::inset(ui, |ui| {
                ui.add_space(8.0);
                ui.label(theme::text(ui, if self.on { t.stream_waiting } else { t.stream_off }, Tone::Dim));
            });
            return;
        };
        let x1 = last;
        let x0 = x1 - WINDOWS[self.win];
        let n = self.groups.len().max(1);
        let avail = ui.available_size();
        let strip_h = ((avail.y - 4.0) / n as f32).max(60.0);
        let now = Instant::now();
        for gi in 0..self.groups.len() {
            let (rect, _) = ui.allocate_exact_size(Vec2::new(avail.x, strip_h), egui::Sense::hover());
            self.strip(ui, rect, gi, x0, x1, now, gi + 1 == self.groups.len());
        }
        if self.on && self.paused.is_none() {
            ui.ctx().request_repaint_after(std::time::Duration::from_millis(33));
        }
    }

    #[allow(clippy::too_many_arguments)]
    fn strip(&mut self, ui: &egui::Ui, rect: Rect, gi: usize, x0: f64, x1: f64, now: Instant, last_strip: bool) {
        let font = egui::TextStyle::Body.resolve(ui.style());
        let small = egui::TextStyle::Small.resolve(ui.style());
        let dim = theme::tone(ui, Tone::Dim);
        let grid = ui.visuals().widgets.noninteractive.bg_stroke.color;
        let title_h = font.size + 6.0;
        let time_h = if last_strip { small.size + 6.0 } else { 4.0 };
        let left = 64.0;
        let plot = Rect::from_min_max(
            Pos2::new(rect.left() + left, rect.top() + title_h),
            Pos2::new(rect.right() - 8.0, rect.bottom() - time_h),
        );
        let painter = ui.painter_at(rect);
        let g = &mut self.groups[gi];

        // 범례: ■ 이름 값 …  (단위)
        let mut x = rect.left() + theme::TEXT_INSET;
        for &c in &g.ch {
            let color = theme::series(ui, c);
            let name = self.desc.ch[c].name.as_str();
            let ch = &self.desc.ch[c];
            let v = fmt_value(self.series.last(c), int_digits(ch, self.desc.sample_type), decimals(ch.scale));
            let r = painter.text(Pos2::new(x, rect.top()), egui::Align2::LEFT_TOP, "■", font.clone(), color);
            x = r.right() + 4.0;
            let r = painter.text(
                Pos2::new(x, rect.top()),
                egui::Align2::LEFT_TOP,
                name,
                font.clone(),
                theme::tone(ui, Tone::Head),
            );
            x = r.right() + 6.0;
            // 값 칸은 늘 같은 글자 수 (고정폭 글꼴) — 값이 바뀌어도 칸 · 다음 채널이 움직이지 않는다
            let r = painter.text(Pos2::new(x, rect.top()), egui::Align2::LEFT_TOP, v, font.clone(), color);
            x = r.right() + 16.0;
        }
        painter.text(Pos2::new(plot.right(), rect.top()), egui::Align2::RIGHT_TOP, &g.unit, font.clone(), dim);

        // Y 범위: 묶음 채널 모두의 최소 · 최대
        let (dmin, dmax) =
            g.ch.iter()
                .filter_map(|&c| self.series.min_max(c, x0, x1))
                .fold((f64::INFINITY, f64::NEG_INFINITY), |(a, b), (lo, hi)| (a.min(lo as f64), b.max(hi as f64)));
        let (lo, hi) = g.auto.update(dmin, dmax, now);
        painter.rect_filled(plot, 0.0, theme::pal(ui).bg);
        let to_y = |v: f64| plot.bottom() - ((v - lo) / (hi - lo)) as f32 * plot.height();
        let to_x = |t: f64| plot.left() + ((t - x0) / (x1 - x0)) as f32 * plot.width();
        let max_y_ticks = ((plot.height() / 18.0) as usize).max(2);
        let step = nice_step(hi - lo, max_y_ticks);
        let mut last_label: Option<f32> = None;
        for v in nice_ticks(lo, hi, max_y_ticks) {
            let y = to_y(v);
            painter.hline(plot.x_range(), y, Stroke::new(1.0, grid));
            let half = small.size * 0.6;
            let ty = y.clamp(plot.top() + half, (plot.bottom() - half).max(plot.top() + half));
            if last_label.is_some_and(|l| (l - ty).abs() < small.size) {
                continue;
            }
            last_label = Some(ty);
            painter.text(
                Pos2::new(plot.left() - 6.0, ty),
                egui::Align2::RIGHT_CENTER,
                format_tick(v, step),
                small.clone(),
                dim,
            );
        }
        if lo < 0.0 && hi > 0.0 {
            painter.hline(plot.x_range(), to_y(0.0), Stroke::new(1.0, dim));
        }
        // 시간 눈금: 끝(마지막 표본) = 0 s
        let xt = ((plot.width() / 90.0) as usize).max(2);
        let ticks = nice_ticks(x0 - x1, 0.0, xt);
        for &rt in &ticks {
            painter.vline(to_x(x1 + rt), plot.y_range(), Stroke::new(1.0, grid));
        }
        // 선
        let width = plot.width().max(2.0) as usize;
        let clip = ui.painter_at(plot);
        for &c in &g.ch {
            let color: Color32 = theme::series(ui, c);
            let env = self.series.envelope(c, x0, x1, width);
            let mut line = Vec::with_capacity(env.len() * 2);
            for (t, a, b) in env {
                let px = to_x(t);
                line.push(Pos2::new(px, to_y(a as f64)));
                if b != a {
                    line.push(Pos2::new(px, to_y(b as f64)));
                }
            }
            if line.len() >= 2 {
                clip.add(egui::Shape::line(line, Stroke::new(1.5, color)));
            }
        }
        painter.rect_stroke(plot, 0.0, Stroke::new(1.0, grid), egui::StrokeKind::Inside);
        if last_strip {
            let step = nice_step(x1 - x0, xt);
            let band = Rect::from_min_max(Pos2::new(rect.left(), plot.bottom()), rect.right_bottom());
            for &rt in &ticks {
                // 끝 눈금(0 s)은 그림 오른쪽 끝이라 가운데 맞추면 잘린다 — 오른쪽 맞춤
                let x = to_x(x1 + rt);
                let align =
                    if x > plot.right() - 20.0 { egui::Align2::RIGHT_CENTER } else { egui::Align2::CENTER_CENTER };
                ui.painter_at(band).text(
                    Pos2::new(x.min(plot.right()), band.center().y),
                    align,
                    format!("{}s", format_tick(rt, step)),
                    small.clone(),
                    dim,
                );
            }
        }
    }
}

/// 채널의 소수 자릿수: 원시 1 LSB 가 보이는 만큼 (acc 0.000122 g → 4, gyro 0.07 dps → 2, 온도 1/256 → 3).
fn decimals(scale: f32) -> usize {
    if !(scale.is_finite() && scale > 0.0) {
        return 3;
    }
    (-scale.abs().log10()).ceil().clamp(0.0, 4.0) as usize
}

/// 채널의 정수 자릿수: 원시 형의 끝값으로 낼 수 있는 가장 큰 화면 값 (acc ±4 g → 1, gyro ±2293 → 4, 온도 153 → 3).
fn int_digits(ch: &ChDesc, ty: SampleType) -> usize {
    let raw_max = match ty {
        SampleType::I16 => 32768.0,
        SampleType::U16 => 65535.0,
        SampleType::I32 | SampleType::F32 => return 6,
    };
    let m = ((raw_max + ch.offset.abs()) * ch.scale.abs()) as f64;
    if !(m.is_finite() && m >= 1.0) {
        return 1;
    }
    (m.log10().floor() as usize + 1).clamp(1, 6)
}

/// 범례 값: 자릿수 고정, 부호 늘 붙임 — 값이 바뀌어도 글자 수가 같다. 값이 없으면 같은 폭의 `-`.
fn fmt_value(v: Option<f32>, int: usize, dec: usize) -> String {
    // 부호 1 + 정수 + 점 1 + 소수
    let w = 1 + int + if dec == 0 { 0 } else { 1 + dec };
    match v {
        Some(v) => format!("{v:>+w$.dec$}"),
        None => format!("{:>w$}", "-"),
    }
}

/// 자동 Y 범위 (baram-can-studio `graph.rs` 와 같음). 넓히기는 바로, 좁히기는 1 초 유지될 때만.
#[derive(Default)]
struct AutoRange {
    lo: Option<f64>,
    hi: Option<f64>,
    shrink_since: Option<Instant>,
}

impl AutoRange {
    fn update(&mut self, dmin: f64, dmax: f64, now: Instant) -> (f64, f64) {
        if !(dmin.is_finite() && dmax.is_finite()) {
            return match (self.lo, self.hi) {
                (Some(l), Some(h)) => (l, h),
                _ => (-1.0, 1.0),
            };
        }
        let (mut dmin, mut dmax) = (dmin, dmax);
        // 잡음만 있을 때 너무 확대되지 않게: 범위가 아주 작으면 넓힌다
        let min_span = dmax.abs().max(dmin.abs()).max(1e-3) * 0.02;
        if dmax - dmin < min_span {
            let mid = (dmax + dmin) / 2.0;
            dmin = mid - min_span / 2.0;
            dmax = mid + min_span / 2.0;
        }
        let pad = (dmax - dmin) * 0.05;
        let (tlo, thi) = (dmin - pad, dmax + pad);
        match (self.lo, self.hi) {
            (Some(lo), Some(hi)) if tlo < lo || thi > hi => {
                self.lo = Some(lo.min(tlo));
                self.hi = Some(hi.max(thi));
                self.shrink_since = None;
            }
            (Some(lo), Some(hi)) if (thi - tlo) < (hi - lo) * 0.7 => match self.shrink_since {
                None => self.shrink_since = Some(now),
                Some(t) if now.duration_since(t).as_secs_f64() >= 1.0 => {
                    self.lo = Some(tlo);
                    self.hi = Some(thi);
                    self.shrink_since = None;
                }
                _ => {}
            },
            (Some(_), Some(_)) => self.shrink_since = None,
            _ => {
                self.lo = Some(tlo);
                self.hi = Some(thi);
            }
        }
        (self.lo.unwrap_or(tlo), self.hi.unwrap_or(thi))
    }
}

/// 1-2-5 간격.
fn nice_step(span: f64, max_ticks: usize) -> f64 {
    let raw = span / max_ticks.max(1) as f64;
    if raw <= 0.0 || !raw.is_finite() {
        return 1.0;
    }
    let mag = 10f64.powf(raw.log10().floor());
    for m in [1.0, 2.0, 5.0, 10.0] {
        if m * mag >= raw * (1.0 - 1e-9) {
            return m * mag;
        }
    }
    10.0 * mag
}

fn nice_ticks(lo: f64, hi: f64, max_ticks: usize) -> Vec<f64> {
    if !(lo.is_finite() && hi.is_finite()) || hi <= lo {
        return Vec::new();
    }
    let step = nice_step(hi - lo, max_ticks);
    let mut v = Vec::new();
    let mut i = (lo / step - 1e-9).ceil();
    while i * step <= hi + step * 1e-9 && v.len() < 100 {
        v.push(i * step);
        i += 1.0;
    }
    v
}

fn format_tick(v: f64, step: f64) -> String {
    let v = if v.abs() < step * 1e-9 { 0.0 } else { v };
    if v.abs() >= 1e6 || (step > 0.0 && step < 1e-4) {
        return format!("{v:.3e}");
    }
    let decimals = if step < 1.0 { (-step.log10().floor()) as usize } else { 0 };
    format!("{v:.decimals$}")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ticks() {
        assert_eq!(nice_step(10.0, 5), 2.0);
        assert_eq!(nice_ticks(-5.0, 0.0, 5), [-5.0, -4.0, -3.0, -2.0, -1.0, 0.0]);
        assert_eq!(format_tick(-2.5, 0.5), "-2.5");
    }

    #[test]
    fn legend_value_width_is_fixed() {
        assert_eq!(decimals(0.000122), 4);
        assert_eq!(decimals(0.07), 2);
        assert_eq!(decimals(1.0 / 256.0), 3);
        let gyro = ChDesc::new("gyro_x", "dps", 0.07, 0.0);
        let temp = ChDesc::new("temp", "°C", 1.0 / 256.0, 6400.0);
        assert_eq!(int_digits(&ChDesc::new("acc_x", "g", 0.000122, 0.0), SampleType::I16), 1);
        assert_eq!(int_digits(&gyro, SampleType::I16), 4);
        assert_eq!(int_digits(&temp, SampleType::I16), 3);
        let w = |v: Option<f32>| fmt_value(v, 4, 2).chars().count();
        assert_eq!(fmt_value(Some(-2.45), 4, 2), "   -2.45");
        assert!([Some(0.0), Some(-12.67), Some(561.3), Some(-1999.9), None].iter().all(|&v| w(v) == 8));
    }

    #[test]
    fn auto_range_keeps_tiny_noise_readable() {
        let mut a = AutoRange::default();
        let (lo, hi) = a.update(0.9999, 1.0001, Instant::now());
        assert!(hi - lo >= 0.02 * 0.99);
    }
}
