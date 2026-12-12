# 66b. GUI CAN-FD 탭

> **끝 (2026-12-13, 펌웨어 V261213R50, 실제 보드 내부 루프백 · 가상 장치).** 펌웨어에 `CAN` 모듈(명령 `0x0300` 대역)을, GUI 에 CAN-FD 탭을 넣었다. 명령 페이로드를 baram-can-studio(판 2)와 같게 두어 GUI 는 그쪽 `baram-can-proto` · `baram-can-core` 크레이트를 그대로 쓴다. 탭은 baram-can-studio 의 축소판이다 — 긴 분석(DBC · 신호 · 필터 · 재생)은 baram-can-studio 로 한다.

![실제 보드, CAN 탭, 내부 루프백, Dark](../../software/baram-xiao-c5/docs/images/66b-board-can-dark.png)

---

## 1. 만든 것

### 펌웨어

| 파일 | 내용 |
|---|---|
| `ap/modules/board/can/can_m.c` | stm32g4-fdcan 의 `ap/thread/manage/can.cpp` 를 C 로 옮겼다 (사용자 지적: cpp 일 필요 없음). OPEN · CLOSE · DATA · ERR_INFO · SET/GET_FILTER · RX2 묶음(`CAN_RX`, 1 ms 또는 480 B) · `CAN_STAT`(1 초) · 주기 송신 슬롯 8 · PERIODIC_STAT · TIMING_SET/GET/CONST. 버스 상태가 바뀌면 `CAN_ERR_INFO` EVENT. USB 가 끊기면 버스를 닫는다. CLI `canbus info` |
| `ap/modules/common/dev/dev.h` · `cmd/process/cmd_dev.c` | `dev_mod_t` 에 `process` · `update` 콜백 — **모듈 명령은 모듈이 갖는다** (cmd → dev → 모듈, [63](63-dev-module.md) 3절, 사용자 결정) |
| `hw/driver/cdc.c` (앱 · 부트로더) | `cdcTxFree(ch)` — 묶음을 보내기 전에 자리를 본다 (fdcan 프로젝트의 `cdcTxFree(void)` 를 채널 판으로, 사용자 승인) |
| `common/err_code.h` | `ERR_CAN_NOT_OPEN 0x0040` · `ERR_CAN_BAD_PARAM 0x0041` |

명령 번호 = `0x0300 + (baram-can-studio 번호 − 0x0110)` ([61](61-device-protocol.md) 3절). 받은 프레임은 TYPE=CAN(0x05), 상태 · 수는 TYPE=EVENT.

### GUI

| 곳 | 내용 |
|---|---|
| `Cargo.toml` | `baram-can-proto` · `baram-can-core` 를 git 의존성으로, 커밋 고정 (`chcbaram/baram-can-studio`, 공개 저장소) |
| `proto::can` | 0x0300 대역 번호 · `from_studio` · `to_studio` · 이름. `PacketType::Can` (0x05). 의존성은 그대로 없음 |
| `backend` | `Job::Can(cmd, data)` → 응답 `Event::CanResp`. **`Job::CanSend` — `CAN_DATA` 는 펌웨어가 응답하지 않아 보내기만 한다** (`Link::send`). 수신 스레드가 TYPE=CAN 과 CAN 대역 EVENT 를 `Event::Can` 으로 |
| `panels/can.rs` | 열기 설정(모드 NORMAL · MONITOR · LOOPBACK 내부 · 외부, CLASSIC · FD · FD+BRS, nominal · data 속도, 자동 재전송, bus-off 자동 복구) · 상태 줄(버스 상태 · TEC/REC · RX/TX · 놓침 · 부하) · 트레이스(멈춤 · 지우기 · 따라가기 · CSV 저장) · 송신 표(최대 8 줄 = 보드 슬롯 8, LEN 고르기, 한 번 · 주기 송신, 도는 동안 COUNT 칸에 보낸 수). 버스는 늘 RX2 로 연다 — 보낸 것도 송신 확인 레코드로 보드 µs 시각에 찍힌다 |
| 가상 장치 (`backend/virtual_can.rs`) | 같은 바이트를 내는 가상 버스 + 가짜 ECU (0x100 · 100 ms, 0x18FF5001 · 500 ms, 0x7DF 에 0x7E8 로 답). 루프백이면 보낸 것이 되돌아온다. TIMING_* 는 흉내 내지 않는다 |
| 캡처 (`dev.rs`) | `BARAM_XIAO_C5_SCREENSHOT_CAN=1 · loopback` — 연결 뒤 버스를 열고 송신 줄을 보낸다 |

탭은 `MOD_LIST` 에 종류 CAN(0x0030)이 있을 때만 생긴다. 보드 종류로 나누지 않는다 ([60](60-gui-architecture.md) 4절). 모듈 이름은 `CAN` (처음 `CAN2` 였다가 사용자 요청으로).

## 2. 막혔던 곳

