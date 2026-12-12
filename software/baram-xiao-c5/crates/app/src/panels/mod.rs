//! 화면의 큰 패널 (60 3절). CLI 터미널(69), 모듈 패널(64): 범용 스트림 그래프 · IMU · 모듈 정보, CAN-FD 탭(66b).
//!
//! 스트림 하나 = `ModulePanel` 하나. 종류(kind)로 전용 패널을 고르고, 없으면 범용 `StreamPanel` (60 4절).

pub mod attitude_box;
pub mod can;
pub mod form;
pub mod imu;
pub mod info;
pub mod param;
pub mod stream;
pub mod terminal;

use baram_xiao_c5_proto::dev::kind;
use baram_xiao_c5_proto::stream::StreamDesc;
use eframe::egui;

use crate::i18n::Tr;
use stream::{Action, StreamPanel};

/// 스트림 하나의 화면. 데이터는 늘 범용 그래프(`StreamPanel`)를 거치고, 전용 패널은 그리는 방법만 더한다.
pub trait ModulePanel {
    fn graph(&self) -> &StreamPanel;
    fn graph_mut(&mut self) -> &mut StreamPanel;
    /// 설명이 바뀌었다 (켜기 직전에 다시 읽음).
    fn set_desc(&mut self, desc: StreamDesc) {
        self.graph_mut().set_desc(desc);
    }
    /// STREAM 패킷 DATA 하나.
    fn feed(&mut self, data: &[u8]) -> Result<(), String> {
        self.graph_mut().feed(data)
    }
    /// `board(ui, vertical)` 은 보드 파라미터 칸을 그린다 — 전용 패널은 조작 칸 안에 (vertical), 범용은 맨 위 한 줄.
    fn ui(&mut self, ui: &mut egui::Ui, t: &Tr, online: bool, board: &mut Board) -> Option<Action>;
}

/// 보드 파라미터 칸을 그리는 함수 (`ui`, 세로 표인가).
pub type Board<'a> = dyn FnMut(&mut egui::Ui, bool) + 'a;

impl ModulePanel for StreamPanel {
    fn graph(&self) -> &StreamPanel {
        self
    }

    fn graph_mut(&mut self) -> &mut StreamPanel {
        self
    }

    fn ui(&mut self, ui: &mut egui::Ui, t: &Tr, online: bool, board: &mut Board) -> Option<Action> {
        board(ui, false);
        StreamPanel::ui(self, ui, t, online)
    }
}

/// 등록표: 모듈 종류 → 패널. 전용 패널이 없는 종류는 범용 그래프.
pub fn make(mod_kind: u16, desc: StreamDesc, title: String) -> Box<dyn ModulePanel> {
    let g = StreamPanel::new(desc, title);
    match mod_kind {
        kind::IMU if imu::ImuPanel::fits(&desc) => Box::new(imu::ImuPanel::new(g)),
        _ => Box::new(g),
    }
}
