//! 가상 장치: 앱 안의 가짜 XIAO 보드 (60 6절).
//!
//! 실제 보드와 같은 길을 타도록 **바이트로** 주고받는다: PC 쪽은 `Read` · `Write` 를 받고,
//! 보드 스레드가 `proto` 파서 · 인코더로 명령을 풀고 응답 · LOG 패킷을 만든다.
//! 그래서 가상 장치로 통과한 화면 코드는 실제 보드에서도 같은 코드로 돈다.
//!
//! 지금 흉내 내는 것: INFO · VERSION, 63 의 DEV_INFO · MOD_LIST (실제 펌웨어보다 먼저), 부팅 로그와 2 초마다 로그 한 줄,
//! CLI 포트 (69, `cli.c` 와 같은 줄 편집 · 이력 바이트), 64 의 IMU 스트림 (천천히 기울고 도는 움직임 + 잡음).
//! 65 의 IMU 파라미터, 66b 의 CAN (`virtual_can`: 가상 버스 + 가짜 ECU).

use super::{Rd, Wr};
use std::io::{self, Read, Write};
use std::sync::mpsc::{self, Receiver, RecvTimeoutError, Sender};
use std::thread;
use std::time::{Duration, Instant};

use baram_xiao_c5_core::sim::{Motion, Sensor, Sim};
use baram_xiao_c5_proto::boot::{BootInfo, Version, MODE_APP};
use baram_xiao_c5_proto::dev::{self, kind, DevInfo, ModEntry, ModList};
use baram_xiao_c5_proto::param::{ParamDesc, ParamIdValue, ParamType, ParamValue};
use baram_xiao_c5_proto::stream::{ChDesc, SampleType, StreamData, StreamDesc, CH_MAX};
use baram_xiao_c5_proto::{cmd, encode, encoded_len, err, PacketType, Parser, Text, MAX_RX_DATA, MAX_TX_DATA};

use super::virtual_can::VCan;
use super::{Kind, Target};

pub const VERSION_STR: &str = "V-VIRTUAL";

pub fn target() -> Target {
    Target { kind: Kind::Virtual, data: "virtual".into(), cli: Some("virtual-cli".into()), serial: "VIRTUAL".into() }
}

/// 가짜 보드의 DATA 포트를 띄운다. (PC 가 읽을 쪽, PC 가 쓸 쪽). 둘 다 버리면 보드 스레드가 끝난다.
pub fn open() -> (Rd, Wr) {
    pipe("virtual-board", board)
}

/// 가짜 보드의 CLI 포트.
pub fn open_cli() -> (Rd, Wr) {
    pipe("virtual-cli", cli)
}

fn pipe(name: &str, f: fn(Receiver<Vec<u8>>, Sender<Vec<u8>>)) -> (Rd, Wr) {
    let (to_board, from_pc) = mpsc::channel::<Vec<u8>>();
    let (to_pc, from_board) = mpsc::channel::<Vec<u8>>();
    thread::Builder::new().name(name.into()).spawn(move || f(from_pc, to_pc)).expect("spawn virtual");
    (Box::new(VRead { rx: from_board, buf: Vec::new(), pos: 0 }), Box::new(VWrite { tx: to_board }))
}

struct VRead {
    rx: Receiver<Vec<u8>>,
    buf: Vec<u8>,
    pos: usize,
}

impl Read for VRead {
    fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
        if self.pos >= self.buf.len() {
            // 시리얼 포트처럼: 오래 기다리지 않고 TimedOut
            self.buf = match self.rx.recv_timeout(Duration::from_millis(50)) {
                Ok(b) => b,
                Err(RecvTimeoutError::Timeout) => return Err(io::ErrorKind::TimedOut.into()),
                Err(RecvTimeoutError::Disconnected) => return Err(io::ErrorKind::BrokenPipe.into()),
            };
            self.pos = 0;
        }
        let n = out.len().min(self.buf.len() - self.pos);
        out[..n].copy_from_slice(&self.buf[self.pos..self.pos + n]);
        self.pos += n;
        Ok(n)
    }
}

struct VWrite {
    tx: Sender<Vec<u8>>,
}

impl Write for VWrite {
    fn write(&mut self, b: &[u8]) -> io::Result<usize> {
        self.tx.send(b.to_vec()).map_err(|_| io::Error::from(io::ErrorKind::BrokenPipe))?;
        Ok(b.len())
    }

