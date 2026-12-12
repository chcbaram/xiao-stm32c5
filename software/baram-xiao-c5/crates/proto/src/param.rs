//! 파라미터 — `PARAM_DESC` · `PARAM_GET` · `PARAM_SET` (61 6절, 65).
//!
//! 번호(`id`)는 보드 전체에서 0 부터 `DEV_INFO.param_count − 1`. 어느 모듈 것인지는 설명의 `mod_idx`.
//! 값은 8 B: `BOOL` · `INT` · `ENUM`(선택지 번호)은 `i32`, `FLOAT` 는 `f32`, 뒤 4 B 는 0.

use crate::{need, rd_u16, room, CodecError, Text};

/// 값의 형.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ParamType {
    Bool,
    Int,
    Float,
    Enum,
    Action,
    Text,
}

impl ParamType {
    pub const fn from_u8(v: u8) -> Option<Self> {
        match v {
            0 => Some(Self::Bool),
            1 => Some(Self::Int),
            2 => Some(Self::Float),
            3 => Some(Self::Enum),
            4 => Some(Self::Action),
            5 => Some(Self::Text),
            _ => None,
        }
    }

    pub const fn to_u8(self) -> u8 {
        match self {
            Self::Bool => 0,
            Self::Int => 1,
            Self::Float => 2,
            Self::Enum => 3,
            Self::Action => 4,
            Self::Text => 5,
        }
    }
}

// PARAM_DESC.flags
pub const P_RO: u8 = 1 << 0;
pub const P_PERSIST: u8 = 1 << 1;
pub const P_LIVE: u8 = 1 << 2;

/// 선택지 칸 최대 (`|` 로 나눈 글자, 0 으로 끝).
pub const LABELS_MAX: usize = 128;

/// `PARAM_DESC` (0x0120) 응답.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ParamDesc {
    pub id: u16,
    pub mod_idx: u8,
    pub ptype: ParamType,
    pub flags: u8,
    /// 0 자동 · 1 슬라이더 · 2 숫자 칸 · 3 켜기 버튼.
    pub widget: u8,
    pub name: Text<16>,
    pub unit: Text<8>,
    pub min: f32,
    pub max: f32,
    /// 0 이면 연속.
    pub step: f32,
    pub labels: Text<LABELS_MAX>,
}

impl ParamDesc {
    /// 선택지 앞까지의 길이.
    pub const HEAD_LEN: usize = 42;

    pub const fn has(&self, flag: u8) -> bool {
        self.flags & flag != 0
    }

    /// `ENUM` 의 선택지.
    pub fn labels(&self) -> impl Iterator<Item = &str> {
        let s = self.labels.as_str();
        s.split('|').filter(move |_| !s.is_empty())
    }

    pub fn decode(b: &[u8]) -> Result<Self, CodecError> {
        need(b, Self::HEAD_LEN)?;
        let ptype = ParamType::from_u8(b[3]).ok_or(CodecError::Range)?;
        let f = |at: usize| f32::from_le_bytes([b[at], b[at + 1], b[at + 2], b[at + 3]]);
        let mut labels = [0u8; LABELS_MAX];
        let rest = &b[Self::HEAD_LEN..];
        let n = rest.len().min(LABELS_MAX);
        labels[..n].copy_from_slice(&rest[..n]);
        Ok(Self {
            id: rd_u16(b, 0),
            mod_idx: b[2],
            ptype,
            flags: b[4],
            widget: b[5],
            name: Text::read(b, 6),
            unit: Text::read(b, 22),
            min: f(30),
            max: f(34),
            step: f(38),
            labels: Text(labels),
        })
    }

