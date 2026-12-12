//! CAN-FD 탭 (66b): 버스 열기 · 상태 · 트레이스 · 보내기 (한 번 · 보드 주기 송신) · CSV 저장.
//!
//! `MOD_LIST` 에 종류 CAN(0x0030) 이 있으면 그 모듈 탭에 이 패널이 들어간다 (보드 종류로 가르지 않는다).
//! 페이로드는 baram-can-studio 와 같아서 그 `proto` (풀고 만들기) · `core` (기록 · 송신 줄 · 부하 · CSV) 를 쓴다.
//! 번호만 이 보드의 0x0300 대역 (`baram_xiao_c5_proto::can`).
//!
//! 버스는 늘 RX2 로 연다: 받은 것 · 보낸 것(송신 확인) · 주기 송신을 보드 µs 시각으로 받는다.

use std::sync::mpsc::{self, Receiver};
use std::time::{Instant, SystemTime, UNIX_EPOCH};

use baram_can_core::busload::{frame_time_ns, LoadMeter};
use baram_can_core::fmt;
use baram_can_core::log::{Dir, ErrInfo, MsgLog};
use baram_can_core::logfile::{Format, LogWriter};
use baram_can_core::stats::IdStats;
use baram_can_core::txlist::TxLine;
use baram_can_proto::can::{dlc_to_len, Bitrate, Frame, FrameFormat, Mode, OpenOpt};
use baram_can_proto::dev::BusStatus;
use baram_can_proto::rx2::{self, Stat, Unwrap};
use baram_xiao_c5_proto::{can, err};
use eframe::egui;

use crate::backend::Job;
use crate::i18n::Tr;
use crate::theme::{self, Tone};

/// 트레이스 줄 최대 (넘치면 오래된 줄부터).
const LOG_CAP: usize = 100_000;
/// 보드 주기 송신 슬롯 수 (펌웨어 PERIODIC_SLOTS). 송신 줄 번호 = 슬롯.
pub const SLOTS: usize = 8;
/// 펌웨어 CanMode_t 의 이 보드 확장 (TX 핀으로 나가면서 되돌려 받는다).
const MODE_LOOPBACK_EXT: u8 = 3;

/// 송신 줄 하나 + 보드 슬롯 상태.
struct TxRow {
    line: TxLine,
    /// 보낼 횟수 (0 = 멈출 때까지).
    count: u32,
    /// 보드 슬롯이 돌고 있다 (PERIODIC_SET 응답 · PERIODIC_STAT).
    running: bool,
    sent: u32,
}

impl TxRow {
    fn new(id: &str, data: &str, cycle_ms: u32) -> Self {
        let mut line = TxLine { id_hex: id.into(), data_hex: data.into(), cycle_ms, ..TxLine::default() };
        line.fit_dlc();
        Self { line, count: 0, running: false, sent: 0 }
    }

    /// 확장 ID · FD+BRS 줄.
    fn fd(id: &str, data: &str, cycle_ms: u32) -> Self {
        let mut r = Self::new(id, data, cycle_ms);
        (r.line.ext, r.line.fd, r.line.brs) = (true, true, true);
        r.line.fit_dlc();
        r
    }
}

pub struct CanPanel {
    // 설정 (다시 연결해도 남는다)
    mode: u8,
    format: FrameFormat,
    baud: Bitrate,
    baud_data: Bitrate,
    retransmit: bool,
    auto_recovery: bool,
    rows: Vec<TxRow>,
    // 상태
    pub open: bool,
    busy: bool,
    bus: Option<BusStatus>,
    stat: Option<Stat>,
    log: MsgLog,
    ids: IdStats,
    unwrap: Unwrap,
    load: LoadMeter,
    /// 트레이스 0 초 (보드 µs, 첫 레코드).
    t0: Option<u64>,
    /// 마지막으로 받은 보드 시각 (부하 계산의 지금).
    last_us: u64,
    /// 판 1 프레임(`CAN_DATA`)의 시각: 앱 시계.
    host0: Instant,
    paused: bool,
    follow: bool,
    note: Option<(Tone, String)>,
    saving: Option<Receiver<Result<String, String>>>,
}

