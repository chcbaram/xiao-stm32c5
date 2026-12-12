//! 장치 백엔드와 작업 스레드 (60 5 · 6절, baram-can-studio `backend/mod.rs` 와 같은 틀).
//!
//! 화면은 어떤 장치인지 모른다. `Job` 을 보내고 `Event` 를 받을 뿐이다.
//!
//! | 백엔드 | 내용 |
//! |---|---|
//! | `xiao` | USB CDC 1 (`XIAO-C5 DATA`) 과 CDC 0 (`XIAO-C5 CLI`) 을 함께 연다. CLI 를 못 열어도(다른 프로그램이 쥠) DATA 는 쓴다 |
//! | `virtual_dev` | 앱 안의 가짜 보드. 실제 펌웨어와 같은 `proto` 바이트를 만든다 |
//!
//! 스레드:
//! - 화면: `Job` 을 보내고 매 프레임 `Event` 를 비운다. 블로킹 I/O 없음.
//! - 작업 스레드 (장치 하나): `Job` 을 하나씩. 응답을 기다리는 명령은 여기서만.
//! - 수신 스레드 (`Link` 가 띄움): 바이트를 패킷으로 잘라 RESP 는 작업 스레드로, LOG · STREAM · CAN 은 `Event` 로.
//! - CLI 수신 · 송신 스레드 (`CliLink`, 69): 받은 바이트는 `Event::Cli` 로, 화면은 `CliOpened` 의 `Sender` 로 바로 보낸다.

pub mod virtual_can;
pub mod virtual_dev;
pub mod xiao;

use std::io::{Read, Write};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::mpsc::{self, Receiver, Sender};
use std::sync::Arc;
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use baram_xiao_c5_proto::boot::{BootInfo, Version};
use baram_xiao_c5_proto::dev::{DevInfo, ModEntry, ModList};
use baram_xiao_c5_proto::param::{ParamDesc, ParamIdValue, ParamValue};
use baram_xiao_c5_proto::stream::StreamDesc;
use baram_xiao_c5_proto::{can, cmd, err, PacketType, Parser, MAX_RX_DATA};

/// 장치에서 읽는 쪽 · 쓰는 쪽. 실제 보드(시리얼)와 가상 장치가 같은 모양으로 낸다.
pub type Rd = Box<dyn Read + Send>;
pub type Wr = Box<dyn Write + Send>;

/// 응답을 기다리는 시간 (61 1절).
pub const RESP_TIMEOUT: Duration = Duration::from_millis(500);

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Kind {
    Xiao,
    /// 앱 안의 가상 장치 (보드 없이 시험).
    Virtual,
}

/// 연결할 대상 하나 (장치 목록의 한 줄). 한 보드의 CDC 두 개를 묶은 것.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Target {
    pub kind: Kind,
    /// CDC 1 (DATA) 포트 경로. 가상이면 "virtual".
    pub data: String,
    /// CDC 0 (CLI) 포트 경로. 가상이면 "virtual-cli".
    pub cli: Option<String>,
    /// USB 일련번호 (칩 UID). 다시 꽂아 경로가 바뀌어도 이것으로 찾는다.
    pub serial: String,
}

impl Target {
    /// 장치 목록 · 상단 막대에 보일 이름.
    pub fn label(&self) -> String {
        match self.kind {
            Kind::Virtual => "VIRTUAL".into(),
            Kind::Xiao => {
                let short = self.serial.get(self.serial.len().saturating_sub(8)..).unwrap_or(&self.serial);
                format!("XIAO-C5 {short}  {}", self.data)
            }
        }
    }
}

/// 장치 목록: USB 보드 + 가상 장치 (맨 아래).
pub fn scan() -> Vec<Target> {
    let mut v = xiao::scan();
    v.push(virtual_dev::target());
    v
}