    fn flush(&mut self) -> io::Result<()> {
        Ok(())
    }
}

/// 패킷 하나를 만든다.
fn packet(ptype: PacketType, c: u16, e: u16, data: &[u8]) -> Vec<u8> {
    let mut out = vec![0u8; encoded_len(data.len())];
    let n = encode(&mut out, ptype, c, e, data).expect("virtual packet");
    out.truncate(n);
    out
}

fn log(s: &str) -> Vec<u8> {
    packet(PacketType::Log, 0, 0, s.as_bytes())
}

fn uid() -> [u8; 12] {
    *b"VIRTUAL-C5\0\0"
}

fn modules() -> [ModEntry; 5] {
    let m = |idx: u8, k: u16, flags: u8, name: &str, pin: u8| ModEntry {
        idx,
        kind: k,
        inst: 0,
        ver: 1,
        flags: flags | dev::M_ENABLED,
        name: Text::new(name),
        pins: [pin, dev::NO_PIN, dev::NO_PIN, dev::NO_PIN],
    };
    [
        m(0, kind::SYSTEM, dev::M_HAS_PARAM, "SYSTEM", dev::NO_PIN),
        m(1, kind::LED, dev::M_HAS_PARAM, "LED", dev::NO_PIN),
        m(2, kind::BUTTON, dev::M_HAS_EVENT, "BUTTON", dev::NO_PIN),
        m(3, kind::IMU, dev::M_HAS_STREAM | dev::M_HAS_PARAM, "IMU", dev::NO_PIN),
        m(4, kind::CAN, dev::M_HAS_CMD | dev::M_HAS_EVENT, "CAN", dev::NO_PIN),
    ]
}

/// 가상 IMU 스트림 (실제 펌웨어 board/imu 와 같은 7 채널 i16, 61 7절).
const IMU_MOD_IDX: u8 = 3;
/// 파라미터 (펌웨어 board/imu 와 같은 선택지 · 배율, 65): ODR Hz, 가속도 (± g, g/LSB), 자이로 (± dps, dps/LSB).
const ODR: [f32; 8] = [12.5, 26.0, 52.0, 104.0, 208.0, 416.0, 833.0, 1660.0];
const ACC: [(u16, f32); 4] = [(2, 0.061e-3), (4, 0.122e-3), (8, 0.244e-3), (16, 0.488e-3)];
const GYRO: [(u16, f32); 5] = [(125, 4.375e-3), (250, 8.75e-3), (500, 17.5e-3), (1000, 35e-3), (2000, 70e-3)];

fn imu_params() -> [ParamDesc; 3] {
    let e = |id: u16, name: &str, unit: &str, labels: &str, n: usize| ParamDesc {
        id,
        mod_idx: IMU_MOD_IDX,
        ptype: ParamType::Enum,
        flags: 0,
        widget: 0,
        name: Text::new(name),
        unit: Text::new(unit),
        min: 0.0,
        max: (n - 1) as f32,
        step: 1.0,
        labels: Text::new(labels),
    };
    [
        e(0, "ODR", "Hz", "12|26|52|104|208|416|833|1660", ODR.len()),
        e(1, "Acc range", "g", "2|4|8|16", ACC.len()),
        e(2, "Gyro range", "dps", "125|250|500|1000|2000", GYRO.len()),
    ]
}

/// 가짜 보드의 상태: 스트림 켜짐 · 순번 · 다음 표본 번호.
struct Board {
    start: Instant,
    on: bool,
    seq: u16,
    /// 켠 뒤 보낸 표본 수 (= 다음 표본 번호).
    k: u64,
    /// 켠 시각 (보드 µs).
    on_us: u64,
    rng: u32,
    /// 파라미터 값 (선택지 번호): ODR · 가속도 · 자이로.
    param: [i32; 3],
    /// 정답이 있는 가상 IMU (64b-1): 표준 시나리오를 되풀이. ODR 이 바뀌면 새로 만든다.
    sim: Option<Sim>,
    can: VCan,
}

impl Board {
    fn new() -> Self {
        Self {
            start: Instant::now(),
            on: false,
            seq: 0,
            k: 0,
            on_us: 0,
            rng: 0x1234_5678,
            param: [4, 1, 4],
            sim: None,
            can: VCan::new(),
        }
    }

