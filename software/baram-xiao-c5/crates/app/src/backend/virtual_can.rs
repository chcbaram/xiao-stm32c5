//! 가상 장치의 CAN (66b): 펌웨어 `board/can/can.c` 와 같은 바이트를 내는 가상 버스 + 가짜 ECU 하나.
//!
//! - 명령: OPEN · CLOSE · DATA (응답 없음) · ERR_INFO · SET/GET_FILTER · PERIODIC_SET/STOP/STAT.
//!   TIMING_* 는 흉내 내지 않는다 (`ERR_CMD_NO_CMD`).
//! - 받기: RX2 면 `CAN_RX` 레코드 묶음 (보낸 것은 FLAG_TX 확인 레코드) + 1 초마다 `CAN_STAT`,
//!   아니면 프레임마다 `CAN_DATA` (TYPE=CAN). 열면 버스 상태 EVENT 한 번.
//! - 가짜 ECU (NORMAL · MONITOR 에서만 보인다): 0x100 을 100 ms 마다 (8 B, 카운터 · 회전수),
//!   0x18FF5001 을 500 ms 마다 (FD 면 FD+BRS 16 B, 아니면 8 B). 0x7DF 를 받으면 0x7E8 로 답한다.
//! - LOOPBACK (내부 · 외부): 보낸 프레임이 그대로 받은 것으로 돌아온다. ECU 는 보이지 않는다.

use baram_can_proto::can::{Filter, FilterType, Frame, FrameFormat, IdType};
use baram_can_proto::dev::BusStatus;
use baram_can_proto::rx2::{self, Stat};
use baram_xiao_c5_proto::{can, err, PacketType};

/// 펌웨어 err_code.h (66b).
pub const ERR_CAN_NOT_OPEN: u16 = 0x0040;
pub const ERR_CAN_BAD_PARAM: u16 = 0x0041;
const ERR_INVALID_INDEX: u16 = 0x0003;

const SLOTS: usize = 8;
const PERIODIC_MIN_US: u32 = 100;
const RX2_BATCH_MAX: usize = 480;

/// 모드 바이트 (펌웨어 CanMode_t): 0 NORMAL, 1 MONITOR, 2 LOOPBACK, 3 LOOPBACK_EXT (이 보드 확장).
const MODE_MONITOR: u8 = 1;
const MODE_LOOPBACK: u8 = 2;
const MODE_LOOPBACK_EXT: u8 = 3;

#[derive(Clone, Copy)]
struct Slot {
    frame: Frame,
    period_us: u32,
    count: u32,
    sent: u32,
    next_us: u64,
    /// 멈춘 슬롯도 보낸 수를 남긴다 (PERIODIC_STAT).
    active: bool,
}

struct Open {
    mode: u8,
    fd: bool,
    rx2: bool,
}

pub struct VCan {
    open: Option<Open>,
    filter: Filter,
    slots: [Option<Slot>; SLOTS],
    /// 다음 묶음에 넣을 레코드 (RX2) 또는 프레임 (판 1).
    pend: Vec<(u64, Frame, bool, Option<u8>)>,
    stat: Stat,
    /// 마지막 CAN_STAT 시각. 열면 바로 한 번 (펌웨어와 같다).
    stat_us: Option<u64>,
    status_sent: bool,
    /// 스스로 멈춘 슬롯을 알릴 것.
    report: bool,
    ecu_100: u64,
    ecu_500: u64,
    ecu_cnt: u8,
}

impl VCan {
    pub fn new() -> Self {
        Self {
            open: None,
            filter: Filter::default(),
            slots: [None; SLOTS],
            pend: Vec::new(),
            stat: Stat::default(),
            stat_us: None,
            status_sent: false,
            report: false,
            ecu_100: 0,
            ecu_500: 0,
            ecu_cnt: 0,
        }
    }

    pub fn is_open(&self) -> bool {
        self.open.is_some()
    }

