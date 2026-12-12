//! 부트 명령 응답 — 펌웨어 `common/hw/include/boot_cmd.h` 와 바이트가 같다 (packed).
//!
//! 앱과 부트로더가 같은 번호로 답한다. `INFO.mode` 로 어느 쪽이 답했는지 안다.
//! `tools/cmdproto.py` 의 `parse_info` · `parse_version` 과 같은 해석.

use crate::{need, rd_u32, room, CodecError, Text};

pub const MODE_BOOT: u32 = 0;
pub const MODE_APP: u32 = 1;

/// `INFO` (0x0000) 응답, `boot_info_t`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct BootInfo {
    pub magic: u32,
    pub mode: u32,
    pub boot_addr: u32,
    pub boot_size: u32,
    /// TAG 시작 (0x0801_8000).
    pub firm_addr: u32,
    /// 앱 벡터 시작 (0x0801_A000).
    pub firm_vec_addr: u32,
    pub firm_size: u32,
    pub tag_size: u32,
    pub max_fw_size: u32,
    pub family_id: u32,
    pub name: Text<32>,
    pub version: Text<32>,
    /// 확장 (없으면 0).
    pub cmd_ver: u32,
    pub boot2_addr: u32,
    pub data_addr: u32,
    pub data_size: u32,
    pub baud: u32,
}

impl BootInfo {
    /// 확장 전 크기.
    pub const BASE_LEN: usize = 104;
    pub const LEN: usize = 124;

    pub const fn is_boot(&self) -> bool {
        self.mode == MODE_BOOT
    }

    /// 104 B 이상이면 읽는다. 확장(20 B)이 없으면 0.
    pub fn decode(b: &[u8]) -> Result<Self, CodecError> {
        need(b, Self::BASE_LEN)?;
        let u = |i: usize| rd_u32(b, i * 4);
        let ext = |i: usize| if b.len() >= Self::LEN { rd_u32(b, Self::BASE_LEN + i * 4) } else { 0 };
        Ok(Self {
            magic: u(0),
            mode: u(1),
            boot_addr: u(2),
            boot_size: u(3),
            firm_addr: u(4),
            firm_vec_addr: u(5),
            firm_size: u(6),
            tag_size: u(7),
            max_fw_size: u(8),
            family_id: u(9),
            name: Text::read(b, 40),
            version: Text::read(b, 72),
            cmd_ver: ext(0),
            boot2_addr: ext(1),
            data_addr: ext(2),
            data_size: ext(3),
            baud: ext(4),
        })
    }

    /// 가상 장치용. 124 B 를 쓴다.
    pub fn encode(&self, out: &mut [u8]) -> Result<usize, CodecError> {
        room(out, Self::LEN)?;
        let w = [
            self.magic,
            self.mode,
            self.boot_addr,
            self.boot_size,
            self.firm_addr,
            self.firm_vec_addr,
            self.firm_size,
            self.tag_size,
            self.max_fw_size,
            self.family_id,
        ];
        for (i, v) in w.iter().enumerate() {
            out[i * 4..i * 4 + 4].copy_from_slice(&v.to_le_bytes());
        }
        out[40..72].copy_from_slice(&self.name.0);
        out[72..104].copy_from_slice(&self.version.0);
        let e = [self.cmd_ver, self.boot2_addr, self.data_addr, self.data_size, self.baud];
        for (i, v) in e.iter().enumerate() {
            let at = Self::BASE_LEN + i * 4;
            out[at..at + 4].copy_from_slice(&v.to_le_bytes());
        }
        Ok(Self::LEN)
    }
}

/// `VERSION` (0x0001) 응답, `boot_version_t`: 올라가 있는 앱 이미지.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Version {
    /// 0 NONE · 1 RAW · 2 VER · 3 TAG.
    pub img_type: u8,
    pub fw_size: u32,
    pub fw_crc: u32,
    pub name: Text<32>,
    pub version: Text<32>,
}

impl Version {
    pub const LEN: usize = 76;

    pub const fn img_str(&self) -> &'static str {
        match self.img_type {
            0 => "NONE",
            1 => "RAW",
            2 => "VER",
            3 => "TAG",
            _ => "?",
        }
    }

    pub fn decode(b: &[u8]) -> Result<Self, CodecError> {
        need(b, Self::LEN)?;
        Ok(Self {
            img_type: b[0],
            fw_size: rd_u32(b, 4),
            fw_crc: rd_u32(b, 8),
            name: Text::read(b, 12),
            version: Text::read(b, 44),
        })
    }

    pub fn encode(&self, out: &mut [u8]) -> Result<usize, CodecError> {
        room(out, Self::LEN)?;
        out[..4].copy_from_slice(&[self.img_type, 0, 0, 0]);
        out[4..8].copy_from_slice(&self.fw_size.to_le_bytes());
        out[8..12].copy_from_slice(&self.fw_crc.to_le_bytes());
        out[12..44].copy_from_slice(&self.name.0);
        out[44..76].copy_from_slice(&self.version.0);
        Ok(Self::LEN)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn info() -> BootInfo {
        BootInfo {
            magic: 0x5AA5_5AA5,
            mode: MODE_APP,
            boot_addr: 0x0800_8000,
            boot_size: 64 * 1024,
            firm_addr: 0x0801_8000,
            firm_vec_addr: 0x0801_A000,
            firm_size: 0x0006_8000,
            tag_size: 0x2000,
            max_fw_size: 0x0006_6000,
            family_id: 0x00C5_C5C5,
            name: Text::new("XIAO-C5-FW"),
            version: Text::new("V261213R32"),
            cmd_ver: 1,
            boot2_addr: 0,
            data_addr: 0,
            data_size: 0,
            baud: 0,
        }
    }

    #[test]
    fn info_layout_matches_boot_cmd_h() {
        let mut b = [0u8; BootInfo::LEN];
        assert_eq!(info().encode(&mut b), Ok(124));
        // mode 는 4 번째 바이트부터, name 은 40, version 은 72, 확장은 104
        assert_eq!(&b[4..8], &[1, 0, 0, 0]);
        assert_eq!(&b[40..50], b"XIAO-C5-FW");
        assert_eq!(&b[72..82], b"V261213R32");
        assert_eq!(&b[104..108], &[1, 0, 0, 0]);
        assert_eq!(BootInfo::decode(&b), Ok(info()));
    }

    #[test]
    fn info_without_extension() {
        let mut b = [0u8; BootInfo::LEN];
        info().encode(&mut b).unwrap();
        let d = BootInfo::decode(&b[..BootInfo::BASE_LEN]).unwrap();
        assert_eq!(d.cmd_ver, 0);
        assert_eq!(d.version.as_str(), "V261213R32");
        assert!(BootInfo::decode(&b[..100]).is_err());
    }

    #[test]
    fn version_roundtrip() {
        let v = Version {
            img_type: 3,
            fw_size: 110_792,
            fw_crc: 0xE1AD,
            name: Text::new("XIAO-C5-FW"),
            version: Text::new("V261213R32"),
        };
        let mut b = [0u8; Version::LEN];
        v.encode(&mut b).unwrap();
        assert_eq!(&b[12..22], b"XIAO-C5-FW");
        assert_eq!(Version::decode(&b), Ok(v));
        assert_eq!(v.img_str(), "TAG");
    }
}
