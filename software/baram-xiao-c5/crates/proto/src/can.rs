//! CAN 명령 번호 (61 3절, 66b).
//!
//! 페이로드는 baram-can-studio 판 2 와 같다. 번호만 이 보드의 `0x0300` 대역으로 옮겼다:
//! `0x0300 + (baram-can-studio 번호 − 0x0110)`. 페이로드를 풀고 만드는 것은 앱이
//! `baram-can-proto` 크레이트로 한다 (이 크레이트는 의존성을 두지 않는다).

pub const OPEN: u16 = 0x0300;
pub const CLOSE: u16 = 0x0301;
/// 응답 = 보냈다. 판 1 수신(RX2 가 꺼짐)이면 받은 프레임도 이 번호로 (TYPE=CAN).
pub const DATA: u16 = 0x0302;
/// 버스 상태 16 B. 요청 응답 · TYPE=EVENT 같은 형식.
pub const ERR_INFO: u16 = 0x0303;
pub const SET_FILTER: u16 = 0x0304;
pub const GET_FILTER: u16 = 0x0305;
/// 받은 프레임 레코드 묶음 (TYPE=CAN, RX2).
pub const RX: u16 = 0x0311;
/// 1 초마다 센 수 (TYPE=EVENT, RX2).
pub const STAT: u16 = 0x0312;
pub const PERIODIC_SET: u16 = 0x0313;
pub const PERIODIC_STOP: u16 = 0x0314;
/// 슬롯 상태. 요청 응답 · TYPE=EVENT (슬롯이 스스로 멈추면).
pub const PERIODIC_STAT: u16 = 0x0315;
pub const TIMING_SET: u16 = 0x0316;
pub const TIMING_GET: u16 = 0x0317;
pub const TIMING_CONST: u16 = 0x0318;

/// baram-can-studio 의 CAN 대역 시작 (`CAN_OPEN`).
pub const STUDIO_BASE: u16 = 0x0110;
pub const BASE: u16 = OPEN;

/// 이 대역의 CAN 명령인가.
pub const fn is_can(c: u16) -> bool {
    matches!(c, OPEN..=GET_FILTER | RX..=TIMING_CONST)
}

/// baram-can-studio 번호 → 이 보드 번호. CAN 명령이 아니면 None (`DEV_INFO` 0x0120 도).
pub const fn from_studio(c: u16) -> Option<u16> {
    if c < STUDIO_BASE {
        return None;
    }
    let n = c - STUDIO_BASE + BASE;
    if is_can(n) {
        Some(n)
    } else {
        None
    }
}

/// 이 보드 번호 → baram-can-studio 번호.
pub const fn to_studio(c: u16) -> Option<u16> {
    if is_can(c) {
        Some(c - BASE + STUDIO_BASE)
    } else {
        None
    }
}

/// 로그에 찍을 이름.
pub const fn name(c: u16) -> &'static str {
    match c {
        OPEN => "CAN_OPEN",
        CLOSE => "CAN_CLOSE",
        DATA => "CAN_DATA",
        ERR_INFO => "CAN_ERR_INFO",
        SET_FILTER => "CAN_SET_FILTER",
        GET_FILTER => "CAN_GET_FILTER",
        RX => "CAN_RX",
        STAT => "CAN_STAT",
        PERIODIC_SET => "CAN_PERIODIC_SET",
        PERIODIC_STOP => "CAN_PERIODIC_STOP",
        PERIODIC_STAT => "CAN_PERIODIC_STAT",
        TIMING_SET => "CAN_TIMING_SET",
        TIMING_GET => "CAN_TIMING_GET",
        TIMING_CONST => "CAN_TIMING_CONST",
        _ => "?",
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn studio_numbers() {
        // baram-can-studio crates/proto/src/cmd.rs 의 값
        assert_eq!(from_studio(0x0110), Some(OPEN));
        assert_eq!(from_studio(0x0112), Some(DATA));
        assert_eq!(from_studio(0x0115), Some(GET_FILTER));
        assert_eq!(from_studio(0x0120), None); // DEV_INFO
        assert_eq!(from_studio(0x0121), Some(RX));
        assert_eq!(from_studio(0x0128), Some(TIMING_CONST));
        assert_eq!(from_studio(0x0129), None);
        assert_eq!(from_studio(0x0100), None);
        for c in 0x0300..0x0320 {
            assert_eq!(to_studio(c).and_then(from_studio), if is_can(c) { Some(c) } else { None });
        }
        assert_eq!(name(STAT), "CAN_STAT");
    }
}
