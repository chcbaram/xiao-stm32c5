//! 스트림 시계열 버퍼 (64). 스트림 하나 = 시각 열 하나 + 채널마다 값 열.
//!
//! 시각은 보드 시각(µs, u32 넘침)을 이어 붙인 초 단위 `f64` 다. PC 가 받은 때가 아니다 —
//! USB 는 묶음으로 오므로 받은 때로 그리면 계단이 진다. 보드는 한 패킷 안을 고른 간격으로 보내고,
//! 표본을 놓치면 패킷을 끊는다. 그래서 `t0 + k × dt` 가 곧 표본 시각이다 (61 7절).
//!
//! 오래된 표본은 `keep_s` 초 뒤에 버린다. 놓친 패킷은 seq 의 빈 곳으로 센다.

use alloc::collections::VecDeque;
use alloc::vec::Vec;

/// 패킷 하나를 넣을 때 알리는 것.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct PushInfo {
    /// 이 패킷 앞에서 빠진 패킷 수 (seq 빈 곳).
    pub missed: u32,
    /// 이 패킷 앞에 시간 빈 곳이 있다 (앞 패킷 끝 + dt 보다 dt/2 넘게 늦다).
    pub gap: bool,
}

/// 받은 수 · 놓친 수 · 잰 주기.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct Stats {
    pub packets: u64,
    pub samples: u64,
    pub missed: u64,
    pub gaps: u64,
    /// 최근 패킷들의 dt 로 잰 주기 (Hz). 0 = 아직 모름.
    pub rate_hz: f32,
}

pub struct Series {
    ch_count: usize,
    keep_s: f64,
    t: VecDeque<f64>,
    v: Vec<VecDeque<f32>>,
    /// 마지막 보드 시각 (넘침 이어 붙이기용).
    last_raw_us: Option<u32>,
    /// 넘친 만큼 더할 값 (µs).
    base_us: u64,
    last_seq: Option<u16>,
    /// 앞 패킷 다음 표본이 올 시각 (s).
    next_t: Option<f64>,
    stats: Stats,
}

impl Series {
    pub fn new(ch_count: usize, keep_s: f64) -> Self {
        Self {
            ch_count,
            keep_s,
            t: VecDeque::new(),
            v: (0..ch_count).map(|_| VecDeque::new()).collect(),
            last_raw_us: None,
            base_us: 0,
            last_seq: None,
            next_t: None,
            stats: Stats::default(),
        }
    }

    /// 다 비운다 (스트림을 다시 켤 때 · 설명이 바뀔 때).
    pub fn reset(&mut self, ch_count: usize) {
        *self = Self::new(ch_count, self.keep_s);
    }

    pub fn ch_count(&self) -> usize {
        self.ch_count
    }

    pub fn stats(&self) -> Stats {
        self.stats
    }

    pub fn len(&self) -> usize {
        self.t.len()
    }

    pub fn is_empty(&self) -> bool {
        self.t.is_empty()
    }

    /// 마지막 표본 시각 (s).
    pub fn last_t(&self) -> Option<f64> {
        self.t.back().copied()
    }

    /// 채널 `c` 의 마지막 값.
    pub fn last(&self, c: usize) -> Option<f32> {
        self.v.get(c).and_then(|v| v.back().copied())
    }

    fn unwrap_us(&mut self, raw: u32) -> u64 {
        if let Some(last) = self.last_raw_us {
            // 뒤로 크게 가면 넘쳤다 (u32 µs = 71.6 분)
            if raw < last && last - raw > u32::MAX / 2 {
                self.base_us += 1 << 32;
            }
        }
        self.last_raw_us = Some(raw);
        self.base_us + raw as u64
    }

    /// 패킷 하나. `value(k, c)` 는 표본 k 의 채널 c 화면 값.
    pub fn push(
        &mut self,
        seq: u16,
        t0_us: u32,
        dt_us: u32,
        n: usize,
        value: impl Fn(usize, usize) -> f32,
    ) -> PushInfo {
        let mut info = PushInfo::default();
        if let Some(last) = self.last_seq {
            info.missed = seq.wrapping_sub(last).wrapping_sub(1) as u32;
        }
        self.last_seq = Some(seq);

        let t0 = self.unwrap_us(t0_us) as f64 / 1e6;
        let dt = dt_us as f64 / 1e6;
        if let Some(next) = self.next_t {
            info.gap = t0 - next > dt / 2.0;
        }
        for k in 0..n {
            self.t.push_back(t0 + dt * k as f64);
            for (c, col) in self.v.iter_mut().enumerate() {
                col.push_back(value(k, c));
            }
        }
        if n > 0 {
            self.next_t = Some(t0 + dt * n as f64);
        }

        self.stats.packets += 1;
        self.stats.samples += n as u64;
        self.stats.missed += info.missed as u64;
        self.stats.gaps += info.gap as u64;
        if dt_us > 0 {
            let r = 1e6 / dt_us as f32;
            self.stats.rate_hz = if self.stats.rate_hz == 0.0 { r } else { self.stats.rate_hz * 0.9 + r * 0.1 };
        }

        // 오래된 것 버리기
        if let Some(&last) = self.t.back() {
            while self.t.front().is_some_and(|&t| last - t > self.keep_s) {
                self.t.pop_front();
                for col in &mut self.v {
                    col.pop_front();
                }
            }
        }
        info
    }