impl CanPanel {
    pub fn new() -> Self {
        Self {
            mode: Mode::Normal as u8,
            format: FrameFormat::FdBrs,
            baud: Bitrate::K500,
            baud_data: Bitrate::M2,
            retransmit: true,
            auto_recovery: true,
            rows: vec![
                TxRow::new("123", "11 22 33 44 55 66 77 88", 100),
                TxRow::fd("18DAF110", "00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F 10 11 12 13", 250),
                TxRow::new("7DF", "02 01 0C", 0),
            ],
            open: false,
            busy: false,
            bus: None,
            stat: None,
            log: MsgLog::new(LOG_CAP),
            ids: IdStats::new(),
            unwrap: Unwrap::default(),
            load: LoadMeter::new(),
            t0: None,
            last_us: 0,
            host0: Instant::now(),
            paused: false,
            follow: true,
            note: None,
            saving: None,
        }
    }

    /// 연결이 끊겼다 · 새로 붙었다: 보드 쪽 상태는 잊는다 (펌웨어는 USB 가 끊기면 버스를 닫는다).
    pub fn reset_link(&mut self) {
        self.open = false;
        self.busy = false;
        self.bus = None;
        for r in &mut self.rows {
            r.running = false;
        }
    }

    fn open_opt(&self) -> [u8; OpenOpt::LEN_FLAGS] {
        let o = OpenOpt {
            mode: Mode::Normal,
            frame: self.format,
            baud: self.baud,
            baud_data: self.baud_data,
            retransmit: self.retransmit,
            manual_recovery: !self.auto_recovery,
            rx2: true,
            timing: None,
        };
        let mut b = [0u8; OpenOpt::LEN_FLAGS];
        let _ = o.encode_flags(&mut b);
        b[0] = self.mode; // LOOPBACK_EXT(3) 은 baram-can-proto 의 Mode 에 없다
        b
    }

    /// 캡처용 (dev.rs `_CAN`): 버스를 열고, 주기가 있는 줄은 보드 주기 송신, 없는 줄은 한 번. 작업 스레드가 차례로 보낸다.
    pub fn demo(&mut self, loopback: bool) -> Vec<Job> {
        if loopback {
            self.mode = Mode::Loopback as u8;
        }
        self.busy = true;
        let mut jobs = vec![Job::Can(can::OPEN, self.open_opt().to_vec())];
        for (i, r) in self.rows.iter_mut().enumerate() {
            let Ok(f) = r.line.to_frame() else { continue };
            if r.line.cycle_ms > 0 {
                let mut b = [0u8; 16 + 64];
                if let Ok(n) = rx2::encode_periodic_set(i as u8, r.line.cycle_ms * 1000, 0, &f, &mut b) {
                    r.running = true;
                    jobs.push(Job::Can(can::PERIODIC_SET, b[..n].to_vec()));
                }
            } else {
                let mut d = [0u8; Frame::MAX_LEN];
                if let Ok(n) = f.encode(&mut d) {
                    jobs.push(Job::CanSend(d[..n].to_vec()));
                }
            }
        }
        jobs
    }

    /// 명령 응답. 로그에 남길 글이 있으면 돌려준다.
    pub fn on_resp(&mut self, c: u16, e: u16, d: &[u8]) -> Option<String> {
        self.busy = false;
        let fail = e != err::OK;
        match c {
            can::OPEN => {
                self.open = !fail;
                if self.open {
                    self.clear();
                }
            }
            can::CLOSE => {
                self.open = false;
                self.bus = None;
                for r in &mut self.rows {
                    r.running = false;
                }
            }
            can::ERR_INFO if !fail => self.bus = BusStatus::decode(d).ok(),
            can::PERIODIC_SET if !fail => {}
            can::PERIODIC_STAT if !fail => self.slot_stat(d),
            _ => {}
        }
        if fail {
            let msg = format!("{}: {}", can::name(c), err_name(e));
            self.note = Some((Tone::Err, msg.clone()));
            Some(msg)
        } else {
            None
        }
    }