/// 화면 → 작업 스레드.
#[derive(Debug)]
pub enum Job {
    Connect(Target),
    /// 끊긴 장치에 다시 붙어 본다 (자동 다시 연결, 1 초마다). 실패해도 로그를 남기지 않는다.
    Reconnect(Target),
    Disconnect,
    /// 스트림을 켠다 (64). STREAM_DESC 를 다시 읽어 `Event::StreamDesc` 로 보낸 뒤 START.
    StreamStart(u8),
    StreamStop(u8),
    /// 파라미터 쓰기 (61 6절). 응답 값으로 `Event::Param`, 그다음 스트림 설명을 다시 읽는다 (범위 · 주기가 바뀔 수 있다).
    /// 거절되면 보드 값을 다시 읽어 되돌린다.
    ParamSet(u16, ParamValue),
    /// CAN 명령 (66b, 0x0300 대역). 응답을 `Event::CanResp` 로.
    Can(u16, Vec<u8>),
    /// `CAN_DATA` 한 프레임. 펌웨어가 응답하지 않으므로 보내기만 한다.
    CanSend(Vec<u8>),
}

/// 로그 한 줄의 종류. 화면이 색으로 구분한다.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Lvl {
    Info,
    Ok,
    Warn,
    Err,
}

/// 연결하면서 읽은 장치 정보.
#[derive(Debug, Clone)]
pub struct DevDesc {
    pub info: BootInfo,
    pub version: Option<Version>,
    /// 61 의 `DEV_INFO`. 펌웨어 dev 모듈(63) 전에는 None.
    pub dev: Option<DevInfo>,
    pub mods: Vec<ModEntry>,
    /// 스트림 설명 (64). 번호 = 자리.
    pub streams: Vec<StreamDesc>,
    /// 파라미터 (61 6절). 번호 = 자리.
    pub params: Vec<Param>,
}

/// 파라미터 하나: 설명과 지금 값 (읽지 못했으면 None).
#[derive(Debug, Clone)]
pub struct Param {
    pub desc: ParamDesc,
    pub value: Option<ParamValue>,
}

/// 작업 스레드 · 수신 스레드 → 화면.
#[derive(Debug)]
pub enum Event {
    Log(Lvl, String),
    /// 보드가 보낸 LOG 패킷 DATA (조각일 수 있다).
    BoardLog(Vec<u8>),
    Connected(Target, Box<DevDesc>),
    /// 화면이 끊었다.
    Disconnected,
    /// 포트가 사라졌다 (보드 리셋 · 뽑힘). 자동 다시 연결의 신호.
    Lost(String),
    /// CLI 포트를 열었다. 터미널 키는 이 `Sender` 로 바로 보낸다 (작업 스레드를 거치지 않는다).
    CliOpened(Sender<Vec<u8>>),
    /// CLI 포트에서 받은 바이트.
    Cli(Vec<u8>),
    /// CLI 포트를 열지 못했거나 잃었다 (까닭).
    CliClosed(String),
    /// 스트림 설명을 다시 읽었다 (켜기 직전 — CLI 로 ODR · 범위가 바뀌었을 수 있다).
    StreamDesc(Box<StreamDesc>),
    /// 스트림이 켜졌다 · 꺼졌다 (보드 응답 뒤).
    StreamOn(u8, bool),
    /// STREAM 패킷 DATA (스트림 번호, DATA). 화면이 설명으로 푼다.
    Stream(u8, Vec<u8>),
    /// 파라미터 값 (보드가 돌려준 · 다시 읽은 값).
    Param(u16, ParamValue),
    /// CAN 명령의 응답 (명령, ERR, DATA). 응답이 없으면 ERR = `CMD_RX_TIMEOUT`.
    CanResp(u16, u16, Vec<u8>),
    /// 보드가 먼저 보낸 CAN 패킷: TYPE=CAN (`CAN_RX` · `CAN_DATA`) 또는 TYPE=EVENT (`CAN_STAT` · `CAN_ERR_INFO` · `CAN_PERIODIC_STAT`).
    Can(u16, Vec<u8>),
}

/// 화면으로 보내고 깨운다. 수신 스레드가 복제해서 쓴다.
#[derive(Clone)]
pub struct Emitter {
    tx: Sender<Event>,
    repaint: Arc<dyn Fn() + Send + Sync>,
}

impl Emitter {
    pub fn send(&self, e: Event) {
        let _ = self.tx.send(e);
        (self.repaint)();
    }

    pub fn log(&self, lvl: Lvl, s: impl Into<String>) {
        self.send(Event::Log(lvl, s.into()));
    }
}

/// 받은 · 보낸 바이트 수 (상태 줄).
#[derive(Default)]
pub struct Counters {
    pub rx: AtomicU64,
    pub tx: AtomicU64,
    /// 체크섬 · 길이 오류로 버린 패킷.
    pub bad: AtomicU64,
    /// 아직 다루지 않는 패킷 (EVENT, 65 에서).
    pub other: AtomicU64,
}

