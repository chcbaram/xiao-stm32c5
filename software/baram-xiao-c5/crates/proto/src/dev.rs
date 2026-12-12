//! 장치 설명 — `DEV_INFO` (61 4절) · `MOD_LIST` (61 5절) · 모듈 종류 (61 9절).
//!
//! 펌웨어 `dev` 모듈은 63 에서 만든다. 그 전까지는 가상 장치만 이 응답을 낸다.

use crate::{need, rd_u16, rd_u32, room, CodecError, Text};

/// 이 규격의 판.
pub const PROTO_VER: u16 = 1;

// DEV_INFO.flags
pub const F_BOOTLOADER: u16 = 1 << 0;
pub const F_FW_UPDATE: u16 = 1 << 1;
pub const F_STREAM: u16 = 1 << 2;
pub const F_PARAM: u16 = 1 << 3;
pub const F_FW_STAGE: u16 = 1 << 4;

/// `DEV_INFO` (0x0100) 응답.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct DevInfo {
    pub proto: u16,
    pub flags: u16,
    pub uid: [u8; 12],
    pub model: Text<32>,
    pub version: Text<32>,
    pub mod_count: u8,
    pub stream_count: u8,
    pub param_count: u16,
    /// 보드가 감당하는 스트림 총량 (B/s).
    pub stream_bw: u32,
}

impl DevInfo {
    pub const LEN: usize = 88;

    pub const fn has(&self, flag: u16) -> bool {
        self.flags & flag != 0
    }

    /// 뒤에 더 붙은 바이트는 무시한다 (판을 올리지 않고 필드를 더할 수 있게).
    pub fn decode(b: &[u8]) -> Result<Self, CodecError> {
        need(b, Self::LEN)?;
        let mut uid = [0u8; 12];
        uid.copy_from_slice(&b[4..16]);
        Ok(Self {
            proto: rd_u16(b, 0),
            flags: rd_u16(b, 2),
            uid,
            model: Text::read(b, 16),
            version: Text::read(b, 48),
            mod_count: b[80],
            stream_count: b[81],
            param_count: rd_u16(b, 82),
            stream_bw: rd_u32(b, 84),
        })
    }

    pub fn encode(&self, out: &mut [u8]) -> Result<usize, CodecError> {
        room(out, Self::LEN)?;
        out[0..2].copy_from_slice(&self.proto.to_le_bytes());
        out[2..4].copy_from_slice(&self.flags.to_le_bytes());
        out[4..16].copy_from_slice(&self.uid);
        out[16..48].copy_from_slice(&self.model.0);
        out[48..80].copy_from_slice(&self.version.0);
        out[80] = self.mod_count;
        out[81] = self.stream_count;
        out[82..84].copy_from_slice(&self.param_count.to_le_bytes());
        out[84..88].copy_from_slice(&self.stream_bw.to_le_bytes());
        Ok(Self::LEN)
    }
}

// MOD_LIST 항목 flags
pub const M_HAS_STREAM: u8 = 1 << 0;
pub const M_HAS_PARAM: u8 = 1 << 1;
pub const M_HAS_EVENT: u8 = 1 << 2;
pub const M_HAS_CMD: u8 = 1 << 3;
pub const M_ENABLED: u8 = 1 << 4;

/// 핀을 쓰지 않는 자리.
pub const NO_PIN: u8 = 0xFF;

/// `MOD_LIST` 항목 하나 (26 B).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ModEntry {
    pub idx: u8,
    pub kind: u16,
    pub inst: u8,
    pub ver: u8,
    pub flags: u8,
    pub name: Text<16>,
    /// 쓰는 XIAO 핀 (D 번호), 없으면 `NO_PIN`.
    pub pins: [u8; 4],
}

impl ModEntry {
    pub const LEN: usize = 26;

    pub fn decode(b: &[u8]) -> Result<Self, CodecError> {
        need(b, Self::LEN)?;
        Ok(Self {
            idx: b[0],
            kind: rd_u16(b, 1),
            inst: b[3],
            ver: b[4],
            flags: b[5],
            name: Text::read(b, 6),
            pins: [b[22], b[23], b[24], b[25]],
        })
    }

    pub fn encode(&self, out: &mut [u8]) -> Result<usize, CodecError> {
        room(out, Self::LEN)?;
        out[0] = self.idx;
        out[1..3].copy_from_slice(&self.kind.to_le_bytes());
        out[3] = self.inst;
        out[4] = self.ver;
        out[5] = self.flags;
        out[6..22].copy_from_slice(&self.name.0);
        out[22..26].copy_from_slice(&self.pins);
        Ok(Self::LEN)
    }
}

/// `MOD_LIST` 응답: `u8 count` + 항목 × count. 항목은 `entry(i)` 로 꺼낸다.
pub struct ModList<'a> {
    data: &'a [u8],
}

