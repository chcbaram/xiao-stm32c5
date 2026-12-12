//! IMU 전용 패널 (64-2, 60 8절). 범용 그래프 위에 3D 자세 상자 · 자세 숫자 · 필터 조작을 얹는다.
//!
//! - 채널은 이름(`acc_x` … `gyro_z`)으로 찾는다. 없으면 범용 패널로 (`make`).
//! - 같은 표본으로 필터 넷(보완 · Mahony · Madgwick · ESKF, 64b-1)을 함께 돌린다. 주 필터는 상자, 고른 다른 하나는 유령 상자 (선만).
//! - 조작 칸은 이름 왼쪽 · 칸 오른쪽 끝 ([`super::form`], 사용자 지적 2026-12-13).
//! - 적분 간격은 보드 시각 (표본 µs). 첫 표본 · 설명이 바뀜 · 0.5 s 넘는 빈 곳이면 가속도로 다시 시작.
//! - 자이로 보정값(가만히 3 s 평균)은 필터에 넣기 전에 뺀다. 그다음 yaw 흐름 줄이기(`YawAid`: 데드밴드 · 정지 자동 보정).

use baram_xiao_c5_core::attitude::{
    wrap, CalResult, Complementary, Eskf, Filter, GyroCal, Madgwick, Mahony, Quat, YawAid, YawDrift,
};
use baram_xiao_c5_proto::stream::{StreamData, StreamDesc};
use eframe::egui::{self, RichText};

use super::attitude_box::{self, View};
use super::stream::{Action, StreamPanel};
use super::{form, Board, ModulePanel};
use crate::i18n::Tr;
use crate::theme::{self, Tone};

const NAMES: [&str; 6] = ["acc_x", "acc_y", "acc_z", "gyro_x", "gyro_y", "gyro_z"];
/// 이보다 긴 빈 곳이면 필터를 다시 시작한다 (s).
const RESTART_GAP_S: f64 = 0.5;
/// 자이로 보정: 모으는 시간 (보드 시각 s) · 흔들림 문턱 (표준편차 dps). 이 보드 잡음 std 1 ~ 4 dps (31).
const CAL_S: f64 = 3.0;
const CAL_MAX_STD: f32 = 10.0;
/// yaw 흐름을 재는 구간 (s).
const DRIFT_SPAN_S: f64 = 30.0;

#[derive(Clone, Copy, PartialEq, Eq)]
enum Main {
    Comp,
    Mahony,
    Madgwick,
    Eskf,
}

impl Main {
    const ALL: [Main; 4] = [Main::Comp, Main::Mahony, Main::Madgwick, Main::Eskf];

    fn label(self, t: &Tr) -> &'static str {
        match self {
            Main::Comp => t.imu_comp,
            Main::Mahony => t.imu_mahony,
            Main::Madgwick => t.imu_madgwick,
            Main::Eskf => t.imu_eskf,
        }
    }
}

enum Cal {
    Idle,
    /// 모으는 중: 시작한 보드 시각.
    Run(GyroCal, f64),
    Done(CalResult),
}

pub struct ImuPanel {
    g: StreamPanel,
    /// 채널 자리: acc x y z, gyro x y z.
    idx: Option<[usize; 6]>,
    comp: Complementary,
    mahony: Mahony,
    madgwick: Madgwick,
    eskf: Eskf,
    main: Main,
    ghost: bool,
    /// 유령 상자로 그릴 필터.
    other: Main,
    /// 유령 상자의 yaw 를 주 필터에 맞춘다 (기울기 차이만 본다).
    ghost_align: bool,
    /// 앞 표본의 보드 시각 (µs, 넘침 그대로). None = 다음 표본에서 다시 시작.
    last_us: Option<u32>,
    /// 풀어 놓은 보드 시각 (s).
    t_s: f64,
    gyro_off: [f32; 3],
    cal: Cal,
    /// 표시 yaw 에서 뺄 값 (rad). [Yaw 0].
    yaw0: f32,
    drift: YawDrift,
    aid: YawAid,
    view: View,
}