    /// 보드가 먼저 보낸 CAN 패킷.
    pub fn feed(&mut self, c: u16, d: &[u8]) -> Result<(), String> {
        match c {
            can::RX => {
                for r in rx2::records(d) {
                    let r = r.map_err(|e| format!("CAN_RX: {e:?}"))?;
                    let t = self.unwrap.push(r.t_us);
                    if let Some(e) = r.err {
                        let info = ErrInfo { kind: e[0], phase: e[1], tec: e[2], rec: e[3] };
                        self.push(t, Dir::Err, info.frame());
                    } else {
                        if let Some(row) = r.slot.and_then(|i| self.rows.get_mut(i as usize)) {
                            row.sent += 1;
                        }
                        self.push(t, if r.tx { Dir::Tx } else { Dir::Rx }, r.frame);
                    }
                }
            }
            can::DATA => {
                let f = Frame::decode(d).map_err(|e| format!("CAN_DATA: {e:?}"))?;
                let t = self.host0.elapsed().as_micros() as u64;
                self.push(t, Dir::Rx, f);
            }
            can::STAT => {
                let s = Stat::decode(d).map_err(|e| format!("CAN_STAT: {e:?}"))?;
                self.stat = Some(s);
            }
            can::ERR_INFO => self.bus = BusStatus::decode(d).ok(),
            can::PERIODIC_STAT => self.slot_stat(d),
            _ => {}
        }
        Ok(())
    }

    fn push(&mut self, t: u64, dir: Dir, f: Frame) {
        self.last_us = self.last_us.max(t);
        if dir.is_frame() {
            self.load.add(t, frame_time_ns(&f, self.baud.bps(), self.baud_data.bps()));
        }
        if self.paused {
            self.log.count_only(dir);
            return;
        }
        let t0 = *self.t0.get_or_insert(t);
        let dt = self.ids.update(t, 0, dir, &f);
        self.log.push(t.saturating_sub(t0), 0, dir, f, dt);
    }

    fn slot_stat(&mut self, d: &[u8]) {
        for s in rx2::slot_stats(d) {
            if let Some(r) = self.rows.get_mut(s.slot as usize) {
                r.running = s.active;
                r.sent = s.sent;
            }
        }
    }

    fn clear(&mut self) {
        self.log.clear();
        self.ids.clear();
        self.load.reset();
        self.unwrap = Unwrap::default();
        self.t0 = None;
        self.last_us = 0;
        self.stat = None;
        self.host0 = Instant::now();
    }