impl<'a> ModList<'a> {
    pub fn decode(b: &'a [u8]) -> Result<Self, CodecError> {
        need(b, 1)?;
        need(b, 1 + b[0] as usize * ModEntry::LEN)?;
        Ok(Self { data: b })
    }

    pub fn count(&self) -> usize {
        self.data[0] as usize
    }

    pub fn entry(&self, i: usize) -> Option<ModEntry> {
        (i < self.count()).then(|| ModEntry::decode(&self.data[1 + i * ModEntry::LEN..]).ok()).flatten()
    }

    /// 항목들을 응답 하나로 쓴다. 들어가는 만큼만 쓰고, 쓴 항목 수를 돌려준다.
    pub fn encode(entries: &[ModEntry], out: &mut [u8]) -> Result<(usize, usize), CodecError> {
        room(out, 1)?;
        let fit = ((out.len() - 1) / ModEntry::LEN).min(entries.len()).min(u8::MAX as usize);
        out[0] = fit as u8;
        for (i, e) in entries[..fit].iter().enumerate() {
            e.encode(&mut out[1 + i * ModEntry::LEN..])?;
        }
        Ok((1 + fit * ModEntry::LEN, fit))
    }
}

/// 모듈 종류 (61 9절). GUI 가 전용 패널을 고르는 열쇠.
pub mod kind {
    pub const SYSTEM: u16 = 0x0001;
    pub const LED: u16 = 0x0002;
    pub const BUTTON: u16 = 0x0003;
    pub const IMU: u16 = 0x0010;
    pub const BATTERY: u16 = 0x0011;
    pub const QSPI_FLASH: u16 = 0x0012;
    pub const GPIO: u16 = 0x0020;
    pub const ADC: u16 = 0x0021;
    pub const PWM: u16 = 0x0022;
    pub const I2C_BUS: u16 = 0x0023;
    pub const CAN: u16 = 0x0030;
    pub const GENERIC: u16 = 0xFFFF;

    pub const fn name(k: u16) -> &'static str {
        match k {
            SYSTEM => "SYSTEM",
            LED => "LED",
            BUTTON => "BUTTON",
            IMU => "IMU",
            BATTERY => "BATTERY",
            QSPI_FLASH => "QSPI_FLASH",
            GPIO => "GPIO",
            ADC => "ADC",
            PWM => "PWM",
            I2C_BUS => "I2C_BUS",
            CAN => "CAN",
            GENERIC => "GENERIC",
            0x0100..=0x7FFF => "EXT",
            _ => "?",
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dev_info_layout() {
        let d = DevInfo {
            proto: PROTO_VER,
            flags: F_FW_UPDATE | F_STREAM | F_PARAM | F_FW_STAGE,
            uid: [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12],
            model: Text::new("XIAO-STM32C5"),
            version: Text::new("V261213R32"),
            mod_count: 3,
            stream_count: 1,
            param_count: 4,
            stream_bw: 400_000,
        };
        let mut b = [0u8; 96];
        assert_eq!(d.encode(&mut b), Ok(88));
        assert_eq!(&b[..4], &[1, 0, 0x1E, 0]);
        assert_eq!(&b[16..28], b"XIAO-STM32C5");
        assert_eq!(&b[48..58], b"V261213R32");
        assert_eq!(&b[80..88], &[3, 1, 4, 0, 0x80, 0x1A, 0x06, 0]);
        // 뒤에 붙은 바이트는 무시
        assert_eq!(DevInfo::decode(&b), Ok(d));
        assert!(d.has(F_STREAM) && !d.has(F_BOOTLOADER));
    }

    #[test]
    fn mod_list_roundtrip_and_split() {
        let e = |idx: u8, kind: u16, name: &str| ModEntry {
            idx,
            kind,
            inst: 0,
            ver: 1,
            flags: M_ENABLED,
            name: Text::new(name),
            pins: [NO_PIN; 4],
        };
        let all = [e(0, kind::SYSTEM, "SYSTEM"), e(1, kind::IMU, "IMU"), e(2, kind::LED, "LED")];
        let mut b = [0u8; 1 + 2 * ModEntry::LEN + 5];
        // 둘만 들어간다
        let (n, fit) = ModList::encode(&all, &mut b).unwrap();
        assert_eq!((n, fit), (53, 2));
        let l = ModList::decode(&b[..n]).unwrap();
        assert_eq!(l.count(), 2);
        assert_eq!(l.entry(1), Some(all[1]));
        assert_eq!(l.entry(2), None);
        // 첫 항목의 kind (SYSTEM 0x0001) 는 count 뒤 1 B 다음
        assert_eq!(&b[2..4], &[0x01, 0x00]);
    }
}
