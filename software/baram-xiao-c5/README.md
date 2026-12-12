# baram-xiao-c5

XIAO STM32C5 시험용 GUI (Rust · eframe/egui). 겉모습과 구조는 baram-can-studio 와 같다.

- 보드의 USB CDC 1 (`XIAO-C5 DATA`) 에 붙어 로그 · 장치 정보 · 모듈 목록 · 스트림 · 파라미터를 다룬다.
- CDC 0 (`XIAO-C5 CLI`) 은 GUI 안의 VT100 터미널로 쓴다. 별도 시리얼 터미널이 필요 없다.
- IMU(LSM6DS3TR-C) 데이터를 그래프와 3D 자세 상자로 본다.
- CAN-FD 버스를 열어 트레이스를 보고 프레임을 보낸다 (한 번 · 보드 주기 송신). baram-can-studio 의 축소판.
- 확장 핀에 기능(모듈)을 더하면, 보드가 알려 주는 설명만으로 범용 패널 · 파라미터 칸이 생긴다. 더 좋은 화면이 필요하면 `ModulePanel` 하나를 더한다.

## 화면

실제 보드(V261213R34)의 IMU 탭, Dark (64-2, 2026-12-13). MODULES 에서 모듈을 누르면 PANELS 에 탭으로 열린다(스트림이 있는 모듈은 연결 때 자동). 탭 막대의 ⧉ 로 별도 창으로 떼고, × 로 닫으면 그 스트림을 끈다. 모듈 앞 원: 흐린 빈 원 = 꺼짐, 초록 빈 원 = 켜짐, 초록 꽉 찬 원 = 스트림 도는 중.

IMU 탭: 보드가 보내는 raw 가속도 · 자이로(208 Hz)로 PC 에서 필터 넷(보완 · Mahony · Madgwick · ESKF, 64b-1)을 함께 돌려, 콤보로 고른 주 필터는 3D 상자로, 비교할 필터는 유령 상자(노란 선)로 그린다. 오른쪽에 roll · pitch · yaw, yaw 흐름, [Yaw 0] · [자이로 보정] · [필터 다시 시작], 고른 두 필터의 파라미터 (이름 왼쪽 · 칸 오른쪽 끝으로 정렬). 상자는 마우스로 끌어 돌리고 휠로 확대, 더블클릭으로 되돌린다. 아래는 같은 스트림의 범용 그래프. 자이로 · 온도가 튀는 것은 이 보드의 잡음이다(31 확인 필요).

실제 보드(V261213R37), Dark (64b-1, 2026-12-13). 주 필터 Mahony, 유령 상자 ESKF. 오른쪽 조작 칸 맨 아래 접힌 **Board settings** (ODR · Acc range · Gyro range) 는 보드 파라미터(`PARAM_DESC`)를 보고 그린 칸 — 고르면 보드에 바로 들어가고 그래프 배율 · 주기가 따라간다. 보드를 기울여 둔 모습. IMU 축: USB = +Y, 오른쪽 = +X, 부품 면 = +Z.

![실제 보드, IMU 탭, Dark](docs/images/64-board-imu-panel-dark.png)

실제 보드(V261213R50)의 CAN 탭, Dark (66b, 2026-12-13). 내부 루프백으로 열고 0x123 (100 ms) · 0x18DAF110 FD+BRS 20 B (250 ms) 를 보드 주기 송신 슬롯으로 보낸 모습 — 보낸 것(TX, 파랑)은 보드의 송신 확인, 받은 것(RX)은 루프백으로 되돌아온 것. 시각 · Δt 는 보드 µs 시계. 도는 줄은 COUNT 칸에 보낸 수 / 횟수.

![실제 보드, CAN 탭, Dark](docs/images/66b-board-can-dark.png)

가상 장치의 CAN 탭, Light. 가상 버스의 가짜 ECU 가 0x100 (100 ms) · 0x18FF5001 (500 ms) 를 보내고, 0x7DF 를 보내면 0x7E8 로 답한다.

![가상 장치, CAN 탭, Light](docs/images/66b-virtual-can-light.png)

가상 장치의 IMU 탭, Light. 가상 IMU 는 정답이 있는 시뮬레이터(`core::sim`, 64b-1) — 정지 · roll 30° · pitch −20° · yaw 90° · 흔들기 시나리오를 되풀이하고, 잡음 · 오프셋은 이 보드에서 잰 값. 사진은 roll 30° · pitch −20° 구간.

![가상 장치, IMU 탭, Light](docs/images/64-virtual-imu-panel-light.png)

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
