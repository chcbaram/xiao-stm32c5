//! 화면과 상관없는 모델. `no_std` + `alloc`.
//!
//! 로그 줄 버퍼(62), 터미널 화면 모델(69), 스트림 시계열 버퍼(64), 자세 계산(64-2), 정답 있는 가상 IMU · 지표(64b-1).
#![no_std]
#![forbid(unsafe_code)]

extern crate alloc;

pub mod attitude;
pub mod log;
pub mod series;
pub mod sim;
pub mod term;
