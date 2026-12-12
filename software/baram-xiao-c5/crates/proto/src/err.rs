//! 응답 패킷 ERR 값 (61 10절). baram-can-studio 의 표 + 이 보드의 부트 · 모듈 오류.

pub const OK: u16 = 0x0000;
pub const MEMORY: u16 = 0x0001;
pub const BOOT_WRONG_CMD: u16 = 0x000A;
pub const BOOT_FLASH_ERASE: u16 = 0x000C;
pub const BOOT_WRONG_RANGE: u16 = 0x000D;
pub const BOOT_FLASH_WRITE: u16 = 0x000E;
pub const BOOT_BUF_OVF: u16 = 0x000F;
pub const BOOT_INVALID_FW: u16 = 0x0010;
pub const BOOT_FW_CRC: u16 = 0x0011;
pub const BOOT_JUMP_TO_FW: u16 = 0x0012;
pub const BOOT_TAG_SIZE: u16 = 0x0014;
pub const BOOT_FLASH_READ: u16 = 0x0015;
pub const BOOT_NO_PENDING: u16 = 0x0016;
pub const BOOT_NO_SLOT: u16 = 0x0017;
pub const CMD_MAX_LENGTH: u16 = 0x0020;
pub const CMD_CHECKSUM: u16 = 0x0021;
/// PC 쪽에서만 쓰는 값: 응답이 시간 안에 오지 않았다.
pub const CMD_RX_TIMEOUT: u16 = 0x0022;
pub const CMD_NO_CMD: u16 = 0x0023;
pub const MOD_INDEX: u16 = 0x0050;
pub const PARAM_ID: u16 = 0x0051;
pub const PARAM_RANGE: u16 = 0x0052;
pub const PARAM_RO: u16 = 0x0053;
pub const STREAM_ID: u16 = 0x0054;
pub const STREAM_BW: u16 = 0x0055;

/// 로그에 찍을 이름.
pub const fn name(code: u16) -> &'static str {
    match code {
        OK => "OK",
        MEMORY => "ERR_MEMORY",
        BOOT_WRONG_CMD => "ERR_BOOT_WRONG_CMD",
        BOOT_FLASH_ERASE => "ERR_BOOT_FLASH_ERASE",
        BOOT_WRONG_RANGE => "ERR_BOOT_WRONG_RANGE",
        BOOT_FLASH_WRITE => "ERR_BOOT_FLASH_WRITE",
        BOOT_BUF_OVF => "ERR_BOOT_BUF_OVF",
        BOOT_INVALID_FW => "ERR_BOOT_INVALID_FW",
        BOOT_FW_CRC => "ERR_BOOT_FW_CRC",
        BOOT_JUMP_TO_FW => "ERR_BOOT_JUMP_TO_FW",
        BOOT_TAG_SIZE => "ERR_BOOT_TAG_SIZE",
        BOOT_FLASH_READ => "ERR_BOOT_FLASH_READ",
        BOOT_NO_PENDING => "ERR_BOOT_NO_PENDING",
        BOOT_NO_SLOT => "ERR_BOOT_NO_SLOT",
        CMD_MAX_LENGTH => "ERR_CMD_MAX_LENGTH",
        CMD_CHECKSUM => "ERR_CMD_CHECKSUM",
        CMD_RX_TIMEOUT => "ERR_CMD_RX_TIMEOUT",
        CMD_NO_CMD => "ERR_CMD_NO_CMD",
        MOD_INDEX => "ERR_MOD_INDEX",
        PARAM_ID => "ERR_PARAM_ID",
        PARAM_RANGE => "ERR_PARAM_RANGE",
        PARAM_RO => "ERR_PARAM_RO",
        STREAM_ID => "ERR_STREAM_ID",
        STREAM_BW => "ERR_STREAM_BW",
        _ => "ERR_UNKNOWN",
    }
}