/// 작업 스레드를 띄운다. 돌려받은 `Sender` 를 버리면 장치를 닫고 스레드가 끝난다.
pub fn spawn_worker(repaint: impl Fn() + Send + Sync + 'static, cnt: Arc<Counters>) -> (Sender<Job>, Receiver<Event>) {
    let (job_tx, job_rx) = mpsc::channel::<Job>();
    let (ev_tx, ev_rx) = mpsc::channel::<Event>();
    let em = Emitter { tx: ev_tx, repaint: Arc::new(repaint) };
    thread::Builder::new().name("worker".into()).spawn(move || worker(job_rx, em, cnt)).expect("spawn worker");
    (job_tx, ev_rx)
}

fn worker(jobs: Receiver<Job>, em: Emitter, cnt: Arc<Counters>) {
    let mut link: Option<Link> = None;
    let mut cli: Option<CliLink> = None;
    let close = |link: &mut Option<Link>, cli: &mut Option<CliLink>| {
        if let Some(l) = link.take() {
            l.close();
        }
        if let Some(c) = cli.take() {
            c.close();
        }
    };
    while let Ok(job) = jobs.recv() {
        match job {
            Job::Connect(t) | Job::Reconnect(t) if link.is_some() => {
                em.log(Lvl::Warn, format!("already connected, ignored {}", t.data));
            }
            Job::Connect(t) => {
                em.log(Lvl::Info, format!("connect {}", t.data));
                match connect(&t, &em, &cnt) {
                    Ok((l, d)) => {
                        link = Some(l);
                        em.send(Event::Connected(t.clone(), Box::new(d)));
                        cli = open_cli(&t, &em);
                    }
                    Err(e) => em.log(Lvl::Err, format!("connect {}: {e}", t.data)),
                }
            }
            Job::Reconnect(t) => {
                // 경로가 바뀌었을 수 있다 (다시 꽂기): 같은 일련번호를 다시 찾는다
                let t = scan().into_iter().find(|x| x.kind == t.kind && x.serial == t.serial).unwrap_or(t);
                if let Ok((l, d)) = connect(&t, &em, &cnt) {
                    em.log(Lvl::Ok, format!("reconnected {}", t.data));
                    link = Some(l);
                    em.send(Event::Connected(t.clone(), Box::new(d)));
                    cli = open_cli(&t, &em);
                }
            }
            Job::Disconnect => {
                close(&mut link, &mut cli);
                em.send(Event::Disconnected);
            }
            Job::StreamStart(id) | Job::StreamStop(id) if link.is_none() => {
                em.log(Lvl::Warn, format!("stream {id}: not connected"));
            }
            Job::ParamSet(id, _) if link.is_none() => {
                em.log(Lvl::Warn, format!("param {id}: not connected"));
            }
            Job::Can(c, _) if link.is_none() => {
                em.log(Lvl::Warn, format!("{}: not connected", can::name(c)));
            }
            Job::CanSend(_) if link.is_none() => {}
            Job::Can(c, d) => {
                let l = link.as_mut().expect("link");
                match l.request(c, &d) {
                    Ok((e, d)) => em.send(Event::CanResp(c, e, d)),
                    Err(e) => {
                        em.log(Lvl::Err, e);
                        em.send(Event::CanResp(c, err::CMD_RX_TIMEOUT, Vec::new()));
                    }
                }
            }
            Job::CanSend(d) => {
                let l = link.as_mut().expect("link");
                if let Err(e) = l.send(can::DATA, &d) {
                    em.log(Lvl::Err, format!("CAN_DATA: {e}"));
                }
            }
            Job::ParamSet(id, value) => {
                let l = link.as_mut().expect("link");
                param_set(l, &em, id, value);
            }
            Job::StreamStart(id) => {
                let l = link.as_mut().expect("link");
                let r = l
                    .request_ok(cmd::STREAM_DESC, &[id])
                    .and_then(|d| StreamDesc::decode(&d).map_err(|e| format!("STREAM_DESC: {e:?}")))
                    .and_then(|d| {
                        em.send(Event::StreamDesc(Box::new(d)));
                        l.request_ok(cmd::STREAM_START, &[id])
                    });
                match r {
                    Ok(_) => em.send(Event::StreamOn(id, true)),
                    Err(e) => em.log(Lvl::Err, format!("stream {id} start: {e}")),
                }
            }
            Job::StreamStop(id) => {
                let l = link.as_mut().expect("link");
                match l.request_ok(cmd::STREAM_STOP, &[id]) {
                    Ok(_) => em.send(Event::StreamOn(id, false)),
                    Err(e) => em.log(Lvl::Err, format!("stream {id} stop: {e}")),
                }
            }
        }
        // 수신 스레드가 포트를 잃었으면 닫는다 (화면은 Lost 를 받았다)
        if link.as_ref().is_some_and(|l| l.lost()) {
            close(&mut link, &mut cli);
        }
    }
    close(&mut link, &mut cli);
}

