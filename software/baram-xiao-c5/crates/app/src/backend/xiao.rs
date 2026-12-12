//! XIAO STM32C5 USB 보드. 컴포짓 CDC 두 채널 (61 2절):
//! CDC 0 `XIAO-C5 CLI` (인터페이스 0) · CDC 1 `XIAO-C5 DATA` (인터페이스 2).
//!
//! - 두 포트는 USB 일련번호(칩 UID)로 같은 보드인지 묶는다 (60 6절).
//! - CLI · DATA 는 인터페이스 번호로 가린다. 번호를 주지 않는 OS 에서는 경로 이름 순서로
//!   (macOS `usbmodemXXXX1` CLI · `...3` DATA, `tools/cdc_log.py` 와 같은 규칙).
//! - 열 때 115200 · DTR 켬 (pyserial 기본과 같게). 1200 bps 는 UF2 터치라 쓰지 않는다 (44).

use super::{Rd, Wr};
use std::collections::BTreeMap;
use std::time::Duration;

use super::{Kind, Target};

pub const VID: u16 = 0xCAFE;
pub const PID: u16 = 0x40C5;

/// 시험용: USB 가 아닌 포트(pty 등)를 DATA 로 붙인다. 예) `BARAM_XIAO_C5_PORT=/dev/ttys012`
const PORT_ENV: &str = "BARAM_XIAO_C5_PORT";

pub fn scan() -> Vec<Target> {
    let mut boards: BTreeMap<String, Vec<(Option<u8>, String)>> = BTreeMap::new();
    for p in serialport::available_ports().unwrap_or_default() {
        let serialport::SerialPortType::UsbPort(u) = &p.port_type else { continue };
        if u.vid != VID || u.pid != PID {
            continue;
        }
        // macOS 는 tty · cu 가 둘 다 나온다: cu 만 (열 때 DCD 를 기다리지 않는다)
        if p.port_name.starts_with("/dev/tty.") {
            continue;
        }
        let serial = u.serial_number.clone().unwrap_or_default();
        boards.entry(serial).or_default().push((u.interface, p.port_name.clone()));
    }
    let mut v: Vec<Target> = boards.into_iter().filter_map(|(serial, ports)| group(serial, ports)).collect();
    if let Ok(ports) = std::env::var(PORT_ENV) {
        for p in ports.split(',').map(str::trim).filter(|p| !p.is_empty()) {
            v.push(Target { kind: Kind::Xiao, data: p.into(), cli: None, serial: PORT_ENV.into() });
        }
    }
    v
}

/// 한 보드의 포트들 → (DATA, CLI). 인터페이스 번호가 있으면 그것으로 (0 CLI · 2 DATA), 없으면 이름 순서.
fn group(serial: String, mut ports: Vec<(Option<u8>, String)>) -> Option<Target> {
    ports.sort_by(|a, b| a.1.cmp(&b.1));
    let by_if = |n: u8| ports.iter().find(|p| p.0 == Some(n)).map(|p| p.1.clone());
    let (data, cli) = match (by_if(2), by_if(0)) {
        (Some(d), c) => (d, c),
        _ => match ports.len() {
            0 => return None,
            1 => (ports[0].1.clone(), None),
            _ => (ports[1].1.clone(), Some(ports[0].1.clone())),
        },
    };
    Some(Target { kind: Kind::Xiao, data, cli, serial })
}

/// 포트를 연다 (DATA · CLI 같다). (읽기, 쓰기) — 읽기는 수신 스레드가 쓴다.
/// 다른 프로그램이 쥐고 있으면 실패한다 (serialport 는 배타로 연다).
pub fn open(path: &str) -> Result<(Rd, Wr), String> {
    let mut port =
        serialport::new(path, 115_200).timeout(Duration::from_millis(50)).open().map_err(|e| e.to_string())?;
    port.write_data_terminal_ready(true).map_err(|e| e.to_string())?;
    let rd = port.try_clone().map_err(|e| e.to_string())?;
    Ok((Box::new(rd), Box::new(port)))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn p(i: Option<u8>, n: &str) -> (Option<u8>, String) {
        (i, n.to_string())
    }

    #[test]
    fn group_by_interface_number() {
        let t = group("S".into(), vec![p(Some(2), "/dev/ttyACM0"), p(Some(0), "/dev/ttyACM1")]).unwrap();
        assert_eq!(t.data, "/dev/ttyACM0");
        assert_eq!(t.cli.as_deref(), Some("/dev/ttyACM1"));
    }

    #[test]
    fn group_by_name_without_interface() {
        let t = group("S".into(), vec![p(None, "/dev/cu.usbmodem141103"), p(None, "/dev/cu.usbmodem141101")]).unwrap();
        assert_eq!(t.data, "/dev/cu.usbmodem141103");
        assert_eq!(t.cli.as_deref(), Some("/dev/cu.usbmodem141101"));
        assert!(group("S".into(), vec![]).is_none());
    }
}