    fn rate_hz(&self) -> f32 {
        ODR[self.param[0] as usize]
    }

    fn acc_scale(&self) -> f32 {
        ACC[self.param[1] as usize].1
    }

    fn gyro_scale(&self) -> f32 {
        GYRO[self.param[2] as usize].1
    }

    fn imu_desc(&self) -> StreamDesc {
        let mut ch = [ChDesc::EMPTY; CH_MAX];
        for (i, a) in ["x", "y", "z"].iter().enumerate() {
            ch[i] = ChDesc::new(&format!("acc_{a}"), "g", self.acc_scale(), 0.0);
            ch[3 + i] = ChDesc::new(&format!("gyro_{a}"), "dps", self.gyro_scale(), 0.0);
        }
        ch[6] = ChDesc::new("temp", "°C", 1.0 / 256.0, 6400.0);
        StreamDesc {
            id: 0,
            mod_idx: IMU_MOD_IDX,
            sample_type: SampleType::I16,
            rate_hz: self.rate_hz(),
            ch_count: 7,
            ch,
        }
    }

    /// 파라미터 쓰기. 범위 밖이면 None. ODR 이 바뀌면 표본 시각을 지금부터 다시 센다.
    fn param_set(&mut self, id: u16, v: i32) -> Option<i32> {
        let n = [ODR.len(), ACC.len(), GYRO.len()].get(id as usize).copied()?;
        if v < 0 || v as usize >= n {
            return None;
        }
        self.param[id as usize] = v;
        if self.on {
            self.k = 0;
            self.on_us = self.now_us();
        }
        Some(v)
    }

    fn now_us(&self) -> u64 {
        self.start.elapsed().as_micros() as u64
    }

    /// 0 근처 잡음 (−1 ~ 1). 의존성 없이 xorshift.
    fn noise(&mut self) -> f32 {
        self.rng ^= self.rng << 13;
        self.rng ^= self.rng >> 17;
        self.rng ^= self.rng << 5;
        (self.rng as f32 / u32::MAX as f32) * 2.0 - 1.0
    }

    /// 시각 t (s) 의 표본: 표준 시나리오(정지 · 기울이기 · yaw 90° · 흔들기, 37 s)를 되풀이한다.
    /// 잡음 · 오프셋은 이 보드에서 잰 값 (`Sensor::BOARD_208HZ`). 표본 순서대로 불려야 한다.
    fn imu_sample(&mut self, t: f32) -> [i16; 7] {
        let rate = self.rate_hz();
        if self.sim.as_ref().is_none_or(|s| s.rate_hz != rate) {
            let mut sim = Sim::new(Motion::standard(), Sensor::BOARD_208HZ, rate, 0x5EED);
            sim.repeat = true;
            self.sim = Some(sim);
        }
        let x = self.sim.as_mut().expect("sim").next_sample();
        let mut v = [0i16; 7];
        let (sa, sg) = (self.acc_scale(), self.gyro_scale());
        for i in 0..3 {
            v[i] = (x.acc[i] / sa).clamp(-32768.0, 32767.0) as i16;
            v[3 + i] = (x.gyro[i] / sg).clamp(-32768.0, 32767.0) as i16;
        }
        v[6] = ((0.5 + 0.02 * self.noise() + 0.2 * (t / 60.0).sin()) * 256.0) as i16;
        v
    }

    /// 지금까지 쌓인 표본을 STREAM 패킷으로 (10 ms 마다 불린다).
    fn stream_packets(&mut self) -> Vec<Vec<u8>> {
        let mut out = Vec::new();
        if !self.on {
            return out;
        }
        let dt_us = (1e6 / self.rate_hz()) as u64;
        let due = (self.now_us() - self.on_us) / dt_us + 1;
        while self.k < due {
            let n = (due - self.k).min(72) as u8;
            let t0 = self.on_us + self.k * dt_us;
            let mut samples = Vec::with_capacity(n as usize * 14);
            for j in 0..n as u64 {
                let t = (self.on_us + (self.k + j) * dt_us) as f32 / 1e6;
                for v in self.imu_sample(t) {
                    samples.extend_from_slice(&v.to_le_bytes());
                }
            }
            let d = StreamData { seq: self.seq, t0_us: t0 as u32, dt_us: dt_us as u32, n, samples: &samples };
            let mut b = vec![0u8; StreamData::HEAD_LEN + samples.len()];
            let len = d.encode(&mut b).expect("virtual stream");
            out.push(packet(PacketType::Stream, 0, 0, &b[..len]));
            self.seq = self.seq.wrapping_add(1);
            self.k += n as u64;
        }
        out
    }
}

