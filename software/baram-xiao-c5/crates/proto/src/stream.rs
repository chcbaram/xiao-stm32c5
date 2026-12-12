//! 스트림 — `STREAM_DESC` 응답 · `STREAM` 패킷 (61 7절, 64).
//!
//! 화면 값 = (원시 + offset) × scale. 한 패킷 안의 표본은 고른 간격이다:
//! 표본 k 의 보드 시각 = `t0_us + k × dt_us`. `dt_us` 는 보드가 잰 값이고,
//! 보드는 표본을 놓치면 그 자리에서 패킷을 끊는다 (빈 곳은 패킷 사이 `t0_us` 로 보인다).

use crate::{need, rd_u16, rd_u32, room, CodecError, Text};

/// 채널 최대 수.
pub const CH_MAX: usize = 16;

/// 표본 형 (모든 채널 같은 형).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SampleType {
    I16,
    I32,
    F32,
    U16,
}

impl SampleType {
    pub const fn from_u8(v: u8) -> Option<Self> {
        match v {
            0 => Some(Self::I16),
            1 => Some(Self::I32),
            2 => Some(Self::F32),
            3 => Some(Self::U16),
            _ => None,
        }
    }

    pub const fn to_u8(self) -> u8 {
        match self {
            Self::I16 => 0,
            Self::I32 => 1,
            Self::F32 => 2,
            Self::U16 => 3,
        }
    }

    /// 한 값의 바이트 수.
    pub const fn size(self) -> usize {
        match self {
            Self::I16 | Self::U16 => 2,
            Self::I32 | Self::F32 => 4,
        }
    }

    /// `b` 앞 `size()` 바이트를 원시 값으로.
    pub fn read(self, b: &[u8]) -> f32 {
        match self {
            Self::I16 => i16::from_le_bytes([b[0], b[1]]) as f32,
            Self::U16 => u16::from_le_bytes([b[0], b[1]]) as f32,
            Self::I32 => i32::from_le_bytes([b[0], b[1], b[2], b[3]]) as f32,
            Self::F32 => f32::from_le_bytes([b[0], b[1], b[2], b[3]]),
        }
    }
}

/// 채널 설명 (28 B).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ChDesc {
    pub name: Text<12>,
    pub unit: Text<8>,
    pub scale: f32,
    /// 원시 단위.
    pub offset: f32,
}

impl ChDesc {
    pub const LEN: usize = 28;
    pub const EMPTY: Self = Self { name: Text::EMPTY, unit: Text::EMPTY, scale: 1.0, offset: 0.0 };

    pub fn new(name: &str, unit: &str, scale: f32, offset: f32) -> Self {
        Self { name: Text::new(name), unit: Text::new(unit), scale, offset }
    }

    /// 원시 값 → 화면 값.
    pub fn value(&self, raw: f32) -> f32 {
        (raw + self.offset) * self.scale
    }
}

/// `STREAM_DESC` (0x0110) 응답.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct StreamDesc {
    pub id: u8,
    pub mod_idx: u8,
    pub sample_type: SampleType,
    /// 공칭 주기 (Hz).
    pub rate_hz: f32,
    pub ch_count: u8,
    pub ch: [ChDesc; CH_MAX],
}

impl StreamDesc {
    pub const HEAD_LEN: usize = 8;

    pub fn channels(&self) -> &[ChDesc] {
        &self.ch[..self.ch_count as usize]
    }

    /// 표본 하나의 바이트 수.
    pub fn sample_len(&self) -> usize {
        self.sample_type.size() * self.ch_count as usize
    }

    pub fn decode(b: &[u8]) -> Result<Self, CodecError> {
        need(b, Self::HEAD_LEN)?;
        let ch_count = b[2];
        if ch_count as usize > CH_MAX {
            return Err(CodecError::Range);
        }
        let sample_type = SampleType::from_u8(b[3]).ok_or(CodecError::Range)?;
        need(b, Self::HEAD_LEN + ch_count as usize * ChDesc::LEN)?;
        let mut ch = [ChDesc::EMPTY; CH_MAX];
        for (i, c) in ch.iter_mut().take(ch_count as usize).enumerate() {
            let at = Self::HEAD_LEN + i * ChDesc::LEN;
            *c = ChDesc {
                name: Text::read(b, at),
                unit: Text::read(b, at + 12),
                scale: f32::from_bits(rd_u32(b, at + 20)),
                offset: f32::from_bits(rd_u32(b, at + 24)),
            };
        }
        Ok(Self { id: b[0], mod_idx: b[1], sample_type, rate_hz: f32::from_bits(rd_u32(b, 4)), ch_count, ch })
    }

    pub fn encode(&self, out: &mut [u8]) -> Result<usize, CodecError> {
        let n = Self::HEAD_LEN + self.ch_count as usize * ChDesc::LEN;
        room(out, n)?;
        out[0] = self.id;
        out[1] = self.mod_idx;
        out[2] = self.ch_count;
        out[3] = self.sample_type.to_u8();
        out[4..8].copy_from_slice(&self.rate_hz.to_le_bytes());
        for (i, c) in self.channels().iter().enumerate() {
            let at = Self::HEAD_LEN + i * ChDesc::LEN;
            out[at..at + 12].copy_from_slice(&c.name.0);
            out[at + 12..at + 20].copy_from_slice(&c.unit.0);
            out[at + 20..at + 24].copy_from_slice(&c.scale.to_le_bytes());
            out[at + 24..at + 28].copy_from_slice(&c.offset.to_le_bytes());
        }
        Ok(n)
    }
}

