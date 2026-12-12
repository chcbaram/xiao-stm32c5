//! 터미널 화면 모델 (69, 60 7절).
//!
//! 해석은 `vte` 가 하고, 글자 격자 · 커서 · 스크롤백은 여기서 쥔다.
//! 화면은 "스크롤백 맨 끝의 `rows` 줄" 이다. 커서는 그 안에서만 위로 올라간다.
//! 줄은 들쭉날쭉하다 (쓴 만큼만 칸이 있다). 폭(`cols`)을 넘으면 다음 줄로 넘긴다.
//!
//! 지원 범위는 60 7절 표의 "처음": 펌웨어 `cli.c` 가 쓰는 것 + 커서 위치 · 지우기 · 색 · 커서 저장.
//! 모르는 코드는 화면에 찍지 않고 `unknown()` 에 센다.

pub mod keys;

use alloc::collections::VecDeque;
use alloc::string::String;
use alloc::vec::Vec;

use vte::{Params, Parser, Perform};

/// 글자 색. 실제 색은 화면(테마)이 정한다.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum Color {
    #[default]
    Default,
    /// 0~15 기본 16 색, 16~255 xterm 256 색.
    Idx(u8),
    Rgb(u8, u8, u8),
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct Attr {
    pub fg: Color,
    pub bg: Color,
    pub bold: bool,
    pub underline: bool,
    pub reverse: bool,
}

impl Attr {
    pub const PLAIN: Attr =
        Attr { fg: Color::Default, bg: Color::Default, bold: false, underline: false, reverse: false };
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Cell {
    pub ch: char,
    pub attr: Attr,
}

impl Cell {
    pub const BLANK: Cell = Cell { ch: ' ', attr: Attr::PLAIN };
}

#[derive(Debug, Clone, Default)]
pub struct Line {
    pub cells: Vec<Cell>,
    /// 앱이 넣은 표시 줄 (`── reconnected ──` 등). 흐리게 그린다.
    pub mark: bool,
}

impl Line {
    pub fn text(&self) -> String {
        self.cells.iter().map(|c| c.ch).collect()
    }

    /// 글자 하나라도 기본 모양이 아니면 true (화면이 강조 규칙을 덮어쓰지 않게).
    pub fn styled(&self) -> bool {
        self.cells.iter().any(|c| c.attr != Attr::PLAIN)
    }
}

/// 스크롤백 기본 줄 수 (60 7절).
pub const SCROLLBACK: usize = 10_000;
const TAB: usize = 8;

pub struct Term {
    parser: Parser,
    st: Screen,
}

struct Screen {
    lines: VecDeque<Line>,
    cols: usize,
    rows: usize,
    cap: usize,
    /// 커서 (lines 안의 줄 번호, 칸).
    row: usize,
    col: usize,
    attr: Attr,
    insert: bool,
    cursor_visible: bool,
    /// 저장한 커서 (화면 안 줄, 칸, 모양).
    saved: (usize, usize, Attr),
    dropped: u64,
    bells: u32,
    unknown: u32,
}

impl Term {
    /// `cap` = 화면 위로 남길 줄 수.
    pub fn new(cap: usize) -> Self {
        let mut lines = VecDeque::new();
        lines.push_back(Line::default());
        Self {
            parser: Parser::new(),
            st: Screen {
                lines,
                cols: 0,
                rows: 24,
                cap,
                row: 0,
                col: 0,
                attr: Attr::PLAIN,
                insert: false,
                cursor_visible: true,
                saved: (0, 0, Attr::PLAIN),
                dropped: 0,
                bells: 0,
                unknown: 0,
            },
        }
    }

    pub fn feed(&mut self, bytes: &[u8]) {
        self.parser.advance(&mut self.st, bytes);
    }

    /// 화면 크기. 이미 쓴 줄은 다시 접지 않는다. `cols` 0 = 넘기지 않음.
    pub fn resize(&mut self, cols: usize, rows: usize) {
        self.st.cols = cols;
        self.st.rows = rows.max(1);
    }

    pub fn len(&self) -> usize {
        self.st.lines.len()
    }

    pub fn is_empty(&self) -> bool {
        self.st.lines.len() == 1 && self.st.lines[0].cells.is_empty()
    }

    pub fn line(&self, i: usize) -> Option<&Line> {
        self.st.lines.get(i)
    }

    /// (줄, 칸).
    pub fn cursor(&self) -> (usize, usize) {
        (self.st.row, self.st.col)
    }

    pub fn cursor_visible(&self) -> bool {
        self.st.cursor_visible
    }

    /// 스크롤백이 넘쳐 앞에서 버린 줄 수 (누적). 선택 위치를 줄 번호로 쥔 쪽이 맞춘다.
    pub fn dropped(&self) -> u64 {
        self.st.dropped
    }

