//! 자세 계산 (64-2, 64-imu-attitude 2절). 보드가 보낸 raw 가속도 · 자이로로 PC 에서 계산한다.
//!
//! - 좌표: 몸체(보드) 축 = IMU 축. 세계 축은 Z 위(중력 반대). 쿼터니언 `q` 는 몸체 → 세계 회전.
//! - 입력: 가속도 g, 자이로 dps, 간격 s (보드 시각으로 잰 값, 61 7절).
//! - 필터: 보완(기준선, 오일러각) · Mahony(쿼터니언, PI 되먹임) · Madgwick(경사 하강) · ESKF(오차 상태 칼만, 64b-1).
//!   같은 틀 `Filter` 로 바꿔 끼운다. 정답이 있는 가상 IMU 와 지표는 [`crate::sim`].
//! - 가속도 거르기: `| |a| − 1 g |` 가 문턱보다 크면 가속도 보정을 건너뛴다 (움직이는 중).
//! - 6 축이라 yaw 는 자이로 적분뿐이다 — 천천히 흐른다. [`YawDrift`] 로 흐름을 잰다.

use core::f32::consts::PI;
use libm::{asinf, atan2f, cosf, sinf, sqrtf, tanf};

const D2R: f32 = PI / 180.0;

/// 쿼터니언 (w, x, y, z), 단위 길이.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Quat {
    pub w: f32,
    pub x: f32,
    pub y: f32,
    pub z: f32,
}

impl Quat {
    pub const IDENTITY: Self = Self { w: 1.0, x: 0.0, y: 0.0, z: 0.0 };

    /// ZYX 오일러각(rad)에서: yaw(Z) → pitch(Y) → roll(X).
    pub fn from_euler(roll: f32, pitch: f32, yaw: f32) -> Self {
        let (sr, cr) = (sinf(roll / 2.0), cosf(roll / 2.0));
        let (sp, cp) = (sinf(pitch / 2.0), cosf(pitch / 2.0));
        let (sy, cy) = (sinf(yaw / 2.0), cosf(yaw / 2.0));
        Self {
            w: cr * cp * cy + sr * sp * sy,
            x: sr * cp * cy - cr * sp * sy,
            y: cr * sp * cy + sr * cp * sy,
            z: cr * cp * sy - sr * sp * cy,
        }
    }

    /// Z 축 둘레 회전.
    pub fn from_yaw(yaw: f32) -> Self {
        Self { w: cosf(yaw / 2.0), x: 0.0, y: 0.0, z: sinf(yaw / 2.0) }
    }

    /// (roll, pitch, yaw) rad, ZYX.
    pub fn euler(&self) -> (f32, f32, f32) {
        let Self { w, x, y, z } = *self;
        let roll = atan2f(2.0 * (w * x + y * z), 1.0 - 2.0 * (x * x + y * y));
        let pitch = asinf((2.0 * (w * y - z * x)).clamp(-1.0, 1.0));
        let yaw = atan2f(2.0 * (w * z + x * y), 1.0 - 2.0 * (y * y + z * z));
        (roll, pitch, yaw)
    }

    pub fn mul(&self, o: &Self) -> Self {
        Self {
            w: self.w * o.w - self.x * o.x - self.y * o.y - self.z * o.z,
            x: self.w * o.x + self.x * o.w + self.y * o.z - self.z * o.y,
            y: self.w * o.y - self.x * o.z + self.y * o.w + self.z * o.x,
            z: self.w * o.z + self.x * o.y - self.y * o.x + self.z * o.w,
        }
    }

    pub fn conj(&self) -> Self {
        Self { w: self.w, x: -self.x, y: -self.y, z: -self.z }
    }

    pub fn normalized(&self) -> Self {
        let n = sqrtf(self.w * self.w + self.x * self.x + self.y * self.y + self.z * self.z);
        if n <= 0.0 {
            return Self::IDENTITY;
        }
        Self { w: self.w / n, x: self.x / n, y: self.y / n, z: self.z / n }
    }

    /// 몸체 벡터를 세계로.
    pub fn rotate(&self, v: [f32; 3]) -> [f32; 3] {
        let p = Self { w: 0.0, x: v[0], y: v[1], z: v[2] };
        let r = self.mul(&p).mul(&self.conj());
        [r.x, r.y, r.z]
    }
}

/// 필터 하나의 틀. 바꿔 끼우고 같은 입력으로 여러 개를 함께 돌린다.
pub trait Filter {
    fn name(&self) -> &'static str;
    /// 가속도로 기울기를 잡고 yaw 0 으로 시작한다.
    fn reset(&mut self, acc: [f32; 3]);
    /// 표본 하나. acc g, gyro dps (보정값을 뺀 것), dt s.
    fn update(&mut self, acc: [f32; 3], gyro: [f32; 3], dt: f32);
    fn quat(&self) -> Quat;
    /// 필터가 추정한 자이로 오프셋 (dps). 없으면 0.
    fn bias(&self) -> [f32; 3] {
        [0.0; 3]
    }
    /// 가속도 보정을 건너뛴 표본 수 (움직이는 중).
    fn acc_skipped(&self) -> u64;
}

/// 가속도로 본 기울기 (roll, pitch) rad.
pub fn tilt(acc: [f32; 3]) -> (f32, f32) {
    let roll = atan2f(acc[1], acc[2]);
    let pitch = atan2f(-acc[0], sqrtf(acc[1] * acc[1] + acc[2] * acc[2]));
    (roll, pitch)
}