impl ImuPanel {
    /// IMU 채널(`acc_x` … `gyro_z`)이 다 있나. 없으면 범용 그래프로 (`make`).
    pub fn fits(desc: &StreamDesc) -> bool {
        find(desc).is_some()
    }

    pub fn new(g: StreamPanel) -> Self {
        Self {
            idx: find(&g.desc),
            g,
            comp: Complementary::new(0.98),
            mahony: Mahony::new(1.0, 0.1),
            madgwick: Madgwick::new(0.1, 0.0),
            eskf: Eskf::new(),
            main: Main::Mahony,
            ghost: true,
            other: Main::Eskf,
            ghost_align: false,
            last_us: None,
            t_s: 0.0,
            gyro_off: [0.0; 3],
            cal: Cal::Idle,
            yaw0: 0.0,
            drift: YawDrift::new(DRIFT_SPAN_S),
            aid: YawAid::new(),
            view: View::default(),
        }
    }

    fn restart(&mut self) {
        self.last_us = None;
        self.drift.clear();
        self.aid.reset(true);
    }

    fn filter(&self, k: Main) -> &dyn Filter {
        match k {
            Main::Comp => &self.comp,
            Main::Mahony => &self.mahony,
            Main::Madgwick => &self.madgwick,
            Main::Eskf => &self.eskf,
        }
    }

    fn main_filter(&self) -> &dyn Filter {
        self.filter(self.main)
    }

    fn other_filter(&self) -> &dyn Filter {
        self.filter(self.other)
    }

    fn filters_mut(&mut self) -> [&mut dyn Filter; 4] {
        [&mut self.comp, &mut self.mahony, &mut self.madgwick, &mut self.eskf]
    }

    /// 표본 하나: 필터 넷 · 보정 · 흐름.
    fn sample(&mut self, t_us: u32, acc: [f32; 3], gyro_raw: [f32; 3]) {
        let gyro = [gyro_raw[0] - self.gyro_off[0], gyro_raw[1] - self.gyro_off[1], gyro_raw[2] - self.gyro_off[2]];
        let dt = self.last_us.map(|l| t_us.wrapping_sub(l) as f64 / 1e6);
        self.last_us = Some(t_us);
        match dt {
            Some(dt) if dt > 0.0 && dt <= RESTART_GAP_S => {
                self.t_s += dt;
                let gyro = self.aid.apply(self.main_filter().quat(), acc, gyro, dt as f32);
                for f in self.filters_mut() {
                    f.update(acc, gyro, dt as f32);
                }
            }
            _ => {
                for f in self.filters_mut() {
                    f.reset(acc);
                }
                self.drift.clear();
            }
        }
        if let Cal::Run(c, t0) = &mut self.cal {
            c.push(gyro_raw);
            if self.t_s - *t0 >= CAL_S {
                let r = c.finish(CAL_MAX_STD);
                self.cal = match r {
                    Some(r) => Cal::Done(r),
                    None => Cal::Idle,
                };
                if let Some(CalResult::Ok(off)) = r {
                    self.gyro_off = off;
                    self.restart();
                    self.aid.reset(false);
                }
            }
        }
        let yaw = self.main_filter().quat().euler().2;
        self.drift.push(self.t_s, yaw);
    }

    /// 유령 상자 자세: 다른 필터. `ghost_align` 이면 yaw 를 주 필터에 맞춘다.
    fn ghost_quat(&self) -> Quat {
        let g = self.other_filter().quat();
        if !self.ghost_align {
            return self.shown(g);
        }
        let dy = self.main_filter().quat().euler().2 - g.euler().2;
        self.shown(Quat::from_yaw(dy).mul(&g))
    }

    /// 상자 · 숫자에 쓰는 자세: [Yaw 0] 을 뺀 것.
    fn shown(&self, q: Quat) -> Quat {
        Quat::from_yaw(-self.yaw0).mul(&q)
    }

