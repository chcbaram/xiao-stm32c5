//! 조작 칸의 한 줄: 이름(· 단위)은 왼쪽, 칸은 오른쪽 끝 (사용자 지적 2026-12-13: "정렬되게, 박스는 우측 정렬").
//!
//! - 칸 폭은 모두 [`field_w`] 로 같다. 콤보 상자 · 슬라이더 + 숫자 칸의 왼쪽 · 오른쪽 끝이 줄마다 맞는다.
//! - 단위는 칸 밖 오른쪽이 아니라 이름 쪽에 둔다. 그래야 오른쪽 끝이 한 줄로 선다.

use eframe::egui::{self, Align, Layout};

use crate::theme::{self, Tone};

/// 칸 폭.
pub fn field_w(ui: &egui::Ui) -> f32 {
    170.0 * theme::zoom(ui)
}

/// 칸 오른쪽 여백.
pub fn margin(ui: &egui::Ui) -> f32 {
    12.0 * theme::zoom(ui)
}

/// 이름 칸은 `label` 이 그리고, 칸은 `add` 가 오른쪽 끝 `field_w` 안에 왼쪽부터 그린다.
pub fn row<R>(ui: &mut egui::Ui, label: impl FnOnce(&mut egui::Ui), add: impl FnOnce(&mut egui::Ui) -> R) -> R {
    let w = field_w(ui);
    let h = ui.spacing().interact_size.y;
    ui.horizontal(|ui| {
        label(ui);
        ui.with_layout(Layout::right_to_left(Align::Center), |ui| {
            // 오른쪽 여백: 스크롤 막대에 붙지 않게 (사용자 요청 2026-12-13)
            ui.add_space(margin(ui));
            ui.allocate_ui_with_layout(egui::vec2(w, h), Layout::left_to_right(Align::Center), add).inner
        })
        .inner
    })
    .inner
}

/// 흐린 이름 + (있으면) 단위.
pub fn name(ui: &mut egui::Ui, name: &str, unit: &str) -> egui::Response {
    let r = ui.label(theme::text(ui, name, Tone::Dim));
    if !unit.is_empty() {
        ui.label(theme::text(ui, unit, Tone::Dim));
    }
    r
}

/// 칸 폭에 맞춘 슬라이더 + 숫자 칸.
pub fn slider(ui: &mut egui::Ui, s: egui::Slider<'_>) -> egui::Response {
    let num_w = theme::text_width(ui, "0.0000") + ui.spacing().button_padding.x * 2.0;
    ui.spacing_mut().interact_size.x = num_w;
    ui.spacing_mut().slider_width = (field_w(ui) - num_w - ui.spacing().item_spacing.x).max(20.0);
    ui.add(s)
}
