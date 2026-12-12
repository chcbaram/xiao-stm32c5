# xiao-stm32c5 — Claude Code 작업 규칙

XIAO STM32C5(STM32C5A3CG) 펌웨어. 디버거 없이 USB-C 하나로 작업한다.

## 먼저 읽을 것

**[firmware/docs/README.md](firmware/docs/README.md) 의 "다음 작업"** 이 이어서 할 일의 유일한 목록이다. 맨 위 항목부터 한다.
대화 맥락은 압축되면 사라진다. 이 문서가 인계 지점이다.

- 한 단계를 끝내면 그 단계의 문서(`firmware/docs/NN-*.md`)를 쓴다. 내용은 "무엇을 왜 + 막혔던 지점 + 검증 방법" 이다.
- 같은 때에 docs/README 의 현재 상태 · 다음 작업 · 로드맵 표를 고치고, 날짜를 적는다.
- 확인하지 못한 것은 확인하지 못했다고 적는다. 각 문서 끝의 "확인 필요" 에 남긴다. 안 되는 길도 적는다.

## 절대 하지 않는 것

- **`0x0800_0000` ~ `0x0800_7FFF` (TinyUF2) 에 쓰거나 지우지 않는다.** 디버거가 없으므로 이 영역이 깨지면 BOOT 버튼 + ROM DFU 말고는 살릴 길이 없다. 플래시 드라이버와 부트로더는 이 범위를 거부해야 한다 ([02](firmware/docs/02-memory-map.md)).
- 옵션 바이트(RDP · WRP · nBOOT0 · nSWBOOT0 등)를 바꾸지 않는다. 사용자에게 먼저 묻는다.
- 제조사 도구(STM32CubeMX · CubeIDE · CubeProgrammer · CubeCLT)를 빌드나 기록 경로에 넣지 않는다. 라이브러리는 `src/lib/` 에 파일로 고정한다 ([11](firmware/docs/11-sdk-vendoring.md)).

## 보드와 주고받기

- 기록 (UF2): `cmake --build build --target flash-uf2` — 드라이브가 없으면 CDC 1200 bps 터치로 `XIAOC5BOOT` 를 띄운다(44, 리셋 버튼 필요 없음. 보드가 응답하지 않을 때만 리셋 두 번). CLI `reset uf2` 도 같다. 앱 UF2 는 TAG + 앱을 `0x0801_8000` 부터, 부트로더 UF2 는 `0x0800_8000` 에. 앱에서 `reset boot` 로 부트로더에 머문다.
- 기록 (로드맵 43 이후): USB CDC 다운로드 — `cmake --build build --target flash-cdc` (`tools/download.py`). 앱이 돌고 있으면 앱이 외부 플래시 슬롯에 받고 `MODE_BIT_UPDATE` 리셋 뒤 부트로더가 옮긴다 (46 주 경로). 앱이 없거나 `--direct` 면 부트로더가 바로 받는다 (43). 슬롯은 CLI `boot slot`. 부트로더 자신은 UF2 로만.
- USB 는 컴포짓 CDC 두 채널: **CDC 0 = CLI 전용** (baram-term, 로그를 섞지 않는다), **CDC 1 = 로그 · 데이터 패킷** (GUI · `download.py`, [61](firmware/docs/61-device-protocol.md)). baram-term 이 CLI 포트를 쥐고 있으면 baram-term 스킬로 명령을 보낸다.
- 보드에 무언가를 쓰기 전에 무엇을 어디에 쓰는지 말하고 시작한다.

## 원칙