fn norm(v: [f32; 3]) -> f32 {
    sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
}

/// 가속도 보정을 써도 되나: 크기가 1 g 에서 `gate` 안.
fn acc_ok(acc: [f32; 3], gate: f32) -> bool {
    let n = norm(acc);
    n > 0.0 && (n - 1.0).abs() <= gate
}

/// 보완 필터 (기준선): 오일러각으로 자이로 적분 + 가속도 기울기를 α 로 섞는다. yaw 는 적분만.
/// 몸체 각속도를 오일러각 변화율로 바꿔 적분한다. pitch ±90° 근처에서는 깨진다 (기준선의 한계).
pub struct Complementary {
    /// 자이로 쪽 비율 (0 ~ 1). 1 에 가까울수록 가속도를 덜 믿는다.
    pub alpha: f32,
    /// 가속도 거르기 문턱 (g).
    pub gate: f32,
    roll: f32,
    pitch: f32,
    yaw: f32,
    skipped: u64,
}

impl Complementary {
    pub fn new(alpha: f32) -> Self {
        Self { alpha, gate: 0.2, roll: 0.0, pitch: 0.0, yaw: 0.0, skipped: 0 }
    }
}

impl Filter for Complementary {
    fn name(&self) -> &'static str {
        "Complementary"
    }

    fn reset(&mut self, acc: [f32; 3]) {
        (self.roll, self.pitch) = tilt(acc);
        self.yaw = 0.0;
        self.skipped = 0;
    }

    fn update(&mut self, acc: [f32; 3], gyro: [f32; 3], dt: f32) {
        let (p, q, r) = (gyro[0] * D2R, gyro[1] * D2R, gyro[2] * D2R);
        let (sr, cr) = (sinf(self.roll), cosf(self.roll));
        let cp = cosf(self.pitch).max(1e-3);
        let tp = tanf(self.pitch);
        self.roll += (p + sr * tp * q + cr * tp * r) * dt;
        self.pitch += (cr * q - sr * r) * dt;
        self.yaw += (sr * q + cr * r) / cp * dt;
        if acc_ok(acc, self.gate) {
            let (ar, ap) = tilt(acc);
            // 각을 ±π 로 감싼 차이로 섞는다 (roll 이 ±180° 를 넘나들 때)
            self.roll += (1.0 - self.alpha) * wrap(ar - self.roll);
            self.pitch += (1.0 - self.alpha) * (ap - self.pitch);
        } else {
            self.skipped += 1;
        }
        self.roll = wrap(self.roll);
        self.yaw = wrap(self.yaw);
    }

    fn quat(&self) -> Quat {
        Quat::from_euler(self.roll, self.pitch, self.yaw)
    }

    fn acc_skipped(&self) -> u64 {
        self.skipped
    }
}

/// Mahony: 가속도로 본 중력 방향과 추정한 방향의 차이(외적)를 PI 로 자이로에 되먹인다.
/// Ki 의 적분 항이 자이로 오프셋을 잡는다 (roll · pitch 축만 — yaw 축은 가속도로 안 보인다).
pub struct Mahony {
    pub kp: f32,
    pub ki: f32,
    pub gate: f32,
    q: Quat,
    /// 적분 항 (rad/s). 부호를 바꾸면 자이로 오프셋 추정.
    integral: [f32; 3],
    skipped: u64,
}

impl Mahony {
    pub fn new(kp: f32, ki: f32) -> Self {
        Self { kp, ki, gate: 0.2, q: Quat::IDENTITY, integral: [0.0; 3], skipped: 0 }
    }
}

impl Filter for Mahony {
    fn name(&self) -> &'static str {
        "Mahony"
    }

    fn reset(&mut self, acc: [f32; 3]) {
        let (r, p) = tilt(acc);
        self.q = Quat::from_euler(r, p, 0.0);
        self.integral = [0.0; 3];
        self.skipped = 0;
    }

    fn update(&mut self, acc: [f32; 3], gyro: [f32; 3], dt: f32) {
        let mut w = [gyro[0] * D2R, gyro[1] * D2R, gyro[2] * D2R];
        if acc_ok(acc, self.gate) {
            let n = norm(acc);
            let a = [acc[0] / n, acc[1] / n, acc[2] / n];
            // 추정한 "위" 방향을 몸체 축으로: q* · (0,0,1) · q
            let v = up_body(self.q);
            let e = [a[1] * v[2] - a[2] * v[1], a[2] * v[0] - a[0] * v[2], a[0] * v[1] - a[1] * v[0]];
            for i in 0..3 {
                if self.ki > 0.0 {
                    self.integral[i] += self.ki * e[i] * dt;
                }
                w[i] += self.kp * e[i] + self.integral[i];
            }
        } else {
            self.skipped += 1;
            for i in 0..3 {
                w[i] += self.integral[i];
            }
        }
        self.q = integrate(self.q, w, dt);
    }

    fn quat(&self) -> Quat {
        self.q
    }

    fn bias(&self) -> [f32; 3] {
        [-self.integral[0] / D2R, -self.integral[1] / D2R, -self.integral[2] / D2R]
    }

    fn acc_skipped(&self) -> u64 {
        self.skipped
    }
}

