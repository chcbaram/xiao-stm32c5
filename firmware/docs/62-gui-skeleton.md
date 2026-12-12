# 62. GUI 뼈대 (`baram-xiao-c5`)

> 시험 GUI 의 첫 단계: 워크스페이스, 테마 · 문구, 보드 찾기 · 연결, 로그, 가상 장치, 화면 캡처. 실제 보드(V261213R32)에 붙어 INFO · VERSION 과 로그를 받는 것을 확인했다 (2026-12-13).
> 관련: [60](60-gui-architecture.md) 구조 · [61](61-device-protocol.md) 프로토콜 · 코드 `software/baram-xiao-c5`

---

## 1. 만든 것

```
software/baram-xiao-c5/
  Cargo.toml            워크스페이스 (proto · core · app), rust 1.85+
  rust-toolchain.toml   stable + thumbv8m.main-none-eabihf (no_std 확인용)
  crates/proto/         no_std · 의존성 없음 — 패킷 · 명령 번호 · 오류 코드 · BootInfo · Version · DevInfo · ModList
  crates/core/          no_std + alloc — LogBuf (줄 나누기 · 수준 · 개수 제한)
  crates/app/           eframe 0.37 · serialport 4.10
    src/app.rs          화면: 메뉴 · 연결 줄 · DEVICE · MODULES · PANELS · LOG · 상태 줄
    src/backend/        일꾼 스레드 · 보드 찾기(xiao.rs) · 가상 장치(virtual_dev.rs)
    src/theme.rs        baram-can-studio 에서 그대로 가져옴 (색은 여기서만)
    src/i18n.rs         영어 · 한국어
    src/dev.rs          화면 캡처 (BARAM_XIAO_C5_SCREENSHOT)
```

| 항목 | 내용 |
|---|---|
| 보드 찾기 | VID:PID `CAFE:40C5` 포트를 USB 일련번호(칩 UID)로 묶어 보드 하나 = 항목 하나. 인터페이스 0 = CLI, 2 = DATA. 번호를 주지 않는 OS 는 경로 이름 순서. macOS 의 `/dev/tty.*` 는 뺀다. `BARAM_XIAO_C5_PORT` 로 DATA 포트를 직접 줄 수 있다 |
| 연결 | DATA(CDC 1) 만 연다 (115200, DTR 켬). 열리면 INFO → VERSION → DEV_INFO → MOD_LIST 를 차례로 묻는다(각 500 ms). DEV_INFO 가 없으면 "63 전" 으로 보이고 계속 간다 |
| 일꾼 스레드 | 화면 스레드는 블로킹 I/O 를 하지 않는다. `Job`(Connect · Reconnect · Disconnect)을 보내고 `Event`(Log · BoardLog · Connected · Disconnected · Lost)를 받는다. 받는 스레드가 따로 돌며 RESP 는 기다리는 쪽에, LOG 는 로그로 |
| 끊김 | 읽기 오류면 `Lost` → 1 초마다 같은 일련번호의 보드를 다시 찾아 붙는다 (리셋 · 다운로드 뒤) |
| 로그 | 보드 LOG 패킷 + 앱 자신의 줄. `[OK]` · `[E_]` · `[W_]` 로 색. 시각은 앱이 받은 때 |
| 상태 줄 | 상태 · RX KB/s · 깨진 패킷 수 · 로그 줄 수 |
| 가상 장치 | 앱 안의 가짜 보드. **바이트로** 주고받는다 — 보드 스레드가 `proto` 로 명령을 풀고 응답 · LOG 를 만든다. 그래서 가상 장치로 통과한 코드가 실제 보드에서도 같은 길로 돈다. 63 의 DEV_INFO · MOD_LIST 를 펌웨어보다 먼저 흉내 낸다 |
| 화면 캡처 | `BARAM_XIAO_C5_SCREENSHOT=<png>` 와 `_THEME` · `_LANG` · `_SIZE` · `_MENU` · `_CONNECT`(virtual · board) · `_WAIT`. 저장된 설정은 바꾸지 않는다 |
| 설정 | 테마 · 언어 · 로그 창 · 마지막 장치를 eframe 저장소에 |

실행:

```bash
cd software/baram-xiao-c5
cargo run -p baram-xiao-c5
BARAM_XIAO_C5_SCREENSHOT=/tmp/shot.png BARAM_XIAO_C5_SCREENSHOT_CONNECT=virtual cargo run -p baram-xiao-c5
```

## 2. 왜 이렇게

- **proto 는 baram-can-studio 의 `packet.rs` 를 그대로 가져왔다** (1c8b318). 펌웨어의 cmd 패킷(`02 FD`)이 같은 모양이다. 타입 `STREAM 0x07` 만 더했다 (61).
- **DATA 포트만 연다.** CLI 포트는 지금 baram-term 이 쥐고 있다. GUI 안의 터미널은 69 에서 CLI 포트를 연다. 그때까지 DEVICE 에 CLI 경로만 보인다.
- **화면은 보드 종류로 가르지 않는다.** DEV_INFO 의 기능 비트와 MOD_LIST 의 `kind` 만 본다 (60 4절). 지금 보드는 DEV_INFO 가 없어 MODULES 가 비어 있다.
- 테마는 baram-can-studio 의 `theme.rs` 를 고치지 않고 가져왔다. 아직 안 쓰는 함수가 있어 파일에 `#![allow(dead_code)]` 를 둔다.

## 3. 확인 (2026-12-13)

| 항목 | 결과 |
|---|---|
| `cargo test --workspace` | proto 10 · core 3 · app 3 통과 |
| `cargo clippy --workspace --all-targets -- -D warnings` | 경고 없음 |
| no_std | `proto` · `core` 를 `thumbv8m.main-none-eabihf` 로 빌드 |
| 가상 장치 | ONLINE, DEVICE · MODULES(SYSTEM · LED · BUTTON · IMU) · 부팅 로그 · 2 초마다 로그 |
| 실제 보드 (V261213R32) | `XIAO-C5 003E0070` 로 묶여 찾음, DATA `…141103` · CLI `…141101`. INFO · VERSION(`XIAO-C5-FW V261213R32`, TAG 112840 B crc 9AB2) 받음, DEV_INFO 없음 표시, 보드 로그 52 줄 |
| 화면 | Dark · Light 캡처를 눈으로 봄 — `software/baram-xiao-c5/docs/images/` |

![실제 보드, Dark](../../software/baram-xiao-c5/docs/images/62-board-dark.png)

## 4. 막혔던 것

- 가져온 `theme.rs` 에 아직 안 쓰는 함수 경고 → 파일 단위 `allow(dead_code)`. 쓰게 되면 지운다.
- clippy `type_complexity` (`(Box<dyn Read + Send>, Box<dyn Write + Send>)`) → `backend::Rd` · `Wr` 별칭.
- 처음 1200 px 폭에서 연결 줄의 버전 글자가 잘려 보였다. 지금 캡처(기본 크기)에서는 잘리지 않는다.

## 확인 필요

- [ ] Windows · Linux 에서 포트 묶기 (인터페이스 번호를 주는지). macOS 만 봤다
- [ ] 보드 리셋 · `flash-cdc` 뒤 자동 다시 붙기 — 코드는 있고 실제 보드로 재지 않았다
- [ ] RX KB/s 는 지금 로그만 받아 0.0 이다. 스트림(64)에서 935 KB/s (22) 와 비교한다
- [ ] 보드 로그 시각이 앱이 받은 때다. 보드 시각을 실을지는 61 과 함께 정한다
