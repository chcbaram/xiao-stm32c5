//! 화면 (62 뼈대). 60 3절 배치의 일부:
//!
//! ```text
//! ┌ 메뉴: File · Device · View · Help ─────────────────────────────────────┐
//! ├ [장치 ▼] [Scan] [Connect] │ XIAO-C5-FW V261213R32 APP                   ┤
//! ├ DEVICE ───────────┬ PANELS: 모듈마다 탭 [IMU] [LED] ─────────── × ⧉ ────┤
//! │ 상태 · 포트 · 판  │ 스트림 모듈 = 전용 · 범용 패널, 나머지 = 모듈 정보  │
//! ├ MODULES ──────────┤ (64-2). ⧉ 로 탭을 별도 창으로 뗀다                 │
//! │ 누르면 탭 열기    │                                                    │
//! ├ TERMINAL (CDC 0, 69) │ LOG (보드 LOG 패킷 + 앱) ────────────────── × ┤
//! ├ 상태 줄 ───────────────────────────────────────────────────────────────┤
//! ```
//!
//! 화면 스레드에서는 블로킹 I/O 를 하지 않는다. 장치 일은 `Job` 으로 보내고 `Event` 로 받는다.
//! 색은 `theme::Tone`, 문구는 `i18n` 에서만.

use std::sync::atomic::Ordering;
use std::sync::mpsc::{Receiver, Sender};
use std::sync::Arc;
use std::time::{Duration, Instant};

use baram_xiao_c5_core::log::{Level, LogBuf, Src};
use baram_xiao_c5_proto::dev::{self, kind};
use eframe::egui::{self, RichText};

use crate::backend::{self, Counters, DevDesc, Event, Job, Kind, Lvl, Target};
use crate::dev as shot;
use crate::i18n::{self, Tr};
use crate::panels::can::CanPanel;
use crate::panels::stream::Action;
use crate::panels::terminal::{Port, Terminal};
use crate::panels::{self, info, param, ModulePanel};
use crate::theme::{self, Tone};

const KEY: &str = "settings";
/// 로그 줄 최대 (넘치면 오래된 줄부터).
const LOG_CAP: usize = 20_000;
/// 자동 다시 연결 간격.
const RECONNECT: Duration = Duration::from_secs(1);

#[derive(serde::Serialize, serde::Deserialize)]
#[serde(default)]
struct Settings {
    theme: String,
    font_px: f32,
    lang: String,
    /// 아래 패널 (터미널 · 로그).
    #[serde(alias = "show_log")]
    show_bottom: bool,
    /// 아래 패널의 탭: 0 터미널, 1 로그.
    bottom_tab: usize,
    auto_reconnect: bool,
    /// 마지막에 붙은 보드의 일련번호 (다음 실행 때 목록에서 먼저 고른다).
    last_serial: String,
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            theme: "dark".into(),
            font_px: 14.0,
            lang: "en".into(),
            show_bottom: true,
            bottom_tab: 0,
            auto_reconnect: true,
            last_serial: String::new(),
        }
    }
}

/// 모듈 탭 하나. `detached` 면 별도 OS 창에 그린다.
struct Tab {
    name: String,
    detached: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum State {
    Offline,
    Connecting,
    Online,
    /// 포트를 잃었다 (리셋 · 뽑힘). 자동 다시 연결이 켜져 있으면 다시 붙어 본다.
    Lost,
}

impl State {
    const fn label(self) -> &'static str {
        match self {
            State::Offline => "OFFLINE",
            State::Connecting => "CONNECTING",
            State::Online => "ONLINE",
            State::Lost => "LOST",
        }
    }

    const fn tone(self) -> Tone {
        match self {
            State::Offline => Tone::Dim,
            State::Connecting => Tone::Info,
            State::Online => Tone::Ok,
            State::Lost => Tone::Warn,
        }
    }
}

pub struct App {
    s: Settings,
    jobs: Sender<Job>,
    events: Receiver<Event>,
    cnt: Arc<Counters>,
    targets: Vec<Target>,
    sel: usize,
    state: State,
    /// 붙은 (또는 잃은) 장치.
    cur: Option<(Target, Box<DevDesc>)>,
    log: LogBuf,
    term: Terminal,
    /// 스트림 번호 순 (64). 연결 때 만들고, 다시 연결되면 켜 두었던 것을 다시 켠다.
    streams: Vec<Box<dyn ModulePanel>>,
    /// PANELS 의 모듈 탭 (64-2). 모듈 이름으로 든다 — 다시 연결돼도 같은 탭.
    tabs: Vec<Tab>,
    /// 메인 화면에서 고른 탭 (모듈 이름).
    tab: Option<String>,
    /// CAN-FD 탭 (66b). 모듈 목록에 CAN 이 있으면 만든다. 설정 · 송신 줄은 다시 연결돼도 남긴다.
    can: Option<CanPanel>,
    start: Instant,
    last_try: Instant,
    /// 초당 받은 바이트 (상태 줄): (지난 표본 시각, 그때 rx, 속도).
    rate: (Instant, u64, f64),
    theme_applied: (String, f32),
    show_about: bool,
    shot: Option<shot::Shot>,
    /// 떼어 낸 창에 명령을 보낼 때 (앞으로 가져오기).
    ctx: egui::Context,
}