/// 파라미터를 쓰고, 들어간 값 · 다시 읽은 스트림 설명을 화면에 보낸다.
fn param_set(l: &mut Link, em: &Emitter, id: u16, value: ParamValue) {
    let mut b = [0u8; ParamIdValue::LEN];
    let _ = ParamIdValue { id, value }.encode(&mut b);
    match l.request_ok(cmd::PARAM_SET, &b).and_then(|d| ParamIdValue::decode(&d).map_err(|e| format!("{e:?}"))) {
        Ok(r) => em.send(Event::Param(r.id, r.value)),
        Err(e) => {
            em.log(Lvl::Err, format!("param {id} set: {e}"));
            if let Some(v) = param_get(l, id) {
                em.send(Event::Param(id, v));
            }
        }
    }
    // 스트림 설명은 많지 않다: 다 다시 읽는다
    for sid in 0..=u8::MAX {
        match l.request(cmd::STREAM_DESC, &[sid]) {
            Ok((err::OK, d)) => match StreamDesc::decode(&d) {
                Ok(d) => em.send(Event::StreamDesc(Box::new(d))),
                Err(_) => break,
            },
            _ => break,
        }
    }
}

fn param_get(l: &mut Link, id: u16) -> Option<ParamValue> {
    let d = l.request_ok(cmd::PARAM_GET, &id.to_le_bytes()).ok()?;
    ParamIdValue::decode(&d).ok().map(|r| r.value)
}

/// CLI 포트를 연다. 못 열면 까닭을 화면에 알리고 None (DATA 는 그대로 쓴다).
fn open_cli(t: &Target, em: &Emitter) -> Option<CliLink> {
    let opened = match (t.kind, t.cli.as_deref()) {
        (Kind::Virtual, _) => Ok(virtual_dev::open_cli()),
        (Kind::Xiao, Some(p)) => xiao::open(p).map_err(|e| format!("{p}: {e}")),
        (Kind::Xiao, None) => Err("no CLI port".into()),
    };
    match opened {
        Ok((rd, wr)) => {
            let c = CliLink::start(rd, wr, em.clone());
            em.send(Event::CliOpened(c.tx.clone()));
            Some(c)
        }
        Err(e) => {
            em.send(Event::CliClosed(e));
            None
        }
    }
}

/// 연결: 포트를 열고 INFO · VERSION · DEV_INFO · MOD_LIST 를 묻는다.
fn connect(t: &Target, em: &Emitter, cnt: &Arc<Counters>) -> Result<(Link, DevDesc), String> {
    let (rd, wr) = match t.kind {
        Kind::Xiao => xiao::open(&t.data)?,
        Kind::Virtual => virtual_dev::open(),
    };
    let mut link = Link::start(rd, wr, em.clone(), cnt.clone());
    match describe(&mut link) {
        Ok(d) => Ok((link, d)),
        Err(e) => {
            link.close();
            Err(e)
        }
    }
}

