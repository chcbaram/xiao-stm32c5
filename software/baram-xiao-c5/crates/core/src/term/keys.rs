//! 키 → 보드로 보낼 바이트 (60 7절, baram-term `docs/firmware-cli.md` 와 같다).
//!
//! 터미널은 영문 입력이다: 한글 입력 상태에서 들어온 자모 · 음절은 두벌식 자판의 영문 키로 되돌린다.

use alloc::string::String;
use alloc::vec::Vec;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Key {
    Enter,
    Backspace,
    Delete,
    Left,
    Right,
    Up,
    Down,
    Home,
    End,
    Tab,
    Escape,
}

pub fn bytes(k: Key) -> &'static [u8] {
    match k {
        Key::Enter => b"\r",
        // 펌웨어에서 0x7F 는 커서 글자 지우기다
        Key::Backspace => b"\x08",
        Key::Delete => b"\x7f",
        Key::Left => b"\x1b[D",
        Key::Right => b"\x1b[C",
        Key::Up => b"\x1b[A",
        Key::Down => b"\x1b[B",
        Key::Home => b"\x1b[1~",
        Key::End => b"\x1b[4~",
        Key::Tab => b"\t",
        Key::Escape => b"\x1b",
    }
}

/// Ctrl + 글자 → 제어 문자 (Ctrl-C = 0x03).
pub fn ctrl(c: char) -> Option<u8> {
    match c.to_ascii_uppercase() {
        c @ '@'..='_' => Some(c as u8 & 0x1F),
        _ => None,
    }
}

/// 입력 글자 → 보낼 영문. ASCII 는 그대로, 한글은 두벌식 키로, 나머지는 버린다.
pub fn typed(s: &str, out: &mut String) {
    for c in s.chars() {
        if c.is_ascii() && !c.is_ascii_control() {
            out.push(c);
        } else {
            hangul_keys(c, out);
        }
    }
}

/// 붙여넣기: 줄 끝은 CR 하나로, ASCII 만.
pub fn paste(s: &str) -> Vec<u8> {
    let mut v = Vec::with_capacity(s.len());
    let mut it = s.chars().peekable();
    while let Some(c) = it.next() {
        match c {
            '\r' => {
                if it.peek() == Some(&'\n') {
                    it.next();
                }
                v.push(b'\r');
            }
            '\n' => v.push(b'\r'),
            '\t' => v.push(b'\t'),
            c if c.is_ascii() && !c.is_ascii_control() => v.push(c as u8),
            _ => {}
        }
    }
    v
}

/// 호환 자모 ㄱ(U+3131) ~ ㅣ(U+3163) 의 두벌식 키.
const COMPAT: [&str; 51] = [
    "r", "R", "rt", "s", "sw", "sg", "e", "E", "f", "fr", "fa", "fq", "ft", "fx", "fv", "fg", "a", "q", "Q", "qt", "t",
    "T", "d", "w", "W", "c", "z", "x", "v", "g", // 자음 30
    "k", "o", "i", "O", "j", "p", "u", "P", "h", "hk", "ho", "hl", "y", "n", "nj", "np", "nl", "b", "m", "ml",
    "l", // 모음 21
];
/// 음절의 첫소리 19.
const LEAD: [&str; 19] =
    ["r", "R", "s", "e", "E", "f", "a", "q", "Q", "t", "T", "d", "w", "W", "c", "z", "x", "v", "g"];
/// 음절의 끝소리 27 (0 = 없음 은 빼고).
const TAIL: [&str; 27] = [
    "r", "R", "rt", "s", "sw", "sg", "e", "f", "fr", "fa", "fq", "ft", "fx", "fv", "fg", "a", "q", "qt", "t", "T", "d",
    "w", "c", "z", "x", "v", "g",
];

fn hangul_keys(c: char, out: &mut String) {
    let u = c as u32;
    match u {
        0x3131..=0x3163 => out.push_str(COMPAT[(u - 0x3131) as usize]),
        0xAC00..=0xD7A3 => {
            let s = u - 0xAC00;
            let (l, v, t) = (s / 588, (s % 588) / 28, s % 28);
            out.push_str(LEAD[l as usize]);
            out.push_str(COMPAT[30 + v as usize]);
            if t > 0 {
                out.push_str(TAIL[t as usize - 1]);
            }
        }
        _ => {}
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn t(s: &str) -> String {
        let mut o = String::new();
        typed(s, &mut o);
        o
    }

    #[test]
    fn hangul_back_to_qwerty() {
        // "help" 를 한글 상태로 치면 ㅗ ㄷ ㅣ ㅔ
        assert_eq!(t("ㅗㄷㅣㅔ"), "help");
        assert_eq!(t("ㅑㅡㅕ ㅑㅜ래"), "imu info");
        // 음절로 묶여 들어와도 (ㄹ+ㅐ = 래, 닭 = e k fr)
        assert_eq!(t("래"), "fo");
        assert_eq!(t("닭"), "ekfr");
        assert_eq!(t("ㅘ"), "hk");
        assert_eq!(t("a1-é"), "a1-");
    }

    #[test]
    fn ctrl_and_paste() {
        assert_eq!(ctrl('c'), Some(0x03));
        assert_eq!(ctrl('['), Some(0x1B));
        assert_eq!(ctrl('1'), None);
        assert_eq!(paste("a\r\nb\nc\rd"), b"a\rb\rc\rd");
    }
}