impl App {
    pub fn new(cc: &eframe::CreationContext<'_>) -> Self {
        let mut s: Settings = cc.storage.and_then(|st| eframe::get_value(st, KEY)).unwrap_or_default();
        let shot = shot::Shot::from_env();
        if let Some(sh) = &shot {
            // 캡처는 늘 같은 배치에서
            cc.egui_ctx.memory_mut(|m| *m = Default::default());
            if let Some(t) = &sh.theme {
                s.theme = t.clone();
            }
            if let Some(l) = &sh.lang {
                s.lang = l.clone();
            }
            match sh.tab.as_deref() {
                Some("log") => s.bottom_tab = 1,
                Some(_) => s.bottom_tab = 0,
                None => {}
            }
            s.show_bottom = sh.bottom;
        }
        s.theme = theme::by_name(&s.theme).name.into();
        theme::install_fonts(&cc.egui_ctx);
        let ctx = cc.egui_ctx.clone();
        let cnt = Arc::new(Counters::default());
        let (jobs, events) = backend::spawn_worker(move || ctx.request_repaint(), cnt.clone());
        let now = Instant::now();
        let mut app = Self {
            s,
            jobs,
            events,
            cnt,
            targets: Vec::new(),
            sel: 0,
            state: State::Offline,
            cur: None,
            log: LogBuf::new(LOG_CAP),
            term: Terminal::new(),
            streams: Vec::new(),
            tabs: Vec::new(),
            tab: None,
            can: None,
            start: now,
            last_try: now,
            rate: (now, 0, 0.0),
            theme_applied: (String::new(), 0.0),
            show_about: false,
            shot,
            ctx: cc.egui_ctx.clone(),
        };
        app.scan();
        // 캡처: 정해진 장치에 붙여서 찍는다
        match app.shot.as_ref().and_then(|s| s.connect.clone()).as_deref() {
            Some("virtual") => {
                app.sel = app.targets.iter().position(|t| t.kind == Kind::Virtual).unwrap_or(0);
                app.connect();
            }
            Some("board") if app.targets.first().is_some_and(|t| t.kind == Kind::Xiao) => {
                app.sel = 0;
                app.connect();
            }
            _ => {}
        }
        app
    }

