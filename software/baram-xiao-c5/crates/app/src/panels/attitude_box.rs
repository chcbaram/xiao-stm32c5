//! 3D 자세 상자 (64-2, 60 8절). egui painter 로 직접 투영한다 — GPU 설정 · 셰이더 없음.
//!
//! 순서: 꼭짓점 8 · 면 6 을 자세 q(몸체 → 세계)로 돌림 → 시점 회전 → 원근 → 뒷면 빼기 → 먼 면부터 칠하기.
//! 세계 축: Z 위. 시점은 세계 Z 둘레 방위각 · 올려본 각으로 정하고, 마우스로 돌린다.

use baram_xiao_c5_core::attitude::Quat;
use eframe::egui::{self, Color32, Pos2, Rect, Sense, Shape, Stroke};

use crate::theme;

/// XIAO 판 크기 (mm, 몸체 X · Y · Z): 폭 · 길이(USB 방향) · 두께 (두께는 보기 좋게).
const SIZE: [f32; 3] = [17.8, 21.0, 3.0];
/// USB-C 가 있는 쪽: 몸체 +Y 면 (`FACES[2]`). 보드를 USB 위로 세우면 acc_y = +1 g, 오른쪽을 위로 acc_x = +1 g,
/// 부품 면 위 acc_z = +1 g (64-2 확인 2026-12-13).
const USB_FACE: usize = 2;
/// 카메라 거리 (mm). 클수록 원근이 약하다.
const CAM_DIST: f32 = 90.0;
/// 바닥 높이 (mm, 세계 Z) · 격자 반폭 · 간격.
const FLOOR_Z: f32 = -16.0;
const GRID_HALF: f32 = 30.0;
const GRID_STEP: f32 = 10.0;
/// 몸체 축 화살표 길이 (mm).
const AXIS_LEN: f32 = 15.0;
/// 빛 방향 (세계, 위 · 앞 · 왼쪽에서).
const LIGHT: [f32; 3] = [-0.3, -0.5, 0.81];

/// 시점 (방위각 · 올려본 각 rad, 확대). 더블클릭으로 기본값.
#[derive(Clone, Copy)]
pub struct View {
    pub az: f32,
    pub el: f32,
    pub zoom: f32,
}

impl Default for View {
    fn default() -> Self {
        Self { az: 30f32.to_radians(), el: 25f32.to_radians(), zoom: 1.0 }
    }
}

/// 면: (바깥 법선 축, 부호). 꼭짓점 순서는 `corners` 에서 만든다.
const FACES: [(usize, f32); 6] = [(0, 1.0), (0, -1.0), (1, 1.0), (1, -1.0), (2, 1.0), (2, -1.0)];

