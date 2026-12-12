//! 정답이 있는 가상 IMU 와 필터 지표 (64b-1, 64-imu-attitude 4 · 5절).
//!
//! - [`Motion`]: 구간을 이은 움직임. 구간마다 끝 자세(roll · pitch · yaw)로 부드럽게 옮기거나, 선가속도로 흔든다.
//! - [`Sensor`]: 정답 자세에서 이상적인 가속도 · 자이로를 만든 뒤 잡음 · 오프셋 · 오프셋 흐름을 더한다.
//! - [`Sim`]: 둘을 묶어 표본을 차례로 낸다. 표본마다 정답 자세가 같이 나온다.
//! - [`score`]: 필터 하나를 시나리오 끝까지 돌려 기울기 · yaw 오차, 흔들기 중 오차, 정지 구간 yaw 흐름을 잰다.
//!
//! 자이로 표본 k 는 정답 자세 k−1 → k 의 회전을 dt 로 나눈 값이다. 필터가 표본 k 의 자이로로 k−1 → k 를 굴리는 것과 맞춘다.

use alloc::vec::Vec;
use core::f32::consts::PI;
use libm::{acosf, atan2f, cosf, logf, sinf, sqrtf};

use crate::attitude::{wrap, Filter, Quat};

const D2R: f32 = PI / 180.0;

/// 구간 종류. 지표를 구간별로 나눠 계산한다.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Kind {
    /// 가만히 (자세 그대로).
    Still,
    /// 끝 자세로 옮긴다.
    Move,
    /// 자세 그대로, 선가속도로 흔든다.
    Shake,
}

#[derive(Debug, Clone, Copy)]
pub struct Segment {
    pub kind: Kind,
    /// 길이 (s).
    pub dur: f32,
    /// 구간이 끝날 때 자세 roll · pitch · yaw (°). `Move` 만 쓴다.
    pub to: [f32; 3],
    /// 흔들기 세기 (g). `Shake` 만 쓴다.
    pub shake: f32,
}

impl Segment {
    pub fn still(dur: f32) -> Self {
        Self { kind: Kind::Still, dur, to: [0.0; 3], shake: 0.0 }
    }

    pub fn to(dur: f32, roll: f32, pitch: f32, yaw: f32) -> Self {
        Self { kind: Kind::Move, dur, to: [roll, pitch, yaw], shake: 0.0 }
    }

    pub fn shake(dur: f32, g: f32) -> Self {
        Self { kind: Kind::Shake, dur, to: [0.0; 3], shake: g }
    }
}

/// 구간을 이은 움직임. 시작 자세는 `start`.
#[derive(Debug, Clone)]
pub struct Motion {
    pub start: [f32; 3],
    pub segs: Vec<Segment>,
}

impl Motion {
    /// 기본 시나리오 (37 s): 정지 → roll 30° → pitch −20° → yaw +90° → 흔들기 0.3 g → yaw 되돌림 → 수평 → 정지.
    /// 끝 자세 = 시작 자세라 이어 붙여 되풀이할 수 있다 (가상 장치).
    pub fn standard() -> Self {
        Self {
            start: [0.0; 3],
            segs: alloc::vec![
                Segment::still(5.0),
                Segment::to(2.0, 30.0, 0.0, 0.0),
                Segment::still(3.0),
                Segment::to(2.0, 30.0, -20.0, 0.0),
                Segment::still(3.0),
                Segment::to(3.0, 30.0, -20.0, 90.0),
                Segment::still(3.0),
                Segment::shake(4.0, 0.3),
                Segment::still(2.0),
                Segment::to(3.0, 30.0, -20.0, 0.0),
                Segment::to(2.0, 0.0, 0.0, 0.0),
                Segment::still(5.0),
            ],
        }
    }

    /// 기울여 둔 채 가만히 `dur` 초 (yaw 흐름 시험).
    pub fn still(dur: f32, roll: f32, pitch: f32) -> Self {
        Self { start: [roll, pitch, 0.0], segs: alloc::vec![Segment::still(dur)] }
    }

    pub fn duration(&self) -> f32 {
        self.segs.iter().map(|s| s.dur).sum()
    }