    /// CAN 명령이면 응답 (`DATA` 는 응답이 없어 Some(None)). CAN 명령이 아니면 None.
    pub fn reply(&mut self, c: u16, d: &[u8], now_us: u64) -> Option<Option<(u16, Vec<u8>)>> {
        if !can::is_can(c) {
            return None;
        }
        let ok = |v: Vec<u8>| Some(Some((err::OK, v)));
        let e = |code: u16| Some(Some((code, Vec::new())));
        match c {
            can::OPEN => {
                if d.len() < 4 {
                    return e(ERR_CAN_BAD_PARAM);
                }
                let flags = d.get(4).copied().unwrap_or(0);
                self.open = None;
                if d[0] > MODE_LOOPBACK_EXT || d[1] > 2 || d[2] > 4 || d[3] > 7 || flags & 0x08 != 0 {
                    return e(ERR_CAN_BAD_PARAM);
                }
                self.open = Some(Open { mode: d[0], fd: d[1] != 0, rx2: flags & 0x04 != 0 });
                self.filter = Filter::default();
                self.slots = [None; SLOTS];
                self.pend.clear();
                self.stat = Stat::default();
                self.stat_us = None;
                self.status_sent = false;
                self.ecu_100 = now_us;
                self.ecu_500 = now_us;
                ok(Vec::new())
            }
            can::CLOSE => {
                self.open = None;
                self.slots = [None; SLOTS];
                self.pend.clear();
                ok(Vec::new())
            }
            can::DATA => {
                if self.open.is_some() {
                    if let Ok(f) = Frame::decode(d) {
                        self.transmit(now_us, f, None);
                    }
                }
                Some(None)
            }
            can::ERR_INFO if self.open.is_none() => e(ERR_CAN_NOT_OPEN),
            can::ERR_INFO => {
                let mut b = vec![0u8; BusStatus::LEN];
                let _ = BusStatus::default().encode(&mut b);
                ok(b)
            }
            can::SET_FILTER => match Filter::decode(d) {
                Ok(f) => {
                    self.filter = f;
                    ok(Vec::new())
                }
                Err(_) => e(ERR_CAN_BAD_PARAM),
            },
            can::GET_FILTER => {
                let mut b = vec![0u8; Filter::LEN];
                let _ = self.filter.encode(&mut b);
                ok(b)
            }
            can::PERIODIC_SET => {
                if self.open.is_none() {
                    return e(ERR_CAN_NOT_OPEN);
                }
                if d.len() < 16 {
                    return e(ERR_CAN_BAD_PARAM);
                }
                let slot = d[0] as usize;
                if slot >= SLOTS {
                    return e(ERR_INVALID_INDEX);
                }
                let u32_at = |i: usize| u32::from_le_bytes([d[i], d[i + 1], d[i + 2], d[i + 3]]);
                let (period_us, count) = (u32_at(2), u32_at(6));
                // 시각 없는 레코드 → 시각을 붙여 rx2 레코드로 푼다
                let mut rec = vec![0u8; 4];
                rec.extend_from_slice(&d[10..]);
                let Some(Ok(r)) = rx2::records(&rec).next() else { return e(ERR_CAN_BAD_PARAM) };
                if period_us < PERIODIC_MIN_US {
                    return e(ERR_CAN_BAD_PARAM);
                }
                let restart = self.slots[slot].is_none_or(|s| !s.active || s.period_us != period_us);
                let prev = self.slots[slot];
                self.slots[slot] = Some(Slot {
                    frame: r.frame,
                    period_us,
                    count,
                    sent: if restart { 0 } else { prev.map_or(0, |s| s.sent) },
                    next_us: if restart { now_us } else { prev.map_or(now_us, |s| s.next_us) },
                    active: true,
                });
                ok(Vec::new())
            }
            can::PERIODIC_STOP => {
                match d.first().copied().unwrap_or(0xFF) {
                    0xFF => self.slots.iter_mut().flatten().for_each(|s| s.active = false),
                    s if (s as usize) < SLOTS => {
                        if let Some(x) = &mut self.slots[s as usize] {
                            x.active = false;
                        }
                    }
                    _ => return e(ERR_INVALID_INDEX),
                }
                ok(Vec::new())
            }
            can::PERIODIC_STAT => ok(self.slot_stat()),
            _ => e(err::CMD_NO_CMD),
        }
    }