/// 쿼터니언을 `w` (rad/s) 로 `dt` 만큼 굴린다 (1 차, 정규화).
fn integrate(q: Quat, w: [f32; 3], dt: f32) -> Quat {
    let d = q.mul(&Quat { w: 0.0, x: w[0], y: w[1], z: w[2] });
    Quat { w: q.w + 0.5 * d.w * dt, x: q.x + 0.5 * d.x * dt, y: q.y + 0.5 * d.y * dt, z: q.z + 0.5 * d.z * dt }
        .normalized()
}

/// 추정한 "위" 방향(세계 Z)을 몸체 축으로: q* · (0,0,1) · q. 가만히 있을 때 가속도(g)와 같아야 한다.
fn up_body(q: Quat) -> [f32; 3] {
    let Quat { w, x, y, z } = q;
    [2.0 * (x * z - w * y), 2.0 * (w * x + y * z), w * w - x * x - y * y + z * z]
}

/// Madgwick (IMU 판): 가속도 오차 함수의 경사 방향으로 쿼터니언을 β 만큼 민다.
/// ζ 가 0 보다 크면 경사 방향에서 자이로 오프셋을 배운다 (Madgwick 2010, 7절).
pub struct Madgwick {
    /// 경사 하강 세기 (rad/s). 자이로 잡음이 클수록 크게.
    pub beta: f32,
    /// 오프셋 학습 세기 (1/s). 0 이면 끈다.
    pub zeta: f32,
    pub gate: f32,
    q: Quat,
    /// 자이로 오프셋 (rad/s).
    bias: [f32; 3],
    skipped: u64,
}

impl Madgwick {
    pub fn new(beta: f32, zeta: f32) -> Self {
        Self { beta, zeta, gate: 0.2, q: Quat::IDENTITY, bias: [0.0; 3], skipped: 0 }
    }
}

impl Filter for Madgwick {
    fn name(&self) -> &'static str {
        "Madgwick"
    }

    fn reset(&mut self, acc: [f32; 3]) {
        let (r, p) = tilt(acc);
        self.q = Quat::from_euler(r, p, 0.0);
        self.bias = [0.0; 3];
        self.skipped = 0;
    }

    fn update(&mut self, acc: [f32; 3], gyro: [f32; 3], dt: f32) {
        let w = [gyro[0] * D2R, gyro[1] * D2R, gyro[2] * D2R];
        let Quat { w: q0, x: q1, y: q2, z: q3 } = self.q;
        let mut step = Quat { w: 0.0, x: 0.0, y: 0.0, z: 0.0 };
        if acc_ok(acc, self.gate) {
            let n = norm(acc);
            let v = up_body(self.q);
            let f = [v[0] - acc[0] / n, v[1] - acc[1] / n, v[2] - acc[2] / n];
            // 경사 = Jᵀ f
            let s = Quat {
                w: -2.0 * q2 * f[0] + 2.0 * q1 * f[1],
                x: 2.0 * q3 * f[0] + 2.0 * q0 * f[1] - 4.0 * q1 * f[2],
                y: -2.0 * q0 * f[0] + 2.0 * q3 * f[1] - 4.0 * q2 * f[2],
                z: 2.0 * q1 * f[0] + 2.0 * q2 * f[1],
            };
            let sn = sqrtf(s.w * s.w + s.x * s.x + s.y * s.y + s.z * s.z);
            if sn > 0.0 {
                step = Quat { w: s.w / sn, x: s.x / sn, y: s.y / sn, z: s.z / sn };
                if self.zeta > 0.0 {
                    // 경사 방향을 몸체 각속도 오차로: 2 q* ⊗ ṡ
                    let e = self.q.conj().mul(&step);
                    self.bias[0] += self.zeta * 2.0 * e.x * dt;
                    self.bias[1] += self.zeta * 2.0 * e.y * dt;
                    self.bias[2] += self.zeta * 2.0 * e.z * dt;
                }
            }
        } else {
            self.skipped += 1;
        }
        let w = [w[0] - self.bias[0], w[1] - self.bias[1], w[2] - self.bias[2]];
        let d = self.q.mul(&Quat { w: 0.0, x: w[0], y: w[1], z: w[2] });
        let b = self.beta;
        self.q = Quat {
            w: q0 + (0.5 * d.w - b * step.w) * dt,
            x: q1 + (0.5 * d.x - b * step.x) * dt,
            y: q2 + (0.5 * d.y - b * step.y) * dt,
            z: q3 + (0.5 * d.z - b * step.z) * dt,
        }
        .normalized();
    }

    fn quat(&self) -> Quat {
        self.q
    }

    fn bias(&self) -> [f32; 3] {
        [self.bias[0] / D2R, self.bias[1] / D2R, self.bias[2] / D2R]
    }

    fn acc_skipped(&self) -> u64 {
        self.skipped
    }
}

type M6 = [[f32; 6]; 6];