    /// 시각 t (s) 의 정답 자세 · 세계 축 선가속도 (g) · 구간 번호. 끝을 넘으면 마지막 구간에 머문다.
    pub fn at(&self, t: f32) -> (Quat, [f32; 3], usize) {
        let mut from = self.start;
        let mut t0 = 0.0;
        let last = self.segs.len().saturating_sub(1);
        for (i, s) in self.segs.iter().enumerate() {
            if t < t0 + s.dur || i == last {
                let u = ((t - t0) / s.dur).clamp(0.0, 1.0);
                let mut e = from;
                let mut lin = [0.0; 3];
                match s.kind {
                    Kind::Still => {}
                    Kind::Move => {
                        // 시작 · 끝에서 속도 0 (cos 꼴)
                        let k = 0.5 - 0.5 * cosf(PI * u);
                        for j in 0..3 {
                            e[j] = from[j] + (s.to[j] - from[j]) * k;
                        }
                    }
                    Kind::Shake => {
                        let env = sinf(PI * u);
                        let tt = t - t0;
                        lin = [
                            s.shake * env * sinf(2.0 * PI * 2.0 * tt),
                            0.6 * s.shake * env * sinf(2.0 * PI * 3.1 * tt),
                            0.3 * s.shake * env * sinf(2.0 * PI * 1.7 * tt),
                        ];
                    }
                }
                return (Quat::from_euler(e[0] * D2R, e[1] * D2R, e[2] * D2R), lin, i);
            }
            if s.kind == Kind::Move {
                from = s.to;
            }
            t0 += s.dur;
        }
        (Quat::from_euler(from[0] * D2R, from[1] * D2R, from[2] * D2R), [0.0; 3], 0)
    }
}

/// 센서 모델. 잡음은 표본마다의 표준편차 (ODR 에 따라 다르다).
#[derive(Debug, Clone, Copy)]
pub struct Sensor {
    /// 자이로 잡음 std (dps, 표본마다).
    pub gyro_std: f32,
    /// 자이로 오프셋 (dps, 시작 값).
    pub gyro_bias: [f32; 3],
    /// 오프셋 흐름, random walk (dps/√s).
    pub bias_walk: f32,
    /// 가속도 잡음 std (g, 표본마다).
    pub acc_std: f32,
}

impl Sensor {
    /// 잡음 · 오프셋 없음.
    pub const IDEAL: Self = Self { gyro_std: 0.0, gyro_bias: [0.0; 3], bias_walk: 0.0, acc_std: 0.0 };

    /// 이 보드에서 잰 값 (31 확인 필요, 208 Hz 정지): 자이로 std 약 3.7 dps, 가속도 약 2 mg.
    /// 오프셋은 [Calibrate gyro] 뒤에 남는 정도로 잡았다 (잰 값 아님).
    pub const BOARD_208HZ: Self =
        Self { gyro_std: 3.7, gyro_bias: [0.3, -0.2, 0.15], bias_walk: 0.005, acc_std: 0.002 };
}

/// 정규 난수 (xorshift64* + Box–Muller). 씨앗이 같으면 같은 표본.
struct Rng {
    s: u64,
    spare: Option<f32>,
}

impl Rng {
    fn new(seed: u64) -> Self {
        Self { s: seed | 1, spare: None }
    }

    fn uniform(&mut self) -> f32 {
        self.s ^= self.s >> 12;
        self.s ^= self.s << 25;
        self.s ^= self.s >> 27;
        let v = self.s.wrapping_mul(0x2545_F491_4F6C_DD1D) >> 40;
        (v as f32 + 0.5) / (1u64 << 24) as f32
    }

    fn gauss(&mut self) -> f32 {
        if let Some(v) = self.spare.take() {
            return v;
        }
        let (u1, u2) = (self.uniform(), self.uniform());
        let r = sqrtf(-2.0 * logf(u1));
        self.spare = Some(r * sinf(2.0 * PI * u2));
        r * cosf(2.0 * PI * u2)
    }
}

/// 표본 하나.
#[derive(Debug, Clone, Copy)]
pub struct Sample {
    /// 시각 (s).
    pub t: f32,
    /// 가속도 (g) · 자이로 (dps), 센서 오차를 더한 것.
    pub acc: [f32; 3],
    pub gyro: [f32; 3],
    /// 정답 자세.
    pub truth: Quat,
    /// 구간 번호 (`Motion::segs`).
    pub seg: usize,
}

/// 움직임 + 센서 → 표본.
pub struct Sim {
    pub motion: Motion,
    pub sensor: Sensor,
    pub rate_hz: f32,
    /// 끝나면 처음부터 되풀이 (가상 장치).
    pub repeat: bool,
    k: u64,
    prev: Option<Quat>,
    bias: [f32; 3],
    rng: Rng,
}