    fn controls(&mut self, ui: &mut egui::Ui, t: &Tr) {
        let q = self.shown(self.main_filter().quat());
        let (r, p, y) = q.euler();
        let big = egui::FontId::monospace(egui::TextStyle::Body.resolve(ui.style()).size * 1.6);
        egui::Grid::new("imu_angles").num_columns(2).spacing([8.0, 0.0]).show(ui, |ui| {
            for (name, v) in [("ROLL", r), ("PITCH", p), ("YAW", y)] {
                ui.label(theme::text(ui, name, Tone::Dim));
                ui.label(
                    RichText::new(format!("{:>+7.1}°", v.to_degrees()))
                        .font(big.clone())
                        .color(theme::tone(ui, Tone::Head)),
                );
                ui.end_row();
            }
        });
        let drift = match self.drift.deg_per_min() {
            Some(d) => format!("{d:+.2} °/min"),
            None => "-".into(),
        };
        ui.label(theme::text(ui, format!("{}  {drift}", t.imu_drift), Tone::Dim)).on_hover_text(t.imu_drift_tip);
        ui.add_space(6.0);

        ui.horizontal(|ui| {
            if ui.button(t.imu_yaw0).on_hover_text(t.imu_yaw0_tip).clicked() {
                self.yaw0 = self.main_filter().quat().euler().2;
            }
            let running = matches!(self.cal, Cal::Run(..));
            if ui
                .add_enabled(!running && self.g.on, egui::Button::new(t.imu_cal))
                .on_hover_text(t.imu_cal_tip)
                .clicked()
            {
                self.cal = Cal::Run(GyroCal::default(), self.t_s);
            }
            if ui.button(t.imu_reset).on_hover_text(t.imu_reset_tip).clicked() {
                self.restart();
            }
        });
        match &self.cal {
            Cal::Idle => {}
            Cal::Run(c, t0) => {
                let left = (CAL_S - (self.t_s - t0)).max(0.0);
                ui.label(theme::text(ui, format!("{}  {left:.1} s  ({})", t.imu_keep_still, c.count()), Tone::Warn));
            }
            Cal::Done(CalResult::Ok(_)) => {
                ui.label(theme::text(ui, t.imu_cal_done, Tone::Ok));
            }
            Cal::Done(CalResult::Moved(s)) => {
                ui.label(theme::text(ui, format!("{}  (std {s:.1} dps)", t.imu_cal_moved), Tone::Err));
            }
        }
        let o = self.gyro_off;
        ui.label(theme::text(ui, format!("{}  {:+.2} {:+.2} {:+.2} dps", t.imu_gyro_off, o[0], o[1], o[2]), Tone::Dim));
        ui.add_space(6.0);

        let main = self.main;
        form::row(
            ui,
            |ui| {
                form::name(ui, t.imu_filter, "");
            },
            |ui| choose(ui, t, "imu_main", &mut self.main),
        );
        // 켜기 상자와 같은 줄의 칸은 그리기 전 값으로 (한 화면 늦을 뿐)
        let (ghost, deadband, auto_bias) = (self.ghost, self.aid.deadband, self.aid.auto_bias);
        form::row(
            ui,
            |ui| {
                ui.checkbox(&mut self.ghost, t.imu_ghost).on_hover_text(t.imu_ghost_tip);
            },
            |ui| ui.add_enabled_ui(ghost, |ui| choose(ui, t, "imu_other", &mut self.other)),
        );
        ui.add_enabled_ui(self.ghost, |ui| {
            ui.checkbox(&mut self.ghost_align, t.imu_ghost_align).on_hover_text(t.imu_ghost_align_tip);
        });
        // 주 필터 − 다른 필터 (°): 어느 축이 벌어지는지
        let (mr, mp, my) = self.main_filter().quat().euler();
        let (gr, gp, gy) = self.other_filter().quat().euler();
        let d = |a: f32, b: f32| wrap(a - b).to_degrees();
        ui.label(theme::text(
            ui,
            format!("Δ  r {:+.1}°  p {:+.1}°  y {:+.1}°", d(mr, gr), d(mp, gp), d(my, gy)),
            Tone::Dim,
        ))
        .on_hover_text(t.imu_delta_tip);
        ui.add_space(4.0);

        // 필터 파라미터: 주 필터, 유령 상자를 켰으면 그 필터도
        self.params(ui, t, main);
        if self.ghost && self.other != main {
            self.params(ui, t, self.other);
        }
        // yaw 흐름 줄이기
        form::row(
            ui,
            |ui| {
                ui.checkbox(&mut self.aid.deadband, t.imu_deadband).on_hover_text(t.imu_deadband_tip);
                form::name(ui, "", "dps");
            },
            |ui| {
                ui.add_enabled_ui(deadband, |ui| {
                    form::slider(ui, egui::Slider::new(&mut self.aid.deadband_dps, 0.5..=15.0).fixed_decimals(1))
                })
            },
        );
        form::row(
            ui,
            |ui| {
                ui.checkbox(&mut self.aid.auto_bias, t.imu_auto_bias).on_hover_text(t.imu_auto_bias_tip);
                form::name(ui, "", "dps");
            },
            |ui| {
                ui.add_enabled_ui(auto_bias, |ui| {
                    form::slider(ui, egui::Slider::new(&mut self.aid.still_dps, 0.5..=15.0).fixed_decimals(1))
                        .on_hover_text(t.imu_still_tip)
                })
            },
        );
        if self.aid.auto_bias {
            let a = self.aid.bias();
            let (s, tone) = if self.aid.is_still() { ("STILL", Tone::Ok) } else { ("MOVING", Tone::Dim) };
            ui.horizontal(|ui| {
                ui.label(theme::text(ui, s, tone));
                ui.label(theme::text(ui, format!("σ {:.1} dps", self.aid.jitter()), Tone::Dim))
                    .on_hover_text(t.imu_still_tip);
            });
            ui.label(theme::text(
                ui,
                format!("{}  {:+.2} {:+.2} {:+.2} dps", t.imu_auto_off, a[0], a[1], a[2]),
                Tone::Dim,
            ));
        }
        ui.add_space(4.0);
        let f = self.main_filter();
        let b = f.bias();
        ui.label(theme::text(
            ui,
            format!("{} ({})  {:+.2} {:+.2} {:+.2} dps", t.imu_bias, f.name(), b[0], b[1], b[2]),
            Tone::Dim,
        ))
        .on_hover_text(t.imu_bias_tip);
        if main == Main::Eskf || (self.ghost && self.other == Main::Eskf) {
            let (sa, sb) = self.eskf.sigma();
            ui.label(theme::text(
                ui,
                format!(
                    "ESKF ±1σ  {:.1} {:.1} {:.1}°  {:.2} {:.2} {:.2} dps",
                    sa[0], sa[1], sa[2], sb[0], sb[1], sb[2]
                ),
                Tone::Dim,
            ))
            .on_hover_text(t.imu_sigma_tip);
        }
        let sk = f.acc_skipped();
        ui.label(theme::text(ui, format!("{}  {sk}", t.imu_acc_skipped), Tone::Dim))
            .on_hover_text(t.imu_acc_skipped_tip);
    }