/// 오차 상태 칼만 필터 (64-imu-attitude 2절).
///
/// - 명목 상태: 자세 `q` · 자이로 오프셋 `b`. 자이로에서 `b` 를 빼고 굴린다.
/// - 오차 상태 6 개: 몸체 축 작은 각도 δθ (3) · 오프셋 오차 δb (3). 공분산 `P` 6×6.
/// - 측정: 가속도 방향 = 추정한 "위" 방향. H = [ [v]× | 0 ]. 선가속도가 크면 측정 잡음을 키운다.
/// - 고친 오차를 명목 상태에 넣고 오차는 0 으로 (리셋 자코비안은 I 로 본다).
/// - 6 축이라 세계 Z 축 둘레(yaw)와 그 축 쪽 오프셋은 보이지 않는다 — 그 공분산은 계속 커진다.
pub struct Eskf {
    /// 자이로 잡음 밀도 (dps/√Hz).
    pub gyro_nd: f32,
    /// 오프셋 흐름, random walk (dps/√s).
    pub bias_rw: f32,
    /// 가속도 방향 측정 잡음 (g, 정규화한 벡터 기준).
    pub acc_std: f32,
    /// 선가속도 몫: `| |a| − 1 g |` 에 곱해 측정 잡음에 더한다.
    pub acc_adapt: f32,
    pub gate: f32,
    /// 시작 불확실성: 각도 (°) · 오프셋 (dps).
    pub p0_angle: f32,
    pub p0_bias: f32,
    q: Quat,
    /// 자이로 오프셋 (rad/s).
    b: [f32; 3],
    p: M6,
    skipped: u64,
}

impl Eskf {
    pub fn new() -> Self {
        let mut f = Self {
            gyro_nd: 0.3,
            bias_rw: 0.005,
            acc_std: 0.05,
            acc_adapt: 10.0,
            gate: 0.2,
            p0_angle: 5.0,
            p0_bias: 1.0,
            q: Quat::IDENTITY,
            b: [0.0; 3],
            p: [[0.0; 6]; 6],
            skipped: 0,
        };
        f.reset_p();
        f
    }

    fn reset_p(&mut self) {
        self.p = [[0.0; 6]; 6];
        let (a, b) = (self.p0_angle * D2R, self.p0_bias * D2R);
        for i in 0..3 {
            self.p[i][i] = a * a;
            self.p[3 + i][3 + i] = b * b;
        }
    }

    /// ±1σ: 각도 (°, 몸체 축) · 오프셋 (dps).
    pub fn sigma(&self) -> ([f32; 3], [f32; 3]) {
        let s = |i: usize| sqrtf(self.p[i][i].max(0.0)) / D2R;
        ([s(0), s(1), s(2)], [s(3), s(4), s(5)])
    }

    fn predict(&mut self, w: [f32; 3], dt: f32) {
        // Φ = [[I − [w dt]×, −I dt], [0, I]]
        let mut f: M6 = [[0.0; 6]; 6];
        for (i, row) in f.iter_mut().enumerate() {
            row[i] = 1.0;
        }
        let r = [w[0] * dt, w[1] * dt, w[2] * dt];
        f[0][1] = r[2];
        f[0][2] = -r[1];
        f[1][0] = -r[2];
        f[1][2] = r[0];
        f[2][0] = r[1];
        f[2][1] = -r[0];
        for i in 0..3 {
            f[i][3 + i] = -dt;
        }
        let fp = mul6(&f, &self.p);
        let mut p = [[0.0; 6]; 6];
        for (i, row) in p.iter_mut().enumerate() {
            for (j, v) in row.iter_mut().enumerate() {
                *v = (0..6).map(|k| fp[i][k] * f[j][k]).sum();
            }
        }
        let (g, b) = (self.gyro_nd * D2R, self.bias_rw * D2R);
        for i in 0..3 {
            p[i][i] += g * g * dt;
            p[3 + i][3 + i] += b * b * dt;
        }
        self.p = p;
    }

    fn correct(&mut self, acc: [f32; 3]) {
        let n = norm(acc);
        let a = [acc[0] / n, acc[1] / n, acc[2] / n];
        let v = up_body(self.q);
        let y = [a[0] - v[0], a[1] - v[1], a[2] - v[2]];
        // H_θ = [v]×, H_b = 0
        let h = [[0.0, -v[2], v[1]], [v[2], 0.0, -v[0]], [-v[1], v[0], 0.0]];
        // PHᵀ (6×3): 각도 열만 쓴다
        let mut pht = [[0.0f32; 3]; 6];
        for (i, row) in pht.iter_mut().enumerate() {
            for (j, o) in row.iter_mut().enumerate() {
                *o = (0..3).map(|k| self.p[i][k] * h[j][k]).sum();
            }
        }
        let r = self.acc_std + self.acc_adapt * (n - 1.0).abs();
        let mut s = [[0.0f32; 3]; 3];
        for i in 0..3 {
            for j in 0..3 {
                s[i][j] = (0..3).map(|k| h[i][k] * pht[k][j]).sum();
            }
            s[i][i] += r * r;
        }
        let Some(si) = inv3(&s) else { return };
        let mut k = [[0.0f32; 3]; 6];
        for (i, row) in k.iter_mut().enumerate() {
            for (j, o) in row.iter_mut().enumerate() {
                *o = (0..3).map(|m| pht[i][m] * si[m][j]).sum();
            }
        }
        let mut dx: [f32; 6] = core::array::from_fn(|i| (0..3).map(|j| k[i][j] * y[j]).sum());
        // 가속도로는 "위" 방향(v) 둘레 회전 · 그 축 오프셋이 보이지 않는다. 그 성분을 고치지 않는다
        // (선형화 오차로 yaw · z 오프셋이 흘러가는 것을 막는다)
        for o in [0, 3] {
            let d = dx[o] * v[0] + dx[o + 1] * v[1] + dx[o + 2] * v[2];
            for i in 0..3 {
                dx[o + i] -= d * v[i];
            }
        }
        // P = P − K (H P),  H P = (P Hᵀ)ᵀ
        let mut p = self.p;
        for (i, row) in p.iter_mut().enumerate() {
            for (j, o) in row.iter_mut().enumerate() {
                *o -= (0..3).map(|m| k[i][m] * pht[j][m]).sum::<f32>();
            }
        }
        for i in 0..6 {
            for j in 0..i {
                let m = 0.5 * (p[i][j] + p[j][i]);
                p[i][j] = m;
                p[j][i] = m;
            }
        }
        self.p = p;
        let dq = Quat { w: 1.0, x: 0.5 * dx[0], y: 0.5 * dx[1], z: 0.5 * dx[2] };
        self.q = self.q.mul(&dq).normalized();
        for i in 0..3 {
            self.b[i] += dx[3 + i];
        }
    }
}