/// 명령 하나 → (ERR, DATA).
fn reply(st: &mut Board, c: u16, data: &[u8]) -> (u16, Vec<u8>) {
    let mut out = vec![0u8; MAX_RX_DATA];
    let n = match c {
        cmd::INFO => BootInfo {
            magic: 0x5AA5_5AA5,
            mode: MODE_APP,
            boot_addr: 0x0800_8000,
            boot_size: 64 * 1024,
            firm_addr: 0x0801_8000,
            firm_vec_addr: 0x0801_A000,
            firm_size: 0x0006_8000,
            tag_size: 0x2000,
            max_fw_size: 0x0006_6000,
            family_id: 0x00C5_C5C5,
            name: Text::new("XIAO-C5-FW"),
            version: Text::new(VERSION_STR),
            cmd_ver: 1,
            boot2_addr: 0,
            data_addr: 0,
            data_size: 0,
            baud: 0,
        }
        .encode(&mut out),
        cmd::VERSION => Version {
            img_type: 3,
            fw_size: 110_792,
            fw_crc: 0x1234,
            name: Text::new("XIAO-C5-FW"),
            version: Text::new(VERSION_STR),
        }
        .encode(&mut out),
        cmd::DEV_INFO => DevInfo {
            proto: dev::PROTO_VER,
            flags: dev::F_FW_UPDATE | dev::F_STREAM | dev::F_PARAM | dev::F_FW_STAGE,
            uid: uid(),
            model: Text::new("XIAO-STM32C5"),
            version: Text::new(VERSION_STR),
            mod_count: modules().len() as u8,
            stream_count: 1,
            param_count: imu_params().len() as u16,
            stream_bw: 400_000,
        }
        .encode(&mut out),
        cmd::MOD_LIST => {
            let all = modules();
            let start = (data.first().copied().unwrap_or(0) as usize).min(all.len());
            ModList::encode(&all[start..], &mut out).map(|(n, _)| n)
        }
        cmd::STREAM_DESC | cmd::STREAM_START | cmd::STREAM_STOP if data.first() != Some(&0) => {
            return (err::STREAM_ID, Vec::new())
        }
        cmd::STREAM_DESC => st.imu_desc().encode(&mut out),
        cmd::PARAM_DESC | cmd::PARAM_GET | cmd::PARAM_SET => {
            let id = match data {
                [a, b, ..] => u16::from_le_bytes([*a, *b]),
                _ => return (err::PARAM_ID, Vec::new()),
            };
            let Some(desc) = imu_params().get(id as usize).copied() else { return (err::PARAM_ID, Vec::new()) };
            match c {
                cmd::PARAM_DESC => desc.encode(&mut out),
                cmd::PARAM_GET => ParamIdValue { id, value: ParamValue::int(st.param[id as usize]) }.encode(&mut out),
                _ => {
                    let Ok(r) = ParamIdValue::decode(data) else { return (err::PARAM_ID, Vec::new()) };
                    let Some(v) = st.param_set(id, r.value.as_int()) else { return (err::PARAM_RANGE, Vec::new()) };
                    ParamIdValue { id, value: ParamValue::int(v) }.encode(&mut out)
                }
            }
        }
        cmd::STREAM_START => {
            if !st.on {
                st.on = true;
                st.seq = 0;
                st.k = 0;
                st.on_us = st.now_us();
            }
            Ok(0)
        }
        cmd::STREAM_STOP => {
            st.on = false;
            Ok(0)
        }
        _ => return (err::CMD_NO_CMD, Vec::new()),
    };
    match n {
        Ok(n) => {
            out.truncate(n);
            (err::OK, out)
        }
        Err(_) => (err::MEMORY, Vec::new()),
    }
}

