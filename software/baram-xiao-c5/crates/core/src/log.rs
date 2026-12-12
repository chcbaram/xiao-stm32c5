//! 로그 줄 버퍼. 보드 LOG 패킷(CDC 1)과 앱 로그를 한 목록에 모은다.
//!
//! - 보드 LOG 는 조각으로 올 수 있다(줄 중간에서 끊김). `push_board` 가 줄 끝(`\n`)까지 모은다.
//! - 줄 머리 태그로 수준을 정한다: `[OK]` · `[E_]` · `[W_]` (펌웨어 logPrintf 와 baram-term 규칙).
//! - 가득 차면 오래된 줄부터 버린다.

use alloc::collections::VecDeque;
use alloc::string::String;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Src {
    /// 보드가 보낸 LOG 패킷.
    Board,
    /// 앱이 남긴 줄 (연결 · 오류).
    App,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Level {
    Info,
    Ok,
    Warn,
    Err,
}

impl Level {
    /// 줄 머리 태그 (앞 공백은 건너뛴다).
    pub fn from_tag(line: &str) -> Self {
        let s = line.trim_start();
        if s.starts_with("[OK]") {
            Level::Ok
        } else if s.starts_with("[E_]") {
            Level::Err
        } else if s.starts_with("[W_]") {
            Level::Warn
        } else {
            Level::Info
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Line {
    /// 앱 시작부터 ms.
    pub t_ms: u64,
    pub src: Src,
    pub level: Level,
    pub text: String,
}

pub struct LogBuf {
    lines: VecDeque<Line>,
    cap: usize,
    /// 보드 LOG 의 아직 끝나지 않은 줄.
    partial: String,
    /// 버린 줄 수.
    dropped: u64,
}

impl LogBuf {
    pub fn new(cap: usize) -> Self {
        Self { lines: VecDeque::new(), cap: cap.max(1), partial: String::new(), dropped: 0 }
    }

    pub fn len(&self) -> usize {
        self.lines.len()
    }

    pub fn is_empty(&self) -> bool {
        self.lines.is_empty()
    }

    pub fn dropped(&self) -> u64 {
        self.dropped
    }

    pub fn iter(&self) -> impl DoubleEndedIterator<Item = &Line> + ExactSizeIterator {
        self.lines.iter()
    }

    pub fn get(&self, i: usize) -> Option<&Line> {
        self.lines.get(i)
    }

    pub fn clear(&mut self) {
        self.lines.clear();
        self.partial.clear();
    }

    /// 앱 로그 한 줄 (수준을 정해서).
    pub fn push_app(&mut self, t_ms: u64, level: Level, text: &str) {
        self.add(Line { t_ms, src: Src::App, level, text: String::from(text) });
    }

    /// 보드 LOG 패킷 DATA. CR 은 버리고 LF 마다 줄을 끊는다. 남은 조각은 다음 패킷과 잇는다.
    pub fn push_board(&mut self, t_ms: u64, data: &[u8]) {
        for &c in data {
            match c {
                b'\r' => {}
                b'\n' => {
                    let text = core::mem::take(&mut self.partial);
                    let level = Level::from_tag(&text);
                    self.add(Line { t_ms, src: Src::Board, level, text });
                }
                // 탭은 칸으로, 다른 제어 문자는 버린다
                b'\t' => self.partial.push_str("    "),
                c if c < 0x20 => {}
                c => self.partial.push(if c.is_ascii() { c as char } else { '?' }),
            }
        }
    }

    /// 끊긴 연결에 남은 조각을 줄로 내보낸다.
    pub fn flush_board(&mut self, t_ms: u64) {
        if !self.partial.is_empty() {
            self.push_board(t_ms, b"\n");
        }
    }

    fn add(&mut self, line: Line) {
        if self.lines.len() == self.cap {
            self.lines.pop_front();
            self.dropped += 1;
        }
        self.lines.push_back(line);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn board_lines_split_across_packets() {
        let mut b = LogBuf::new(10);
        b.push_board(1, b"[OK] imuIn");
        assert!(b.is_empty());
        b.push_board(2, b"it()\r\n     chip : LSM\n[E_] x\n");
        assert_eq!(b.len(), 3);
        assert_eq!(b.get(0).unwrap().text, "[OK] imuInit()");
        assert_eq!(b.get(0).unwrap().level, Level::Ok);
        assert_eq!(b.get(1).unwrap().level, Level::Info);
        assert_eq!(b.get(2).unwrap().level, Level::Err);
    }

    #[test]
    fn cap_drops_oldest() {
        let mut b = LogBuf::new(2);
        for i in 0..5 {
            b.push_app(i, Level::Info, "x");
        }
        assert_eq!(b.len(), 2);
        assert_eq!(b.dropped(), 3);
        assert_eq!(b.get(0).unwrap().t_ms, 3);
    }

    #[test]
    fn flush_partial_and_tabs() {
        let mut b = LogBuf::new(4);
        b.push_board(0, b"a\tb\x01");
        b.flush_board(9);
        assert_eq!(b.get(0).unwrap().text, "a    b");
        assert_eq!(Level::from_tag("  [W_] slow"), Level::Warn);
    }
}