impl Default for Eskf {
    fn default() -> Self {
        Self::new()
    }
}

impl Filter for Eskf {
    fn name(&self) -> &'static str {
        "ESKF"
    }

    fn reset(&mut self, acc: [f32; 3]) {
        let (r, p) = tilt(acc);
        self.q = Quat::from_euler(r, p, 0.0);
        self.b = [0.0; 3];
        self.skipped = 0;
        self.reset_p();
    }

    fn update(&mut self, acc: [f32; 3], gyro: [f32; 3], dt: f32) {
        let w = [gyro[0] * D2R - self.b[0], gyro[1] * D2R - self.b[1], gyro[2] * D2R - self.b[2]];
        self.q = integrate(self.q, w, dt);
        self.predict(w, dt);
        if acc_ok(acc, self.gate) {
            self.correct(acc);
        } else {
            self.skipped += 1;
        }
    }

    fn quat(&self) -> Quat {
        self.q
    }

    fn bias(&self) -> [f32; 3] {
        [self.b[0] / D2R, self.b[1] / D2R, self.b[2] / D2R]
    }

    fn acc_skipped(&self) -> u64 {
        self.skipped
    }
}

fn mul6(a: &M6, b: &M6) -> M6 {
    let mut o = [[0.0; 6]; 6];
    for (i, row) in o.iter_mut().enumerate() {
        for (j, v) in row.iter_mut().enumerate() {
            *v = (0..6).map(|k| a[i][k] * b[k][j]).sum();
        }
    }
    o
}

fn inv3(m: &[[f32; 3]; 3]) -> Option<[[f32; 3]; 3]> {
    let c = |i: usize, j: usize| {
        let (i1, i2) = ((i + 1) % 3, (i + 2) % 3);
        let (j1, j2) = ((j + 1) % 3, (j + 2) % 3);
        m[i1][j1] * m[i2][j2] - m[i1][j2] * m[i2][j1]
    };
    let det = m[0][0] * c(0, 0) + m[0][1] * c(0, 1) + m[0][2] * c(0, 2);
    if det.abs() < 1e-20 {
        return None;
    }
    // 역행렬 = 여인수 행렬의 전치 / det
    Some(core::array::from_fn(|i| core::array::from_fn(|j| c(j, i) / det)))
}

/// 각을 −π ~ π 로.
pub fn wrap(a: f32) -> f32 {
    let mut a = a;
    while a > PI {
        a -= 2.0 * PI;
    }
    while a < -PI {
        a += 2.0 * PI;
    }
    a
}

/// yaw 흐름 줄이기 (64-2, 사용자 요청 2026-12-13). 필터에 넣기 전에 자이로를 손본다. 둘 다 골라 켠다.
///
/// - **정지 자동 보정**: |a| 의 흔들림(최근 `STAT_TAU_S` 표준편차)이 `STILL_ACC_STD_G` 보다 작고 크기가 1 g 에서
///   `STILL_ACC_G` 안이며(이 보드 가속도 배율 오차 4.5 % 라 넉넉하게), 자이로의 **흔들림**(최근 `STAT_TAU_S` 표준편차,
///   축 중 가장 큰 것)이 `still_dps` 보다 작은 상태가 `STILL_HOLD_S` 이어지면 정지. 크기가 아니라 흔들림으로 보므로
///   오프셋이 커도(이 보드 z 축 약 −6 dps) 정지를 알아본다. 정지 동안 오프셋을 `BIAS_TAU_S` 로 따라가고
///   yaw(수직 성분)를 붙잡는다. 대가: 아주 고르게 도는 회전(턴테이블)은 정지로 잘못 볼 수 있다.
/// - **데드밴드**: 세계 수직축 둘레 각속도(보드가 기울어도 yaw 쪽 성분)를 저역 통과(`LPF_TAU_S`)한 값이
///   `deadband_dps` 보다 작으면 그 표본의 수직 성분을 0 으로. 오프셋을 뺀 뒤에 본다 — 오프셋이 문턱보다 크면
///   ([자이로 보정] 이나 자동 보정 전에는) 듣지 않는다. 천천히 도는 움직임(문턱보다 느린)도 같이 잘린다.
#[derive(Debug, Clone)]
pub struct YawAid {
    pub deadband: bool,
    pub deadband_dps: f32,
    pub auto_bias: bool,
    /// 정지 문턱: 자이로 흔들림 (표준편차 dps).
    pub still_dps: f32,
    /// 걸러진 각속도 (dps, 몸체, 오프셋 뺀 것).
    lpf: [f32; 3],
    /// 흔들림 재기: 평균 · 제곱 편차 (지수 평균).
    mean: [f32; 3],
    var: [f32; 3],
    /// |a| 의 평균 · 제곱 편차 (지수 평균).
    acc_mean: f32,
    acc_var: f32,
    /// 자동으로 찾은 오프셋 (dps, 몸체).
    bias: [f32; 3],
    still_s: f32,
    /// 흔들림 통계가 자리 잡았나 (처음 `STAT_TAU_S` 동안은 정지로 보지 않는다).
    warm_s: f32,
}