    /// 때가 된 일 (ECU · 주기 송신 · 묶음 · STAT) 을 하고 보낼 패킷들을 낸다.
    pub fn packets(&mut self, now_us: u64, packet: impl Fn(PacketType, u16, &[u8]) -> Vec<u8>) -> Vec<Vec<u8>> {
        let mut out = Vec::new();
        let Some(o) = &self.open else { return out };
        let (mode, fd, use_rx2) = (o.mode, o.fd, o.rx2);
        if !self.status_sent {
            self.status_sent = true;
            let mut b = [0u8; BusStatus::LEN];
            let _ = BusStatus::default().encode(&mut b);
            out.push(packet(PacketType::Event, can::ERR_INFO, &b));
        }
        if mode != MODE_LOOPBACK && mode != MODE_LOOPBACK_EXT {
            self.ecu(now_us, fd);
        }
        for i in 0..SLOTS {
            while let Some(s) = self.slots[i] {
                if !s.active || now_us < s.next_us {
                    break;
                }
                self.transmit(s.next_us, s.frame, Some(i as u8));
                let mut s = s;
                s.sent += 1;
                s.next_us += s.period_us as u64;
                if s.count != 0 && s.sent >= s.count {
                    s.active = false;
                    self.report = true;
                }
                self.slots[i] = Some(s);
            }
        }
        if self.report {
            self.report = false;
            out.push(packet(PacketType::Event, can::PERIODIC_STAT, &self.slot_stat()));
        }
        let pend = std::mem::take(&mut self.pend);
        if use_rx2 {
            let mut b = Vec::new();
            for (t, f, tx, slot) in pend {
                let mut r = [0u8; 4 + Frame::MAX_LEN];
                let Ok(n) = rx2::encode_rec(t as u32, &f, &mut r) else { continue };
                if tx {
                    r[8] |= rx2::FLAG_TX;
                }
                if let Some(s) = slot {
                    r[8] |= rx2::FLAG_SLOT;
                    let id = f.id | (s as u32) << 29;
                    r[4..8].copy_from_slice(&id.to_le_bytes());
                }
                if b.len() + n > RX2_BATCH_MAX {
                    out.push(packet(PacketType::Can, can::RX, &b));
                    b.clear();
                }
                b.extend_from_slice(&r[..n]);
            }
            if !b.is_empty() {
                out.push(packet(PacketType::Can, can::RX, &b));
            }
            if self.stat_us.is_none_or(|t| now_us >= t + 1_000_000) {
                self.stat_us = Some(now_us);
                self.stat.t_us = now_us as u32;
                let mut b = [0u8; Stat::LEN];
                let _ = self.stat.encode(&mut b);
                out.push(packet(PacketType::Event, can::STAT, &b));
            }
        } else {
            for (t, mut f, tx, _) in pend {
                if tx {
                    continue; // 판 1 은 송신 확인이 없다
                }
                f.timestamp = (t / 1000) as u16;
                let mut b = [0u8; Frame::MAX_LEN];
                if let Ok(n) = f.encode(&mut b) {
                    out.push(packet(PacketType::Can, can::DATA, &b[..n]));
                }
            }
        }
        out
    }

    /// 버스로 내보낸다: 송신 확인 레코드, 루프백이면 받은 것, ECU 가 들으면 답.
    fn transmit(&mut self, t: u64, f: Frame, slot: Option<u8>) {
        let Some(o) = &self.open else { return };
        if o.mode == MODE_MONITOR {
            return; // 듣기만 한다
        }
        let loopback = o.mode == MODE_LOOPBACK || o.mode == MODE_LOOPBACK_EXT;
        self.stat.tx += 1;
        self.pend.push((t, f, true, slot));
        if loopback {
            self.receive(t, f);
        } else if f.id == 0x7DF && f.id_type == IdType::Std {
            // OBD 요청 흉내: 0x7E8 로 길이 · 서비스+0x40 · PID · 값
            let pid = f.payload().get(2).copied().unwrap_or(0);
            let data = [0x04, f.payload().get(1).copied().unwrap_or(1) + 0x40, pid, 0x1A, 0xF8, 0, 0, 0];
            if let Ok(r) = Frame::new(0x7E8, IdType::Std, FrameFormat::Classic, &data) {
                self.receive(t + 300, r);
            }
        }
    }

    fn receive(&mut self, t: u64, f: Frame) {
        let id_ok = match self.filter.ftype {
            FilterType::Mask => (f.id & self.filter.id2) == (self.filter.id1 & self.filter.id2),
            FilterType::Range => (self.filter.id1..=self.filter.id2).contains(&f.id),
        };
        if !id_ok {
            return;
        }
        self.stat.rx += 1;
        self.pend.push((t, f, false, None));
    }

    fn ecu(&mut self, now_us: u64, fd: bool) {
        while now_us >= self.ecu_100 {
            let t = self.ecu_100;
            self.ecu_100 += 100_000;
            self.ecu_cnt = self.ecu_cnt.wrapping_add(1);
            let rpm = 800 + ((t / 10_000) % 3000) as u16;
            let r = rpm.to_le_bytes();
            let data = [self.ecu_cnt, r[0], r[1], 0x5A, 0, 0, 0, 0];
            if let Ok(f) = Frame::new(0x100, IdType::Std, FrameFormat::Classic, &data) {
                self.receive(t, f);
            }
        }
        while now_us >= self.ecu_500 {
            let t = self.ecu_500;
            self.ecu_500 += 500_000;
            let mut data = [0u8; 16];
            for (i, b) in data.iter_mut().enumerate() {
                *b = self.ecu_cnt.wrapping_add(i as u8);
            }
            let (fmt, n) = if fd { (FrameFormat::FdBrs, 16) } else { (FrameFormat::Classic, 8) };
            if let Ok(f) = Frame::new(0x18FF_5001, IdType::Ext, fmt, &data[..n]) {
                self.receive(t, f);
            }
        }
    }