impl Sim {
    pub fn new(motion: Motion, sensor: Sensor, rate_hz: f32, seed: u64) -> Self {
        Self { bias: sensor.gyro_bias, motion, sensor, rate_hz, repeat: false, k: 0, prev: None, rng: Rng::new(seed) }
    }

    /// 표본 수 (되풀이하지 않을 때 끝까지).
    pub fn len(&self) -> usize {
        (self.motion.duration() * self.rate_hz) as usize
    }

    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }

    pub fn next_sample(&mut self) -> Sample {
        let dt = 1.0 / self.rate_hz;
        let mut t = self.k as f32 * dt;
        if self.repeat {
            t %= self.motion.duration();
        }
        self.k += 1;
        let (q, lin, seg) = self.motion.at(t);
        // 몸체 각속도: 앞 자세 → 지금 자세의 회전 벡터 / dt
        let w = match self.prev {
            Some(p) => {
                let mut d = p.conj().mul(&q);
                if d.w < 0.0 {
                    d = Quat { w: -d.w, x: -d.x, y: -d.y, z: -d.z };
                }
                let vn = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
                if vn > 1e-9 {
                    let a = 2.0 * atan2f(vn, d.w) / dt / vn;
                    [d.x * a, d.y * a, d.z * a]
                } else {
                    [0.0; 3]
                }
            }
            None => [0.0; 3],
        };
        self.prev = Some(q);
        // 비력 = 선가속도 + 중력 반대(위 1 g), 몸체 축으로
        let f = q.conj().rotate([lin[0], lin[1], lin[2] + 1.0]);
        let s = self.sensor;
        let walk = s.bias_walk * sqrtf(dt);
        let mut acc = [0.0; 3];
        let mut gyro = [0.0; 3];
        for i in 0..3 {
            self.bias[i] += walk * self.rng.gauss();
            acc[i] = f[i] + s.acc_std * self.rng.gauss();
            gyro[i] = w[i] / D2R + self.bias[i] + s.gyro_std * self.rng.gauss();
        }
        Sample { t, acc, gyro, truth: q, seg }
    }

    /// 지금 센서 오프셋 (dps). 흐름이 있으면 시간에 따라 바뀐다.
    pub fn bias(&self) -> [f32; 3] {
        self.bias
    }
}

/// 기울기 오차 (°): 추정 · 정답의 "위" 방향 사이 각. yaw 와 상관없다.
pub fn tilt_err(est: Quat, truth: Quat) -> f32 {
    let up = |q: Quat| q.conj().rotate([0.0, 0.0, 1.0]);
    let (a, b) = (up(est), up(truth));
    let d = (a[0] * b[0] + a[1] * b[1] + a[2] * b[2]).clamp(-1.0, 1.0);
    acosf(d) / D2R
}

/// yaw 오차 (°, −180 ~ 180).
pub fn yaw_err(est: Quat, truth: Quat) -> f32 {
    wrap(est.euler().2 - truth.euler().2) / D2R
}

/// 필터 지표 (64-imu-attitude 5절). 각도는 °.
#[derive(Debug, Clone, Copy, Default)]
pub struct Score {
    /// 기울기 오차 RMS · 최대 (흔들기 구간 빼고).
    pub tilt_rms: f32,
    pub tilt_max: f32,
    /// 흔들기 구간의 기울기 오차 최대 (선가속도 내성).
    pub shake_max: f32,
    /// 정지 구간의 기울기 오차 std (잡음).
    pub still_std: f32,
    /// yaw 오차 RMS · 끝 값.
    pub yaw_rms: f32,
    pub yaw_end: f32,
    /// 마지막 정지 구간의 yaw 흐름 (°/분, 최소제곱 기울기).
    pub drift_dpm: f32,
    /// 끝에서 추정한 오프셋 − 실제 오프셋 (dps).
    pub bias_err: [f32; 3],
}

