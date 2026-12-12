# baram-xiao-c5

XIAO STM32C5 시험용 GUI (Rust · eframe/egui). 겉모습과 구조는 baram-can-studio 와 같다.

- 보드의 USB CDC 1 (`XIAO-C5 DATA`) 에 붙어 로그 · 장치 정보 · 모듈 목록 · 스트림 · 파라미터를 다룬다.
- CDC 0 (`XIAO-C5 CLI`) 은 GUI 안의 VT100 터미널로 쓴다. 별도 시리얼 터미널이 필요 없다.
- IMU(LSM6DS3TR-C) 데이터를 그래프와 3D 자세 상자로 본다.
- 확장 핀에 기능(모듈)을 더하면, 보드가 알려 주는 설명만으로 범용 패널 · 파라미터 칸이 생긴다. 더 좋은 화면이 필요하면 `ModulePanel` 하나를 더한다.

## 화면

실제 보드(V261213R34)의 IMU 스트림, Dark (64-1, 2026-12-13). 모듈 목록에서 스트림이 있는 IMU 를 보고 범용 그래프를 연다 — 같은 단위끼리 한 띠(g · dps · °C), 가로축은 보드 시각. 208 Hz, 놓친 패킷 0. 보드는 가만히 놓여 있고, 자이로 · 온도가 튀는 것은 이 칩의 잡음이다(31 확인 필요).

![실제 보드, IMU 스트림, Dark](docs/images/64-board-imu-stream-dark.png)

가상 장치의 IMU 스트림(천천히 기울고 도는 움직임 + 잡음), Light · 한국어.

![가상 장치, IMU 스트림, Light](docs/images/64-virtual-imu-stream-light.png)

실제 보드(V261213R32)에 붙어 GUI 안의 터미널로 `imu info` 를 친 모습, Dark (69, 2026-12-13). 보드에 아직 DEV_INFO 가 없어(63) MODULES 는 비어 있다.

![실제 보드, 터미널, Dark](docs/images/69-board-terminal-dark.png)

가상 장치, Light. 가짜 CLI 의 `color` — `[OK]` · `[W_]` · `[E_]` 강조와 16 색. 63 의 DEV_INFO · MOD_LIST 를 흉내 내 모듈 목록이 보인다.

![가상 장치, 터미널, Light](docs/images/69-virtual-terminal-light.png)

## 실행

```bash
cargo run -p baram-xiao-c5
```

VSCode 에서 저장소 맨 위를 열었으면 태스크 `gui-run` (릴리스 `gui-run-release`, 검사 `gui-check`).

- 보드(`CAFE:40C5`)를 일련번호로 찾아 CLI · DATA 포트를 묶는다. 연결 줄에서 보드 또는 `VIRTUAL` 을 고른다.
- 포트를 직접 줄 때: `BARAM_XIAO_C5_PORT=/dev/cu.usbmodemXXXX3`.
- 스트림: 가운데 PANELS 의 `Start` 로 켠다. 창 2 · 5 · 10 s, `Pause` 로 멈춰 본다. 다시 연결되면 켜 두었던 스트림을 다시 켠다.
- 터미널: 아래 패널 TERMINAL 탭을 누르고 친다. CLI 포트를 baram-term 이 쥐고 있으면 `BUSY` — 닫고 다시 연결한다.
- 화면 캡처: `BARAM_XIAO_C5_SCREENSHOT=/tmp/shot.png BARAM_XIAO_C5_SCREENSHOT_CONNECT=virtual BARAM_XIAO_C5_SCREENSHOT_TYPE='help;' cargo run -p baram-xiao-c5` (`_THEME` · `_LANG` · `_SIZE` · `_MENU` · `_WAIT` · `_TAB` · `_TYPE` · `_STREAM`, [src/dev.rs](crates/app/src/dev.rs)).

## 검사

```bash
cargo test --workspace
cargo clippy --workspace --all-targets -- -D warnings
cargo build -p baram-xiao-c5-proto -p baram-xiao-c5-core --target thumbv8m.main-none-eabihf
```

설계는 [../../firmware/docs/60-gui-architecture.md](../../firmware/docs/60-gui-architecture.md), 규격은 [61-device-protocol.md](../../firmware/docs/61-device-protocol.md), 단계 기록은 [62-gui-skeleton.md](../../firmware/docs/62-gui-skeleton.md) · [69-gui-terminal.md](../../firmware/docs/69-gui-terminal.md).