    /// 트레이스를 CSV 로 (다운로드 폴더, 없으면 홈). 파일 쓰기는 화면 스레드 밖에서.
    fn export(&mut self) {
        let unix_us = SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_micros() as u64);
        let mut w = LogWriter::new(Format::Csv, 0, unix_us);
        let mut s = w.header();
        for e in self.log.iter() {
            s.push_str(&w.line(e.t_us, "CAN", e.dir, &e.frame));
        }
        s.push_str(&w.footer());
        let home = std::env::var_os("HOME").map(std::path::PathBuf::from).unwrap_or_default();
        let dir = if home.join("Downloads").is_dir() { home.join("Downloads") } else { home };
        let path = dir.join(format!("xiao-c5-can-{}.csv", unix_us / 1_000_000));
        let (tx, rx) = mpsc::channel();
        std::thread::spawn(move || {
            let r = std::fs::write(&path, s).map(|_| path.display().to_string()).map_err(|e| e.to_string());
            let _ = tx.send(r);
        });
        self.saving = Some(rx);
    }

    /// 화면. 보낼 일을 돌려준다.
    pub fn ui(&mut self, ui: &mut egui::Ui, t: &Tr, online: bool) -> Vec<Job> {
        let mut jobs = Vec::new();
        if let Some(r) = self.saving.as_ref().and_then(|rx| rx.try_recv().ok()) {
            self.saving = None;
            self.note = Some(match r {
                Ok(p) => (Tone::Ok, format!("{} {p}", t.can_saved)),
                Err(e) => (Tone::Err, e),
            });
        }
        self.port_row(ui, t, online, &mut jobs);
        ui.add_space(2.0);
        self.status_row(ui, t);
        ui.add_space(4.0);
        let send_h = (self.rows.len() as f32 + 2.5) * (ui.spacing().interact_size.y + ui.spacing().item_spacing.y);
        let trace_h = (ui.available_height() - send_h - 40.0).max(120.0);
        ui.allocate_ui(egui::vec2(ui.available_width(), trace_h), |ui| {
            theme::inset(ui, |ui| self.trace(ui, t));
        });
        ui.add_space(4.0);
        theme::inset(ui, |ui| self.send_table(ui, t, online, &mut jobs));
        if self.open {
            ui.ctx().request_repaint_after(std::time::Duration::from_millis(100));
        }
        jobs
    }

    fn port_row(&mut self, ui: &mut egui::Ui, t: &Tr, online: bool, jobs: &mut Vec<Job>) {
        let modes = [
            (Mode::Normal as u8, t.can_mode_normal),
            (Mode::Monitor as u8, t.can_mode_monitor),
            (Mode::Loopback as u8, t.can_mode_loopback),
            (MODE_LOOPBACK_EXT, t.can_mode_loopback_ext),
        ];
        let formats = [(FrameFormat::Classic, "CLASSIC"), (FrameFormat::FdNoBrs, "FD"), (FrameFormat::FdBrs, "FD+BRS")];
        ui.horizontal_wrapped(|ui| {
            // 열기 · 닫기를 맨 앞에 (창이 좁아 줄이 접혀도 늘 보이게)
            let label = if self.open { t.can_close } else { t.can_open };
            let b = ui
                .add_enabled_ui(online && !self.busy, |ui| theme::fixed_button(ui, label, &[t.can_open, t.can_close]))
                .inner;
            if b.clicked() {
                self.busy = true;
                self.note = None;
                jobs.push(if self.open {
                    Job::Can(can::CLOSE, Vec::new())
                } else {
                    Job::Can(can::OPEN, self.open_opt().to_vec())
                });
            }
            ui.add_enabled_ui(!self.open, |ui| {
                ui.label(theme::text(ui, t.can_mode, Tone::Dim));
                let cur = modes.iter().find(|m| m.0 == self.mode).map_or("?", |m| m.1);
                egui::ComboBox::from_id_salt("can_mode").selected_text(cur).show_ui(ui, |ui| {
                    for (v, name) in modes {
                        ui.selectable_value(&mut self.mode, v, name);
                    }
                });
                ui.label(theme::text(ui, t.can_frame, Tone::Dim));
                let cur = formats.iter().find(|f| f.0 == self.format).map_or("?", |f| f.1);
                egui::ComboBox::from_id_salt("can_format").selected_text(cur).show_ui(ui, |ui| {
                    for (v, name) in formats {
                        ui.selectable_value(&mut self.format, v, name);
                    }
                });
                ui.label(theme::text(ui, t.can_nominal, Tone::Dim));
                egui::ComboBox::from_id_salt("can_baud").selected_text(self.baud.label()).show_ui(ui, |ui| {
                    for b in Bitrate::ALL.into_iter().filter(|b| b.nominal_ok()) {
                        ui.selectable_value(&mut self.baud, b, b.label());
                    }
                });
                ui.add_enabled_ui(self.format == FrameFormat::FdBrs, |ui| {
                    ui.label(theme::text(ui, t.can_data_rate, Tone::Dim));
                    egui::ComboBox::from_id_salt("can_baud_data").selected_text(self.baud_data.label()).show_ui(
                        ui,
                        |ui| {
                            for b in Bitrate::ALL.into_iter().filter(|b| *b >= self.baud) {
                                ui.selectable_value(&mut self.baud_data, b, b.label());
                            }
                        },
                    );
                });
                ui.checkbox(&mut self.retransmit, t.can_retransmit).on_hover_text(t.can_retransmit_tip);
                ui.checkbox(&mut self.auto_recovery, t.can_auto_recovery).on_hover_text(t.can_auto_recovery_tip);
            });
            if self.baud_data < self.baud {
                self.baud_data = self.baud;
            }
        });
    }

    fn status_row(&mut self, ui: &mut egui::Ui, t: &Tr) {
        let (load, fps) = self.load.now(self.last_us);
        // 한 줄로 (값이 바뀌어 줄이 접혔다 펴지면 아래 트레이스 높이가 바뀌어 스크롤이 떨린다)
        ui.horizontal(|ui| {
            let (s, tone) = match (self.open, self.bus.map(|b| b.state)) {
                (false, _) => ("CLOSED", Tone::Dim),
                (true, Some(0) | None) => ("ACTIVE", Tone::Ok),
                (true, Some(1)) => ("WARNING", Tone::Warn),
                (true, Some(2)) => ("PASSIVE", Tone::Warn),
                (true, Some(_)) => ("BUS-OFF", Tone::Err),
            };
            theme::dot(ui, self.open, tone);
            ui.label(theme::text(ui, s, tone));
            if let Some(b) = self.bus.filter(|_| self.open) {
                theme::sep(ui);
                ui.label(format!("TEC {}  REC {}", b.tec, b.rec));
                if b.errors > 0 || b.bus_off > 0 {
                    ui.label(theme::text(ui, format!("ERR {}  BUS-OFF {}", b.errors, b.bus_off), Tone::Warn));
                }
            }
            theme::sep(ui);
            ui.label(format!("RX {}  TX {}", fmt::count(self.log.rx_count()), fmt::count(self.log.tx_count())));
            if let Some(s) = self.stat {
                let lost = s.lost() as u64 + s.tx_drop as u64;
                let tone = if lost > 0 { Tone::Warn } else { Tone::Dim };
                ui.label(theme::text(ui, format!("{} {}", t.can_lost, fmt::count(lost)), tone)).on_hover_text(format!(
                    "hw {}  queue {}  usb {}  tx drop {}",
                    s.lost_hw, s.lost_queue, s.lost_usb, s.tx_drop
                ));
            }
            theme::sep(ui);
            ui.label(format!("{} {load:.1}%  {fps:.0} fps", t.can_load));
            if let Some((tone, n)) = &self.note {
                theme::sep(ui);
                ui.label(theme::text(ui, n, *tone));
            }
        });
    }

    fn trace(&mut self, ui: &mut egui::Ui, t: &Tr) {
        ui.horizontal(|ui| {
            theme::head(ui, t.can_trace);
            let p = if self.paused { t.can_resume } else { t.can_pause };
            if theme::fixed_button(ui, p, &[t.can_pause, t.can_resume]).clicked() {
                self.paused = !self.paused;
            }
            if ui.button(t.clear).clicked() {
                self.clear();
            }
            ui.checkbox(&mut self.follow, t.can_follow);
            if ui
                .add_enabled(!self.log.is_empty() && self.saving.is_none(), egui::Button::new(t.can_export))
                .on_hover_text(t.can_export_tip)
                .clicked()
            {
                self.export();
            }
            ui.label(theme::text(
                ui,
                format!("{} / {}", fmt::count(self.log.len() as u64), fmt::count(LOG_CAP as u64)),
                Tone::Dim,
            ));
        });
        ui.label(
            theme::text(
                ui,
                format!(
                    "{:>12} {:>9} {:<3} {:>9} {:<10} {:>3}  {}",
                    "TIME", "Δt ms", "DIR", "ID", "TYPE", "LEN", "DATA"
                ),
                Tone::Head,
            )
            .monospace(),
        );
        // 줄 높이를 정확히 고정한다 (글자마다 높이가 조금씩 달라 show_rows 의 자리 계산이 어긋나면 스크롤이 떨린다)
        let font = egui::TextStyle::Monospace.resolve(ui.style());
        let row_h = (ui.text_style_height(&egui::TextStyle::Monospace) + 2.0).round();
        let n = self.log.len();
        egui::ScrollArea::vertical().id_salt("can_trace").auto_shrink(false).stick_to_bottom(self.follow).show_rows(
            ui,
            row_h,
            n,
            |ui, range| {
                if n == 0 {
                    ui.label(theme::text(ui, if self.open { t.can_waiting } else { t.can_closed_hint }, Tone::Dim));
                }
                for i in range {
                    let Some(e) = self.log.get(i) else { continue };
                    let time = fmt::time_us(e.t_us);
                    let dt = e.dt_us.map_or(String::new(), fmt::dt_ms);
                    let (line, tone) = match e.dir {
                        Dir::Rx | Dir::Tx => (
                            format!(
                                "{time:>12} {dt:>9} {:<3} {:>9} {:<10} {:>3}  {}",
                                if e.dir == Dir::Rx { "RX" } else { "TX" },
                                fmt::id(&e.frame),
                                fmt::kind(&e.frame),
                                e.frame.len,
                                fmt::data_hex(&e.frame)
                            ),
                            if e.dir == Dir::Rx { Tone::Normal } else { Tone::Info },
                        ),
                        Dir::Err => {
                            let x = ErrInfo::unpack(e.frame.id);
                            let ph = if x.phase == 1 { "data" } else { "nominal" };
                            (
                                format!(
                                    "{time:>12} {:>9} ERR {} ({ph})  TEC {}  REC {}",
                                    "",
                                    x.kind_name(),
                                    x.tec,
                                    x.rec
                                ),
                                Tone::Err,
                            )
                        }
                        Dir::Lost => (format!("{time:>12} {:>9} LOST {}", "", e.frame.id), Tone::Warn),
                    };
                    let (rect, _) =
                        ui.allocate_exact_size(egui::vec2(ui.available_width(), row_h), egui::Sense::hover());
                    let col = theme::tone(ui, tone);
                    ui.painter().text(rect.left_center(), egui::Align2::LEFT_CENTER, line, font.clone(), col);
                }
            },
        );
    }

    fn send_table(&mut self, ui: &mut egui::Ui, t: &Tr, online: bool, jobs: &mut Vec<Job>) {
        let can_send = online && self.open && self.mode != Mode::Monitor as u8;
        let fd_ok = self.format != FrameFormat::Classic;
        let brs_ok = self.format == FrameFormat::FdBrs;
        ui.horizontal(|ui| {
            theme::head(ui, t.can_send);
            if ui.add_enabled(self.rows.len() < SLOTS, egui::Button::new(t.can_add_row)).clicked() {
                self.rows.push(TxRow::new("100", "00", 0));
            }
        });
        // 칸 폭: 모두 정해 두고 DATA 만 남는 폭을 받는다 (끝 칸 Remove 가 늘 오른쪽 끝, 칸이 겹치지 않는다)
        let h = ui.spacing().interact_size.y;
        let gap = 6.0;
        let pad = ui.spacing().button_padding.x * 2.0;
        let bw = |ui: &egui::Ui, ss: &[&str]| ss.iter().map(|s| theme::text_width(ui, s)).fold(0.0, f32::max) + pad;
        let w_no = theme::text_width(ui, "00");
        let (w_id, w_chk, w_len, w_val) = (90.0, theme::text_width(ui, "BRS").max(22.0), 60.0, 76.0);
        let w_once = bw(ui, &[t.can_once]);
        let w_run = bw(ui, &[t.can_start, t.can_stop]);
        let w_rm = bw(ui, &[t.can_remove]);
        let fixed = w_no + w_id + w_chk * 3.0 + w_len + w_val * 2.0 + w_once + w_run + w_rm + gap * 10.0;
        let w_data = (ui.available_width() - fixed).max(120.0);
        let widths = [w_no, w_id, w_chk, w_chk, w_chk, w_len, w_data, w_val, w_val, w_once, w_run, w_rm];
        // 한 칸: 정한 폭 · 높이 안에 왼쪽부터
        fn cell<R>(ui: &mut egui::Ui, w: f32, h: f32, add: impl FnOnce(&mut egui::Ui) -> R) -> R {
            ui.allocate_ui_with_layout(egui::vec2(w, h), egui::Layout::left_to_right(egui::Align::Center), |ui| {
                ui.set_min_size(egui::vec2(w, h));
                add(ui)
            })
            .inner
        }
        let row = |ui: &mut egui::Ui, add: &mut dyn FnMut(&mut egui::Ui)| {
            ui.horizontal(|ui| {
                ui.spacing_mut().item_spacing.x = gap;
                add(ui)
            });
        };
        row(ui, &mut |ui| {
            let heads = ["#", "ID", "EXT", "FD", "BRS", "LEN", "DATA", t.can_period, t.can_count, "", "", ""];
            for (w, s) in widths.iter().zip(heads) {
                cell(ui, *w, h, |ui| ui.label(theme::text(ui, s, Tone::Dim)));
            }
        });
        let mut remove = None;
        let nrows = self.rows.len();
        for (i, r) in self.rows.iter_mut().enumerate() {
            row(ui, &mut |ui| {
                let l = &mut r.line;
                let edit = !r.running;
                let frame = l.to_frame();
                let bad = frame.is_err();
                let no = theme::text(ui, format!("{i}"), if bad { Tone::Err } else { Tone::Dim });
                cell(ui, w_no, h, |ui| ui.label(no));
                cell(ui, w_id, h, |ui| {
                    ui.add_enabled(
                        edit,
                        egui::TextEdit::singleline(&mut l.id_hex).desired_width(w_id).font(egui::TextStyle::Monospace),
                    )
                });
                cell(ui, w_chk, h, |ui| ui.add_enabled(edit, egui::Checkbox::without_text(&mut l.ext)));
                if !fd_ok {
                    l.fd = false;
                }
                let fd =
                    cell(ui, w_chk, h, |ui| ui.add_enabled(edit && fd_ok, egui::Checkbox::without_text(&mut l.fd)));
                if fd.changed() {
                    l.fit_dlc();
                }
                if !l.fd || !brs_ok {
                    l.brs = false;
                }
                cell(ui, w_chk, h, |ui| {
                    ui.add_enabled(edit && l.fd && brs_ok, egui::Checkbox::without_text(&mut l.brs))
                });
                // 클래식으로 바뀌면 8 B 까지
                if !l.fd && l.dlc > 8 {
                    l.dlc = 8;
                    l.fit_data();
                }
                // LEN: 보낼 수 있는 길이 (DLC 코드). 고르면 데이터를 그 길이로 맞춘다
                let max_dlc = if l.fd { 15 } else { 8 };
                cell(ui, w_len, h, |ui| {
                    ui.add_enabled_ui(edit, |ui| {
                        egui::ComboBox::from_id_salt(("can_len", i))
                            .width(w_len - 8.0)
                            .selected_text(format!("{}", dlc_to_len(l.dlc)))
                            .show_ui(ui, |ui| {
                                for d in 0..=max_dlc {
                                    if ui.selectable_value(&mut l.dlc, d, format!("{}", dlc_to_len(d))).changed() {
                                        l.fit_data();
                                    }
                                }
                            });
                    });
                });
                let data = cell(ui, w_data, h, |ui| {
                    ui.add_enabled(
                        edit,
                        egui::TextEdit::singleline(&mut l.data_hex)
                            .desired_width(w_data)
                            .font(egui::TextStyle::Monospace),
                    )
                });
                if data.changed() {
                    l.fit_dlc();
                }
                cell(ui, w_val, h, |ui| {
                    ui.add_enabled_ui(edit, |ui| {
                        ui.add_sized([w_val, h], egui::DragValue::new(&mut l.cycle_ms).range(0..=60_000).suffix(" ms"))
                    })
                });
                // 도는 동안은 COUNT 칸에 보낸 수 / 횟수
                cell(ui, w_val, h, |ui| {
                    if r.running {
                        let n = if r.count == 0 { "∞".to_string() } else { r.count.to_string() };
                        ui.add_sized(
                            [w_val, h],
                            egui::Label::new(theme::text(ui, format!("{} / {n}", r.sent), Tone::Info)),
                        )
                        .on_hover_text(t.can_sent);
                    } else {
                        ui.add_sized([w_val, h], egui::DragValue::new(&mut r.count).range(0..=1_000_000))
                            .on_hover_text(t.can_count_tip);
                    }
                });
                let ok = can_send && !bad;
                let tip = if bad { t.can_bad_line } else { "" };
                let once = cell(ui, w_once, h, |ui| {
                    ui.add_enabled(ok && edit, egui::Button::new(t.can_once).min_size(egui::vec2(w_once, 0.0)))
                });
                if once.on_disabled_hover_text(tip).clicked() {
                    if let Ok(f) = &frame {
                        let mut b = [0u8; Frame::MAX_LEN];
                        if let Ok(n) = f.encode(&mut b) {
                            jobs.push(Job::CanSend(b[..n].to_vec()));
                        }
                    }
                }
                let label = if r.running { t.can_stop } else { t.can_start };
                let run = cell(ui, w_run, h, |ui| {
                    ui.add_enabled(
                        ok && (l.cycle_ms > 0 || r.running),
                        egui::Button::new(label).min_size(egui::vec2(w_run, 0.0)),
                    )
                });
                if run.on_disabled_hover_text(tip).clicked() {
                    if r.running {
                        r.running = false;
                        jobs.push(Job::Can(can::PERIODIC_STOP, vec![i as u8]));
                    } else if let Ok(f) = &frame {
                        let mut b = [0u8; 16 + 64];
                        if let Ok(n) = rx2::encode_periodic_set(i as u8, l.cycle_ms * 1000, r.count, f, &mut b) {
                            r.running = true;
                            r.sent = 0;
                            jobs.push(Job::Can(can::PERIODIC_SET, b[..n].to_vec()));
                        }
                    }
                }
                let last = i + 1 == nrows && i > 0;
                cell(ui, w_rm, h, |ui| {
                    if last && edit && theme::remove_button(ui, ("can_row", i), t.can_remove, &[t.can_remove]).clicked()
                    {
                        remove = Some(i);
                    }
                });
            });
        }
        if let Some(i) = remove {
            self.rows.remove(i);
        }
    }
}