/// 필터를 시나리오 끝까지 돌려 지표를 낸다. 처음 `warm` 초는 지표에서 뺀다 (수렴).
pub fn score(f: &mut dyn Filter, sim: &mut Sim, warm: f32) -> Score {
    let n = sim.len();
    let last_still = sim.motion.segs.iter().rposition(|s| s.kind == Kind::Still);
    let dt = 1.0 / sim.rate_hz;
    let mut sc = Score::default();
    let (mut n_t, mut s2_t, mut n_y, mut s2_y) = (0u32, 0.0f64, 0u32, 0.0f64);
    let (mut n_s, mut s1_s, mut s2_s) = (0u32, 0.0f64, 0.0f64);
    // 최소제곱: Σt, Σy, Σt², Σty
    let (mut dn, mut st, mut sy, mut stt, mut sty) = (0.0f64, 0.0f64, 0.0f64, 0.0f64, 0.0f64);
    for k in 0..n {
        let s = sim.next_sample();
        if k == 0 {
            f.reset(s.acc);
            continue;
        }
        f.update(s.acc, s.gyro, dt);
        if s.t < warm {
            continue;
        }
        let q = f.quat();
        let te = tilt_err(q, s.truth);
        let ye = yaw_err(q, s.truth);
        let kind = sim.motion.segs[s.seg].kind;
        if kind == Kind::Shake {
            sc.shake_max = sc.shake_max.max(te);
        } else {
            n_t += 1;
            s2_t += (te * te) as f64;
            sc.tilt_max = sc.tilt_max.max(te);
        }
        if kind == Kind::Still {
            n_s += 1;
            s1_s += te as f64;
            s2_s += (te * te) as f64;
        }
        n_y += 1;
        s2_y += (ye * ye) as f64;
        sc.yaw_end = ye;
        if Some(s.seg) == last_still {
            let (t, y) = (s.t as f64, ye as f64);
            dn += 1.0;
            st += t;
            sy += y;
            stt += t * t;
            sty += t * y;
        }
    }
    let rms = |s2: f64, n: u32| if n > 0 { libm::sqrt(s2 / n as f64) as f32 } else { 0.0 };
    sc.tilt_rms = rms(s2_t, n_t);
    sc.yaw_rms = rms(s2_y, n_y);
    if n_s > 1 {
        let m = s1_s / n_s as f64;
        sc.still_std = libm::sqrt((s2_s / n_s as f64 - m * m).max(0.0)) as f32;
    }
    let den = dn * stt - st * st;
    if dn > 1.0 && den.abs() > 1e-12 {
        sc.drift_dpm = ((dn * sty - st * sy) / den * 60.0) as f32;
    }
    let (b, tb) = (f.bias(), sim.bias());
    sc.bias_err = [b[0] - tb[0], b[1] - tb[1], b[2] - tb[2]];
    sc
}

#[cfg(test)]
mod tests {
    extern crate std;
    use super::*;
    use crate::attitude::{Complementary, Eskf, Madgwick, Mahony};
    use std::boxed::Box;
    use std::println;

    const RATE: f32 = 208.0;

    fn filters() -> [Box<dyn Filter>; 4] {
        [
            Box::new(Complementary::new(0.98)),
            Box::new(Mahony::new(1.0, 0.1)),
            Box::new(Madgwick::new(0.1, 0.0)),
            Box::new(Eskf::new()),
        ]
    }

    fn run(motion: &Motion, sensor: Sensor) -> std::vec::Vec<(&'static str, Score)> {
        let mut out = std::vec::Vec::new();
        for mut f in filters() {
            let mut sim = Sim::new(motion.clone(), sensor, RATE, 7);
            let s = score(f.as_mut(), &mut sim, 2.0);
            println!(
                "{:14} tilt rms {:5.2} max {:5.2} | shake {:5.2} | still std {:5.3} | yaw rms {:6.2} end {:+7.2} | drift {:+7.2} °/min | bias err {:+.2} {:+.2} {:+.2}",
                f.name(),
                s.tilt_rms,
                s.tilt_max,
                s.shake_max,
                s.still_std,
                s.yaw_rms,
                s.yaw_end,
                s.drift_dpm,
                s.bias_err[0],
                s.bias_err[1],
                s.bias_err[2]
            );
            out.push((f.name(), s));
        }
        out
    }

    #[test]
    fn motion_shape() {
        let m = Motion::standard();
        assert_eq!(m.duration(), 37.0);
        let (q, _, seg) = m.at(8.0);
        assert_eq!(seg, 2);
        let (r, p, y) = q.euler();
        assert!((r / D2R - 30.0).abs() < 1e-3 && p.abs() < 1e-4 && y.abs() < 1e-4);
        // 끝 = 시작 (되풀이)
        let (q, _, _) = m.at(36.9);
        assert!(tilt_err(q, Quat::IDENTITY) < 1e-3);
    }