/// 상자 하나를 그린다. `ghost` 는 비교 필터 (선만).
pub fn draw(ui: &mut egui::Ui, rect: Rect, q: Quat, ghost: Option<Quat>, view: &mut View, usb_label: &str) {
    let resp = ui.interact(rect, ui.scope_id().with("attitude_box"), Sense::click_and_drag());
    if resp.dragged() {
        let d = resp.drag_delta();
        view.az -= d.x * 0.01;
        view.el = (view.el + d.y * 0.01).clamp(-1.45, 1.45);
    }
    if resp.double_clicked() {
        *view = View::default();
    }
    if resp.hovered() {
        let s = ui.input(|i| i.smooth_scroll_delta.y);
        if s != 0.0 {
            view.zoom = (view.zoom * (s * 0.002).exp()).clamp(0.4, 4.0);
        }
    }

    let p = theme::pal(ui);
    let bc = theme::box_colors(ui);
    let painter = ui.painter_at(rect);
    painter.rect_filled(rect, 0.0, p.bg);
    let cam = Camera::new(rect, *view);

    // 바닥 격자
    let mut g = -GRID_HALF;
    while g <= GRID_HALF + 0.01 {
        for (a, b) in
            [([g, -GRID_HALF, FLOOR_Z], [g, GRID_HALF, FLOOR_Z]), ([-GRID_HALF, g, FLOOR_Z], [GRID_HALF, g, FLOOR_Z])]
        {
            if let (Some(a), Some(b)) = (cam.project(a), cam.project(b)) {
                painter.line_segment([a, b], Stroke::new(1.0, bc.grid));
            }
        }
        g += GRID_STEP;
    }

    // 비교 필터: 모서리 선만
    if let Some(gq) = ghost {
        let c = corners(gq);
        for (i, j) in EDGES {
            if let (Some(a), Some(b)) = (cam.project(c[i]), cam.project(c[j])) {
                painter.line_segment([a, b], Stroke::new(1.2, bc.ghost));
            }
        }
    }

    // 주 필터: 보이는 면을 먼 것부터
    let c = corners(q);
    let mut faces: Vec<(f32, usize)> = Vec::new();
    for (fi, &(ax, sg)) in FACES.iter().enumerate() {
        let n = q.rotate(unit(ax, sg));
        let idx = face_idx(ax, sg);
        let center = mean(idx.iter().map(|&k| c[k]));
        let to_cam = sub(cam.eye, center);
        if dot(n, to_cam) <= 0.0 {
            continue;
        }
        faces.push((cam.depth(center), fi));
    }
    faces.sort_by(|a, b| b.0.total_cmp(&a.0));
    for &(_, fi) in &faces {
        let (ax, sg) = FACES[fi];
        let idx = face_idx(ax, sg);
        let pts: Option<Vec<Pos2>> = idx.iter().map(|&k| cam.project(c[k])).collect();
        let Some(pts) = pts else { continue };
        let base = if ax == 2 && sg > 0.0 {
            bc.top
        } else if fi == USB_FACE {
            bc.usb
        } else {
            bc.side
        };
        let n = q.rotate(unit(ax, sg));
        let light = 0.55 + 0.45 * dot(n, norm(LIGHT)).max(0.0);
        painter.add(Shape::convex_polygon(pts.clone(), theme::shade(base, light), Stroke::new(1.0, bc.edge)));
        if fi == USB_FACE {
            let center = mean(idx.iter().map(|&k| c[k]));
            if let Some(at) = cam.project(center) {
                let font = egui::TextStyle::Small.resolve(ui.style());
                painter.text(at, egui::Align2::CENTER_CENTER, usb_label, font, bc.label);
            }
        }
        if ax == 2 && sg > 0.0 {
            // 윗면 표시: USB 반대쪽 왼쪽 모서리 가까이 작은 점 (판 방향을 한눈에)
            let mark = q.rotate([-SIZE[0] * 0.3, -SIZE[1] * 0.3, SIZE[2] / 2.0]);
            if let Some(at) = cam.project(mark) {
                painter.circle_filled(at, 3.0 * view.zoom, bc.edge);
            }
        }
    }

    // 몸체 축 화살표 (위에 겹쳐 늘 보이게)
    let o = cam.project([0.0; 3]);
    for ax in 0..3 {
        let tip = q.rotate(unit(ax, AXIS_LEN));
        if let (Some(a), Some(b)) = (o, cam.project(tip)) {
            let col: Color32 = theme::axis_color(ui, ax);
            painter.line_segment([a, b], Stroke::new(2.0, col));
            painter.circle_filled(b, 3.0, col);
            let font = egui::TextStyle::Small.resolve(ui.style());
            let lab = ["X", "Y", "Z"][ax];
            let off = (b - a).normalized() * 9.0;
            painter.text(b + off, egui::Align2::CENTER_CENTER, lab, font, col);
        }
    }
}

/// 몸체 꼭짓점 8 개를 세계로. 번호 비트: 0 = x+, 1 = y+, 2 = z+.
fn corners(q: Quat) -> [[f32; 3]; 8] {
    let h = [SIZE[0] / 2.0, SIZE[1] / 2.0, SIZE[2] / 2.0];
    let mut out = [[0.0; 3]; 8];
    for (k, o) in out.iter_mut().enumerate() {
        let v = [
            if k & 1 != 0 { h[0] } else { -h[0] },
            if k & 2 != 0 { h[1] } else { -h[1] },
            if k & 4 != 0 { h[2] } else { -h[2] },
        ];
        *o = q.rotate(v);
    }
    out
}

/// 모서리 12 개: 비트 하나만 다른 꼭짓점 쌍.
const EDGES: [(usize, usize); 12] =
    [(0, 1), (2, 3), (4, 5), (6, 7), (0, 2), (1, 3), (4, 6), (5, 7), (0, 4), (1, 5), (2, 6), (3, 7)];