    /// `[t_from, t_to]` 안의 첫 · 끝 자리 (끝은 포함하지 않음).
    fn range(&self, t_from: f64, t_to: f64) -> (usize, usize) {
        let a = self.t.partition_point(|&t| t < t_from);
        let b = self.t.partition_point(|&t| t <= t_to);
        (a, b)
    }

    /// 채널 `c` 의 `[t_from, t_to]` 최소 · 최대. 없으면 None.
    pub fn min_max(&self, c: usize, t_from: f64, t_to: f64) -> Option<(f32, f32)> {
        let (a, b) = self.range(t_from, t_to);
        self.v.get(c)?.range(a..b).fold(None, |m, &x| match m {
            None => Some((x, x)),
            Some((lo, hi)) => Some((lo.min(x), hi.max(x))),
        })
    }

    /// 그리기용: `[t_from, t_to]` 를 `buckets` 칸으로 나눠 칸마다 (시각, 최소, 최대).
    /// 표본이 칸보다 적으면 표본마다 (t, v, v). 빈 칸은 건너뛴다.
    pub fn envelope(&self, c: usize, t_from: f64, t_to: f64, buckets: usize) -> Vec<(f64, f32, f32)> {
        let mut out = Vec::new();
        let Some(col) = self.v.get(c) else { return out };
        let (a, b) = self.range(t_from, t_to);
        if b <= a || buckets == 0 {
            return out;
        }
        if b - a <= buckets * 2 {
            out.extend((a..b).map(|i| (self.t[i], col[i], col[i])));
            return out;
        }
        let w = (t_to - t_from) / buckets as f64;
        let mut i = a;
        for k in 0..buckets {
            let end_t = t_from + w * (k + 1) as f64;
            let start = i;
            let (mut lo, mut hi) = (f32::INFINITY, f32::NEG_INFINITY);
            while i < b && (self.t[i] <= end_t || k == buckets - 1) {
                lo = lo.min(col[i]);
                hi = hi.max(col[i]);
                i += 1;
            }
            if i > start {
                out.push((self.t[start], lo, hi));
            }
        }
        out
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn push_time_and_missed() {
        let mut s = Series::new(2, 10.0);
        let i = s.push(5, 1_000_000, 5000, 2, |k, c| (k * 10 + c) as f32);
        assert_eq!(i, PushInfo { missed: 0, gap: false });
        assert_eq!(s.len(), 2);
        assert_eq!(s.last(1), Some(11.0));
        assert!((s.last_t().unwrap() - 1.005).abs() < 1e-9);
        // 이어진 패킷
        let i = s.push(6, 1_010_000, 5000, 1, |_, _| 0.0);
        assert_eq!(i, PushInfo { missed: 0, gap: false });
        // seq 두 개 빠짐 + 시간 빈 곳
        let i = s.push(9, 1_030_000, 5000, 1, |_, _| 0.0);
        assert_eq!(i, PushInfo { missed: 2, gap: true });
        // seq 넘침
        s.push(0xFFFF, 1_035_000, 5000, 1, |_, _| 0.0);
        assert_eq!(s.push(0, 1_040_000, 5000, 1, |_, _| 0.0).missed, 0);
        assert_eq!(s.stats().missed, 0xFFFF - 9 - 1 + 2);
        assert_eq!(s.stats().gaps, 1); // seq 가 넘친 둘은 시간이 이어진다
        assert!((s.stats().rate_hz - 200.0).abs() < 0.01);
    }

    #[test]
    fn time_wraps_and_old_dropped() {
        let mut s = Series::new(1, 1.0);
        s.push(0, u32::MAX - 999, 1000, 1, |_, _| 1.0);
        s.push(1, 1, 1000, 1, |_, _| 2.0); // 넘침 뒤
        let t = s.last_t().unwrap();
        assert!((t - (u32::MAX as f64 + 2.0) / 1e6).abs() < 1e-6);
        // 2 초 뒤 표본 → 앞의 둘은 버린다
        s.push(2, 2_000_001, 1000, 1, |_, _| 3.0);
        assert_eq!(s.len(), 1);
    }

    #[test]
    fn min_max_and_envelope() {
        let mut s = Series::new(1, 100.0);
        // 1 kHz, 1 초: 값 = 표본 번호 % 10
        s.push(0, 0, 1000, 255, |k, _| (k % 10) as f32);
        s.push(1, 255_000, 1000, 255, |k, _| ((k + 255) % 10) as f32);
        s.push(2, 510_000, 1000, 255, |k, _| ((k + 510) % 10) as f32);
        s.push(3, 765_000, 1000, 235, |k, _| ((k + 765) % 10) as f32);
        assert_eq!(s.len(), 1000);
        assert_eq!(s.min_max(0, 0.0, 1.0), Some((0.0, 9.0)));
        assert_eq!(s.min_max(0, 0.0025, 0.0045), Some((3.0, 4.0)));
        let e = s.envelope(0, 0.0, 1.0, 100);
        assert_eq!(e.len(), 100);
        // 칸 = 10 ms = 표본 약 10 개 → 칸마다 0 ~ 9 의 거의 전부
        assert!(e.iter().all(|&(_, lo, hi)| lo <= 1.0 && hi >= 8.0));
        // 표본이 적으면 그대로
        assert_eq!(s.envelope(0, 0.0, 0.0045, 100).len(), 5);
        assert!(s.envelope(0, 5.0, 6.0, 100).is_empty());
    }
}