impl YawAid {
    const LPF_TAU_S: f32 = 0.1;
    const STAT_TAU_S: f32 = 1.0;
    const STILL_ACC_G: f32 = 0.15;
    const STILL_ACC_STD_G: f32 = 0.02;
    const STILL_HOLD_S: f32 = 1.0;
    const BIAS_TAU_S: f32 = 3.0;

    pub fn new() -> Self {
        Self {
            deadband: false,
            deadband_dps: 3.0,
            auto_bias: false,
            still_dps: 6.0,
            lpf: [0.0; 3],
            mean: [0.0; 3],
            var: [0.0; 3],
            acc_mean: 1.0,
            acc_var: 0.0,
            bias: [0.0; 3],
            still_s: 0.0,
            warm_s: 0.0,
        }
    }

    /// 걸러진 값 · 통계 · 정지 시간은 지우고, 찾은 오프셋은 `keep_bias` 면 둔다.
    pub fn reset(&mut self, keep_bias: bool) {
        self.lpf = [0.0; 3];
        self.mean = [0.0; 3];
        self.var = [0.0; 3];
        self.acc_mean = 1.0;
        self.acc_var = 0.0;
        self.still_s = 0.0;
        self.warm_s = 0.0;
        if !keep_bias {
            self.bias = [0.0; 3];
        }
    }

    pub fn bias(&self) -> [f32; 3] {
        self.bias
    }

    pub fn is_still(&self) -> bool {
        self.auto_bias && self.still_s >= Self::STILL_HOLD_S
    }

    /// 지금 흔들림 (축 중 가장 큰 표준편차, dps).
    pub fn jitter(&self) -> f32 {
        self.var.iter().fold(0.0f32, |m, &v| m.max(sqrtf(v)))
    }

    /// 표본 하나. `q` = 지금 자세 (수직축을 몸체 축으로 보려고), gyro dps (사용자 보정값을 뺀 것). 손본 gyro.
    pub fn apply(&mut self, q: Quat, acc: [f32; 3], gyro: [f32; 3], dt: f32) -> [f32; 3] {
        let k = (dt / Self::LPF_TAU_S).clamp(0.0, 1.0);
        let ks = (dt / Self::STAT_TAU_S).clamp(0.0, 1.0);
        // 흔들림은 오프셋과 상관없으므로 손보기 전 값으로
        for i in 0..3 {
            let d = gyro[i] - self.mean[i];
            self.mean[i] += ks * d;
            self.var[i] += ks * (d * d - self.var[i]);
        }
        let an = norm(acc);
        let d = an - self.acc_mean;
        self.acc_mean += ks * d;
        self.acc_var += ks * (d * d - self.acc_var);
        self.warm_s += dt;
        let mut g = gyro;
        if self.auto_bias {
            for (gi, bi) in g.iter_mut().zip(self.bias) {
                *gi -= bi;
            }
        }
        for i in 0..3 {
            self.lpf[i] += k * (g[i] - self.lpf[i]);
        }
        // 세계 위 방향을 몸체 축으로
        let up = q.conj().rotate([0.0, 0.0, 1.0]);
        let vert = |v: [f32; 3]| v[0] * up[0] + v[1] * up[1] + v[2] * up[2];
        let mut hold = false;
        if self.auto_bias {
            let calm = (an - 1.0).abs() <= Self::STILL_ACC_G
                && sqrtf(self.acc_var) <= Self::STILL_ACC_STD_G
                && self.warm_s >= Self::STAT_TAU_S
                && self.jitter() <= self.still_dps;
            self.still_s = if calm { self.still_s + dt } else { 0.0 };
            if self.still_s >= Self::STILL_HOLD_S {
                // 정지: 오프셋을 따라간다 (뺀 뒤 남은 것 = 오프셋 오차)
                let kb = (dt / Self::BIAS_TAU_S).clamp(0.0, 1.0);
                for i in 0..3 {
                    self.bias[i] += kb * g[i];
                }
                hold = true;
            }
        }
        if self.deadband && vert(self.lpf).abs() < self.deadband_dps {
            hold = true;
        }
        if hold {
            let v = vert(g);
            for i in 0..3 {
                g[i] -= v * up[i];
            }
        }
        g
    }
}

impl Default for YawAid {
    fn default() -> Self {
        Self::new()
    }
}

/// 자이로 오프셋 재기: 가만히 둔 동안 평균. 흔들리면(표준편차가 문턱 넘음) 실패.
#[derive(Debug, Clone, Default)]
pub struct GyroCal {
    n: u32,
    sum: [f64; 3],
    sum_sq: [f64; 3],
}

/// 보정 결과.
#[derive(Debug, Clone, Copy, PartialEq)]
pub enum CalResult {
    /// 오프셋 (dps).
    Ok([f32; 3]),
    /// 움직였다 — 가장 큰 축의 표준편차 (dps).
    Moved(f32),
}

