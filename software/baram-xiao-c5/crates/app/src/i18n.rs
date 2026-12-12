//! 화면 문구 (영어 · 한국어). baram-can-studio `i18n.rs` 와 같은 방식.
//!
//! - 문구 하나 = `Tr` 의 필드 하나. `EN` · `KO` 둘 다 채워야 컴파일된다 (빠진 번역이 없게).
//! - 단위 · 상태 글자(APP · BOOT · ONLINE · OFFLINE …)와 프로토콜 이름(DEV_INFO · CDC)은 두 언어 모두 영문.
//! - 로그 문구는 영문 (검색 · 이슈에 붙여 넣기 좋게).

/// (설정에 저장하는 코드, 메뉴에 보이는 이름 — 그 언어로)
pub const LANGS: [(&str, &str); 2] = [("en", "English"), ("ko", "한국어")];

impl Tr {
    /// 테마 이름 (`theme::Palette::name` → 화면 글자).
    pub fn theme_label(&self, name: &str) -> &'static str {
        if name == "light" {
            self.theme_light
        } else {
            self.theme_dark
        }
    }
}

pub fn tr(code: &str) -> &'static Tr {
    match code {
        "ko" => &KO,
        _ => &EN,
    }
}

pub struct Tr {
    // 메뉴 막대
    pub m_file: &'static str,
    pub m_device: &'static str,
    pub m_view: &'static str,
    pub m_help: &'static str,
    // File
    pub clear_log: &'static str,
    pub quit: &'static str,
    // Device
    pub scan: &'static str,
    pub connect: &'static str,
    pub disconnect: &'static str,
    pub auto_reconnect: &'static str,
    pub auto_reconnect_tip: &'static str,
    // View
    pub theme_dark: &'static str,
    pub theme_light: &'static str,
    pub font_size: &'static str,
    pub bottom_panel: &'static str,
    pub language: &'static str,
    // Help
    pub about: &'static str,
    pub about_title: &'static str,
    pub tagline: &'static str,
    pub font_credit: &'static str,
    pub close_btn: &'static str,
    // 구역 · 항목
    pub s_device: &'static str,
    pub s_modules: &'static str,
    pub s_panels: &'static str,
    pub s_log: &'static str,
    pub s_terminal: &'static str,
    pub hide_panel_tip: &'static str,
    pub f_state: &'static str,
    pub f_port: &'static str,
    pub f_cli: &'static str,
    pub f_serial: &'static str,
    pub f_mode: &'static str,
    pub f_name: &'static str,
    pub f_version: &'static str,
    pub f_image: &'static str,
    pub f_proto: &'static str,
    pub no_device: &'static str,
    pub no_ports: &'static str,
    pub cli_not_open: &'static str,
    pub cli_fail: &'static str,
    pub term_tip: &'static str,
    pub dev_info_none: &'static str,
    pub modules_none: &'static str,
    pub panels_hint: &'static str,
    pub clear: &'static str,
    pub virtual_desc: &'static str,
}

pub static EN: Tr = Tr {
    m_file: "File",
    m_device: "Device",
    m_view: "View",
    m_help: "Help",
    clear_log: "Clear log",
    quit: "Quit",
    scan: "Scan devices",
    connect: "Connect",
    disconnect: "Disconnect",
    auto_reconnect: "Auto reconnect",
    auto_reconnect_tip: "Reconnect every second when the board resets or is replugged",
    theme_dark: "Dark",
    theme_light: "Light",
    font_size: "Font size",
    bottom_panel: "Terminal · log panel",
    language: "Language",
    about: "About",
    about_title: "About baram-xiao-c5",
    tagline: "Test GUI for the XIAO STM32C5 board",
    font_credit: "Font: D2Coding (NAVER, SIL OFL 1.1), subset",
    close_btn: "Close",
    s_device: "Device",
    s_modules: "Modules",
    s_panels: "Panels",
    s_log: "Log",
    s_terminal: "Terminal",
    hide_panel_tip: "Hide panel (View menu to show again)",
    f_state: "State",
    f_port: "Data",
    f_cli: "CLI",
    f_serial: "Serial",
    f_mode: "Mode",
    f_name: "Name",
    f_version: "Version",
    f_image: "Image",
    f_proto: "Proto",
    no_device: "No device selected",
    no_ports: "No board found. Plug in the XIAO STM32C5 or use the virtual device.",
    cli_not_open: "not open",
    cli_fail: "can't open the CLI port — another program (baram-term?) may hold it. Reconnect after closing it",
    term_tip: "Click and type. Keys go to the board. Cmd+C copy selection, Cmd+V paste, wheel · PgUp/PgDn scroll",
    dev_info_none: "no DEV_INFO yet (firmware dev module: roadmap 63)",
    modules_none: "The board does not list modules yet (roadmap 63).",
    panels_hint: "Module panels (IMU graph, 3D box …) open here — roadmap 64.",
    clear: "Clear",
    virtual_desc: "virtual board (no hardware)",
};

pub static KO: Tr = Tr {
    m_file: "파일",
    m_device: "장치",
    m_view: "보기",
    m_help: "도움말",
    clear_log: "로그 지우기",
    quit: "끝내기",
    scan: "장치 찾기",
    connect: "연결",
    disconnect: "연결 끊기",
    auto_reconnect: "자동 다시 연결",
    auto_reconnect_tip: "보드가 리셋되거나 다시 꽂히면 1 초마다 다시 붙는다",
    theme_dark: "어둡게",
    theme_light: "밝게",
    font_size: "글자 크기",
    bottom_panel: "터미널 · 로그 패널",
    language: "Language",
    about: "정보",
    about_title: "baram-xiao-c5 정보",
    tagline: "XIAO STM32C5 보드 시험 GUI",
    font_credit: "글꼴: D2Coding (NAVER, SIL OFL 1.1) 줄인 판",
    close_btn: "닫기",
    s_device: "장치",
    s_modules: "모듈",
    s_panels: "패널",
    s_log: "로그",
    s_terminal: "터미널",
    hide_panel_tip: "패널 숨기기 (보기 메뉴에서 다시 켠다)",
    f_state: "상태",
    f_port: "데이터",
    f_cli: "CLI",
    f_serial: "일련번호",
    f_mode: "모드",
    f_name: "이름",
    f_version: "판",
    f_image: "이미지",
    f_proto: "규격",
    no_device: "고른 장치가 없다",
    no_ports: "보드를 찾지 못했다. XIAO STM32C5 를 꽂거나 가상 장치를 쓴다.",
    cli_not_open: "열지 않음",
    cli_fail: "CLI 포트를 열지 못했다 — 다른 프로그램(baram-term 등)이 쥐고 있을 수 있다. 닫고 다시 연결",
    term_tip: "눌러서 입력. 키는 보드로 간다. Cmd+C 선택 복사, Cmd+V 붙여넣기, 휠 · PgUp/PgDn 스크롤",
    dev_info_none: "아직 DEV_INFO 없음 (펌웨어 dev 모듈: 로드맵 63)",
    modules_none: "보드가 아직 모듈 목록을 주지 않는다 (로드맵 63).",
    panels_hint: "모듈 패널(IMU 그래프 · 3D 상자 …)이 여기에 열린다 — 로드맵 64.",
    clear: "지우기",
    virtual_desc: "가상 보드 (하드웨어 없음)",
};