    pub fn bells(&self) -> u32 {
        self.st.bells
    }

    /// 해석하지 않고 버린 코드 수.
    pub fn unknown(&self) -> u32 {
        self.st.unknown
    }

    /// 앱이 넣는 표시 줄. 쓰던 줄이 있으면 다음 줄로 넘기고, 표시 뒤에는 빈 줄에 커서를 둔다.
    pub fn mark(&mut self, text: &str) {
        let s = &mut self.st;
        if !s.lines[s.row].cells.is_empty() {
            s.newline();
        }
        let r = s.row;
        s.lines[r] = Line { cells: text.chars().map(|ch| Cell { ch, attr: Attr::PLAIN }).collect(), mark: true };
        s.newline();
        s.attr = Attr::PLAIN;
        s.insert = false;
        s.cursor_visible = true;
    }

    /// 화면과 스크롤백을 모두 지운다.
    pub fn clear(&mut self) {
        let s = &mut self.st;
        s.dropped += s.lines.len() as u64;
        s.lines.clear();
        s.lines.push_back(Line::default());
        s.row = 0;
        s.col = 0;
    }
}

impl Screen {
    fn top(&self) -> usize {
        self.lines.len().saturating_sub(self.rows)
    }

    fn line(&mut self) -> &mut Line {
        let r = self.row;
        &mut self.lines[r]
    }

    /// 화면 안 `r` 번째 줄로 (없으면 만든다).
    fn goto_row(&mut self, r: usize) {
        let abs = self.top() + r.min(self.rows - 1);
        while self.lines.len() <= abs {
            self.lines.push_back(Line::default());
        }
        self.row = abs;
    }

    fn newline(&mut self) {
        self.col = 0;
        if self.row + 1 < self.lines.len() {
            self.row += 1;
            return;
        }
        self.lines.push_back(Line::default());
        self.row += 1;
        while self.lines.len() > self.cap + self.rows {
            self.lines.pop_front();
            self.row -= 1;
            self.dropped += 1;
        }
    }

    fn put(&mut self, ch: char) {
        if self.cols > 0 && self.col >= self.cols {
            self.newline();
        }
        let (col, cols, insert) = (self.col, self.cols, self.insert);
        let cell = Cell { ch, attr: self.attr };
        let l = self.line();
        if l.cells.len() < col {
            l.cells.resize(col, Cell::BLANK);
        }
        if insert {
            l.cells.insert(col, cell);
            if cols > 0 {
                l.cells.truncate(cols);
            }
        } else if col < l.cells.len() {
            l.cells[col] = cell;
        } else {
            l.cells.push(cell);
        }
        self.col += 1;
    }

    fn clamp_col(&self, c: usize) -> usize {
        if self.cols > 0 {
            c.min(self.cols - 1)
        } else {
            c
        }
    }

    /// 화면 지우기 (ESC[nJ). 지운 줄은 스크롤백으로 밀지 않고 그 자리에서 비운다.
    fn erase_display(&mut self, mode: u16) {
        let (top, row, col) = (self.top(), self.row, self.col);
        match mode {
            0 => {
                self.lines[row].cells.truncate(col);
                for l in self.lines.iter_mut().skip(row + 1) {
                    l.cells.clear();
                }
            }
            1 => {
                for l in self.lines.iter_mut().skip(top).take(row - top) {
                    l.cells.clear();
                }
                blank(&mut self.lines[row], 0, col + 1);
            }
            _ => {
                for l in self.lines.iter_mut().skip(top) {
                    l.cells.clear();
                    l.mark = false;
                }
            }
        }
    }

    fn erase_line(&mut self, mode: u16) {
        let col = self.col;
        let l = self.line();
        match mode {
            0 => l.cells.truncate(col),
            1 => blank(l, 0, col + 1),
            _ => l.cells.clear(),
        }
    }