    /// 필터 `k` 의 파라미터 줄.
    fn params(&mut self, ui: &mut egui::Ui, t: &Tr, k: Main) {
        let sl = |ui: &mut egui::Ui, name: &str, unit: &str, tip: &str, s: egui::Slider<'_>| {
            form::row(
                ui,
                |ui| {
                    form::name(ui, name, unit).on_hover_text(tip);
                },
                |ui| form::slider(ui, s),
            );
        };
        match k {
            Main::Comp => {
                sl(ui, "α", "", t.imu_alpha_tip, egui::Slider::new(&mut self.comp.alpha, 0.9..=0.999).fixed_decimals(3))
            }
            Main::Mahony => {
                sl(ui, "Kp", "", t.imu_kp_tip, egui::Slider::new(&mut self.mahony.kp, 0.0..=5.0).fixed_decimals(3));
                sl(ui, "Ki", "", t.imu_ki_tip, egui::Slider::new(&mut self.mahony.ki, 0.0..=1.0).fixed_decimals(3));
            }
            Main::Madgwick => {
                let m = &mut self.madgwick;
                sl(ui, "β", "", t.imu_beta_tip, egui::Slider::new(&mut m.beta, 0.0..=1.0).fixed_decimals(3));
                sl(ui, "ζ", "", t.imu_zeta_tip, egui::Slider::new(&mut m.zeta, 0.0..=0.1).fixed_decimals(4));
            }
            Main::Eskf => {
                let e = &mut self.eskf;
                sl(ui, t.imu_gnoise, "dps/√Hz", t.imu_gnoise_tip, log(&mut e.gyro_nd, 0.01..=3.0, 3));
                sl(ui, t.imu_bwalk, "dps/√s", t.imu_bwalk_tip, log(&mut e.bias_rw, 0.0001..=0.1, 4));
                sl(ui, t.imu_anoise, "g", t.imu_anoise_tip, log(&mut e.acc_std, 0.005..=0.5, 3));
            }
        }
    }
}

