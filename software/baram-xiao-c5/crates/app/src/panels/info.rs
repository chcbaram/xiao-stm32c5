//! 모듈 정보 탭 (64-2): 스트림이 없는 모듈(SYSTEM · LED · BUTTON …). `MOD_LIST` 항목을 그대로 보인다.
//! 65 의 파라미터 · 이벤트가 들어올 자리.

use baram_xiao_c5_proto::dev::{self, kind, ModEntry};
use eframe::egui::{self, RichText};

use crate::i18n::Tr;
use crate::theme::{self, Tone};

pub fn ui(ui: &mut egui::Ui, t: &Tr, m: &ModEntry) {
    ui.add_space(4.0);
    egui::Grid::new(("mod_info", m.idx)).num_columns(2).spacing([0.0, 2.0]).show(ui, |ui| {
        let row = |ui: &mut egui::Ui, name: &str, v: RichText| {
            theme::field(ui, name);
            ui.label(v);
            ui.end_row();
        };
        row(ui, t.f_name, theme::text(ui, m.name.as_str(), Tone::Head));
        row(ui, t.f_kind, RichText::new(format!("{} (0x{:04X})  v{}", kind::name(m.kind), m.kind, m.ver)));
        row(ui, t.f_inst, RichText::new(format!("{}  #{}", m.inst, m.idx)));
        let pins: Vec<String> = m.pins.iter().filter(|&&p| p != dev::NO_PIN).map(|p| format!("D{p}")).collect();
        let pins = if pins.is_empty() { "-".to_string() } else { pins.join(" ") };
        row(ui, t.f_pins, RichText::new(pins));
        let mut fl = Vec::new();
        for (bit, name) in [
            (dev::M_ENABLED, "ENABLED"),
            (dev::M_HAS_STREAM, "STREAM"),
            (dev::M_HAS_PARAM, "PARAM"),
            (dev::M_HAS_EVENT, "EVENT"),
            (dev::M_HAS_CMD, "CMD"),
        ] {
            if m.flags & bit != 0 {
                fl.push(name);
            }
        }
        row(ui, t.f_flags, RichText::new(format!("0x{:02X}  {}", m.flags, fl.join(" "))));
    });
    ui.add_space(8.0);
    ui.label(theme::text(ui, t.mod_info_hint, Tone::Dim));
}
