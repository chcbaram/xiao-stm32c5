//! 개발용 화면 캡처. 앱이 자기 화면을 PNG 로 저장하고 끝난다 (60 10절).
//! OS 화면 녹화 권한이 필요 없어서, 화면을 고친 뒤 결과를 Claude 가 직접 볼 때 쓴다.
//!
//! ```text
//! BARAM_XIAO_C5_SCREENSHOT=/tmp/shot.png cargo run -p baram-xiao-c5
//! BARAM_XIAO_C5_SCREENSHOT=/tmp/light.png BARAM_XIAO_C5_SCREENSHOT_THEME=light cargo run -p baram-xiao-c5
//! ```
//!
//! | 변수 | 뜻 |
//! |---|---|
//! | `BARAM_XIAO_C5_SCREENSHOT` | 저장할 PNG 경로. 이것이 있어야 캡처 모드 |
//! | `BARAM_XIAO_C5_SCREENSHOT_THEME` | 테마 (dark · light). 저장된 설정은 바꾸지 않는다 |
//! | `BARAM_XIAO_C5_SCREENSHOT_LANG` | 화면 언어 (en · ko) |
//! | `BARAM_XIAO_C5_SCREENSHOT_SIZE` | 창 크기 `가로x세로` (기본 1200x760) |
//! | `BARAM_XIAO_C5_SCREENSHOT_MENU` | 펼쳐 둘 메뉴 (File · Device · View · Help), `About` 이면 정보 창 |
//! | `BARAM_XIAO_C5_SCREENSHOT_CONNECT` | `virtual` 이면 가상 장치에, `board` 면 찾은 첫 보드에 붙여 찍는다 |
//! | `BARAM_XIAO_C5_SCREENSHOT_WAIT` | 찍기 전에 기다리는 초 (기본 1.5) |
//! | `BARAM_XIAO_C5_SCREENSHOT_TAB` | 아래 패널 탭 (terminal · log) |
//! | `BARAM_XIAO_C5_SCREENSHOT_TYPE` | CLI 포트가 열리면 터미널에 칠 글자. `;` 는 Enter (예: `help;imu info;`) |
//! | `BARAM_XIAO_C5_SCREENSHOT_STREAM` | `1` 이면 연결 뒤 스트림을 모두 켠다 (64) |
//! | `BARAM_XIAO_C5_SCREENSHOT_OPEN` | 연결 뒤 열어 둘 모듈 탭 이름 (예: `LED`, 64-2) |
//! | `BARAM_XIAO_C5_SCREENSHOT_BOTTOM` | `0` 이면 아래 패널(터미널 · 로그)을 숨긴다 (64-2, 모듈 패널을 크게) |
//! | `BARAM_XIAO_C5_SCREENSHOT_CAN` | `1` 이면 연결 뒤 CAN 버스를 열고 송신 줄을 보낸다 — 주기가 있는 줄은 보드 주기 송신, 없는 줄은 한 번 (66b). `loopback` 이면 내부 루프백으로 |
//!
//! 캡처 모드에서는 설정을 저장하지 않는다.
//! 출처: baram-can-studio `crates/app/src/dev.rs` 의 틀 (변수는 이 앱에 필요한 것만).

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

use eframe::egui;

const PREFIX: &str = "BARAM_XIAO_C5_SCREENSHOT";
/// 창이 뜨고 글꼴 · 배치가 자리 잡을 때까지 기다리는 시간.
const SETTLE: Duration = Duration::from_millis(1500);
/// 이 안에 저장이 안 되면 그냥 끝낸다 (창이 안 닫히는 일 방지).
const GIVE_UP: Duration = Duration::from_secs(10);