impl ModulePanel for ImuPanel {
    fn graph(&self) -> &StreamPanel {
        &self.g
    }

    fn graph_mut(&mut self) -> &mut StreamPanel {
        &mut self.g
    }

    fn set_desc(&mut self, desc: StreamDesc) {
        self.g.set_desc(desc);
        self.idx = find(&desc);
        self.restart();
    }

    fn feed(&mut self, data: &[u8]) -> Result<(), String> {
        self.g.feed(data)?;
        let Some(ix) = self.idx else { return Ok(()) };
        let desc = self.g.desc;
        let d = StreamData::decode(data, desc.sample_len()).map_err(|e| format!("{e:?}"))?;
        for k in 0..d.n as usize {
            let v = |i: usize| d.value(&desc, k, ix[i]);
            self.sample(d.time_us(k), [v(0), v(1), v(2)], [v(3), v(4), v(5)]);
        }
        Ok(())
    }

    fn ui(&mut self, ui: &mut egui::Ui, t: &Tr, online: bool, board: &mut Board) -> Option<Action> {
        if self.idx.is_none() {
            board(ui, false);
            return self.g.ui(ui, t, online);
        }
        let act = self.g.header(ui, t, online);
        let z = theme::zoom(ui);
        let top_h = (ui.available_height() * 0.55).max(220.0 * z);
        let ctl_w = 340.0 * z;
        ui.allocate_ui(egui::vec2(ui.available_width(), top_h), |ui| {
            ui.horizontal_top(|ui| {
                let box_w = (ui.available_width() - ctl_w - 8.0).max(120.0);
                let (rect, _) = ui.allocate_exact_size(egui::vec2(box_w, top_h), egui::Sense::hover());
                let q = self.shown(self.main_filter().quat());
                let ghost = self.ghost.then(|| self.ghost_quat());
                attitude_box::draw(ui, rect, q, ghost, &mut self.view, t.imu_usb);
                ui.vertical(|ui| {
                    ui.set_width(ctl_w);
                    ui.set_max_width(ctl_w);
                    egui::ScrollArea::vertical().id_salt("imu_ctl").max_height(top_h).show(ui, |ui| {
                        self.controls(ui, t);
                        // 자주 바꾸지 않으니 맨 아래, 접어 둔다 (사용자 지적 2026-12-13)
                        ui.separator();
                        egui::CollapsingHeader::new(theme::text(ui, t.board_settings, Tone::Dim))
                            .id_salt("imu_board")
                            .default_open(false)
                            .show(ui, |ui| board(ui, true));
                    });
                });
            });
        });
        ui.add_space(4.0);
        self.g.graphs(ui, t);
        act
    }
}

fn log(v: &mut f32, r: core::ops::RangeInclusive<f32>, d: usize) -> egui::Slider<'_> {
    egui::Slider::new(v, r).logarithmic(true).fixed_decimals(d)
}

/// 필터 고르기 상자 (칸 폭).
fn choose(ui: &mut egui::Ui, t: &Tr, id: &str, k: &mut Main) {
    let w = form::field_w(ui);
    egui::ComboBox::from_id_salt(id).width(w).selected_text(k.label(t)).show_ui(ui, |ui| {
        for m in Main::ALL {
            ui.selectable_value(k, m, m.label(t));
        }
    });
}

/// IMU 채널 자리를 이름으로 찾는다.
fn find(desc: &StreamDesc) -> Option<[usize; 6]> {
    let ch = desc.channels();
    let mut out = [0; 6];
    for (o, name) in out.iter_mut().zip(NAMES) {
        *o = ch.iter().position(|c| c.name.as_str() == name)?;
    }
    Some(out)
}