fn describe(link: &mut Link) -> Result<DevDesc, String> {
    let info =
        link.request_ok(cmd::INFO, &[]).and_then(|d| BootInfo::decode(&d).map_err(|e| format!("INFO: {e:?}")))?;
    let version = link.request_ok(cmd::VERSION, &[]).ok().and_then(|d| Version::decode(&d).ok());
    // DEV_INFO 는 63 에서 펌웨어에 들어간다. 없으면 ERR_CMD_NO_CMD
    let dev = match link.request(cmd::DEV_INFO, &[])? {
        (err::OK, d) => Some(DevInfo::decode(&d).map_err(|e| format!("DEV_INFO: {e:?}"))?),
        _ => None,
    };
    let mut mods = Vec::new();
    if dev.is_some_and(|d| d.mod_count > 0) {
        // 한 응답에 들어가는 만큼씩, count 가 0 일 때까지 (61 5절)
        while mods.len() < 255 {
            let d = link.request_ok(cmd::MOD_LIST, &[mods.len() as u8])?;
            let l = ModList::decode(&d).map_err(|e| format!("MOD_LIST: {e:?}"))?;
            if l.count() == 0 {
                break;
            }
            mods.extend((0..l.count()).filter_map(|i| l.entry(i)));
        }
    }
    let mut streams = Vec::new();
    for id in 0..dev.map_or(0, |d| d.stream_count) {
        let d = link.request_ok(cmd::STREAM_DESC, &[id])?;
        streams.push(StreamDesc::decode(&d).map_err(|e| format!("STREAM_DESC: {e:?}"))?);
    }
    let mut params = Vec::new();
    for id in 0..dev.map_or(0, |d| d.param_count) {
        let d = link.request_ok(cmd::PARAM_DESC, &id.to_le_bytes())?;
        let desc = ParamDesc::decode(&d).map_err(|e| format!("PARAM_DESC: {e:?}"))?;
        params.push(Param { desc, value: param_get(link, id) });
    }
    Ok(DevDesc { info, version, dev, mods, streams, params })
}

/// 응답 하나: (ERR, DATA).
type Resp = (u16, u16, Vec<u8>);

/// 패킷 링크: 쓰기는 이 스레드에서, 읽기는 수신 스레드가.
pub struct Link {
    wr: Wr,
    resp: Receiver<Resp>,
    stop: Arc<AtomicBool>,
    lost: Arc<AtomicBool>,
    reader: Option<JoinHandle<()>>,
    cnt: Arc<Counters>,
}

impl Link {
    fn start(mut rd: Box<dyn Read + Send>, wr: Wr, em: Emitter, cnt: Arc<Counters>) -> Self {
        let (resp_tx, resp) = mpsc::channel::<Resp>();
        let stop = Arc::new(AtomicBool::new(false));
        let lost = Arc::new(AtomicBool::new(false));
        let (stop2, lost2, cnt2) = (stop.clone(), lost.clone(), cnt.clone());
        let reader = thread::Builder::new()
            .name("rx".into())
            .spawn(move || {
                let mut p = Parser::<MAX_RX_DATA>::new();
                let mut buf = [0u8; 4096];
                while !stop2.load(Ordering::Relaxed) {
                    let n = match rd.read(&mut buf) {
                        Ok(0) => continue,
                        Ok(n) => n,
                        Err(e)
                            if matches!(e.kind(), std::io::ErrorKind::TimedOut | std::io::ErrorKind::Interrupted) =>
                        {
                            continue
                        }
                        Err(e) => {
                            if !stop2.load(Ordering::Relaxed) {
                                lost2.store(true, Ordering::Relaxed);
                                em.send(Event::Lost(e.to_string()));
                            }
                            break;
                        }
                    };
                    cnt2.rx.fetch_add(n as u64, Ordering::Relaxed);
                    for &b in &buf[..n] {
                        match p.push(b) {
                            Some(Ok(pk)) => match pk.ptype {
                                PacketType::Resp => {
                                    let _ = resp_tx.send((pk.cmd, pk.err, pk.data.to_vec()));
                                }
                                PacketType::Log => em.send(Event::BoardLog(pk.data.to_vec())),
                                PacketType::Stream => em.send(Event::Stream(pk.cmd as u8, pk.data.to_vec())),
                                PacketType::Can => em.send(Event::Can(pk.cmd, pk.data.to_vec())),
                                PacketType::Event if can::is_can(pk.cmd) => {
                                    em.send(Event::Can(pk.cmd, pk.data.to_vec()))
                                }
                                _ => {
                                    cnt2.other.fetch_add(1, Ordering::Relaxed);
                                }
                            },
                            Some(Err(_)) => {
                                cnt2.bad.fetch_add(1, Ordering::Relaxed);
                            }
                            None => {}
                        }
                    }
                }
            })
            .expect("spawn rx");
        Self { wr, resp, stop, lost, reader: Some(reader), cnt }
    }

    fn lost(&self) -> bool {
        self.lost.load(Ordering::Relaxed)
    }