- **`cmdCanInit()` 공개 함수** — 처음엔 `cmd/process/cmd_can.c` 에 두고 cmd 가 불렀다. 모듈은 공개 `xxxInit()` 을 만들지 않는 규칙에 걸려(사용자 지적) 모듈로 옮겼다. "cmd_can.c 안에 MODULE_DEF 만 더하면 되지 않나" 도 됐지만, 기능 하나가 파일 하나에 있고 앞으로 확장 핀 모듈(66)도 같은 길을 쓰도록 `process` · `update` 콜백으로 정했다.
- **baram-can-proto 의 `Mode` 에 LOOPBACK_EXT(3) 가 없다** — 이 보드의 확장이다. OPEN 바이트를 만든 뒤 첫 바이트만 덮어쓴다.
- **트레이스 스크롤이 떨렸다** (사용자 지적). 줄을 `label` 로 그리면 실제 높이가 `show_rows` 에 준 높이와 조금 달라 내용 높이가 매 프레임 바뀌고 따라가기 위치가 흔들렸다. 줄을 정확한 높이로 직접 그리고(`allocate_exact_size` + `painter.text`), 상태 줄은 접히지 않게 한 줄로. 중간에 줄 간격을 두 번 세어 끝에 빈칸이 생긴 것도 고쳤다 (egui 가 간격을 더한다).
- **송신 표 상자 크기가 제각각 · 1200 폭에서 잘림** (사용자 지적). `Grid` 는 지난 프레임의 칸 폭으로 놓아서, DATA 칸 폭을 재며 맞추면 한 프레임씩 늦어 칸이 겹쳤다. 칸마다 폭을 정하고 DATA 만 남는 폭을 받는 줄로 다시 썼다 — Remove 가 늘 오른쪽 끝(사용자 요청), 값 칸 · 단추 폭이 같다.
- **트레이스 칸 이름** — "DLC" 칸에 실제로는 바이트 길이가 찍혔다. LEN 으로 바꾸고, 송신 표에도 LEN 고르기를 넣었다 (사용자 결정).
- **`format_diff.py` 와 이름 바꾼 파일** — 이름을 바꾼 `cmd_m.c` 를 새 파일로 보고 고치지 않은 줄까지 서식을 바꿨다. 되돌리고 고친 줄만 남겼다. 이름을 바꾼 파일은 서식 검사 뒤 diff 를 본다.

## 3. 같이 정한 것

- [x] 모듈 명령은 `dev_mod_t` 의 `process` · `update` 콜백으로 ([63](63-dev-module.md))
- [x] 모듈 파일 이름: hw · common 에 같은 이름이 있으면 `_m` — diff 목록에서 파일 이름만 보고 구분하려고 (사용자 결정, [13](13-coding-rules.md))
- [x] **CAN 모듈은 자기 스레드로 간다** (사용자 의견, 2026-12-13) — 지금은 cmd 스레드의 `update`(1 ms 폴링)에서 돈다. cmd 가 오래 걸리는 일(외부 플래시 지우기 등)을 하면 RX 큐 32 개(1M classic 약 4 ms)가 넘칠 수 있고, 주기 송신이 1 ms 단위로 흔들린다(9999 ~ 10423 µs). 할 것: `canThread`, 송신 `cmd_t` 따로, CDC 1 쓰기는 `uartLock`, 명령은 큐로 넘기기. → **끝** ([66b-can-thread](66b-can-thread.md), V261213R52). 명령은 큐 대신 모듈 잠금으로

## 4. 검증

| 무엇 | 결과 |
|---|---|
| 펌웨어 명령 (파이썬 `can_test.py`, R49) | TIMING_CONST 80 MHz · OPEN 루프백 FD+BRS 1M/5M · DATA 5 개 → RX2 레코드 10 (확인 5 · 받음 5) · 주기 10 ms × 10 (dt 9999 ~ 10423 µs) · ERR_INFO · CLOSE 뒤 0x40 |
| GUI + 실제 보드 (V261213R50, 내부 루프백, 500K / 2M FD+BRS) | 0x123 100 ms · 0x18DAF110 FD+BRS 20 B 250 ms 를 보드 슬롯으로 → 받은 것 · 보낸 것 같은 수, 간격 99.9 ~ 100.0 · 249.9 ms, 놓침 0, ACTIVE · TEC/REC 0 |
| 가상 장치 | ECU 프레임 · 주기 송신 · 0x7DF → 0x7E8 · PERIODIC_STAT |
| `cargo test --workspace` | 통과 (proto 번호표, 가상 CAN 루프백 · 슬롯, 패널 OPEN 바이트 · RX2 풀기, baram-can-studio 번호와 대응) |
| clippy `-D warnings` · no_std 빌드 | 통과 |
| 화면 | Dark · Light, 1200 · 1600 폭 캡처 |

## 확인 필요

- **실제 CAN 버스** (다른 노드와 ACK · 오류 · bus-off). 지금은 내부 루프백만
- 부트로더의 `cdcTxFree` 는 빌드만 (부트로더는 CAN 을 쓰지 않는다)
- 높은 부하에서 놓침 — 스레드로 바꾼 뒤 1M classic 몰아 보내기 · 주기 0.5 ms 는 놓침 0 ([66b-can-thread](66b-can-thread.md)). FD 짧은 프레임으로 꽉 찬 버스는 아직
- PERIODIC_STAT 이 멈추는 순간 `sent` 가 하나 적게 보일 때 (G4 와 같은 동작)
- 수신 필터 · 비트 타이밍 직접 설정은 탭에 없다 (펌웨어 명령은 있음)
- 탭 순서는 연 순서다. 끌어서 옮기기는 없다
- CSV 는 `~/Downloads` 에 고정 이름(`xiao-c5-can-<유닉스 초>.csv`)으로. 저장 창은 없다
