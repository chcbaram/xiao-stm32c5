//! 보드 파라미터 칸 (61 6절, 65-1). 설명(`PARAM_DESC`)만 보고 그린다. 전용 패널(IMU)은 오른쪽 조작 칸 맨 아래
//! 접힌 "보드 설정" 안에 이름 왼쪽 · 칸 오른쪽 끝 ([`super::form`]), 범용 그래프 · 모듈 정보 탭은 맨 위 한 줄로
//! (사용자 지적 2026-12-13: 설정은 조작 칸에 → 자주 안 바꾸니 맨 아래 → 정렬).
//!
//! - `ENUM` 은 고르기 상자(선택지 + 단위), `BOOL` 은 켜기 상자, `INT` · `FLOAT` 는 숫자 칸(범위 · 간격),
//!   `ACTION` 은 버튼, `TEXT` 는 글자. 읽기 전용(`RO`)이거나 끊겼으면 누를 수 없다.
//! - 바꾸면 화면 값을 먼저 바꾸고 `PARAM_SET` 을 보낸다. 보드가 돌려준 값으로 다시 맞춘다 (`Event::Param`).

use baram_xiao_c5_proto::param::{ParamType, ParamValue, P_RO};
use eframe::egui;

use super::form;
use crate::backend::Param;
use crate::i18n::Tr;
use crate::theme::{self, Tone};

/// 모듈 `mod_idx` 의 파라미터. `vertical` 이면 한 줄에 하나, 칸은 오른쪽 끝 (전용 패널의 조작 칸 안), 아니면 한 줄.
/// 바꾼 것이 있으면 (번호, 새 값).
pub fn show(
    ui: &mut egui::Ui,
    t: &Tr,
    params: &mut [Param],
    mod_idx: u8,
    online: bool,
    vertical: bool,
) -> Option<(u16, ParamValue)> {
    let mut out = None;
    let mine = params.iter_mut().filter(|p| p.desc.mod_idx == mod_idx);
    if vertical {
        for p in mine {
            let name = p.desc.name;
            let v = form::row(
                ui,
                |ui| {
                    ui.label(theme::text(ui, name.as_str(), Tone::Dim)).on_hover_text(t.param_tip);
                },
                |ui| edit(ui, p, online, Some(form::field_w(ui))),
            );
            if let Some(v) = v {
                out = Some((p.desc.id, v));
            }
        }
    } else {
        ui.horizontal_wrapped(|ui| {
            for p in mine {
                ui.label(theme::text(ui, p.desc.name.as_str(), Tone::Dim)).on_hover_text(t.param_tip);
                if let Some(v) = edit(ui, p, online, None) {
                    out = Some((p.desc.id, v));
                }
                ui.add_space(8.0);
            }
        });
    }
    out
}

/// 칸 하나. `width` 가 있으면 고르기 상자를 그 폭으로. 바꿨으면 새 값.
fn edit(ui: &mut egui::Ui, p: &mut Param, online: bool, width: Option<f32>) -> Option<ParamValue> {
    let d = p.desc;
    let unit = d.unit.as_str();
    let on = online && !d.has(P_RO) && p.value.is_some();
    let Some(v) = p.value.as_mut() else {
        ui.label(theme::text(ui, "-", Tone::Dim));
        return None;
    };
    let changed = ui
        .add_enabled_ui(on, |ui| match d.ptype {
            ParamType::Enum => {
                let labels: Vec<&str> = d.labels().collect();
                let mut i = v.as_int();
                let shown = |i: i32| match labels.get(i as usize) {
                    Some(l) if unit.is_empty() => l.to_string(),
                    Some(l) => format!("{l} {unit}"),
                    None => format!("? ({i})"),
                };
                let mut ch = false;
                let mut cb = egui::ComboBox::from_id_salt(("param", d.id)).selected_text(shown(i));
                if let Some(w) = width {
                    cb = cb.width(w);
                }
                cb.show_ui(ui, |ui| {
                    for k in 0..labels.len() as i32 {
                        ch |= ui.selectable_value(&mut i, k, shown(k)).changed();
                    }
                });
                *v = ParamValue::int(i);
                ch
            }
            ParamType::Bool => {
                let mut b = v.as_int() != 0;
                let ch = ui.checkbox(&mut b, "").changed();
                *v = ParamValue::int(b as i32);
                ch
            }
            ParamType::Int => {
                let mut i = v.as_int();
                let r = d.min as i32..=d.max as i32;
                let ch = ui.add(egui::DragValue::new(&mut i).range(r).suffix(format!(" {unit}"))).changed();
                *v = ParamValue::int(i);
                ch
            }
            ParamType::Float => {
                let mut f = v.as_float();
                let mut w = egui::DragValue::new(&mut f).range(d.min..=d.max).suffix(format!(" {unit}"));
                if d.step > 0.0 {
                    w = w.speed(d.step);
                }
                let ch = ui.add(w).changed();
                *v = ParamValue::float(f);
                ch
            }
            ParamType::Action => ui.button(d.name.as_str()).clicked(),
            ParamType::Text => false,
        })
        .inner;
    changed.then_some(*v)
}
