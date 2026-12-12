//! 가상 장치: 앱 안의 가짜 XIAO 보드 (60 6절).
//!
//! 실제 보드와 같은 길을 타도록 **바이트로** 주고받는다: PC 쪽은 `Read` · `Write` 를 받고,
//! 보드 스레드가 `proto` 파서 · 인코더로 명령을 풀고 응답 · LOG 패킷을 만든다.
//! 그래서 가상 장치로 통과한 화면 코드는 실제 보드에서도 같은 코드로 돈다.
//!
//! 지금 흉내 내는 것: INFO · VERSION, 63 의 DEV_INFO · MOD_LIST (실제 펌웨어보다 먼저), 부팅 로그와 2 초마다 로그 한 줄.
//! 스트림 · 파라미터 · 가짜 CLI 는 64 · 65 · 69 에서 더한다.

use super::{Rd, Wr};
use std::io::{self, Read, Write};
use std::sync::mpsc::{self, Receiver, RecvTimeoutError, Sender};
use std::thread;
use std::time::{Duration, Instant};

use baram_xiao_c5_proto::boot::{BootInfo, Version, MODE_APP};
use baram_xiao_c5_proto::dev::{self, kind, DevInfo, ModEntry, ModList};
use baram_xiao_c5_proto::{cmd, encode, encoded_len, err, PacketType, Parser, Text, MAX_RX_DATA, MAX_TX_DATA};

use super::{Kind, Target};

pub const VERSION_STR: &str = "V-VIRTUAL";

pub fn target() -> Target {
    Target { kind: Kind::Virtual, data: "virtual".into(), cli: None, serial: "VIRTUAL".into() }
}

/// 가짜 보드를 띄운다. (PC 가 읽을 쪽, PC 가 쓸 쪽). 둘 다 버리면 보드 스레드가 끝난다.
pub fn open() -> (Rd, Wr) {
    let (to_board, from_pc) = mpsc::channel::<Vec<u8>>();
    let (to_pc, from_board) = mpsc::channel::<Vec<u8>>();
    thread::Builder::new().name("virtual-board".into()).spawn(move || board(from_pc, to_pc)).expect("spawn virtual");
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

fn modules() -> [ModEntry; 4] {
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
    ]
}

/// 명령 하나 → (ERR, DATA).
fn reply(c: u16, data: &[u8]) -> (u16, Vec<u8>) {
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
            param_count: 0,
            stream_bw: 400_000,
        }
        .encode(&mut out),
        cmd::MOD_LIST => {
            let all = modules();
            let start = (data.first().copied().unwrap_or(0) as usize).min(all.len());
            ModList::encode(&all[start..], &mut out).map(|(n, _)| n)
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
    let start = Instant::now();
    let mut next_tick = Duration::from_secs(2);
    let mut tick = 0u32;
    loop {
        match from_pc.recv_timeout(Duration::from_millis(100)) {
            Ok(bytes) => {
                for b in bytes {
                    if let Some(Ok(pk)) = p.push(b) {
                        if pk.ptype != PacketType::Cmd {
                            continue;
                        }
                        let (e, d) = reply(pk.cmd, pk.data);
                        if to_pc.send(packet(PacketType::Resp, pk.cmd, e, &d)).is_err() {
                            return;
                        }
                    }
                }
            }
            Err(RecvTimeoutError::Timeout) => {}
            Err(RecvTimeoutError::Disconnected) => return,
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn replies_decode() {
        let (e, d) = reply(cmd::INFO, &[]);
        assert_eq!(e, err::OK);
        assert_eq!(BootInfo::decode(&d).unwrap().version.as_str(), VERSION_STR);
        let (_, d) = reply(cmd::MOD_LIST, &[2]);
        let l = ModList::decode(&d).unwrap();
        assert_eq!(l.count(), 2);
        assert_eq!(l.entry(1).unwrap().kind, kind::IMU);
        let (_, d) = reply(cmd::MOD_LIST, &[4]);
        assert_eq!(ModList::decode(&d).unwrap().count(), 0);
        assert_eq!(reply(0x0999, &[]).0, err::CMD_NO_CMD);
    }
}