    /// 선택지는 0 으로 끝나게 그 길이만큼만 쓴다.
    pub fn encode(&self, out: &mut [u8]) -> Result<usize, CodecError> {
        let lab = self.labels.as_str().as_bytes();
        let len = Self::HEAD_LEN + lab.len() + 1;
        room(out, len)?;
        out[0..2].copy_from_slice(&self.id.to_le_bytes());
        out[2] = self.mod_idx;
        out[3] = self.ptype.to_u8();
        out[4] = self.flags;
        out[5] = self.widget;
        out[6..22].copy_from_slice(&self.name.0);
        out[22..30].copy_from_slice(&self.unit.0);
        out[30..34].copy_from_slice(&self.min.to_le_bytes());
        out[34..38].copy_from_slice(&self.max.to_le_bytes());
        out[38..42].copy_from_slice(&self.step.to_le_bytes());
        out[42..42 + lab.len()].copy_from_slice(lab);
        out[len - 1] = 0;
        Ok(len)
    }
}

/// 값 8 B.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct ParamValue(pub [u8; 8]);

impl ParamValue {
    pub fn int(v: i32) -> Self {
        let mut b = [0u8; 8];
        b[..4].copy_from_slice(&v.to_le_bytes());
        Self(b)
    }

    pub fn float(v: f32) -> Self {
        let mut b = [0u8; 8];
        b[..4].copy_from_slice(&v.to_le_bytes());
        Self(b)
    }

    pub fn as_int(&self) -> i32 {
        i32::from_le_bytes([self.0[0], self.0[1], self.0[2], self.0[3]])
    }

    pub fn as_float(&self) -> f32 {
        f32::from_le_bytes([self.0[0], self.0[1], self.0[2], self.0[3]])
    }
}

/// `PARAM_GET` 응답 · `PARAM_SET` 요청과 응답: `u16 id` + 값 8 B.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ParamIdValue {
    pub id: u16,
    pub value: ParamValue,
}

impl ParamIdValue {
    pub const LEN: usize = 10;

    pub fn decode(b: &[u8]) -> Result<Self, CodecError> {
        need(b, Self::LEN)?;
        let mut v = [0u8; 8];
        v.copy_from_slice(&b[2..10]);
        Ok(Self { id: rd_u16(b, 0), value: ParamValue(v) })
    }

    pub fn encode(&self, out: &mut [u8]) -> Result<usize, CodecError> {
        room(out, Self::LEN)?;
        out[0..2].copy_from_slice(&self.id.to_le_bytes());
        out[2..10].copy_from_slice(&self.value.0);
        Ok(Self::LEN)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn desc_roundtrip_and_labels() {
        let d = ParamDesc {
            id: 3,
            mod_idx: 2,
            ptype: ParamType::Enum,
            flags: P_PERSIST,
            widget: 0,
            name: Text::new("ODR"),
            unit: Text::new("Hz"),
            min: 0.0,
            max: 7.0,
            step: 1.0,
            labels: Text::new("12|26|52|104|208|416|833|1660"),
        };
        let mut b = [0u8; 256];
        let n = d.encode(&mut b).unwrap();
        assert_eq!(n, ParamDesc::HEAD_LEN + 30);
        let r = ParamDesc::decode(&b[..n]).unwrap();
        assert_eq!(r, d);
        assert_eq!(r.labels().count(), 8);
        assert_eq!(r.labels().nth(4), Some("208"));
        assert!(r.has(P_PERSIST) && !r.has(P_RO));
        // 선택지 없는 설명
        let mut e = d;
        e.ptype = ParamType::Float;
        e.labels = Text::EMPTY;
        let n = e.encode(&mut b).unwrap();
        assert_eq!(ParamDesc::decode(&b[..n]).unwrap().labels().count(), 0);
        assert!(ParamDesc::decode(&b[..10]).is_err());
    }

    #[test]
    fn value_roundtrip() {
        let v = ParamIdValue { id: 7, value: ParamValue::float(1.5) };
        let mut b = [0u8; 10];
        v.encode(&mut b).unwrap();
        let r = ParamIdValue::decode(&b).unwrap();
        assert_eq!(r.id, 7);
        assert_eq!(r.value.as_float(), 1.5);
        assert_eq!(ParamValue::int(-4).as_int(), -4);
    }
}