    fn sgr(&mut self, params: &Params) {
        let mut it = params.iter().flat_map(|p| p.iter().copied());
        let mut any = false;
        while let Some(p) = it.next() {
            any = true;
            let a = &mut self.attr;
            match p {
                0 => *a = Attr::PLAIN,
                1 => a.bold = true,
                4 => a.underline = true,
                7 => a.reverse = true,
                22 => a.bold = false,
                24 => a.underline = false,
                27 => a.reverse = false,
                30..=37 => a.fg = Color::Idx((p - 30) as u8),
                39 => a.fg = Color::Default,
                40..=47 => a.bg = Color::Idx((p - 40) as u8),
                49 => a.bg = Color::Default,
                90..=97 => a.fg = Color::Idx((p - 90 + 8) as u8),
                100..=107 => a.bg = Color::Idx((p - 100 + 8) as u8),
                38 | 48 => {
                    let c = match it.next() {
                        Some(5) => it.next().map(|n| Color::Idx(n as u8)),
                        Some(2) => match (it.next(), it.next(), it.next()) {
                            (Some(r), Some(g), Some(b)) => Some(Color::Rgb(r as u8, g as u8, b as u8)),
                            _ => None,
                        },
                        _ => None,
                    };
                    match (p, c) {
                        (38, Some(c)) => a.fg = c,
                        (48, Some(c)) => a.bg = c,
                        _ => self.unknown += 1,
                    }
                }
                _ => self.unknown += 1,
            }
        }
        if !any {
            self.attr = Attr::PLAIN;
        }
    }
}

/// `from..to` 칸을 빈칸으로 (줄이 짧으면 있는 만큼).
fn blank(l: &mut Line, from: usize, to: usize) {
    let to = to.min(l.cells.len());
    for c in l.cells.iter_mut().take(to).skip(from) {
        *c = Cell::BLANK;
    }
}

/// 첫 값, 0 이나 없으면 `def`.
fn arg(params: &Params, i: usize, def: u16) -> u16 {
    match params.iter().nth(i).and_then(|p| p.first().copied()) {
        Some(0) | None => def,
        Some(v) => v,
    }
}

impl Perform for Screen {
    fn print(&mut self, c: char) {
        self.put(c);
    }

    fn execute(&mut self, b: u8) {
        match b {
            // LF 는 줄 처음으로도 (baram-term 과 같다, 60 7절)
            b'\n' | 0x0B | 0x0C => self.newline(),
            b'\r' => self.col = 0,
            0x08 => self.col = self.col.saturating_sub(1),
            b'\t' => self.col = self.clamp_col((self.col / TAB + 1) * TAB),
            0x07 => self.bells += 1,
            0x00 => {}
            _ => self.unknown += 1,
        }
    }

    fn csi_dispatch(&mut self, params: &Params, inter: &[u8], ignore: bool, action: char) {
        if ignore {
            self.unknown += 1;
            return;
        }
        let n = arg(params, 0, 1) as usize;
        let private = inter == b"?";
        match (action, private) {
            ('A', false) => self.row = self.row.saturating_sub(n).max(self.top()),
            ('B', false) => {
                let r = self.row - self.top() + n;
                self.goto_row(r);
            }
            ('C', false) => self.col = self.clamp_col(self.col + n),
            ('D', false) => self.col = self.col.saturating_sub(n),
            ('G' | '`', false) => self.col = self.clamp_col(n - 1),
            ('d', false) => self.goto_row(n - 1),
            ('H' | 'f', false) => {
                self.goto_row(arg(params, 0, 1) as usize - 1);
                self.col = self.clamp_col(arg(params, 1, 1) as usize - 1);
            }
            ('J', false) => self.erase_display(arg(params, 0, 0)),
            ('K', false) => self.erase_line(arg(params, 0, 0)),
            ('P', false) => {
                let col = self.col;
                let l = self.line();
                if col < l.cells.len() {
                    let end = (col + n).min(l.cells.len());
                    l.cells.drain(col..end);
                }
            }
            ('@', false) => {
                let (col, cols) = (self.col, self.cols);
                let l = self.line();
                if col < l.cells.len() {
                    for _ in 0..n {
                        l.cells.insert(col, Cell::BLANK);
                    }
                    if cols > 0 {
                        l.cells.truncate(cols);
                    }
                }
            }
            ('X', false) => {
                let col = self.col;
                blank(self.line(), col, col + n);
            }
            ('m', false) => self.sgr(params),
            ('h' | 'l', _) => {
                let on = action == 'h';
                for p in params.iter().filter_map(|p| p.first().copied()) {
                    match (p, private) {
                        (4, false) => self.insert = on,
                        (25, true) => self.cursor_visible = on,
                        _ => self.unknown += 1,
                    }
                }
            }
            ('s', false) => self.saved = (self.row - self.top(), self.col, self.attr),
            ('u', false) => {
                let (r, c, a) = self.saved;
                self.goto_row(r);
                self.col = c;
                self.attr = a;
            }
            _ => self.unknown += 1,
        }
    }

    fn esc_dispatch(&mut self, inter: &[u8], _ignore: bool, b: u8) {
        match (inter, b) {
            ([], b'7') => self.saved = (self.row - self.top(), self.col, self.attr),
            ([], b'8') => {
                let (r, c, a) = self.saved;
                self.goto_row(r);
                self.col = c;
                self.attr = a;
            }
            _ => self.unknown += 1,
        }
    }

    fn osc_dispatch(&mut self, _params: &[&[u8]], _bell: bool) {
        self.unknown += 1;
    }