    #[test]
    fn ideal_sensor_matches_truth() {
        // 잡음 없는 센서: 자이로를 적분하면 정답과 같아야 한다 (자이로 = 정답 회전).
        let mut sim = Sim::new(Motion::standard(), Sensor::IDEAL, RATE, 1);
        let s0 = sim.next_sample();
        let mut q = s0.truth;
        for _ in 1..sim.len() {
            let s = sim.next_sample();
            let w = [s.gyro[0] * D2R, s.gyro[1] * D2R, s.gyro[2] * D2R];
            let d = q.mul(&Quat { w: 0.0, x: w[0], y: w[1], z: w[2] });
            let dt = 1.0 / RATE;
            q = Quat {
                w: q.w + 0.5 * d.w * dt,
                x: q.x + 0.5 * d.x * dt,
                y: q.y + 0.5 * d.y * dt,
                z: q.z + 0.5 * d.z * dt,
            }
            .normalized();
            assert!(tilt_err(q, s.truth) < 0.05 && yaw_err(q, s.truth).abs() < 0.05, "t {}", s.t);
            // 흔들기 아닐 때 가속도 = 위 방향
            if sim.motion.segs[s.seg].kind != Kind::Shake {
                let up = s.truth.conj().rotate([0.0, 0.0, 1.0]);
                assert!((0..3).all(|i| (s.acc[i] - up[i]).abs() < 1e-4));
            }
        }
    }

    #[test]
    fn rng_is_gaussian() {
        let mut r = Rng::new(3);
        let n = 20000;
        let (mut s1, mut s2) = (0.0f64, 0.0f64);
        for _ in 0..n {
            let v = r.gauss() as f64;
            s1 += v;
            s2 += v * v;
        }
        let m = s1 / n as f64;
        let sd = libm::sqrt(s2 / n as f64 - m * m);
        assert!(m.abs() < 0.03 && (sd - 1.0).abs() < 0.03, "mean {m} std {sd}");
    }

    /// 기본 시나리오, 이 보드 같은 센서 (208 Hz). 숫자는 `cargo test -p baram-xiao-c5-core filters_standard -- --nocapture`.
    #[test]
    fn filters_standard() {
        let r = run(&Motion::standard(), Sensor::BOARD_208HZ);
        for (name, s) in &r {
            assert!(s.tilt_rms < 0.5, "{name} tilt rms {}", s.tilt_rms);
            assert!(s.tilt_max < 1.5, "{name} tilt max {}", s.tilt_max);
            assert!(s.shake_max < 8.0, "{name} shake max {}", s.shake_max);
            assert!(s.drift_dpm.abs() < 5.0, "{name} drift {}", s.drift_dpm);
        }
        // 오프셋을 배우는 필터는 흔들기에도 강하다
        for (name, s) in r.iter().filter(|(n, _)| *n != "Complementary") {
            assert!(s.shake_max < 3.5, "{name} shake max {}", s.shake_max);
        }
    }

    /// 표본 하나당 계산 시간 (출력만). `--release` 로 볼 것.
    #[test]
    fn filters_time() {
        let mut sim = Sim::new(Motion::standard(), Sensor::BOARD_208HZ, RATE, 5);
        let xs: std::vec::Vec<Sample> = (0..sim.len()).map(|_| sim.next_sample()).collect();
        for mut f in filters() {
            f.reset(xs[0].acc);
            let t0 = std::time::Instant::now();
            for s in &xs[1..] {
                f.update(s.acc, s.gyro, 1.0 / RATE);
            }
            let us = t0.elapsed().as_secs_f64() * 1e6 / (xs.len() - 1) as f64;
            println!("{:14} {us:.3} us/sample", f.name());
        }
    }

    /// 30° 기울여 10 분 정지: yaw 흐름 · 오프셋 추정.
    #[test]
    fn filters_still_10min() {
        let r = run(&Motion::still(600.0, 30.0, -10.0), Sensor::BOARD_208HZ);
        for (name, s) in &r {
            assert!(s.tilt_rms < 0.5, "{name} tilt rms {}", s.tilt_rms);
        }
        // ESKF: 보이는 축(위 방향에 수직)의 오프셋은 맞힌다
        let (_, e) = r.iter().find(|(n, _)| *n == "ESKF").unwrap();
        let (r0, p0) = (30.0 * D2R, -10.0 * D2R);
        let v = [-sinf(p0), sinf(r0) * cosf(p0), cosf(r0) * cosf(p0)];
        let b = e.bias_err;
        let d = b[0] * v[0] + b[1] * v[1] + b[2] * v[2];
        let perp = sqrtf((0..3).map(|i| (b[i] - d * v[i]) * (b[i] - d * v[i])).sum());
        assert!(perp < 0.05, "ESKF observable bias err {perp}");
    }
}