/// 면의 꼭짓점 4 개 (둘레 순서).
fn face_idx(ax: usize, sg: f32) -> [usize; 4] {
    let bit = 1 << ax;
    let fixed = if sg > 0.0 { bit } else { 0 };
    let (a, b) = match ax {
        0 => (2, 4),
        1 => (1, 4),
        _ => (1, 2),
    };
    [fixed, fixed | a, fixed | a | b, fixed | b]
}

fn unit(ax: usize, s: f32) -> [f32; 3] {
    let mut v = [0.0; 3];
    v[ax] = s;
    v
}

fn dot(a: [f32; 3], b: [f32; 3]) -> f32 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}

fn sub(a: [f32; 3], b: [f32; 3]) -> [f32; 3] {
    [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
}

fn norm(v: [f32; 3]) -> [f32; 3] {
    let n = dot(v, v).sqrt();
    [v[0] / n, v[1] / n, v[2] / n]
}

fn mean(it: impl Iterator<Item = [f32; 3]>) -> [f32; 3] {
    let mut s = [0.0; 3];
    let mut n = 0.0;
    for v in it {
        s = [s[0] + v[0], s[1] + v[1], s[2] + v[2]];
        n += 1.0;
    }
    [s[0] / n, s[1] / n, s[2] / n]
}

/// 세계 → 화면. 카메라는 원점을 본다: 오른쪽 = 방위각만큼 돈 X, 위 = 올려본 각만큼 기운 Z.
struct Camera {
    right: [f32; 3],
    up: [f32; 3],
    /// 화면 안쪽 (카메라에서 원점 쪽).
    fwd: [f32; 3],
    eye: [f32; 3],
    center: Pos2,
    scale: f32,
}

impl Camera {
    fn new(rect: Rect, v: View) -> Self {
        let (sa, ca) = v.az.sin_cos();
        let (se, ce) = v.el.sin_cos();
        let right = [ca, sa, 0.0];
        // 수평 앞 방향 (화면 안쪽, 바닥 위)
        let h = [-sa, ca, 0.0];
        let fwd = [h[0] * ce, h[1] * ce, -se];
        let up = [h[0] * se, h[1] * se, ce];
        let eye = [-fwd[0] * CAM_DIST, -fwd[1] * CAM_DIST, -fwd[2] * CAM_DIST];
        // 상자 대각선(약 28 mm)이 짧은 변의 절반 남짓이 되게
        let scale = rect.width().min(rect.height()) / 46.0 * v.zoom;
        Self { right, up, fwd, eye, center: rect.center(), scale }
    }

    /// 카메라에서 앞으로 잰 깊이 (mm).
    fn depth(&self, p: [f32; 3]) -> f32 {
        dot(sub(p, self.eye), self.fwd)
    }

    fn project(&self, p: [f32; 3]) -> Option<Pos2> {
        let d = self.depth(p);
        if d < 1.0 {
            return None;
        }
        let k = CAM_DIST / d * self.scale;
        Some(Pos2::new(self.center.x + dot(p, self.right) * k, self.center.y - dot(p, self.up) * k))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// 면 꼭짓점 4 개는 모두 그 면 위에 있고, 둘레 순서다 (이웃끼리 비트 하나 차이).
    #[test]
    fn faces_are_quads_on_their_plane() {
        for &(ax, sg) in &FACES {
            let f = face_idx(ax, sg);
            for k in 0..4 {
                assert_eq!((f[k] >> ax) & 1 == 1, sg > 0.0);
                assert_eq!((f[k] ^ f[(k + 1) % 4]).count_ones(), 1);
            }
        }
    }

    /// 기본 시점: 위에서 내려다보므로 윗면이 보이고 아랫면은 안 보인다. 원점은 화면 가운데.
    #[test]
    fn camera_sees_top() {
        let rect = Rect::from_min_size(Pos2::ZERO, egui::vec2(400.0, 300.0));
        let cam = Camera::new(rect, View::default());
        assert!(dot([0.0, 0.0, 1.0], sub(cam.eye, [0.0; 3])) > 0.0);
        assert!(dot([0.0, 0.0, -1.0], sub(cam.eye, [0.0; 3])) < 0.0);
        let o = cam.project([0.0; 3]).unwrap();
        assert!((o - rect.center()).length() < 1e-3);
        // 위쪽 점은 화면에서 위(작은 y)
        assert!(cam.project([0.0, 0.0, 10.0]).unwrap().y < o.y);
    }
}