fn board(from_pc: Receiver<Vec<u8>>, to_pc: Sender<Vec<u8>>) {
    let boot = [
        "",
        "[ Firmware Begin... ]",
        "Booting..Name \t\t: XIAO-C5-FW (virtual)",
        "Booting..Ver  \t\t: V-VIRTUAL",
        "[OK] i2cBegin(I2C2 IMU)",
        "[OK] imuInit()",
        "     chip      : LSM6DS3TR-C (virtual)",
        "[OK] usbInit()",
    ];
    for l in boot {
        if to_pc.send(log(&format!("{l}\n"))).is_err() {
            return;
        }
    }
    let mut p = Parser::<MAX_TX_DATA>::new();
    let mut st = Board::new();
    let start = st.start;
    let mut next_tick = Duration::from_secs(2);
    let mut tick = 0u32;
    loop {
        // 스트림을 켜면 실제 보드처럼 10 ms 마다 묶어 보낸다
        let wait = if st.on || st.can.is_open() { Duration::from_millis(10) } else { Duration::from_millis(100) };
        match from_pc.recv_timeout(wait) {
            Ok(bytes) => {
                for b in bytes {
                    if let Some(Ok(pk)) = p.push(b) {
                        if pk.ptype != PacketType::Cmd {
                            continue;
                        }
                        // CAN 명령 (CAN_DATA 는 응답이 없다)
                        let now = st.now_us();
                        if let Some(r) = st.can.reply(pk.cmd, pk.data, now) {
                            if let Some((e, d)) = r {
                                if to_pc.send(packet(PacketType::Resp, pk.cmd, e, &d)).is_err() {
                                    return;
                                }
                            }
                            continue;
                        }
                        let (e, d) = reply(&mut st, pk.cmd, pk.data);
                        if to_pc.send(packet(PacketType::Resp, pk.cmd, e, &d)).is_err() {
                            return;
                        }
                    }
                }
            }
            Err(RecvTimeoutError::Timeout) => {}
            Err(RecvTimeoutError::Disconnected) => return,
        }
        let now = st.now_us();
        for pk in st.can.packets(now, |t, c, d| packet(t, c, 0, d)) {
            if to_pc.send(pk).is_err() {
                return;
            }
        }
        for pk in st.stream_packets() {
            if to_pc.send(pk).is_err() {
                return;
            }
        }
        if start.elapsed() >= next_tick {
            next_tick += Duration::from_secs(2);
            tick += 1;
            let w = if tick % 5 == 0 { "[W_] virtual: every 10 s a warning line" } else { "virtual: alive" };
            if to_pc.send(log(&format!("{w} ({tick})\n"))).is_err() {
                return;
            }
        }
    }
}

// ── 가짜 CLI: 펌웨어 `cli.c` 의 cliUpdate 와 같은 바이트를 낸다 (에코 · 줄 편집 · 이력)

const PROMPT: &str = "\n\rcli# ";

/// 줄 편집 상태.
#[derive(Default)]
struct Cli {
    line: Vec<u8>,
    cursor: usize,
    hist: Vec<Vec<u8>>,
    hist_i: usize,
    /// ESC 뒤 몇 바이트째인지 (0 = 보통).
    esc: u8,
    out: Vec<u8>,
}

impl Cli {
    fn put(&mut self, s: &str) {
        self.out.extend_from_slice(s.as_bytes());
    }

    fn key(&mut self, b: u8) {
        match self.esc {
            1 => {
                self.esc = if b == b'[' { 2 } else { 0 };
                return;
            }
            2 => {
                self.esc = 0;
                self.arrow(b);
                return;
            }
            3 => {
                // Home · End 뒤의 '~'
                self.esc = 0;
                return;
            }
            _ => {}
        }
        match b {
            0x1B => self.esc = 1,
            b'\r' => {
                if !self.line.is_empty() {
                    let l = std::mem::take(&mut self.line);
                    self.hist.push(l.clone());
                    self.hist_i = self.hist.len();
                    self.put("\r\n");
                    self.run(&String::from_utf8_lossy(&l));
                }
                self.line.clear();
                self.cursor = 0;
                self.put(PROMPT);
            }
            0x7F => {
                if self.cursor < self.line.len() {
                    self.line.remove(self.cursor);
                    self.put("\x1B[1P");
                }
            }
            0x08 => {
                if self.cursor > 0 {
                    self.cursor -= 1;
                    self.line.remove(self.cursor);
                    self.put("\x08 \x08\x1B[1P");
                }
            }
            0x20..=0x7E => {
                if self.line.len() >= 63 {
                    return;
                }
                if self.cursor == self.line.len() {
                    self.line.push(b);
                    self.out.push(b);
                } else {
                    self.line.insert(self.cursor, b);
                    self.put(&format!("\x1B[4h{}\x1B[4l", b as char));
                }
                self.cursor += 1;
            }
            _ => {}
        }
    }