pub struct Shot {
    path: String,
    pub theme: Option<String>,
    pub lang: Option<String>,
    pub menu: Option<String>,
    pub connect: Option<String>,
    pub tab: Option<String>,
    /// 터미널에 칠 바이트 (CLI 가 열리면 한 번).
    pub typing: Option<Vec<u8>>,
    /// 연결 뒤 스트림을 모두 켠다.
    pub stream: bool,
    /// 연결 뒤 열 모듈 탭.
    pub open: Option<String>,
    /// 아래 패널을 보인다 (기본 true).
    pub bottom: bool,
    /// 연결 뒤 CAN 버스를 열고 보낸다: Some(루프백인가).
    pub can: Option<bool>,
    wait: Duration,
    size: Option<[f32; 2]>,
    start: Instant,
    requested: bool,
    done: Arc<AtomicBool>,
}

impl Shot {
    pub fn from_env() -> Option<Self> {
        let path = std::env::var(PREFIX).ok().filter(|p| !p.is_empty())?;
        let var = |k: &str| std::env::var(format!("{PREFIX}_{k}")).ok().filter(|v| !v.is_empty());
        Some(Self {
            path,
            theme: var("THEME"),
            lang: var("LANG"),
            menu: var("MENU"),
            connect: var("CONNECT"),
            tab: var("TAB"),
            typing: var("TYPE").map(|t| t.replace(';', "\r").into_bytes()),
            stream: var("STREAM").is_some_and(|v| v == "1"),
            open: var("OPEN"),
            bottom: var("BOTTOM").is_none_or(|v| v != "0"),
            can: var("CAN").map(|v| v == "loopback"),
            wait: var("WAIT")
                .and_then(|v| v.parse::<f64>().ok())
                .map_or(SETTLE, |s| Duration::from_secs_f64(s.clamp(0.5, 60.0))),
            size: var("SIZE").and_then(|v| {
                let (w, h) = v.split_once('x')?;
                Some([w.trim().parse().ok()?, h.trim().parse().ok()?])
            }),
            start: Instant::now(),
            requested: false,
            done: Arc::new(AtomicBool::new(false)),
        })
    }

    /// 매 프레임 부른다. 때가 되면 캡처를 요청하고, 저장이 끝나면 창을 닫는다.
    pub fn tick(&mut self, ctx: &egui::Context) {
        if self.done.load(Ordering::SeqCst) || self.start.elapsed() > self.wait + GIVE_UP {
            ctx.send_viewport_cmd(egui::ViewportCommand::Close);
            return;
        }
        // eframe 는 저장된 창 크기를 불러온 뒤 띄우므로, 뜬 다음 크기를 바꾼다.
        if let Some([w, h]) = self.size.take() {
            ctx.send_viewport_cmd(egui::ViewportCommand::InnerSize(egui::vec2(w, h)));
        }
        if !self.requested && self.start.elapsed() >= self.wait {
            self.requested = true;
            let (path, done, c2) = (self.path.clone(), self.done.clone(), ctx.clone());
            ctx.request_screenshot(move |img| {
                match save_png(&path, &img) {
                    Ok(()) => eprintln!("screenshot: {path} ({}x{})", img.size[0], img.size[1]),
                    Err(e) => eprintln!("screenshot: {path}: {e}"),
                }
                done.store(true, Ordering::SeqCst);
                c2.request_repaint();
            });
        }
        ctx.request_repaint_after(Duration::from_millis(50));
    }
}

fn save_png(path: &str, img: &egui::ColorImage) -> Result<(), String> {
    let [w, h] = img.size;
    let rgba: Vec<u8> = img.pixels.iter().flat_map(|c| c.to_array()).collect();
    let file = std::fs::File::create(path).map_err(|e| e.to_string())?;
    let mut enc = png::Encoder::new(std::io::BufWriter::new(file), w as u32, h as u32);
    enc.set_color(png::ColorType::Rgba);
    enc.set_depth(png::BitDepth::Eight);
    let mut wr = enc.write_header().map_err(|e| e.to_string())?;
    wr.write_image_data(&rgba).map_err(|e| e.to_string())
}