    /// 명령을 보내기만 한다 (응답이 없는 명령).
    pub fn send(&mut self, cmd: u16, data: &[u8]) -> Result<(), String> {
        let mut out = vec![0u8; baram_xiao_c5_proto::encoded_len(data.len())];
        let n = baram_xiao_c5_proto::encode(&mut out, PacketType::Cmd, cmd, 0, data).map_err(|e| format!("{e:?}"))?;
        self.wr.write_all(&out[..n]).and_then(|_| self.wr.flush()).map_err(|e| e.to_string())?;
        self.cnt.tx.fetch_add(n as u64, Ordering::Relaxed);
        Ok(())
    }

    /// 명령을 보내고 같은 번호의 응답을 기다린다. (ERR, DATA).
    pub fn request(&mut self, cmd: u16, data: &[u8]) -> Result<(u16, Vec<u8>), String> {
        // 늦게 온 지난 응답은 버린다
        while self.resp.try_recv().is_ok() {}
        self.send(cmd, data)?;
        let until = Instant::now() + RESP_TIMEOUT;
        loop {
            let left = until.saturating_duration_since(Instant::now());
            match self.resp.recv_timeout(left) {
                Ok((c, e, d)) if c == cmd => return Ok((e, d)),
                Ok(_) => continue,
                Err(_) => return Err(format!("{}: {}", cmd::name(cmd), err::name(err::CMD_RX_TIMEOUT))),
            }
        }
    }

    /// ERR 가 0 이 아니면 오류로.
    pub fn request_ok(&mut self, cmd: u16, data: &[u8]) -> Result<Vec<u8>, String> {
        match self.request(cmd, data)? {
            (err::OK, d) => Ok(d),
            (e, _) => Err(format!("{}: {}", cmd::name(cmd), err::name(e))),
        }
    }

    fn close(mut self) {
        self.stop.store(true, Ordering::Relaxed);
        if let Some(h) = self.reader.take() {
            let _ = h.join();
        }
    }
}

/// 붙여넣기를 나눠 보내는 크기와 사이 시간 (보드 수신 버퍼를 넘지 않게, 60 7절).
const CLI_CHUNK: usize = 64;
const CLI_GAP: Duration = Duration::from_millis(2);

/// CLI 포트 (CDC 0): 바이트를 그대로 주고받는다. 받기 · 보내기 스레드가 하나씩.
struct CliLink {
    tx: Sender<Vec<u8>>,
    stop: Arc<AtomicBool>,
    threads: Vec<JoinHandle<()>>,
}

impl CliLink {
    fn start(mut rd: Rd, mut wr: Wr, em: Emitter) -> Self {
        let (tx, rx) = mpsc::channel::<Vec<u8>>();
        let stop = Arc::new(AtomicBool::new(false));
        let stop_r = stop.clone();
        let reader = thread::Builder::new()
            .name("cli-rx".into())
            .spawn(move || {
                let mut buf = [0u8; 4096];
                while !stop_r.load(Ordering::Relaxed) {
                    match rd.read(&mut buf) {
                        Ok(0) => {}
                        Ok(n) => em.send(Event::Cli(buf[..n].to_vec())),
                        Err(e)
                            if matches!(e.kind(), std::io::ErrorKind::TimedOut | std::io::ErrorKind::Interrupted) => {}
                        Err(e) => {
                            if !stop_r.load(Ordering::Relaxed) {
                                em.send(Event::CliClosed(e.to_string()));
                            }
                            break;
                        }
                    }
                }
            })
            .expect("spawn cli-rx");
        let stop_w = stop.clone();
        let writer = thread::Builder::new()
            .name("cli-tx".into())
            .spawn(move || {
                while !stop_w.load(Ordering::Relaxed) {
                    let Ok(b) = rx.recv_timeout(Duration::from_millis(100)) else { continue };
                    for (i, part) in b.chunks(CLI_CHUNK).enumerate() {
                        if i > 0 {
                            thread::sleep(CLI_GAP);
                        }
                        if wr.write_all(part).and_then(|_| wr.flush()).is_err() {
                            return;
                        }
                    }
                }
            })
            .expect("spawn cli-tx");
        Self { tx, stop, threads: vec![reader, writer] }
    }

    fn close(self) {
        self.stop.store(true, Ordering::Relaxed);
        for h in self.threads {
            let _ = h.join();
        }
    }
}