    fn arrow(&mut self, b: u8) {
        match b {
            b'D' if self.cursor > 0 => {
                self.cursor -= 1;
                self.put("\x1B[D");
            }
            b'C' if self.cursor < self.line.len() => {
                self.cursor += 1;
                self.put("\x1B[C");
            }
            b'A' | b'B' if !self.hist.is_empty() => {
                if self.cursor > 0 {
                    self.put(&format!("\x1B[{}D", self.cursor));
                }
                if !self.line.is_empty() {
                    self.put(&format!("\x1B[{}P", self.line.len()));
                }
                let n = self.hist.len();
                self.hist_i = if b == b'A' { (self.hist_i + n - 1) % n } else { (self.hist_i + 1) % n };
                self.line = self.hist[self.hist_i].clone();
                self.cursor = self.line.len();
                let s = String::from_utf8_lossy(&self.line).into_owned();
                self.put(&s);
            }
            b'1' => {
                if self.cursor > 0 {
                    self.put(&format!("\x1B[{}D", self.cursor));
                }
                self.cursor = 0;
                self.esc = 3;
            }
            b'4' => {
                if self.cursor < self.line.len() {
                    self.put(&format!("\x1B[{}C", self.line.len() - self.cursor));
                }
                self.cursor = self.line.len();
                self.esc = 3;
            }
            _ => {}
        }
    }

    fn run(&mut self, l: &str) {
        let args: Vec<&str> = l.split_whitespace().collect();
        match args.as_slice() {
            ["help"] => {
                self.put("\r\n---------- cmd list ---------\r\n");
                for c in ["help", "info", "imu", "led", "color", "clear"] {
                    self.put(&format!("{c}\r\n"));
                }
                self.put("-----------------------------\r\n");
            }
            ["info"] => {
                self.put(&format!("Name  : XIAO-C5-FW (virtual)\nVer   : {VERSION_STR}\n"));
            }
            ["imu", "info"] => {
                self.put(
                    "chip      : LSM6DS3TR-C (virtual)\nodr       : 833 Hz\nacc fs    : 4 g\ngyro fs   : 2000 dps\n",
                );
            }
            ["imu", ..] => self.put("imu info\n"),
            ["led", "on" | "off"] => self.put("[OK] led\n"),
            ["led", ..] => self.put("led on|off\n"),
            ["color"] => {
                self.put("[OK] ok line\n[W_] warning line\n[E_] error line\n");
                for i in 0..8 {
                    self.put(&format!("\x1B[3{i}m3{i}\x1B[0m \x1B[9{i}m9{i}\x1B[0m  "));
                }
                self.put("\n\x1B[1mbold\x1B[0m \x1B[4munderline\x1B[0m \x1B[7mreverse\x1B[0m\n");
            }
            ["clear"] => self.put("\x1B[2J\x1B[H"),
            [c, ..] => self.put(&format!("Command Not Found ({c})\n")),
            [] => {}
        }
    }
}

