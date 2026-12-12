//! XIAO STM32C5 보드와 PC 가 USB CDC 1 (`XIAO-C5 DATA`) 로 주고받는 패킷 프로토콜.
//!
//! 규격: `firmware/docs/61-device-protocol.md`. 부트 명령은 `tools/cmdproto.py` 와 같다.
//! 이 크레이트는 `no_std` 이고 힙을 쓰지 않는다. 펌웨어 쪽 시험에서도 그대로 쓸 수 있어야 한다.
//! 바이트 순서는 모두 little-endian.
#![no_std]
#![forbid(unsafe_code)]

pub mod boot;
pub mod can;
pub mod cmd;
pub mod dev;
pub mod err;
pub mod packet;
pub mod param;
pub mod stream;

pub use packet::{encode, encoded_len, Packet, PacketType, ParseError, Parser, HEADER_LEN};

/// PC → 보드 DATA 최대 (61 1절). 부트로더의 FW_WRITE 만 1024 B.
pub const MAX_TX_DATA: usize = 264;
/// 보드 → PC DATA 최대 (61 1절).
pub const MAX_RX_DATA: usize = 1024;

/// payload 를 읽거나 쓸 때 길이가 모자라면 나는 오류.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CodecError {
    /// 입력 payload 가 기대보다 짧다.
    Short { need: usize, got: usize },
    /// 출력 버퍼가 작다.
    BufTooSmall { need: usize, got: usize },
    /// 값이 허용 범위를 벗어났다.
    Range,
}

pub(crate) fn need(buf: &[u8], n: usize) -> Result<(), CodecError> {
    if buf.len() < n {
        Err(CodecError::Short { need: n, got: buf.len() })
    } else {
        Ok(())
    }
}

pub(crate) fn room(buf: &[u8], n: usize) -> Result<(), CodecError> {
    if buf.len() < n {
        Err(CodecError::BufTooSmall { need: n, got: buf.len() })
    } else {
        Ok(())
    }
}

pub(crate) fn rd_u16(b: &[u8], at: usize) -> u16 {
    u16::from_le_bytes([b[at], b[at + 1]])
}

pub(crate) fn rd_u32(b: &[u8], at: usize) -> u32 {
    u32::from_le_bytes([b[at], b[at + 1], b[at + 2], b[at + 3]])
}

/// 0 으로 채운 고정 길이 ASCII 칸.
#[derive(Clone, Copy, PartialEq, Eq)]
pub struct Text<const N: usize>(pub [u8; N]);

impl<const N: usize> Text<N> {
    pub const EMPTY: Self = Self([0; N]);

    /// 길면 자른다.
    pub fn new(s: &str) -> Self {
        let mut b = [0u8; N];
        let n = s.len().min(N);
        b[..n].copy_from_slice(&s.as_bytes()[..n]);
        Self(b)
    }

    /// 첫 0 앞까지. ASCII 가 아니면 `?` 로 바꾸지 않고 그 앞까지만.
    pub fn as_str(&self) -> &str {
        let end = self.0.iter().position(|&c| c == 0).unwrap_or(N);
        match core::str::from_utf8(&self.0[..end]) {
            Ok(s) => s.trim_end(),
            Err(e) => core::str::from_utf8(&self.0[..e.valid_up_to()]).unwrap_or(""),
        }
    }

    pub(crate) fn read(b: &[u8], at: usize) -> Self {
        let mut t = [0u8; N];
        t.copy_from_slice(&b[at..at + N]);
        Self(t)
    }
}

impl<const N: usize> core::fmt::Debug for Text<N> {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        write!(f, "{:?}", self.as_str())
    }
}