    fn hook(&mut self, _params: &Params, _inter: &[u8], _ignore: bool, _action: char) {
        self.unknown += 1;
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use alloc::vec;

    fn text(t: &Term) -> Vec<String> {
        (0..t.len()).map(|i| t.line(i).unwrap().text()).collect()
    }

    fn term(bytes: &[u8]) -> Term {
        let mut t = Term::new(100);
        t.resize(80, 24);
        t.feed(bytes);
        t
    }

    #[test]
    fn prompt_and_echo() {
        let t = term(b"\n\rcli# help\n\r");
        assert_eq!(text(&t), vec!["", "cli# help", ""]);
        assert_eq!(t.cursor(), (2, 0));
    }

    /// 펌웨어 백스페이스: `\b \b ESC[1P`.
    #[test]
    fn firmware_backspace() {
        let t = term(b"cli# abc\x08 \x08\x1b[1P");
        assert_eq!(text(&t), vec!["cli# ab"]);
        assert_eq!(t.cursor(), (0, 7));
    }

    /// 가운데 넣기 `ESC[4h x ESC[4l`, 가운데 지우기 `ESC[1P`.
    #[test]
    fn firmware_insert_and_delete() {
        let mut t = term(b"cli# ac\x1b[D\x1b[4hb\x1b[4l");
        assert_eq!(text(&t), vec!["cli# abc"]);
        assert_eq!(t.cursor(), (0, 7));
        t.feed(b"\x1b[1D\x1b[1P");
        assert_eq!(text(&t), vec!["cli# ac"]);
    }

    /// 이력: 커서를 줄 처음으로 (`ESC[nD`), 글자 지우고 (`ESC[nP`), 새 줄을 쓴다.
    #[test]
    fn firmware_history_redraw() {
        let t = term(b"cli# imu info\x1b[8D\x1b[8Pled");
        assert_eq!(text(&t), vec!["cli# led"]);
    }

    #[test]
    fn colors_and_reset() {
        let t = term(b"\x1b[1;32mOK\x1b[0m x \x1b[38;5;200mA\x1b[38;2;1;2;3mB");
        let l = t.line(0).unwrap();
        assert_eq!(l.cells[0].attr.fg, Color::Idx(2));
        assert!(l.cells[0].attr.bold);
        assert_eq!(l.cells[2].attr, Attr::PLAIN);
        assert_eq!(l.cells[5].attr.fg, Color::Idx(200));
        assert_eq!(l.cells[6].attr.fg, Color::Rgb(1, 2, 3));
        assert!(l.styled());
        assert_eq!(t.unknown(), 0);
    }

    #[test]
    fn cursor_position_and_erase() {
        let mut t = Term::new(100);
        t.resize(10, 3);
        t.feed(b"aaaa\nbbbb\ncccc\x1b[2;3HX\x1b[K");
        assert_eq!(text(&t), vec!["aaaa", "bbX", "cccc"]);
        t.feed(b"\x1b[2J\x1b[Hz");
        assert_eq!(text(&t), vec!["z", "", ""]);
    }

    #[test]
    fn wrap_and_tab() {
        let mut t = Term::new(100);
        t.resize(4, 5);
        t.feed(b"abcdef\n\tx");
        assert_eq!(text(&t), vec!["abcd", "ef", "   x"]);
    }

    #[test]
    fn cursor_up_stays_on_screen() {
        let mut t = Term::new(100);
        t.resize(10, 2);
        t.feed(b"1\n2\n3\x1b[9AX");
        assert_eq!(text(&t), vec!["1", "2X", "3"]);
    }

    #[test]
    fn save_restore_and_hide() {
        let t = term(b"ab\x1b7cd\x1b8X\x1b[?25l");
        assert_eq!(text(&t), vec!["abXd"]);
        assert!(!t.cursor_visible());
    }

    #[test]
    fn scrollback_cap() {
        let mut t = Term::new(3);
        t.resize(10, 2);
        for i in 0..10 {
            t.feed(alloc::format!("{i}\n").as_bytes());
        }
        assert_eq!(t.len(), 5);
        assert_eq!(t.dropped(), 6);
        assert_eq!(text(&t), vec!["6", "7", "8", "9", ""]);
    }

    #[test]
    fn mark_line() {
        let mut t = term(b"cli# ");
        t.mark("-- reconnected --");
        assert_eq!(text(&t), vec!["cli# ", "-- reconnected --", ""]);
        assert!(t.line(1).unwrap().mark);
        assert_eq!(t.cursor(), (2, 0));
    }

    #[test]
    fn unknown_is_counted_not_printed() {
        let t = term(b"a\x1b]0;title\x07\x1b[6nb");
        assert_eq!(text(&t), vec!["ab"]);
        assert_eq!(t.unknown(), 2);
    }
}
