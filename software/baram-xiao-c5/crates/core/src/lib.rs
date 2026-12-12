//! 화면과 상관없는 모델. `no_std` + `alloc`.
//!
//! 로그 줄 버퍼(62), 터미널 화면 모델(69). 시계열 버퍼 · 자세 계산(64)이 여기에 붙는다.
#![no_std]
#![forbid(unsafe_code)]

extern crate alloc;

pub mod log;
pub mod term;