    fn slot_stat(&self) -> Vec<u8> {
        let mut b = Vec::new();
        for (i, s) in self.slots.iter().enumerate() {
            b.push(i as u8);
            b.push(s.is_some_and(|s| s.active) as u8);
            b.extend_from_slice(&s.map_or(0, |s| s.sent).to_le_bytes());
        }
        b
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn pk(t: PacketType, c: u16, d: &[u8]) -> Vec<u8> {
        let mut v = vec![t.to_u8()];
        v.extend_from_slice(&c.to_le_bytes());
        v.extend_from_slice(d);
        v
    }

    #[test]
    fn loopback_rx2_records() {
        let mut c = VCan::new();
        assert_eq!(c.reply(can::DATA, &[], 0), Some(None));
        assert_eq!(c.reply(can::ERR_INFO, &[], 0).unwrap().unwrap().0, ERR_CAN_NOT_OPEN);
        // LOOPBACK, FD+BRS, 1M, 5M, RX2
        assert_eq!(c.reply(can::OPEN, &[2, 2, 4, 7, 0x04], 0).unwrap().unwrap().0, err::OK);
        let f = Frame::new(0x123, IdType::Std, FrameFormat::FdBrs, &[1, 2, 3]).unwrap();
        let mut b = [0u8; Frame::MAX_LEN];
        let n = f.encode(&mut b).unwrap();
        assert_eq!(c.reply(can::DATA, &b[..n], 10), Some(None));
        let out = c.packets(20, pk);
        // 버스 상태 EVENT, CAN_RX 묶음 (송신 확인 + 받은 것), CAN_STAT
        let rx: Vec<_> = out.iter().filter(|p| p[0] == PacketType::Can.to_u8()).collect();
        assert_eq!(rx.len(), 1);
        let recs: Vec<_> = rx2::records(&rx[0][3..]).map(|r| r.unwrap()).collect();
        assert_eq!(recs.len(), 2);
        assert!(recs[0].tx && !recs[1].tx);
        assert_eq!(recs[1].frame.payload()[..3], [1, 2, 3]);
        assert!(out.iter().any(|p| p[0] == PacketType::Event.to_u8() && p[1..3] == can::STAT.to_le_bytes()));
    }

    #[test]
    fn periodic_slot_and_ecu() {
        let mut c = VCan::new();
        c.reply(can::OPEN, &[0, 0, 3, 3, 0x04], 0);
        let f = Frame::new(0x200, IdType::Std, FrameFormat::Classic, &[9; 8]).unwrap();
        let mut b = [0u8; 32];
        let n = rx2::encode_periodic_set(1, 10_000, 3, &f, &mut b).unwrap();
        assert_eq!(c.reply(can::PERIODIC_SET, &b[..n], 0).unwrap().unwrap().0, err::OK);
        let out = c.packets(250_000, pk);
        let recs: Vec<_> = out
            .iter()
            .filter(|p| p[0] == PacketType::Can.to_u8())
            .flat_map(|p| rx2::records(&p[3..]).map(|r| r.unwrap()).collect::<Vec<_>>())
            .collect();
        assert_eq!(recs.iter().filter(|r| r.slot == Some(1)).count(), 3);
        // ECU 0x100 (0, 100, 200 ms) + 0x18FF5001 (0 ms)
        assert_eq!(recs.iter().filter(|r| !r.tx && r.frame.id == 0x100).count(), 3);
        assert_eq!(recs.iter().filter(|r| !r.tx && r.frame.id == 0x18FF_5001).count(), 1);
        // 세 번 보내고 스스로 멈춤 → PERIODIC_STAT EVENT
        let st = out.iter().find(|p| p[0] == PacketType::Event.to_u8() && p[1..3] == can::PERIODIC_STAT.to_le_bytes());
        let s: Vec<_> = rx2::slot_stats(&st.unwrap()[3..]).collect();
        assert_eq!((s[1].active, s[1].sent), (false, 3));
    }
}