fn cli(from_pc: Receiver<Vec<u8>>, to_pc: Sender<Vec<u8>>) {
    let mut c = Cli::default();
    c.put(PROMPT);
    loop {
        if !c.out.is_empty() && to_pc.send(std::mem::take(&mut c.out)).is_err() {
            return;
        }
        match from_pc.recv() {
            Ok(bytes) => bytes.into_iter().for_each(|b| c.key(b)),
            Err(_) => return,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn replies_decode() {
        let st = &mut Board::new();
        let (e, d) = reply(st, cmd::INFO, &[]);
        assert_eq!(e, err::OK);
        assert_eq!(BootInfo::decode(&d).unwrap().version.as_str(), VERSION_STR);
        let (_, d) = reply(st, cmd::MOD_LIST, &[2]);
        let l = ModList::decode(&d).unwrap();
        assert_eq!(l.count(), 3);
        assert_eq!(l.entry(1).unwrap().kind, kind::IMU);
        assert_eq!(l.entry(2).unwrap().kind, kind::CAN);
        let (_, d) = reply(st, cmd::MOD_LIST, &[5]);
        assert_eq!(ModList::decode(&d).unwrap().count(), 0);
        assert_eq!(reply(st, 0x0999, &[]).0, err::CMD_NO_CMD);
    }

    /// 파라미터: 설명 · 읽기 · 쓰기, 범위 밖 거절, ODR 을 바꾸면 스트림 설명이 따라간다.
    #[test]
    fn virtual_params() {
        let st = &mut Board::new();
        let (e, d) = reply(st, cmd::PARAM_DESC, &0u16.to_le_bytes());
        assert_eq!(e, err::OK);
        let desc = ParamDesc::decode(&d).unwrap();
        assert_eq!((desc.name.as_str(), desc.mod_idx), ("ODR", IMU_MOD_IDX));
        assert_eq!(desc.labels().nth(4), Some("208"));
        let get =
            |st: &mut Board, id: u16| ParamIdValue::decode(&reply(st, cmd::PARAM_GET, &id.to_le_bytes()).1).unwrap();
        assert_eq!(get(st, 0).value.as_int(), 4);
        let mut b = [0u8; 10];
        ParamIdValue { id: 0, value: ParamValue::int(6) }.encode(&mut b).unwrap();
        assert_eq!(reply(st, cmd::PARAM_SET, &b).0, err::OK);
        assert_eq!(get(st, 0).value.as_int(), 6);
        assert_eq!(StreamDesc::decode(&reply(st, cmd::STREAM_DESC, &[0]).1).unwrap().rate_hz, 833.0);
        ParamIdValue { id: 2, value: ParamValue::int(9) }.encode(&mut b).unwrap();
        assert_eq!(reply(st, cmd::PARAM_SET, &b).0, err::PARAM_RANGE);
        assert_eq!(reply(st, cmd::PARAM_GET, &7u16.to_le_bytes()).0, err::PARAM_ID);
    }

    /// 가상 IMU 스트림: 설명대로 풀면 중력 1 g 근처 · 25 °C 근처, 순번 · 시각이 이어진다.
    #[test]
    fn virtual_stream() {
        let st = &mut Board::new();
        st.start -= Duration::from_secs(1);
        assert_eq!(reply(st, cmd::STREAM_DESC, &[1]).0, err::STREAM_ID);
        let (e, d) = reply(st, cmd::STREAM_DESC, &[0]);
        assert_eq!(e, err::OK);
        let desc = StreamDesc::decode(&d).unwrap();
        assert_eq!((desc.ch_count, desc.mod_idx), (7, IMU_MOD_IDX));
        assert_eq!(reply(st, cmd::STREAM_START, &[0]).0, err::OK);
        // 50 ms 앞으로: 표본 약 10 개
        st.on_us -= 50_000;
        let pkts = st.stream_packets();
        let mut p = Parser::<MAX_RX_DATA>::new();
        let mut n = 0;
        for b in pkts.concat() {
            if let Some(Ok(pk)) = p.push(b) {
                assert_eq!(pk.ptype, PacketType::Stream);
                let s = StreamData::decode(pk.data, desc.sample_len()).unwrap();
                for k in 0..s.n as usize {
                    let a: f32 = (0..3).map(|c| s.value(&desc, k, c).powi(2)).sum::<f32>().sqrt();
                    assert!((a - 1.0).abs() < 0.02, "|acc| {a}");
                    assert!((s.value(&desc, k, 6) - 25.5).abs() < 0.5);
                }
                assert_eq!(s.t0_us as u64, st.on_us + n * 4807);
                n += s.n as u64;
            }
        }
        assert!((10..=12).contains(&n), "{n}");
        assert_eq!(reply(st, cmd::STREAM_STOP, &[0]).0, err::OK);
        assert!(st.stream_packets().is_empty());
    }

    /// 가짜 CLI 의 바이트를 터미널 모델에 넣으면 펌웨어와 같은 화면이 된다.
    #[test]
    fn fake_cli_line_edit() {
        use baram_xiao_c5_core::term::Term;
        let mut c = Cli::default();
        let mut t = Term::new(100);
        t.resize(80, 24);
        c.put(PROMPT);
        for b in b"infx\x08o\r".iter().chain(b"ld\x1b[D\x1b[De\x1b[1~\x1b[4~\x1b[A") {
            c.key(*b);
        }
        t.feed(&c.out);
        let last = t.line(t.cursor().0).unwrap().text();
        assert_eq!(last, "cli# info");
        assert!((0..t.len()).any(|i| t.line(i).unwrap().text().starts_with("Ver   : V-VIRTUAL")));
    }
}