- 짐작하지 말고 잰다. 디버거가 없으므로 로그 · CLI · 리셋 원인 · 폴트 기록이 유일한 눈이다. 새 기능에는 확인용 CLI 명령을 같이 만든다.
- 구조는 NUCLEO-C5A3ZG(`~/hdd/git/NUCLEO-C5A3ZG/firmware/stm32c5-ai`)와 FRDM-IMXRT1186(`~/hdd/git/FRDM-IMXRT1186/firmware`)을 따른다: `main → bspInit → hwInit → apInit → apMain`, `ap/bsp/hw/common/lib` 계층.
- 주석과 문서는 한국어. 로그 · CLI 출력은 영문.
- 서식: 커밋 전에 `python3 tools/format_diff.py` — 고친 줄이 든 묶음에만 clang-format. 파일 전체 포맷 금지, `hw_def.h` · 제조사 파일 제외, 코드 안에서는 `// clang-format off/on` ([13](firmware/docs/13-coding-rules.md) 8절, 사용자 결정 2026-12-13).
- 드라이버 `.c` 의 함수 배치: 맨 위에 static 프로토타입, 그다음 **공개 인터페이스 함수**, 그 아래 static 내부 함수, 맨 끝에 CLI (사용자 요청, 2026-12-12).
- `static` 은 프로토타입에만 붙이고 함수 본체에는 붙이지 않는다. 프로토타입 없이 정의만 있는 함수만 본체에 `static` (사용자 결정, 2026-12-12, [13](firmware/docs/13-coding-rules.md) 2절).
- 기능은 `ap/modules/<묶음>/` 에 `MODULE_DEF` 로 더한다. 이름 규칙 ([13](firmware/docs/13-coding-rules.md) 코드 규칙, 사용자 결정 2026-12-12 — 목표는 **일관되고 예측 가능한 코드**):
  - 파일: 폴더 이름 = 파일 이름 (`boot/boot.c`). **hw · common 에 같은 이름의 파일이 있으면 `_m`** (`common/log/log_m.c`, `board/led/led_m.c` — diff 목록에서 파일 이름만 보고 hw 쪽과 구분하려고. 이름에 집중하고 덧붙는 것은 구분만 될 만큼, 사용자 결정 2026-12-13). 스레드인지 update 인지는 파일 이름에 넣지 않는다.
  - 모듈 `.c` 의 함수 배치: static 프로토타입 → `MODULE_DEF` → `xxxModuleInit` · `xxxModuleUpdate` · `xxxThread` (static 이어도 맨 처음) → 공개 함수 → static 내부 함수 → CLI (사용자 요청, 2026-12-12).
  - 함수: 모두 모듈 이름으로 시작. `.init` = `xxxModuleInit`, `.update` = `xxxModuleUpdate`, 스레드 본체 = `xxxThread`, 공개 함수 = `xxx` + 동작 (`bootVerifyFirm`, `Module` 은 넣지 않는다). 공개 `xxxInit()` 은 만들지 않는다. `task` 는 쓰지 않는다.
  - 공개 헤더: 모듈 폴더에 같은 이름(`boot/boot.h`). include 줄 = 파일 위치 — 모듈은 `ap/modules` 기준(`"boot/boot.h"`, `"common/event/event.h"`), hw 는 `"log.h"` · 묶음 폴더째 `"usb/usb.h"`. 묶음 폴더는 include 경로에 넣지 않는다.
  - CLI 명령 함수: 파일에 명령이 하나면 `cliCmd`(모든 파일 같은 이름), 여럿이면 `cliCmd` + 명령 이름(`hw_info.c` 의 `cliCmdClock`).
  - hw 드라이버와 같은 이름의 모듈(usb · log · cli)은 공개 함수를 만들지 않는다. 부르는 방향은 한쪽으로만, 반대는 콜백.
  - 함수 포인터 구조체는 구현이 둘 이상 · 있을 수도 없을 수도 있는 모듈 · 큰 API 일 때만, `static const` + `const xxx_api_t *xxxApi(void)`.

## 시험 GUI (`software/baram-xiao-c5`, 로드맵 60~)

- baram-can-studio(`~/hdd/git/baram-can-studio`)의 규칙을 따른다: `proto` 는 no_std · 의존성 없음, `core` 는 no_std + alloc, 화면 스레드에서 블로킹 I/O 금지, 색은 `theme.rs` 에서만, 문구는 `i18n.rs` 에 영어 · 한국어.
- 화면은 보드 종류로 분기하지 않는다. `DEV_INFO` 기능 비트와 모듈 종류(`kind`)만 본다 ([60](firmware/docs/60-gui-architecture.md) 4절).
- 프로토콜 바이트를 바꾸면 [61](firmware/docs/61-device-protocol.md) 과 `proto` 시험, 펌웨어 헤더를 같이 고친다.
- 변경 후: `cargo test --workspace` · `cargo clippy --workspace --all-targets -- -D warnings` · no_std 빌드. 화면을 고쳤으면 캡처(`BARAM_XIAO_C5_SCREENSHOT`)로 Dark · Light 를 직접 본다.
- **README 에 대표 화면을 넣는다** (사용자 요청, 2026-12-12). GUI 가 처음 뜨는 62 부터, 눈에 띄는 기능(터미널 · IMU 3D 상자 · CAN-FD 탭 등)이 들어갈 때마다 그 기능이 **실제로 동작하는 화면**을 캡처해 `software/baram-xiao-c5/docs/images/` 에 두고 저장소 맨 위 `README.md` 와 `software/baram-xiao-c5/README.md` 에 넣는다. 보드가 있으면 실제 보드로, 없으면 가상 장치로 찍고 어느 쪽인지 적는다. 화면이 바뀌면 캡처도 새로 찍는다.