    fn t(&self) -> &'static Tr {
        i18n::tr(&self.s.lang)
    }

    fn now_ms(&self) -> u64 {
        self.start.elapsed().as_millis() as u64
    }

    fn app_log(&mut self, lvl: Lvl, s: &str) {
        let level = match lvl {
            Lvl::Info => Level::Info,
            Lvl::Ok => Level::Ok,
            Lvl::Warn => Level::Warn,
            Lvl::Err => Level::Err,
        };
        let t = self.now_ms();
        self.log.push_app(t, level, s);
    }

    /// 장치 목록을 다시 읽는다. 고른 것은 같은 일련번호로 이어 고른다.
    fn scan(&mut self) {
        let keep = self.targets.get(self.sel).map(|t| t.serial.clone()).unwrap_or_else(|| self.s.last_serial.clone());
        self.targets = backend::scan();
        self.sel = self.targets.iter().position(|t| t.serial == keep).unwrap_or(0);
    }

    fn connect(&mut self) {
        let Some(t) = self.targets.get(self.sel).cloned() else { return };
        self.state = State::Connecting;
        self.cnt.rx.store(0, Ordering::Relaxed);
        let _ = self.jobs.send(Job::Connect(t));
    }

    fn disconnect(&mut self) {
        let _ = self.jobs.send(Job::Disconnect);
    }

    fn drain_events(&mut self) {
        while let Ok(e) = self.events.try_recv() {
            let now = self.now_ms();
            match e {
                Event::Log(l, s) => self.app_log(l, &s),
                Event::BoardLog(d) => self.log.push_board(now, &d),
                Event::Connected(t, d) => {
                    let v = d.info.version.as_str().to_string();
                    let mode = if d.info.is_boot() { "BOOT" } else { "APP" };
                    self.app_log(Lvl::Ok, &format!("connected {} {} {mode}", d.info.name.as_str(), v));
                    if t.kind == Kind::Xiao {
                        self.s.last_serial = t.serial.clone();
                    }
                    self.state = State::Online;
                    self.set_streams(&d);
                    if d.mods.iter().any(|m| m.kind == kind::CAN) {
                        let c = self.can.get_or_insert_with(CanPanel::new);
                        c.reset_link();
                        if let Some(lb) = self.shot.as_ref().and_then(|s| s.can) {
                            for j in c.demo(lb) {
                                let _ = self.jobs.send(j);
                            }
                        }
                    } else {
                        self.can = None;
                    }
                    self.cur = Some((t, d));
                    self.sync_tabs();
                    if let Some(n) = self.shot.as_ref().and_then(|s| s.open.clone()) {
                        self.open_tab(&n);
                    }
                }
                Event::Disconnected => {
                    self.log.flush_board(now);
                    if self.state != State::Offline {
                        self.app_log(Lvl::Info, "disconnected");
                    }
                    self.state = State::Offline;
                    self.cur = None;
                    self.streams.clear();
                    self.tabs.clear();
                    self.tab = None;
                    self.term.detached();
                    if let Some(c) = &mut self.can {
                        c.reset_link();
                    }
                }
                Event::Lost(why) => {
                    self.log.flush_board(now);
                    self.app_log(Lvl::Warn, &format!("port lost: {why}"));
                    self.state = State::Lost;
                    self.last_try = Instant::now();
                    for p in &mut self.streams {
                        p.graph_mut().on = false;
                    }
                    if let Some(c) = &mut self.can {
                        c.reset_link();
                    }
                    self.term.detached();
                }
                Event::CliOpened(tx) => {
                    self.term.opened(tx.clone());
                    if let Some(b) = self.shot.as_mut().and_then(|s| s.typing.take()) {
                        let _ = tx.send(b);
                    }
                }
                Event::Cli(b) => self.term.feed(&b),
                Event::CliClosed(why) => {
                    // 연결 중에만 알린다 (끊을 때 · 보드를 잃을 때는 DATA 쪽이 이미 알렸다)
                    if self.state == State::Online && !matches!(self.term.port, Port::Closed(_)) {
                        self.app_log(Lvl::Warn, &format!("cli port: {why}"));
                    }
                    self.term.closed(why);
                }
                Event::StreamDesc(d) => {
                    if let Some(p) = self.streams.get_mut(d.id as usize) {
                        p.set_desc(*d);
                    }
                }
                Event::StreamOn(id, on) => {
                    if let Some(p) = self.streams.get_mut(id as usize) {
                        p.graph_mut().on = on;
                    }
                }
                Event::Param(id, v) => {
                    if let Some(p) = self.cur.as_mut().and_then(|(_, d)| d.params.get_mut(id as usize)) {
                        p.value = Some(v);
                    }
                }
                Event::CanResp(c, e, d) => {
                    if let Some(m) = self.can.as_mut().and_then(|p| p.on_resp(c, e, &d)) {
                        self.app_log(Lvl::Err, &m);
                    }
                }
                Event::Can(c, d) => {
                    if let Some(Err(e)) = self.can.as_mut().map(|p| p.feed(c, &d)) {
                        self.app_log(Lvl::Err, &e);
                    }
                }
                Event::Stream(id, data) => {
                    let r = self.streams.get_mut(id as usize).map(|p| p.feed(&data));
                    if let Some(Err(e)) = r {
                        self.app_log(Lvl::Err, &format!("stream {id}: {e}"));
                    }
                }
            }
        }
    }

    /// 연결 때 스트림 패널을 만든다. 같은 번호 · 같은 모양이면 켜 둔 상태를 이어받아 다시 켠다 (60 5절).
    fn set_streams(&mut self, d: &DevDesc) {
        let old = std::mem::take(&mut self.streams);
        let auto = self.shot.as_ref().is_some_and(|s| s.stream);
        for desc in &d.streams {
            let m = d.mods.iter().find(|m| m.idx == desc.mod_idx);
            let title = m.map_or_else(|| "STREAM".into(), |m| m.name.as_str().to_string());
            let mut p = panels::make(m.map_or(kind::GENERIC, |m| m.kind), *desc, title);
            let want = auto
                || old.iter().map(|o| o.graph()).any(|o| {
                    o.want_on && o.desc.id == desc.id && o.desc.ch_count == desc.ch_count && o.title == p.graph().title
                });
            p.graph_mut().want_on = want;
            if want {
                let _ = self.jobs.send(Job::StreamStart(desc.id));
            }
            self.streams.push(p);
        }
    }

    /// 연결 뒤 탭 맞추기: 없어진 모듈의 탭은 닫고, 새로 붙었으면(탭이 없으면) 스트림 모듈을 연다.
    /// 포트를 잃었다 다시 붙은 때는 탭을 그대로 둔다 (사용자가 닫은 탭을 다시 열지 않는다).
    fn sync_tabs(&mut self) {
        let names: Vec<String> = self.mod_list().iter().map(|m| m.name.as_str().to_string()).collect();
        self.tabs.retain(|t| names.contains(&t.name));
        if self.tabs.is_empty() {
            for m in self.mod_list() {
                if m.kind == kind::CAN || self.streams.iter().any(|p| p.graph().desc.mod_idx == m.idx) {
                    self.open_tab(m.name.as_str());
                }
            }
        }
        if self.tab.as_ref().is_some_and(|t| !names.contains(t)) {
            self.tab = None;
        }
    }

    fn mod_list(&self) -> Vec<dev::ModEntry> {
        self.cur.as_ref().map(|c| c.1.mods.clone()).unwrap_or_default()
    }

    /// 모듈 탭을 연다. 이미 있으면 그 탭으로 (떼어 둔 창이면 그 창을 앞으로).
    fn open_tab(&mut self, name: &str) {
        match self.tabs.iter().find(|t| t.name == name) {
            Some(t) if t.detached => {
                self.ctx.send_viewport_cmd_to(tab_viewport(name), egui::ViewportCommand::Focus);
            }
            Some(_) => self.tab = Some(name.to_string()),
            None => {
                self.tabs.push(Tab { name: name.to_string(), detached: false });
                self.tab = Some(name.to_string());
            }
        }
    }

    /// 탭을 닫는다: 그 모듈의 스트림을 끈다 (보이지 않는 스트림이 대역을 쓰지 않게).
    fn close_tab(&mut self, name: &str) {
        let Some(m) = self.mod_list().into_iter().find(|m| m.name.as_str() == name) else { return };
        let acts: Vec<Action> = self
            .streams
            .iter()
            .map(|p| p.graph())
            .filter(|g| g.desc.mod_idx == m.idx && (g.want_on || g.on))
            .map(|g| Action::Stop(g.desc.id))
            .collect();
        self.apply(acts);
        let pos = self.tabs.iter().position(|t| t.name == name);
        if let Some(i) = pos {
            self.tabs.remove(i);
        }
        if self.tab.as_deref() == Some(name) {
            // 옆 탭(메인 화면에 붙은 것)으로
            let docked: Vec<&Tab> = self.tabs.iter().filter(|t| !t.detached).collect();
            let i = pos.unwrap_or(0).min(docked.len().saturating_sub(1));
            self.tab = docked.get(i).map(|t| t.name.clone());
        }
    }

    fn set_detached(&mut self, name: &str, on: bool) {
        if let Some(t) = self.tabs.iter_mut().find(|t| t.name == name) {
            t.detached = on;
        }
        if on && self.tab.as_deref() == Some(name) {
            self.tab = self.tabs.iter().find(|t| !t.detached).map(|t| t.name.clone());
        }
        if !on {
            self.tab = Some(name.to_string());
        }
    }

    fn apply(&mut self, acts: Vec<Action>) {
        for a in acts {
            match a {
                Action::Start(id) => {
                    if let Some(p) = self.streams.get_mut(id as usize) {
                        p.graph_mut().want_on = true;
                    }
                    let _ = self.jobs.send(Job::StreamStart(id));
                }
                Action::Stop(id) => {
                    if let Some(p) = self.streams.get_mut(id as usize) {
                        p.graph_mut().want_on = false;
                    }
                    let _ = self.jobs.send(Job::StreamStop(id));
                }
            }
        }
    }

    /// 포트를 잃었으면 1 초마다 같은 보드에 다시 붙어 본다 (작업 스레드가 같은 일련번호를 다시 찾는다).
    fn auto_reconnect(&mut self, ctx: &egui::Context) {
        if self.state != State::Lost || !self.s.auto_reconnect {
            return;
        }
        if self.last_try.elapsed() >= RECONNECT {
            self.last_try = Instant::now();
            if let Some((t, _)) = &self.cur {
                let _ = self.jobs.send(Job::Reconnect(t.clone()));
            }
        }
        ctx.request_repaint_after(RECONNECT);
    }

    fn update_rate(&mut self) {
        let el = self.rate.0.elapsed();
        if el >= Duration::from_secs(1) {
            let rx = self.cnt.rx.load(Ordering::Relaxed);
            self.rate = (Instant::now(), rx, rx.saturating_sub(self.rate.1) as f64 / el.as_secs_f64());
        }
    }

    // ── 메뉴 · 막대

    fn menu_bar(&mut self, ui: &mut egui::Ui) {
        let t = self.t();
        let config = egui::containers::menu::MenuConfig::new().style(theme::menu_style);
        let want = self.shot.as_ref().and_then(|s| s.menu.clone());
        let force = |name: &str| want.as_deref().is_some_and(|w| w.eq_ignore_ascii_case(name));
        let online = matches!(self.state, State::Online | State::Connecting | State::Lost);
        egui::MenuBar::new().style(theme::menu_bar_style).config(config).ui(ui, |ui| {
            theme::menu_top(ui, t.m_file, false, force("File"), |ui, m| {
                if ui.button(m.item(t.clear_log)).clicked() {
                    self.log.clear();
                }
                theme::menu_sep(ui);
                if ui.button(m.item(t.quit)).clicked() {
                    ui.ctx().send_viewport_cmd(egui::ViewportCommand::Close);
                }
            });
            theme::menu_top(ui, t.m_device, true, force("Device"), |ui, m| {
                if ui.button(m.item(t.scan)).clicked() {
                    self.scan();
                }
                theme::menu_sep(ui);
                if ui.add_enabled(!online, egui::Button::new(m.item(t.connect))).clicked() {
                    self.connect();
                }
                if ui.add_enabled(online, egui::Button::new(m.item(t.disconnect))).clicked() {
                    self.disconnect();
                }
                theme::menu_sep(ui);
                m.check(ui, &mut self.s.auto_reconnect, t.auto_reconnect).on_hover_text(t.auto_reconnect_tip);
            });
            theme::menu_top(ui, t.m_view, true, force("View"), |ui, m| {
                for p in theme::ALL {
                    m.radio(ui, &mut self.s.theme, p.name.to_string(), t.theme_label(p.name));
                }
                m.sub(ui, t.font_size, true, |ui, m| {
                    for px in theme::FONT_SIZES {
                        m.radio(ui, &mut self.s.font_px, px, &format!("{px} px"));
                    }
                });
                theme::menu_sep(ui);
                m.check(ui, &mut self.s.show_bottom, t.bottom_panel);
                theme::menu_sep(ui);
                // 언어 이름은 그 언어로 쓴다 (지금 언어를 못 읽어도 찾을 수 있게)
                m.sub(ui, t.language, true, |ui, m| {
                    for (code, label) in i18n::LANGS {
                        m.radio(ui, &mut self.s.lang, code.to_string(), label);
                    }
                });
            });
            theme::menu_top(ui, t.m_help, false, force("Help"), |ui, m| {
                if ui.button(m.item(t.about)).clicked() {
                    self.show_about = true;
                }
            });
        });
    }

    fn top_bar(&mut self, ui: &mut egui::Ui) {
        let t = self.t();
        let online = matches!(self.state, State::Online | State::Connecting | State::Lost);
        ui.horizontal(|ui| {
            let shown = self.targets.get(self.sel).map_or_else(|| t.no_device.to_string(), Target::label);
            ui.add_enabled_ui(!online, |ui| {
                egui::ComboBox::from_id_salt("target").width(360.0).selected_text(shown).show_ui(ui, |ui| {
                    for (i, tg) in self.targets.iter().enumerate() {
                        ui.selectable_value(&mut self.sel, i, tg.label());
                    }
                });
                if ui.button(t.scan).clicked() {
                    self.scan();
                }
            });
            if online {
                if ui.button(t.disconnect).clicked() {
                    self.disconnect();
                }
            } else if ui.add_enabled(!self.targets.is_empty(), egui::Button::new(t.connect)).clicked() {
                self.connect();
            }
            theme::sep(ui);
            theme::dot(ui, self.state == State::Online, self.state.tone());
            ui.label(theme::text(ui, self.state.label(), self.state.tone()));
            if let Some((_, d)) = &self.cur {
                theme::sep(ui);
                let mode = if d.info.is_boot() { "BOOT" } else { "APP" };
                ui.label(theme::text(ui, format!("{} {}", d.info.name.as_str(), d.info.version.as_str()), Tone::Head));
                ui.label(theme::text(ui, mode, if d.info.is_boot() { Tone::Warn } else { Tone::Info }));
            }
        });
    }

    fn status_bar(&mut self, ui: &mut egui::Ui) {
        ui.horizontal(|ui| {
            theme::dot(ui, self.state == State::Online, self.state.tone());
            ui.label(theme::text(ui, self.state.label(), self.state.tone()));
            theme::sep(ui);
            ui.label(theme::text(ui, format!("RX {:.1} KB/s", self.rate.2 / 1000.0), Tone::Dim));
            let (bad, other) = (self.cnt.bad.load(Ordering::Relaxed), self.cnt.other.load(Ordering::Relaxed));
            if bad > 0 {
                theme::sep(ui);
                ui.label(theme::text(ui, format!("BAD {bad}"), Tone::Warn));
            }
            if other > 0 {
                theme::sep(ui);
                ui.label(theme::text(ui, format!("PKT {other}"), Tone::Dim)).on_hover_text("EVENT (65)");
            }
            theme::sep(ui);
            ui.label(theme::text(ui, format!("LOG {}", self.log.len()), Tone::Dim));
            theme::sep(ui);
            let (s, tone) = self.cli_state();
            ui.label(theme::text(ui, format!("CLI {s}"), tone))
                .on_hover_text(format!("VT unknown {}", self.term.unknown()));
            if self.term.bell_on() {
                theme::sep(ui);
                ui.label(theme::text(ui, "BEL", Tone::Warn));
            }
        });
    }

    /// CLI 포트 상태 글자와 색 (DEVICE · 상태 줄).
    fn cli_state(&self) -> (&'static str, Tone) {
        match self.term.port {
            Port::Open => ("OPEN", Tone::Ok),
            Port::Closed(_) => ("BUSY", Tone::Warn),
            Port::None => ("-", Tone::Dim),
        }
    }

    // ── 패널

    fn device_panel(&mut self, ui: &mut egui::Ui) {
        let t = self.t();
        theme::section(ui, t.s_device);
        let Some(tg) = self.cur.as_ref().map(|c| c.0.clone()).or_else(|| self.targets.get(self.sel).cloned()) else {
            theme::inset(ui, |ui| ui.label(theme::text(ui, t.no_ports, Tone::Dim)));
            return;
        };
        let desc = self.cur.as_ref().map(|c| c.1.clone());
        egui::Grid::new("dev").num_columns(2).spacing([0.0, 2.0]).show(ui, |ui| {
            let row = |ui: &mut egui::Ui, name: &str, v: RichText| {
                theme::field(ui, name);
                ui.label(v);
                ui.end_row();
            };
            row(ui, t.f_state, theme::text(ui, self.state.label(), self.state.tone()));
            if tg.kind == Kind::Virtual {
                row(ui, t.f_port, theme::text(ui, t.virtual_desc, Tone::Info));
            } else {
                row(ui, t.f_port, RichText::new(&tg.data));
                let cli = tg.cli.as_deref().unwrap_or("-");
                let (s, tone) = self.cli_state();
                row(ui, t.f_cli, theme::text(ui, format!("{cli}  {s}"), tone));
                row(ui, t.f_serial, theme::text(ui, &tg.serial, Tone::Dim));
            }
            let Some(d) = desc else { return };
            let mode = if d.info.is_boot() { "BOOT" } else { "APP" };
            row(ui, t.f_mode, theme::text(ui, mode, if d.info.is_boot() { Tone::Warn } else { Tone::Info }));
            row(ui, t.f_name, RichText::new(d.info.name.as_str()));
            row(ui, t.f_version, theme::text(ui, d.info.version.as_str(), Tone::Head));
            if let Some(v) = d.version {
                row(ui, t.f_image, RichText::new(format!("{} {} B  crc {:04X}", v.img_str(), v.fw_size, v.fw_crc)));
            }
            match d.dev {
                Some(di) => {
                    let mut fl = Vec::new();
                    for (bit, name) in [
                        (dev::F_BOOTLOADER, "BOOT"),
                        (dev::F_FW_UPDATE, "FW_UPDATE"),
                        (dev::F_STREAM, "STREAM"),
                        (dev::F_PARAM, "PARAM"),
                        (dev::F_FW_STAGE, "FW_STAGE"),
                    ] {
                        if di.has(bit) {
                            fl.push(name);
                        }
                    }
                    row(ui, t.f_proto, RichText::new(format!("v{}  {}", di.proto, fl.join(" "))));
                }
                None => row(ui, t.f_proto, theme::text(ui, t.dev_info_none, Tone::Dim)),
            }
        });
    }

    fn modules_panel(&mut self, ui: &mut egui::Ui) {
        let t = self.t();
        ui.add_space(8.0);
        theme::section(ui, t.s_modules);
        let mods = self.mod_list();
        let mut open = None;
        theme::inset(ui, |ui| {
            if mods.is_empty() {
                ui.label(theme::text(ui, t.modules_none, Tone::Dim));
                return;
            }
            for m in &mods {
                ui.horizontal(|ui| {
                    // 상태 원: 흐린 빈 원 = 꺼짐, 초록 빈 원 = 켜짐, 초록 꽉 찬 원 = 스트림 도는 중
                    let on = m.flags & dev::M_ENABLED != 0;
                    let streaming = self.streams.iter().any(|p| p.graph().desc.mod_idx == m.idx && p.graph().on);
                    let tip = if streaming {
                        t.mod_streaming_tip
                    } else if on {
                        t.mod_enabled_tip
                    } else {
                        t.mod_disabled_tip
                    };
                    theme::status_ring(ui, streaming, if on { Tone::Ok } else { Tone::Dim }).on_hover_text(tip);
                    let name = m.name.as_str();
                    let shown =
                        self.tab.as_deref() == Some(name) || self.tabs.iter().any(|t| t.detached && t.name == name);
                    // 종류 · 판은 툴팁 (정보 탭에도). 종류 이름이 모듈 이름과 다를 때만 옆에 흐리게 (예: IMU2 → IMU)
                    let kname = kind::name(m.kind);
                    let tip = format!("{kname} (0x{:04X})  v{}", m.kind, m.ver);
                    if ui.selectable_label(shown, format!("{name:<12}")).on_hover_text(tip).clicked() {
                        open = Some(name.to_string());
                    }
                    if kname != name {
                        ui.label(theme::text(ui, kname, Tone::Dim));
                    }
                });
            }
        });
        if let Some(n) = open {
            self.open_tab(&n);
        }
    }

    /// 가운데: 메인 화면에 붙은 모듈 탭들.
    fn panels(&mut self, ui: &mut egui::Ui) {
        let t = self.t();
        let docked: Vec<String> = self.tabs.iter().filter(|t| !t.detached).map(|t| t.name.clone()).collect();
        if docked.is_empty() {
            theme::section(ui, t.s_panels);
            let hint = if self.mod_list().is_empty() { t.panels_hint } else { t.panels_pick };
            theme::inset(ui, |ui| {
                ui.add_space(8.0);
                ui.label(theme::text(ui, hint, Tone::Dim));
            });
            return;
        }
        let mut cur = self.tab.as_ref().and_then(|n| docked.iter().position(|d| d == n)).unwrap_or(0);
        let titles: Vec<&str> = docked.iter().map(String::as_str).collect();
        let icons = [(theme::BarIcon::Close, t.tab_close_tip), (theme::BarIcon::Detach, t.tab_detach_tip)];
        let hit = theme::section_tabs(ui, &titles, &mut cur, &icons);
        let name = docked[cur].clone();
        self.tab = Some(name.clone());
        match hit {
            Some(0) => self.close_tab(&name),
            Some(_) => self.set_detached(&name, true),
            None => self.module_view(ui, &name),
        }
    }

    /// 모듈 하나의 화면: 스트림이 있으면 그 패널(들), 없으면 모듈 정보.
    fn module_view(&mut self, ui: &mut egui::Ui, name: &str) {
        let t = self.t();
        let Some(m) = self.mod_list().into_iter().find(|m| m.name.as_str() == name) else { return };
        let online = self.state == State::Online;
        let ids: Vec<usize> =
            self.streams.iter().enumerate().filter(|(_, p)| p.graph().desc.mod_idx == m.idx).map(|(i, _)| i).collect();
        // 보드 파라미터 칸: 패널이 자리를 정해 부른다 (IMU 는 조작 칸 안). 한 모듈에 한 번만
        let jobs = self.jobs.clone();
        let mut params = self.cur.as_mut().map(|(_, d)| &mut d.params);
        let mut drawn = false;
        let mut board = |ui: &mut egui::Ui, vertical: bool| {
            let Some(ps) = params.as_deref_mut() else { return };
            if drawn || !ps.iter().any(|p| p.desc.mod_idx == m.idx) {
                return;
            }
            drawn = true;
            if let Some((id, v)) = param::show(ui, t, ps, m.idx, online, vertical) {
                let _ = jobs.send(Job::ParamSet(id, v));
            }
            if !vertical {
                ui.add_space(2.0);
            }
        };
        if m.kind == kind::CAN {
            if let Some(p) = &mut self.can {
                board(ui, false);
                for j in p.ui(ui, t, online) {
                    let _ = jobs.send(j);
                }
                return;
            }
        }
        if ids.is_empty() {
            board(ui, false);
            theme::inset(ui, |ui| info::ui(ui, t, &m));
            return;
        }
        let mut acts = Vec::new();
        let h = ui.available_height() / ids.len() as f32;
        for i in ids {
            let p = &mut self.streams[i];
            ui.allocate_ui(egui::vec2(ui.available_width(), h), |ui| {
                theme::inset(ui, |ui| {
                    if let Some(a) = p.ui(ui, t, online, &mut board) {
                        acts.push(a);
                    }
                });
            });
        }
        self.apply(acts);
    }

    /// 떼어 낸 탭: 탭마다 OS 창 하나 (baram-can-studio 그래프 떼기와 같은 모양). 창을 닫거나 붙이기를 누르면
    /// 메인 화면 탭으로 돌아온다. 패널이 `App` 안에 있어서 immediate 창으로 그린다 (메인 화면과 같이 그려진다).
    fn detached_windows(&mut self, ctx: &egui::Context) {
        let t = self.t();
        let names: Vec<String> = self.tabs.iter().filter(|t| t.detached).map(|t| t.name.clone()).collect();
        for name in names {
            let builder = egui::ViewportBuilder::default()
                .with_title(format!("{name} — baram-xiao-c5"))
                .with_inner_size([960.0, 640.0])
                .with_min_inner_size([420.0, 300.0]);
            let mut dock = false;
            let mut close = false;
            ctx.show_viewport_immediate(tab_viewport(&name), builder, |ui, _| {
                if ui.ctx().input(|i| i.viewport().close_requested()) {
                    dock = true;
                }
                let frame = theme::central_frame(ui);
                egui::CentralPanel::default().frame(frame).show(ui, |ui| {
                    let icons = [(theme::BarIcon::Close, t.tab_close_tip), (theme::BarIcon::Dock, t.tab_dock_tip)];
                    match theme::section_with_icons(ui, &name, &icons) {
                        Some(0) => close = true,
                        Some(_) => dock = true,
                        None => self.module_view(ui, &name),
                    }
                });
            });
            if close {
                self.close_tab(&name);
            } else if dock {
                self.set_detached(&name, false);
            }
        }
    }

    /// 아래 패널: 터미널 · 로그 탭.
    fn bottom_panel(&mut self, ui: &mut egui::Ui) {
        let t = self.t();
        let close = [(theme::BarIcon::Close, t.hide_panel_tip)];
        if theme::section_tabs(ui, &[t.s_terminal, t.s_log], &mut self.s.bottom_tab, &close).is_some() {
            self.s.show_bottom = false;
        }
        if self.s.bottom_tab == 0 {
            self.terminal_panel(ui);
        } else {
            self.log_panel(ui);
        }
    }

    fn terminal_panel(&mut self, ui: &mut egui::Ui) {
        let t = self.t();
        ui.horizontal(|ui| {
            if ui.button(t.clear).clicked() {
                self.term.clear();
            }
            theme::sep(ui);
            let cli = self.cur.as_ref().and_then(|c| c.0.cli.clone());
            match &self.term.port {
                Port::Open => {
                    ui.label(theme::text(ui, cli.unwrap_or_default(), Tone::Dim));
                }
                Port::Closed(why) => {
                    ui.label(theme::text(ui, t.cli_fail, Tone::Warn)).on_hover_text(why);
                }
                Port::None => {
                    ui.label(theme::text(ui, t.cli_not_open, Tone::Dim));
                }
            }
        });
        self.term.ui(ui, t.term_tip);
    }

    fn log_panel(&mut self, ui: &mut egui::Ui) {
        let t = self.t();
        ui.horizontal(|ui| {
            if ui.button(t.clear).clicked() {
                self.log.clear();
            }
        });
        let row_h = ui.text_style_height(&egui::TextStyle::Body);
        egui::ScrollArea::vertical()
            .id_salt("log")
            .stick_to_bottom(true)
            .auto_shrink(false)
            .min_scrolled_height(20.0)
            .show_rows(ui, row_h, self.log.len(), |ui, range| {
                theme::inset(ui, |ui| {
                    for i in range {
                        let Some(l) = self.log.get(i) else { continue };
                        let tone = match l.level {
                            Level::Ok => Tone::Ok,
                            Level::Warn => Tone::Warn,
                            Level::Err => Tone::Err,
                            Level::Info if l.src == Src::App => Tone::Info,
                            Level::Info => Tone::Normal,
                        };
                        let ts = format!("{:>7.3} ", l.t_ms as f64 / 1000.0);
                        ui.horizontal(|ui| {
                            ui.spacing_mut().item_spacing.x = 0.0;
                            ui.label(theme::text(ui, ts, Tone::Dim));
                            ui.label(theme::text(ui, &l.text, tone));
                        });
                    }
                });
            });
    }

    fn about(&mut self, ctx: &egui::Context) {
        let t = self.t();
        theme::dialog(ctx, t.about_title, &mut self.show_about, t.close_btn, |ui| {
            ui.label(theme::text(ui, format!("baram-xiao-c5 {}", env!("CARGO_PKG_VERSION")), Tone::Head));
            ui.label(t.tagline);
            ui.add_space(12.0);
            ui.label(theme::text(ui, t.font_credit, Tone::Dim));
        });
    }
}