/// `STREAM` 패킷 (TYPE 0x07) 의 DATA. 스트림 번호는 패킷의 CMD 자리.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct StreamData<'a> {
    pub seq: u16,
    /// 첫 표본의 보드 시각 (µs, 넘치면 0 부터).
    pub t0_us: u32,
    /// 표본 간격 (µs, 보드가 잰 값).
    pub dt_us: u32,
    pub n: u8,
    /// 표본 n 개, 표본마다 채널 순서대로.
    pub samples: &'a [u8],
}

impl<'a> StreamData<'a> {
    pub const HEAD_LEN: usize = 11;

    /// `sample_len` = `StreamDesc::sample_len()`. 표본이 모자라면 오류.
    pub fn decode(b: &'a [u8], sample_len: usize) -> Result<Self, CodecError> {
        need(b, Self::HEAD_LEN)?;
        let n = b[10];
        let len = n as usize * sample_len;
        need(b, Self::HEAD_LEN + len)?;
        Ok(Self {
            seq: rd_u16(b, 0),
            t0_us: rd_u32(b, 2),
            dt_us: rd_u32(b, 6),
            n,
            samples: &b[Self::HEAD_LEN..Self::HEAD_LEN + len],
        })
    }

    /// 머리 + `samples` 를 쓴다.
    pub fn encode(&self, out: &mut [u8]) -> Result<usize, CodecError> {
        let n = Self::HEAD_LEN + self.samples.len();
        room(out, n)?;
        out[0..2].copy_from_slice(&self.seq.to_le_bytes());
        out[2..6].copy_from_slice(&self.t0_us.to_le_bytes());
        out[6..10].copy_from_slice(&self.dt_us.to_le_bytes());
        out[10] = self.n;
        out[Self::HEAD_LEN..n].copy_from_slice(self.samples);
        Ok(n)
    }

    /// 표본 `k` 의 채널 `c` 화면 값.
    pub fn value(&self, desc: &StreamDesc, k: usize, c: usize) -> f32 {
        let size = desc.sample_type.size();
        let at = k * desc.sample_len() + c * size;
        desc.ch[c].value(desc.sample_type.read(&self.samples[at..at + size]))
    }

    /// 표본 `k` 의 보드 시각 (µs, 넘침 그대로).
    pub fn time_us(&self, k: usize) -> u32 {
        self.t0_us.wrapping_add(self.dt_us.wrapping_mul(k as u32))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn imu_desc() -> StreamDesc {
        let mut ch = [ChDesc::EMPTY; CH_MAX];
        ch[0] = ChDesc::new("acc_x", "g", 0.000122, 0.0);
        ch[1] = ChDesc::new("temp", "°C", 1.0 / 256.0, 6400.0);
        StreamDesc { id: 0, mod_idx: 2, sample_type: SampleType::I16, rate_hz: 208.0, ch_count: 2, ch }
    }

    #[test]
    fn desc_layout() {
        let d = imu_desc();
        let mut b = [0u8; 8 + 2 * 28];
        assert_eq!(d.encode(&mut b), Ok(64));
        assert_eq!(&b[..8], &[0, 2, 2, 0, 0x00, 0x00, 0x50, 0x43]); // 208.0f32
        assert_eq!(&b[8..13], b"acc_x");
        assert_eq!(&b[36 + 12..36 + 15], "°C".as_bytes());
        assert_eq!(&b[36 + 24..36 + 28], &6400.0f32.to_le_bytes());
        assert_eq!(StreamDesc::decode(&b), Ok(d));
        // 채널이 모자라면 오류
        assert!(StreamDesc::decode(&b[..40]).is_err());
        // 형이 틀리면 오류
        b[3] = 9;
        assert_eq!(StreamDesc::decode(&b), Err(CodecError::Range));
    }

    #[test]
    fn data_values_and_time() {
        let d = imu_desc();
        // 표본 2 개: (8192, 0) · (-8192, 512) — 온도 0 = 25 °C, 512 = 27 °C
        let samples = [0x00, 0x20, 0x00, 0x00, 0x00, 0xE0, 0x00, 0x02];
        let s = StreamData { seq: 7, t0_us: u32::MAX - 100, dt_us: 4808, n: 2, samples: &samples };
        let mut b = [0u8; 32];
        let n = s.encode(&mut b).unwrap();
        assert_eq!(n, 19);
        assert_eq!(&b[..11], &[7, 0, 0x9B, 0xFF, 0xFF, 0xFF, 0xC8, 0x12, 0, 0, 2]);
        let r = StreamData::decode(&b[..n], d.sample_len()).unwrap();
        assert_eq!(r, s);
        assert!((r.value(&d, 0, 0) - 0.999424).abs() < 1e-5);
        assert!((r.value(&d, 1, 0) + 0.999424).abs() < 1e-5);
        assert_eq!(r.value(&d, 0, 1), 25.0);
        assert_eq!(r.value(&d, 1, 1), 27.0);
        // 넘침
        assert_eq!(r.time_us(1), 4808 - 101);
        // 표본이 모자라면 오류
        assert!(StreamData::decode(&b[..n - 1], d.sample_len()).is_err());
    }
}