impl GyroCal {
    pub fn push(&mut self, gyro: [f32; 3]) {
        self.n += 1;
        for i in 0..3 {
            self.sum[i] += gyro[i] as f64;
            self.sum_sq[i] += (gyro[i] as f64) * (gyro[i] as f64);
        }
    }

    pub fn count(&self) -> u32 {
        self.n
    }

    /// `max_std` dps 보다 흔들렸으면 `Moved`.
    pub fn finish(&self, max_std: f32) -> Option<CalResult> {
        if self.n < 2 {
            return None;
        }
        let n = self.n as f64;
        let mut mean = [0.0f32; 3];
        let mut worst = 0.0f32;
        for i in 0..3 {
            let m = self.sum[i] / n;
            let var = (self.sum_sq[i] / n - m * m).max(0.0);
            mean[i] = m as f32;
            worst = worst.max(sqrtf(var as f32));
        }
        Some(if worst > max_std { CalResult::Moved(worst) } else { CalResult::Ok(mean) })
    }
}

/// yaw 흐름 (°/분): 최근 `span_s` 동안 yaw 변화의 기울기. 감은 각을 풀어서 잰다.
#[derive(Debug, Clone)]
pub struct YawDrift {
    span_s: f64,
    /// (시각 s, 풀린 yaw rad)
    hist: alloc::collections::VecDeque<(f64, f32)>,
    last: Option<f32>,
    unwrapped: f32,
}

impl YawDrift {
    pub fn new(span_s: f64) -> Self {
        Self { span_s, hist: alloc::collections::VecDeque::new(), last: None, unwrapped: 0.0 }
    }

    pub fn clear(&mut self) {
        self.hist.clear();
        self.last = None;
        self.unwrapped = 0.0;
    }

    pub fn push(&mut self, t: f64, yaw: f32) {
        if let Some(l) = self.last {
            self.unwrapped += wrap(yaw - l);
        }
        self.last = Some(yaw);
        self.hist.push_back((t, self.unwrapped));
        while self.hist.front().is_some_and(|&(t0, _)| t - t0 > self.span_s) {
            self.hist.pop_front();
        }
    }

