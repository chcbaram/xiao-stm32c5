//! 명령 번호 (61 3절). 이 보드와 `baram-xiao-c5` 사이에서만 쓴다.

// 부트 · 업데이트 — tools/cmdproto.py (FRDM cmdproto.py) 와 같은 번호
pub const INFO: u16 = 0x0000;
pub const VERSION: u16 = 0x0001;
pub const FW_BEGIN: u16 = 0x0002;
pub const FW_ERASE: u16 = 0x0003;
pub const FW_WRITE: u16 = 0x0004;
pub const FW_READ: u16 = 0x0005;
pub const FW_END: u16 = 0x0006;
pub const FW_VERIFY: u16 = 0x0007;
pub const FW_UPDATE: u16 = 0x0008;
pub const FW_JUMP: u16 = 0x0009;
pub const RESET: u16 = 0x0021;

// 장치 공통 (61 4~8절)
pub const DEV_INFO: u16 = 0x0100;
pub const MOD_LIST: u16 = 0x0101;
pub const STREAM_DESC: u16 = 0x0110;
pub const STREAM_START: u16 = 0x0111;
pub const STREAM_STOP: u16 = 0x0112;
pub const PARAM_DESC: u16 = 0x0120;
pub const PARAM_GET: u16 = 0x0121;
pub const PARAM_SET: u16 = 0x0122;
/// TYPE=EVENT 로 온다.
pub const MOD_EVENT: u16 = 0x0130;
pub const MOD_CMD: u16 = 0x0200;
// CAN (0x0300 대역) 은 `can` 모듈

/// 로그에 찍을 이름.
pub const fn name(cmd: u16) -> &'static str {
    match cmd {
        INFO => "INFO",
        VERSION => "VERSION",
        FW_BEGIN => "FW_BEGIN",
        FW_ERASE => "FW_ERASE",
        FW_WRITE => "FW_WRITE",
        FW_READ => "FW_READ",
        FW_END => "FW_END",
        FW_VERIFY => "FW_VERIFY",
        FW_UPDATE => "FW_UPDATE",
        FW_JUMP => "FW_JUMP",
        RESET => "RESET",
        DEV_INFO => "DEV_INFO",
        MOD_LIST => "MOD_LIST",
        STREAM_DESC => "STREAM_DESC",
        STREAM_START => "STREAM_START",
        STREAM_STOP => "STREAM_STOP",
        PARAM_DESC => "PARAM_DESC",
        PARAM_GET => "PARAM_GET",
        PARAM_SET => "PARAM_SET",
        MOD_EVENT => "MOD_EVENT",
        MOD_CMD => "MOD_CMD",
        _ => crate::can::name(cmd),
    }
}
