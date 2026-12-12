//! baram-xiao-c5 — XIAO STM32C5 보드 시험 GUI (60-gui-architecture.md).

// Windows 릴리스: 두 번 눌러 열 때 콘솔 창이 같이 뜨지 않게
#![cfg_attr(all(windows, not(debug_assertions)), windows_subsystem = "windows")]

mod app;
mod backend;
mod dev;
mod i18n;
mod panels;
mod theme;

fn main() -> eframe::Result {
    let options = eframe::NativeOptions {
        viewport: eframe::egui::ViewportBuilder::default()
            .with_title(concat!("baram-xiao-c5 v", env!("CARGO_PKG_VERSION")))
            .with_inner_size([1200.0, 760.0])
            .with_min_inner_size([800.0, 500.0]),
        // 개발용 캡처 때 바꾼 창 크기를 저장하지 않는다
        persist_window: std::env::var_os("BARAM_XIAO_C5_SCREENSHOT").is_none(),
        ..Default::default()
    };
    eframe::run_native("baram-xiao-c5", options, Box::new(|cc| Ok(Box::new(app::App::new(cc)))))
}