    /// °/분. 표본이 `span_s` 의 절반보다 짧으면 None.
    pub fn deg_per_min(&self) -> Option<f32> {
        let (&(t0, y0), &(t1, y1)) = (self.hist.front()?, self.hist.back()?);
        if t1 - t0 < self.span_s / 2.0 {
            return None;
        }
        Some((y1 - y0) / D2R / ((t1 - t0) as f32) * 60.0)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn close(a: f32, b: f32, tol: f32) -> bool {
        (a - b).abs() <= tol
    }

    /// 자세 q 에서 몸체 축으로 본 가속도 (정지 = 세계 위 방향).
    fn acc_at(q: Quat) -> [f32; 3] {
        q.conj().rotate([0.0, 0.0, 1.0])
    }

    #[test]
    fn euler_roundtrip_and_tilt() {
        let q = Quat::from_euler(0.3, -0.4, 1.2);
        let (r, p, y) = q.euler();
        assert!(close(r, 0.3, 1e-5) && close(p, -0.4, 1e-5) && close(y, 1.2, 1e-5));
        let (tr, tp) = tilt(acc_at(q));
        assert!(close(tr, 0.3, 1e-5) && close(tp, -0.4, 1e-5));
        assert!(close(Quat::from_yaw(0.5).euler().2, 0.5, 1e-6));
    }

    /// 정지한 기울어진 보드: 첫 표본으로 시작하면 기울기를 그대로 유지하고 yaw 가 흐르지 않는다.
    /// 평평하다고 잘못 시작해도 roll · pitch 는 따라간다 (Mahony 는 따라가는 길에 yaw 가 몇 도 옮겨 간다 — 오차 회전이 ZYX 축과 다르다).
    #[test]
    fn still_tilted() {
        let truth = Quat::from_euler(20.0 * D2R, -10.0 * D2R, 0.0);
        let acc = acc_at(truth);
        let mut fs: [&mut dyn Filter; 2] = [&mut Complementary::new(0.98), &mut Mahony::new(1.0, 0.0)];
        for f in fs.iter_mut() {
            for (start, yaw_tol) in [(acc, 0.01), ([0.0, 0.0, 1.0], 3.0)] {
                f.reset(start);
                for _ in 0..2000 {
                    f.update(acc, [0.0; 3], 1.0 / 208.0);
                }
                let (r, p, y) = f.quat().euler();
                assert!(close(r / D2R, 20.0, 0.2), "{} roll {}", f.name(), r / D2R);
                assert!(close(p / D2R, -10.0, 0.2), "{} pitch {}", f.name(), p / D2R);
                assert!(close(y / D2R, 0.0, yaw_tol), "{} yaw {}", f.name(), y / D2R);
            }
        }
    }

    /// yaw 만 30 dps 로 3 초 → 90°.
    #[test]
    fn yaw_rate_integrates() {
        let mut fs: [&mut dyn Filter; 2] = [&mut Complementary::new(0.98), &mut Mahony::new(1.0, 0.0)];
        for f in fs.iter_mut() {
            f.reset([0.0, 0.0, 1.0]);
            for _ in 0..624 {
                f.update([0.0, 0.0, 1.0], [0.0, 0.0, 30.0], 3.0 / 624.0);
            }
            let y = f.quat().euler().2 / D2R;
            assert!(close(y, 90.0, 0.1), "{} yaw {y}", f.name());
        }
    }

    /// Mahony 의 Ki 가 roll · pitch 축 자이로 오프셋을 찾는다.
    #[test]
    fn mahony_finds_bias() {
        let mut f = Mahony::new(2.0, 0.5);
        f.reset([0.0, 0.0, 1.0]);
        for _ in 0..208 * 60 {
            f.update([0.0, 0.0, 1.0], [1.5, -0.8, 0.0], 1.0 / 208.0);
        }
        let b = f.bias();
        assert!(close(b[0], 1.5, 0.05) && close(b[1], -0.8, 0.05), "{b:?}");
        let (r, p, _) = f.quat().euler();
        assert!(close(r / D2R, 0.0, 0.1) && close(p / D2R, 0.0, 0.1));
    }

    /// 흔들리는 중(1.5 g)에는 가속도 보정을 건너뛴다.
    #[test]
    fn acc_gate_skips() {
        let mut f = Mahony::new(1.0, 0.0);
        f.reset([0.0, 0.0, 1.0]);
        f.update([0.0, 1.5, 0.0], [0.0; 3], 0.005);
        assert_eq!(f.acc_skipped(), 1);
        assert!(close(f.quat().euler().0, 0.0, 1e-6));
    }

    #[test]
    fn gyro_cal_and_drift() {
        let mut c = GyroCal::default();
        for i in 0..100 {
            let n = if i % 2 == 0 { 0.5 } else { -0.5 };
            c.push([1.0 + n, -2.0, 0.3]);
        }
        assert_eq!(c.finish(1.0), Some(CalResult::Ok([1.0, -2.0, 0.3])));
        assert!(matches!(c.finish(0.1), Some(CalResult::Moved(_))));

        let mut d = YawDrift::new(10.0);
        // 2 °/s 로 감기며 ±180° 를 넘는다
        for k in 0..=1000 {
            let t = k as f64 * 0.01;
            d.push(t, wrap((170.0 + 2.0 * t as f32) * D2R));
        }
        assert!(close(d.deg_per_min().unwrap(), 120.0, 0.5));
    }

    /// 데드밴드: 가만히 둔 보드에 오프셋 2 dps + 잡음 → 켜면 yaw 가 거의 안 흐르고, 끄면 2 dps 로 흐른다.
    /// 문턱보다 빠른 회전(30 dps)은 그대로 지나간다.
    #[test]
    fn yaw_aid_deadband() {
        let run = |db: bool, rate: f32| {
            let mut f = Mahony::new(1.0, 0.0);
            let mut a = YawAid::new();
            a.deadband = db;
            f.reset([0.0, 0.0, 1.0]);
            for k in 0..208 * 10 {
                let n = if k % 2 == 0 { 3.0 } else { -3.0 };
                let g = a.apply(f.quat(), [0.0, 0.0, 1.0], [0.0, 0.0, rate + 2.0 + n], 1.0 / 208.0);
                f.update([0.0, 0.0, 1.0], g, 1.0 / 208.0);
            }
            f.quat().euler().2 / D2R
        };
        assert!(run(true, 0.0).abs() < 0.5, "{}", run(true, 0.0));
        assert!(close(run(false, 0.0), 20.0, 1.0));
        assert!(close(wrap(run(true, 30.0) * D2R) / D2R, wrap(320.0 * D2R) / D2R, 2.0));
    }

    /// 정지 자동 보정: 오프셋이 정지 문턱보다 커도(이 보드처럼 z −6 dps, 잡음 ±4) 정지를 알아보고 오프셋을 찾는다.
    /// 찾는 동안 yaw 를 붙잡는다. 다 찾은 뒤 끄면(움직이는 중과 같은 조건) 거의 흐르지 않는다.
    #[test]
    fn yaw_aid_auto_bias() {
        let off = [0.5, -1.0, -6.0];
        let mut f = Mahony::new(1.0, 0.0);
        let mut a = YawAid::new();
        a.auto_bias = true;
        f.reset([0.0, 0.0, 1.0]);
        let step = |a: &mut YawAid, f: &mut Mahony, k: usize| {
            let n = if k % 2 == 0 { 4.0 } else { -4.0 };
            // 이 보드처럼 |a| 가 1.045 g (배율 오차)
            let g = a.apply(f.quat(), [0.0, 0.0, 1.045], [off[0], off[1], off[2] + n], 1.0 / 208.0);
            f.update([0.0, 0.0, 1.0], g, 1.0 / 208.0);
        };
        for k in 0..208 * 30 {
            step(&mut a, &mut f, k);
        }
        let b = a.bias();
        assert!(close(b[0], off[0], 0.05) && close(b[1], off[1], 0.05) && close(b[2], off[2], 0.05), "{b:?}");
        assert!(a.is_still());
        // 정지로 보기 전 2 s (통계 1 s + 유지 1 s) 동안만 흐른다: 6 dps × 2 s 남짓
        assert!((f.quat().euler().2 / D2R).abs() < 14.0, "{}", f.quat().euler().2 / D2R);
        // 배운 오프셋만 쓰고 붙잡기는 끈다 (정지 판단이 안 되는 경우와 같다)
        a.still_dps = 0.0;
        let y0 = f.quat().euler().2;
        for k in 0..208 * 10 {
            step(&mut a, &mut f, k);
        }
        assert!((wrap(f.quat().euler().2 - y0) / D2R).abs() < 1.0);
    }
}