impl eframe::App for App {
    fn logic(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        let want = (self.s.theme.clone(), self.s.font_px);
        if want != self.theme_applied {
            theme::apply(ctx, &theme::by_name(&self.s.theme), self.s.font_px);
            self.theme_applied = want;
        }
        self.drain_events();
        self.auto_reconnect(ctx);
        self.update_rate();
        if self.state == State::Online {
            ctx.request_repaint_after(Duration::from_millis(500));
        }
        if self.term.bell_on() {
            ctx.request_repaint_after(Duration::from_millis(100));
        }
        if self.shot.as_ref().is_some_and(|s| s.menu.as_deref() == Some("About")) {
            self.show_about = true;
        }
        if let Some(s) = &mut self.shot {
            s.tick(ctx);
        }
    }

    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        let frame = theme::panel_frame(ui);
        let bar = theme::bar_frame(ui);
        let z = theme::zoom(ui);
        egui::Panel::top("menu").frame(bar).show(ui, |ui| self.menu_bar(ui));
        egui::Panel::top("top").frame(frame).show(ui, |ui| self.top_bar(ui));
        egui::Panel::bottom("status").frame(frame).show(ui, |ui| self.status_bar(ui));
        if self.s.show_bottom {
            let h = ui.available_height();
            egui::Panel::bottom("bottom")
                .frame(frame)
                .resizable(true)
                .default_size(h * 0.45)
                .min_size(60.0)
                .max_size((h - 120.0).max(60.0))
                .show(ui, |ui| self.bottom_panel(ui));
        }
        egui::Panel::left("left").frame(frame).resizable(true).default_size(380.0 * z).min_size(240.0).show(ui, |ui| {
            egui::ScrollArea::vertical().id_salt("left_scroll").auto_shrink(false).show(ui, |ui| {
                self.device_panel(ui);
                self.modules_panel(ui);
            });
        });
        let central = theme::central_frame(ui);
        egui::CentralPanel::default().frame(central).show(ui, |ui| self.panels(ui));
        let ctx = ui.ctx().clone();
        self.detached_windows(&ctx);
        self.about(&ctx);
    }

    /// 캡처 모드에서는 패널 크기 같은 화면 상태도 저장하지 않는다.
    fn persist_egui_memory(&self) -> bool {
        self.shot.is_none()
    }

    fn save(&mut self, storage: &mut dyn eframe::Storage) {
        if self.shot.is_some() {
            return;
        }
        eframe::set_value(storage, KEY, &self.s);
    }
}

/// 떼어 낸 탭 창의 id (모듈 이름으로).
fn tab_viewport(name: &str) -> egui::ViewportId {
    egui::ViewportId::from_hash_of(("module_tab", name))
}