fn err_name(e: u16) -> String {
    match e {
        0x0040 => "ERR_CAN_NOT_OPEN".into(),
        0x0041 => "ERR_CAN_BAD_PARAM".into(),
        e => err::name(e).into(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn open_bytes_and_numbers() {
        let mut p = CanPanel::new();
        p.mode = MODE_LOOPBACK_EXT;
        // LOOPBACK_EXT, FD+BRS, 500K(3), 2M(5), 재전송 · RX2
        assert_eq!(p.open_opt(), [3, 2, 3, 5, 0x05]);
        // baram-can-studio 번호와 같은 자리인가
        use baram_can_proto::cmd as s;
        for (ours, studio) in [
            (can::OPEN, s::CAN_OPEN),
            (can::CLOSE, s::CAN_CLOSE),
            (can::DATA, s::CAN_DATA),
            (can::ERR_INFO, s::CAN_ERR_INFO),
            (can::SET_FILTER, s::CAN_SET_FILTER),
            (can::GET_FILTER, s::CAN_GET_FILTER),
            (can::RX, s::CAN_RX),
            (can::STAT, s::CAN_STAT),
            (can::PERIODIC_SET, s::CAN_PERIODIC_SET),
            (can::PERIODIC_STOP, s::CAN_PERIODIC_STOP),
            (can::PERIODIC_STAT, s::CAN_PERIODIC_STAT),
            (can::TIMING_SET, s::CAN_TIMING_SET),
            (can::TIMING_GET, s::CAN_TIMING_GET),
            (can::TIMING_CONST, s::CAN_TIMING_CONST),
        ] {
            assert_eq!(can::from_studio(studio), Some(ours));
        }
    }

    #[test]
    fn feed_rx2_records() {
        let mut p = CanPanel::new();
        assert!(p.on_resp(can::OPEN, err::OK, &[]).is_none());
        let f = Frame::new(0x123, baram_can_proto::can::IdType::Std, FrameFormat::FdBrs, &[1, 2, 3]).unwrap();
        let mut b = [0u8; 200];
        let n1 = rx2::encode_rec(1000, &f, &mut b).unwrap();
        b[8] |= rx2::FLAG_TX;
        let n2 = rx2::encode_rec(1500, &f, &mut b[n1..]).unwrap();
        p.feed(can::RX, &b[..n1 + n2]).unwrap();
        assert_eq!((p.log.tx_count(), p.log.rx_count()), (1, 1));
        assert_eq!(p.log.get(1).unwrap().t_us, 500);
        assert!(p.on_resp(can::OPEN, 0x0041, &[]).unwrap().contains("BAD_PARAM"));
    }
}
