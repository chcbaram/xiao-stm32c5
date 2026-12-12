# 13. 코드 규칙

> 앱(`stm32c5-fw`)과 부트로더(`stm32c5-boot`)에 같이 쓰는 이름 · 배치 · include 규칙. **목표는 일관되고 예측 가능한 코드**다 — 이름만 보고 어디에 있는지, 어떻게 도는지, 밖에서 불러도 되는지 알 수 있어야 한다(사용자, 2026-12-12). 디버거가 없으므로 `.map` · `nm` · `grep` · 로그에 찍힌 함수 이름이 곧 위치 정보다.
> 관련: [12](12-project-skeleton.md) 디렉터리 · 계층 · 빌드

---

## 1. 계층

| 계층 | 할 일 | 부를 수 있는 것 |
|---|---|---|
| `ap` | 기능 · 모듈 · CLI 명령 | `hw` 의 공개 헤더 (`common/hw/include`), 다른 모듈의 공개 헤더 |
| `hw` | 드라이버. HAL 을 감싼다 | `bsp`, `lib`, `common` |
| `bsp` | 클럭 · 시간 · 점프 · 장치 파일 | `lib` |
| `common` | 칩과 무관한 코드 | 표준 C 만 |

- `ap` 에서 `stm32c5xx_hal_*.h` 를 include 하지 않는다.
- 부트로더와 앱은 **독립된 프로젝트**다. 소스를 경로로 나눠 쓰지 않고 복사해 가진다 ([41](41-boot-skeleton.md) 1절).

## 2. hw 드라이버

| 항목 | 규칙 | 예 |
|---|---|---|
| 파일 | `hw/driver/<이름>.c`, 공개 헤더 `common/hw/include/<이름>.h` | `qspi.c` · `qspi.h` |
| 켜기 | `hw_def.h` 의 `_USE_HW_<이름>`, CLI 는 `_USE_CLI_HW_<이름> 1` → `#if CLI_USE(HW_<이름>)` | `_USE_HW_QSPI` |
| 설정값 | `hw_def.h` 의 `HW_<이름>_…` | `HW_LOG_CH` |
| 함수 | 모두 `<이름>` 으로 시작, 공개 함수는 `<이름>` + 동작 | `qspiInit` · `qspiRead` · `qspiIsInit` |
| 초기화 | 공개 `<이름>Init()` 을 `hwInit()` 이 순서대로 부른다 | `hw.c` |
| 배치 | static 프로토타입 → **공개 함수** → static 내부 함수 → CLI (사용자 요청, 2026-12-12). CLI 묶음 안에서는 출력 도움 함수(`cliPrintSlot` 등)를 먼저 두고 **`cliCmd` 가 파일 맨 끝** (사용자 요청, 2026-12-12) | `qspi.c` · `boot.c` |
| 줄 간격 | 파일 맨 위 선언(프로토타입 · 변수 · 테이블)과 첫 함수 사이만 4 줄. **함수와 함수 사이는 공개 · static 가리지 않고 1 줄** — 기존 프로젝트(FRDM · NUCLEO · W6300 등)와 같다. 다른 프로젝트에서 그대로 가져온 파일(`qbuffer.c` · `syscalls.c` · `cli_gui.c`)은 원본 그대로 둔다 (사용자 결정, 2026-12-12) | `drv_uart.c` |
| static 표시 | **`static` 은 맨 위 프로토타입에만 붙이고 함수 본체에는 붙이지 않는다** — C 에서 앞의 `static` 선언이 내부 연결을 그대로 준다. 어떤 함수가 내부용인지는 프로토타입 묶음과 배치(static 함수는 공개 함수 아래)로 본다. FRDM `cmd_boot.c` 와 같다. 프로토타입 없이 정의만 있는 함수는 본체에 `static` 을 남긴다 — 빼면 공개 함수가 된다 (사용자 결정, 2026-12-12) | `void cliCmd(cli_args_t *args)`, `uint16_t cmdBootBegin(...)` |
| 초기화 로그 | `[OK] <이름>Init()` / `[E_] <이름>Init() …`, 아래 줄에 들여 써서 세부 | `[OK] qspiInit()` |
| 묶음 폴더 | 여러 파일로 된 드라이버나 한 갈래의 것은 폴더로 묶어 소속을 드러낸다. 헤더도 그 폴더에 두고 폴더째 include | `hw/driver/usb/usb.h` (`"usb/usb.h"`), `common/hw/include/osal/thread.h` (`"osal/thread.h"`) |
| 칩 드라이버 | 같은 종류의 칩을 바꿔 끼울 수 있는 드라이버는 apm32e103-kit 의 lcd 모양으로: 일반 `hw/driver/<이름>.c` 가 `<이름>_driver_t`(함수 포인터)를 갖고, 칩 `hw/driver/<이름>/<칩>.c` 의 `<칩>InitDriver()` 가 채운다. 칩 파일은 `<칩>Init` · `<칩>InitDriver` 만 공개. 칩에 딸린 값(기본 설정 · 고를 수 있는 값)은 칩 파일이 갖고, 일반 쪽은 구조체 하나로 묻는다(`getConfig`). 인터럽트도 칩 파일이 받아 `setCallBack` 으로 넘긴다. 일반 API 로 내지 않는 칩 설정도 시험할 수 있게 칩 파일에 자기 CLI(`<칩>`)를 둔다 (사용자 요청, 2026-12-13: CLI 로는 파라미터 대부분을 바꿔 시험할 수 있어야 한다). 헤더는 `common/hw/include/<이름>.h` · `<이름>/<칩>.h` · `<이름>/<칩>_regs.h` (사용자 요청, 2026-12-13, 31) | `imu.c` + `imu/lsm6ds3tr.c` |
| `hw_def.h` 배치 | 설정값이 없는 한 줄 `_USE_HW_<이름>` 은 위에 모으고, 설정값(`HW_<이름>_…`)이 딸린 것은 아래에 빈 줄로 묶음을 나눠 둔다 (사용자 요청, 2026-12-13) | `_USE_HW_FLASH` ↔ `_USE_HW_WDG` + `HW_WDG_TIMEOUT_MS` |

## 3. ap 모듈

### 파일

| 규칙 | 예 |
|---|---|
| 묶음 하나 = 폴더 하나, **폴더 이름 = 파일 이름** | `boot/boot.c` · `common/dev/dev.c` · `board/system/system.c` |
| **hw · common 에 같은 이름의 파일이 있으면 `_m`** (사용자 결정, 2026-12-13). 이런 모듈은 공개 함수 · 헤더가 없어 `.c` 만 바뀐다. 함수 이름은 그대로 (`logModuleInit`) | `common/log/log_m.c` ↔ `hw/driver/log.c` · `common/cmd/cmd_m.c` ↔ `common/hw/src/cmd.c` · `board/led/led_m.c` · `board/can/can_m.c` |
| 스레드인지 update 인지는 파일 이름에 넣지 않는다 | `log_thread.c` ✗ · `log_update.c` ✗ |
| 큰 묶음의 하위 파일은 역할 접두어 | `common/cmd/process/cmd_boot.c` · `common/cmd/driver/drv_uart.c` |
| **hw 드라이버와 같은 이름의 모듈은 `common/` 에** — 드라이버를 앱 · 부트로더에서 돌리는 기반 모듈. 그 밖의 기능 모듈은 `ap/modules` 바로 아래 (사용자 결정, 2026-12-13, FRDM 앱 `99ca188` 과 같다) | `common/cli` · `common/log` · `common/usb` · `common/cmd` ↔ `boot` · `imu` |
| 모듈 이름은 `ap/modules` 전체에서 하나뿐 | `ap/modules/event` 와 `ap/modules/common/event` 를 같이 두지 않는다 |

CLI: 모듈은 `#if CLI_USE(...)` 로 감싸지 않고 `xxxModuleInit` 에서 늘 `cliAdd` 한다. `_USE_CLI_HW_<이름>` 은 hw 드라이버 것이고, ap 의 선택을 `hw_def.h` 에 두면 방향이 거꾸로다 (사용자 결정, 2026-12-13 — NUCLEO `stm32c5-ai` 의 모듈과 같다. FRDM 은 `CLI_USE(HW_BOOT)` 등을 썼다).

파일 안 배치: static 프로토타입 → `MODULE_DEF` → **`ModuleInit` · `ModuleUpdate` · `Thread`** (static 이어도 공개 함수보다 먼저 — 모듈이 어떻게 시작해 도는지 먼저 보이게, 사용자 요청 2026-12-12) → 공개 함수 → static 내부 함수 → CLI.

파일 이름에 도는 방식을 넣지 않는 까닭 (사용자 결정, 2026-12-12, 로드맵 41):

- 22 에서는 hw 드라이버와 같은 이름의 스레드 모듈에 `_thread`(그 전 다수 규칙은 `_task`)를 붙였다. 41 에서 부트로더가 같은 모듈을 update 로 돌리게 되자 `_update` 를 붙일지가 문제가 됐다.
- 모듈 폴더가 이미 hw 드라이버와 구분해 준다(`ap/modules/common/log/log.c` ↔ `hw/driver/log.c`). `grep` · 컴파일 오류 · 오브젝트 파일에 경로가 같이 나온다.
- 그런데 diff · 변경 목록(VS Code Source Control)은 파일 이름을 먼저 보이고 경로는 잘린다. `can.c` · `cmd.c` 만 보고는 hw 쪽인지 모듈인지 모른다 (사용자 지적, 2026-12-13). 그래서 hw · common 과 이름이 겹칠 때만 `_m` 을 붙인다 — `_thread` · `_update` 와 달리 도는 방식이 아니라 계층(모듈)을 나타내므로 구현이 바뀌어도 이름이 바뀌지 않는다. 처음엔 `_mod` 로 했다가 `_m` 으로 — 눈은 모듈 이름에 두고, 덧붙는 것은 구분만 될 만큼 최소로 (사용자 결정).
- 스레드냐 update 냐는 바뀔 수 있는 구현이다. 파일 이름에 넣으면 바꿀 때마다, 앱 ↔ 부트로더로 옮길 때마다 이름이 바뀐다. 도는 방식은 함수 이름에 드러난다.
- 이 규칙은 내 git 프로젝트 98 개의 `ap/modules` 다수 규칙(`boot/boot.c` 16, `system/system.c` 15, CLI `cli.c` 36)에서 출발했다.

### 함수

모든 함수는 모듈 이름으로 시작한다. `static` 이어도 `init` · `update` 같은 맨 이름은 쓰지 않는다.

| 자리 | 이름 | 예 |
|---|---|---|
| `MODULE_DEF` 의 `.init` (static) | `xxxModuleInit` | `logModuleInit` — 앱은 여기서 `threadCreate` |
| `MODULE_DEF` 의 `.update` (static) | `xxxModuleUpdate` | `logModuleUpdate` (부트로더) |
| `threadCreate` 에 넘기는 스레드 본체 (static) | `xxxThread` | `logThread` (앱) |
| 다른 모듈이 부르는 공개 함수 | `xxx` + 동작 (+ 대상). **`Module` 은 넣지 않는다** | `bootVerifyFirm` · `bootJumpFirm` · `bootGetTag` |
| 반대 방향 알림 등록 | `xxxSetCallback` · `xxxAddCallback` | `eventAddCallback` |

- 이름에 `Module` 이 있으면 `MODULE_DEF` 에 붙는 static 함수, `Thread` 로 끝나면 돌아오지 않는 스레드 본체, 그 밖은 공개 함수다.
- **공개 `xxxInit()` 은 만들지 않는다.** 초기화는 `moduleInit()` 이 우선순위 순서로 부른다. 순서가 필요하면 우선순위로 정한다.
- "thread" 를 쓴다(`osal/thread.c` · `threadCreate()` · CLI `thread info`). `task` 는 쓰지 않는다.

### 모듈 사이 인터페이스

- 공개 함수가 있으면 모듈 폴더에 같은 이름의 헤더를 둔다: `boot/boot.c` + `boot/boot.h`.
- hw 드라이버와 같은 이름의 모듈(`usb` · `log` · `cli`)은 공개 함수를 만들지 않는다 — 접두어가 드라이버(`logXxx`)와 겹친다. 필요한 기능은 드라이버에 넣는다. 공개 함수가 필요한 모듈은 드라이버와 다른 이름을 쓴다(예: hw `imu` 위에서 공개 함수를 내는 모듈이 생기면 `imu` 가 아닌 이름으로 — `imuGetData`(드라이버)와 갈리게).
- 부르는 방향은 한쪽으로만(`cmd` → `boot`). 반대로 알릴 때는 콜백 · 이벤트. 순환은 만들지 않는다.

### 함수 포인터 구조체 (인터페이스 구조체)

기본은 위의 공개 함수다. 다음일 때만 쓴다.

| 쓰는 경우 | 예 |
|---|---|
| 같은 인터페이스에 구현이 둘 이상 | cmd 전송 계층(CDC 1 · UART, 43 · 63), 업데이트 이미지 저장소(내장 · QSPI, 46) |
| 있을 수도 없을 수도 있는 모듈을 실행 중에 찾기 | 앱에만 있는 모듈 |
| 함수가 많고 한 객체처럼 다루는 API | `cli_gui` (`cliGui()->clear()`) |

- 구조체는 `static const`(플래시, 초기화 순서 없음). 가져오는 함수는 `const xxx_api_t *xxxApi(void)`.
- 기본으로 쓰지 않는 까닭: 쓰지 않는 함수도 `--gc-sections` 로 지워지지 않는다(부트로더 64 KB), `grep` · 정의로 가기가 구현을 못 따라간다, 빈 칸을 부르면 PC 0 HardFault 라 디버거 없이 찾기 어렵다.
- `cli_gui.c` 는 가져온 공용 코드라 `const` 가 아닌 채로 둔다(예외).

## 4. CLI 명령 함수

| 경우 | 이름 | 예 |
|---|---|---|
| 파일에 명령이 하나 (대부분) | **`cliCmd`** — 모든 파일에서 같은 이름 | `qspi.c` · `flash.c` · `log.c` · `usb.c` · `osal/thread.c` · `module.c` … `cliAdd("qspi", cliCmd)` |
| 파일에 명령이 여럿 | 모두 `cliCmd` + 명령 이름 (첫 글자만 대문자) | `hw_info.c`: `cliCmdHwinfo` · `cliCmdHandoff` · `cliCmdClock` · `cliCmdRam` · `cliCmdSwtimer`, `cli.c`: `cliCmdHelp` · `cliCmdMd` |

- static, 파일 맨 끝(2절 배치).
- **파일마다 같은 콜백 이름을 쓰려는 것이다**(사용자, 2026-12-12). static 이라 충돌하지 않고, 어느 파일을 열어도 CLI 콜백은 `cliCmd` 다. 명령 이름에서 찾을 때는 `grep '"clock"'` 으로 `cliAdd` 줄을 찾는다.
- 3절의 "모든 함수는 모듈 이름으로 시작" 의 예외다. `cliCmd` 는 "이 파일의 CLI 콜백" 한 가지 뜻으로 정해진 이름이라 `init` 같은 맨 이름과 다르다.
- `cli` + 명령 이름(`cliQspi`)은 쓰지 않는다 — cli 자신의 함수와 이름 공간이 겹친다. `thread` 명령의 `cliThread` 가 cli 모듈 스레드 본체 `cliThread` 와 같았고, `module` 명령의 `cliModule` 은 `cliModuleInit` 과 헷갈렸다. 명령을 `open` · `read` · `main` 으로 지으면 `cliOpen` · `cliRead` · `cliMain` 과 겹친다. `cliCmd` 로 시작하는 cli 공개 함수는 없다.

## 5. include

**include 줄 = 파일 위치.** 줄에 적힌 경로가 include 경로 하나에서만 맞아야 한다. 폴더가 붙었다고 계층이 정해지지는 않는다 — 폴더는 소속을 드러내려고 붙인다(사용자, 2026-12-12).

| include 경로 (뿌리) | 들어 있는 것 | 예 |
|---|---|---|
| `common/hw/include` | hw 드라이버 공개 헤더, 묶음은 폴더째 | `"log.h"` · `"qspi.h"` · `"osal/thread.h"` |
| `hw/driver` | 폴더로 묶인 드라이버 | `"usb/usb.h"` |
| `common` · `common/core` | 칩과 무관한 코드 | `"def.h"` · `"qbuffer.h"` |
| `ap/modules` | 모듈 공개 헤더, 묶음 폴더까지 전부 | `"boot/boot.h"` · `"common/event/event.h"` · `"module.h"` |

- 모듈 헤더는 늘 `ap/modules` 부터 적는다. 묶음 폴더(`ap/modules/common` 등)는 include 경로에 넣지 않는다(6절 검토).
- 뿌리가 여럿이므로 겹치지 않게 한다: `ap/modules` 바로 아래에 hw 쪽 폴더 이름(`usb` · `osal`)과 같은 폴더를 만들지 않는다. 겹치면 경로 순서가 몰래 정한다.

## 6. 검토 (2026-12-12)

### 일관성

- 이름: hw · ap 모두 "모듈/드라이버 이름 접두어 + 동작" 하나로 간다. ap 에서는 접미어(`ModuleInit` · `ModuleUpdate` · `Thread`)가 자리를 말해 준다.
- 파일: 폴더 이름 = 파일 이름, 도는 방식은 함수 이름에만. 부트로더와 앱이 같은 모듈 파일 이름을 쓴다.
- 초기화: hw 는 공개 `xxxInit` 을 `hwInit` 이, ap 는 static `xxxModuleInit` 을 `moduleInit` 이 부른다. 누가 부르는지가 계층마다 하나로 정해져 있다.

### `ap/modules/common` 을 include 경로에 넣을지 — 넣지 않는다

| | 넣으면 | 넣지 않으면 (택함) |
|---|---|---|
| include 줄 | `"event/event.h"` — 묶음과 상관없이 같은 모양 | `"common/event/event.h"` — 묶음이 줄에 보인다 |
| 줄만 보고 위치 | `ap/modules/event` · `ap/modules/common/event` · `hw/driver/event` 중 어디인지 경로 순서가 정한다 | 하나로 정해진다 |
| hw 와 모양 | `"usb/usb.h"` 를 이미 hw 드라이버가 쓴다 — 모듈 헤더가 생기면 같은 모양이 된다 | 겹치지 않는다 |
| 모듈을 다른 묶음으로 옮길 때 | include 를 안 고쳐도 된다 | include 를 고친다 (드물다) |
| 묶음이 늘 때 | 묶음마다 include 경로를 더한다 | 그대로 |

예측 가능성을 첫째로 두므로 "줄만 보고 위치를 안다" 를 택했다.

### 규칙과 어긋났던 곳 — 고친 것 · 남긴 것

| 곳 | 결정 |
|---|---|
| CLI 명령 함수 이름이 `cliQspi` 모양 11 곳 · `cliCmd` 2 곳으로 섞였고, `cliThread` 가 두 개였다 | **명령이 하나인 파일은 `cliCmd`, 여럿인 파일은 `cliCmd` + 명령 이름** (앱 · 부트로더, 2026-12-12). 4절 |
| hw 헤더 `"usb/usb.h"` · `"osal/thread.h"` 에 폴더가 붙는다 | **그대로 둔다** — 소속을 드러내려고 묶은 것이다(사용자). "폴더가 붙으면 ap" 로 정하지 않고 "include 줄 = 파일 위치" 로 정했다. 5절 |
| `cliGui()` 가 `const` 아닌 구조체 | 가져온 공용 코드라 예외로 둔다 |

## 7. 기존 프로젝트와 구조 맞추기 (2026-12-12)

FRDM-IMXRT1186 · NUCLEO-C5A3ZG · NUCLEO-N657X0 · stm32h5-w6300 · stm32h7-gfx 와 다른 곳 42 개를 찾았다. 사용자가 항목마다 변경 · 유지를 정했다. 목표는 "최대한 일관되게, 예측 가능하게" 다.

### 고친 것 — 커밋 4dc3c19 · f249c76 · 2c207d1 · e4c7d76 · 6f5fd56 (B261212R11 / V261212R24)

| # | 무엇을 |
|---|---|
| 1 | `apInit` 끝에서 `logBoot(false)` (부팅 로그 버퍼가 계속 열려 있었다) |
| 4 · 5 | 부팅 배너에 Date · Time · Addr, 줄끝 `\r\n`, 끝에 빈 줄. Handoff 줄은 남김 |
| 6 | 앱 `main.c` · `delay()` 를 `_USE_HW_RTOS` 로 가름 |
| 7 | `bsp.c` 의 weak `logPrintf` 지움 |
| 8 | 비상 LED 50/50/500/500 |
| 9 | `ledInit` 을 `cliInit` · `logInit` 바로 뒤로 |
| 10a | 부트로더 CMake 를 `GLOB` + `GLOB_RECURSE` 로 |
| 11 | `firm_ver` 에 `used` |
| 12 · 13 · 14 | `HW_CMD_UART_CH`, `HW_DEV_MODE_BOOT/APP` 는 `def.h`, `_USE_HW_INFO` |
| 16 | `uart info` · `uart test ch` (test 는 앱만) |
| 18 | `cdcInit` 을 `cdc.c` 맨 처음으로 |
| 21 | `hwinfo` 하나에 하위 명령 `info` · `handoff` · `clock` · `ram fill/check` · `swtimer`. `hwinfo` 만 치면 도움말 (FRDM 과 같다) |
| 22 | `qspiEraseBlock` · `qspiEraseSector` · `qspiGetAddr` · `qspiGetLength` |
| 23 | Init 로그를 `[OK]/[E_] xxxInit()` + 들여 쓴 세부로. `upd` 는 실패해도 CLI 등록, 그때 CLI 는 `upd not init` |
| 27 | cmd 모듈 init 순서 `MODULE_PRI_LOWEST` (스레드 우선순위는 NORMAL 그대로) |
| 28 · 29 · 30 | `cmd[CMD_DRIVER_MAX_CH]` 배열, `drv_uart_args_t {ch, baud}`, 헤더에 `extern "C"` · `_USE_HW_CMD`, `cmd.h` 는 `hw.h` 로 |
| 31 | `usbDeInit()` 을 `bootJumpFirm()` 안으로. 검사를 통과한 뒤에만 USB 를 닫는다. USB 를 켜기 전(바로 점프)이면 블록 리셋만 하고 기다리지 않는다 |
| 33 | log · cmd 스레드도 `[OK] Thread Started` |
| 34~37 | `module.h` 출처 주석, static 함수에 파일 이름 접두어(`qspiCmdInit` · `flashRangeOverlap` · `resetBkpRead` …), 공개 → static → CLI 배치 |
| 39 · 40 | 12 의 `flash-cdc` · 도구 위치, 41 의 모듈 우선순위 표 |

같이 한 것: 채널 잠금을 log 에서 uart 로 내림(`uartLock(ch)`, 42b6b48). `cmd_boot.c` 를 명령마다 처리 함수로(apm32e103 · stm32f407-kit 모양). 함수 사이 빈 줄 1 줄.

검토 뒤 고친 것 (2026-12-12, 버전 그대로 — 아직 보드에 올리지 않았다):

- **cmd 채널을 enum 으로** (`cmd_ch_t`: `CMD_CH_CDC`, `CMD_CH_MAX`). 28 의 배열은 `drvUartInit` 을 `[0]` 에만 하고 열기는 모든 칸에 해서, 채널을 늘리며 드라이버 꽂기를 빠뜨리면 NULL 함수 포인터로 폴트 → 리셋 고리였다. 채널마다 드라이버 종류가 다를 수 있어(FRDM 앱: IPC · UART) `{ch, baud}` 표가 아니라 이름 + 채널마다 `drvXxxInit` 으로 했다. 드라이버가 없는 채널은 열지 않고 `[E_] cmdModuleInit()` 를 남긴다 (`cmdReceivePacket` 은 닫힌 채널을 건너뛴다)
- **#26 부팅 판정을 `ap.c` 의 `bootUp()` 으로** (FRDM rt1180-boot 와 같다). `boot` 모듈 init(HIGH)에 숨어 있어 부트로더의 시작점이 안 보였다. `apInit`: `bootUp()` → `moduleInit()` 이라 USB 를 켜기 전에 판정하는 것은 같다. `boot` 모듈은 수단만(`bootIsUpdate` · `bootUpdateFirm` · `bootVerifyFirm` · `bootJumpFirm` · CLI), 우선순위 NORMAL. 판정 순서 · 로그 문구는 그대로. 머물 때의 리셋 원인 기록은 `bootUp()` 이 `resetCommit()` 을 직접 부르고, "머문 뒤의 점프면 JUMP" 표시는 boot 의 `is_stay` 대신 reset 드라이버의 `resetIsCommit()` 으로 — 리셋 원인 관리를 reset 한곳에. `bootUp()` 은 다른 부트로더(apm32e103-kit · stm32g4-fdcan · baram-45k-h7s)의 흐름으로: `is_run_fw` · `is_update_fw` 를 정하고 1 요청 확인(`MODE_BIT_BOOT` · `update ready`) → 2 `bootUpdateFirm()` → 3 `bootJumpFirm()` → 4 머묾(`resetCommit`). **앱 검사는 `bootJumpFirm()` 안에서 한 번만** — 전에는 `bootUp()` 과 `bootJumpFirm()` 이 둘 다 CRC 를 계산해 점프마다 12 ms(꽉 찬 앱이면 약 140 ms)를 더 썼다. 다른 부트로더 다섯 개 모두 한 번만 한다. `bootJumpFirm()` · `bootUpdateFirm()` 은 bool 대신 `err_code` (apm32 · weact 와 같다). 실패 로그 `[E_] boot : update err 0x....` · `[E_] boot : jump err 0x....`. 점프 실패 때 업데이트를 다시 옮기는 단계(apm32)는 47 에서 상태 기록 규칙과 같이 정한다
- **`uart test` 가 cmd 채널(`HW_CMD_UART_CH`, CDC 1)을 거부**. test 루프가 cmd 스레드와 바이트를 나눠 읽고 LOG 패킷 사이에 날 바이트를 써서 `download.py` · `cdc_log.py` 가 깨졌다. CLI 채널처럼 막는다

### 그대로 둔 것 (이유)

| # | 무엇 | 이유 |
|---|---|---|
| 2 | `threadBegin()` 을 `apInit` 의 `moduleInit()` 다음에 | 가장 최근 프로젝트 stm32h7-gfx 와 같다 |
| 17 | CDC 를 `cdcInit` 이 `uartSetDriver` 로 uart 채널에 꽂음 | CDC 두 채널에 깔끔하다 |
| 24 | log 가 LOG 패킷을 직접 만든다 | CDC 1 에 LOG 와 cmd 가 섞인다 (61) |
| 32 | `bootVerifyFirm` CRC 를 한 번에 | 내장 플래시는 바로 읽힌다 |
| 38 | PC 도구를 저장소 맨 위 `tools/` 에 | 앱 · 부트로더 · GUI 가 같이 쓴다 (12) |
| 41 · 42 | `download.py` · `cmdproto.py` 구조 | USB CDC 와 LOG 가 섞이는 채널에 맞게 다시 짰다 |

- **업데이트 코드가 내장 · 외장을 가리지 않게** (B261212R12 / V261212R25). 다른 부트로더(h7s · convex · N6)처럼 `flash.c` 가 `qspiGetAddr()`(0x9000_0000)부터는 QSPI 로 넘기고, boot.c · cmd_boot.c 는 `flashXxx(절대 주소)` 만 부른다. 슬롯은 `FLASH_ADDR_UPDATE 0x9001_0000` · `FLASH_ADDR_BACKUP 0x9011_0000` (h7s 이름). 백업 · 적용은 `bootCopy(dst, src, size)` 하나, CRC 는 `updCalcCrc(addr, …)` 하나(앱 영역 · 새 이미지 · 백업 모두). cmd FW_* 받기는 부트로더 `BOOT_WRITE_ADDR = FLASH_ADDR_FIRM`, 앱 `CMD_BOOT_WRITE_ADDR = FLASH_ADDR_UPDATE` 만 다르다. 상태 기록 칸(QSPI 0x00_0000 · 0x00_1000)은 `upd.c` 안으로 — hw_def 에는 파티션 절대 주소만 둔다
- **#15 백업 레지스터를 rtc 드라이버로** (B261212R13 / V261212R26). 예전 프로젝트 대부분이 부트로더 ↔ 앱 데이터 교환을 rtc 백업 레지스터로 먼저 만든다(사용자). `rtc.c` (앱 · 부트로더 같은 파일): `rtcInit` · `rtcSetReg` · `rtcGetReg` (NUCLEO 이름), CLI `rtc info` · `rtc set reg` · `rtc get info` · `rtc set time/date`. 달력은 앱만(`HW_RTC_CALENDAR`), 원천이 비어 있을 때만 LL 로 LSE 를 골라 백업 도메인 리셋을 피하고 LSE 를 기다리지 않는다 ([24](24-reset-fault.md) 2절). reset.c 는 TAMP 를 직접 만지지 않는다. 번호는 h5 차례로 `RESET_MAGIC 2` · `BOOT_MODE 3` · `RESET_BITS 4` · `RESET_CNT 5` (전에는 28~31). `hwInit` 에서 `rtcInit()` → `resetInit()`
- **`upd` 상태 기록을 없애고 h5 슬롯으로** (B261212R13 / V261212R26). 예전 프로젝트 어디에도 따로 떨어진 진행 기록이 없었다 — 이 프로젝트에서 새로 설계한 것. stm32h5-w6300 방식: 대칭 슬롯 `FLASH_ADDR_SLOT0 · 1`, 슬롯마다 TAG + `boot_slot_t { seq }`, 요청은 rtc `MODE_BIT_UPDATE`. 슬롯 코드는 앱에 새 `boot` 모듈로(h5 fw 와 같다), 부트로더 boot.c 와 같은 코드. h5 를 옮기며 고친 것: `seq` 차이 비교 · 0 예약 · 메타 crc 확인, 요청은 받은 직후 `RESET` 에서만. 되돌리기 검토 9 가지는 [40](40-boot-architecture.md) 8절 (47)
- **보드 확인 B261212R13 · V261212R26/R27 (2026-12-12)**: 주 경로 R26 → R27 (슬롯 1, `firm seq 2`, 3.00 s), 옮기다 꺼짐 흉내 → 슬롯으로 살림, `RESET` 만 → 요청 없음, 예비 경로 1.74 s, 달력 동작 · 백업 레지스터 유지. 자세한 것은 [46](46-stage-update.md) 3절 · [24](24-reset-fault.md) 2절

### 보드 확인 — 부트로더 B261212R11 (2026-12-12, 커밋 8dbc292)

`flash-uf2` 로 `0x0800_8000 ~ 0x0801_4830` (51,248 B UF2) 기록. CDC 1 1200 bps 터치 → TinyUF2 드라이브 → 복사, 리셋 버튼 없이.

| 확인 | 결과 |
|---|---|
| 바로 점프 (31) | 기록 뒤 앱 V261212R21 이 바로 떴고 앱 USB(CLI 포트)가 다시 붙었다. 앱 `log boot` 는 `RESET_BIT_SOFT` |
| `reset boot` → 머묾 | 배너 Name · Ver · Clock · **Date · Time · Addr** · Handoff, `[OK] updInit()` + 들여 쓴 `state NONE, seq 9, last ok`, 새 흐름 `boot : MODE_BIT_BOOT` → `boot : stay (boot request)` (앱 검사 없이), 그 뒤 `usbInit` · `moduleInit` (boot · cmd · cli · log · usb) |
| CLI | `hwinfo` 도움말 · `hwinfo info` · `uart info` (CDC 0 · 1) · `upd info` · `cmd info` · `boot info` (`img TAG (valid) 14 ms`) 모두 나온다 |
| 머문 뒤 `boot jump` | 앱 `log boot` 에 **`RESET_BIT_JUMP`** — `resetIsCommit()` 으로 옮긴 표시가 맞게 넘어간다 |

보인 작은 불일치 (동작 문제는 아니다):

- `hwinfo info` 의 `Build : 21:12:23` 과 배너의 `Time : 22:33:15` 가 다르다. 각각 `hw_info.c` · `hw.c` 의 `__TIME__` 이라 그 파일이 다시 컴파일된 때다. 빌드 시각을 한곳(예: CMake 정의)에서 받게 고칠 만하다
- `cmd info` 는 `ch : uart 1 (CDC 1)` (0 부터), `uart info` 는 `_DEF_UART2 : USB CDC 1` (1 부터). 같은 채널을 다른 번호로 보인다
- 바로 점프에 걸린 시간은 재지 못했다 (점프하면 부트로더 로그가 PC 로 나가지 않는다). 앱이 붙는 데 눈에 띄는 지연은 없었다

### 보드 확인 — B261212R12 · V261212R25 (2026-12-12)

내장 · 외장을 가리지 않는 업데이트 코드(`flash.c` 분기, `bootCopy`, `updCalcCrc`)와 크기 명시(`FLASH_SIZE_FIRM (904*1024)`).

| 확인 | 결과 |
|---|---|
| 부트로더 R12 `flash-uf2` | `0x0800_8000 ~ 0x0801_48F0`. 앱 R21 로 바로 점프 |
| `boot info` 판정 | `TAG (valid) 17 ms` — 전(메모리 직접 CRC) 14 ms. `flashRead` 512 B 조각으로 +3 ms (83 KB) |
| 0-2 `download.py --direct` | 부트로더가 `BOOT_WRITE_ADDR` 로 받음: 지우기 11 ms, 쓰기 0.46 s (181.5 KB/s), CRC `0x15B6` = PC, 판정 TAG → 점프. 합계 0.56 s |
| 앱 R25 | `hwinfo info` V261212R25, `reset info` 에 `RESET_BIT_JUMP`, `uart test 2` → `This is cmd port`, `thread info` 다섯 스레드. `Thread Started : CMD · LOG` 는 `logBoot(false)` 뒤라 `log list` 에만 있다 |
| 0-3 `download.py -v` (주 경로) | 앱이 `flashErase/Write(FLASH_ADDR_UPDATE…)` 로 QSPI 에 받음: 지우기 0.35 s, 쓰기 0.76 s (109.5 KB/s), CRC `0x15B6` → READY → 리셋 → 부트로더 `bootCopy` 백업 · 적용 → 앱 R25 다시 연결 2.2 s. 합계 3.51 s |
| `upd info` · `upd crc new\|bak` | `last ok (885 ms)`, 새 이미지 `0x9001_0000` · 백업 `0x9011_0000` 모두 85,224 B `0x15B6` (각 51 ms) |

### 보드 확인 — 앱 V261212R25 CLI (0-4, 2026-12-12)

| 명령 | 결과 |
|---|---|
| `hwinfo` | 하위 명령 도움말 (info · handoff · clock · ram · swtimer) |
| `hwinfo handoff` | 부트로더에서 넘어온 상태: `VTOR 0x0801A000`, SysTick 꺼짐, NVIC 켜진 것 없음, **`APB2ENR USB 0`** — `bootJumpFirm()` 안의 `usbDeInit()` 이 USB 클럭까지 끄고 넘긴다 (31). `USB CNTR 0xFFFFFFFF` 는 클럭이 꺼진 블록을 읽은 값. `PRIMASK 1` 은 부트로더가 막고 넘긴 것 |
| `hwinfo clock` | SYSCLK 144 MHz HSIS, HSE OK, CK48 HSE, LSE READY |
| `hwinfo swtimer` | 1000 ms 에 1000 틱, 100 ms 루프 10 회 |
| `uart info` · `upd info` · `cmd info` | 모두 나온다. `cmd info` 의 `uart 1` 과 `uart info` 의 `_DEF_UART2` 가 같은 CDC 1 (번호 셈이 다르다, 위 R11 확인에 적은 것) |
| `thread info` | 다섯 스레드. `Thread Started : CMD · LOG` 는 `log list` 에 |

`hwinfo ram fill/check` 는 리셋이 끼는 시험이라 이번에는 하지 않았다 (24 에서 확인).

### 나중에 정한 것 (2026-12-13, 사용자 결정)

| # | 무엇 | 정한 것 |
|---|---|---|
| 5 | 배너 줄끝 | **`\n` 으로 통일** (앱 · 부트로더) |
| 3 | 앱 uart/log open · usb/cdc init 위치 | **NUCLEO 처럼 `hwInit` 에서**: `uartInit` → `cdcInit` → `logOpen` → 배너 → … → 끝에 `usbInit`. usb · log 모듈은 스레드만 만든다. 부트로더는 그대로 — 점프 판정을 USB 를 켜기 **전에** 해야 해서 USB 는 판정 뒤 모듈 init 에서 켠다 |
| 10b | `USE_FULL_ASSERT` · `assert.c` | **넣었다 (앱만)**. NUCLEO `assert.c` (HAL `assert_dbg_param/state_failed`, 4 개 기록, `assert info · clear`). 인터럽트 안이면 로그는 건너뛴다. `-fmacro-prefix-map` 으로 `__FILE__` 에서 PC 경로를 뺐다. 앱 87 → 94 KB. 부트로더는 64 KB 중 49.8 KB 라 넣지 않았다 |

### 아직 정하지 않은 것

| # | 무엇 | 선택지 |
|---|---|---|
| 19 · 20 · 25 | `usbBegin(mode)`, reset 카운터 API · `reset update/fault`, fault getter | 47 에서 reset 카운터 API(`resetGet/SetBootTry` · `resetGet/IncFaultCount` · `resetConfirmBoot`)만 넣었다. 나머지는 필요한 단계에서 |

## 8. 서식 — 바뀐 줄에만 clang-format (2026-12-13)

사용자는 펌웨어를 고칠 때 원하는 부분만 골라 clang-format 을 적용해 왔다. 파일 전체를 한 번에 포맷하지 않는다. Claude 가 손으로 맞추다 빠뜨리는 것(함수 사이 빈 줄 · 줄맞춤 · 중괄호)을 막으려고, **고친 줄에만** 같은 설정을 적용한다.

| 무엇 | 어디 |
|---|---|
| 설정 | `stm32c5-boot/.clang-format` · `stm32c5-fw/.clang-format` (같은 파일). nu54v-dk 설정 기반 |
| 바뀐 줄 포맷 | `python3 tools/format_diff.py` (커밋 전), `--check` 로 차이만 보기, `--base HEAD~1` 처럼 기준 바꾸기 |
| 코드 안에서 빼기 | `// clang-format off` … `// clang-format on` |
| 스크립트가 건너뛰는 파일 | `src/lib/` · `src/bsp/device/` · `src/bsp/startup/` · `src/hw/hw_def.h` — 스크립트 안의 `SKIP`. `.clang-format-ignore` 는 쓰지 않는다 (에디터에서 사람이 골라 포맷할 수 있어야 한다, 사용자 지적) |

- 범위는 바뀐 줄이 든 **묶음(위아래 빈 줄까지)** 으로 넓힌다. 바뀐 줄만 하면 한 묶음 안에서 고친 줄만 줄맞춤이 달라진다.
- `SeparateDefinitionBlocks: Leave` (2026-12-13 바꿈). `Always` 는 고친 함수 바로 앞의 정의까지 건드려 섹션 사이 빈 줄 네 개를 하나로 줄이고 구조체 초기화의 `};` 를 앞 줄에 붙였다. 대신 `format_diff.py` 가 `}` 바로 다음 줄에 함수 정의가 오는 곳을 찾아 빈 줄을 넣는다 (`--check` 는 `file:line: no blank line between functions`).
- `BreakBeforeBraces: Custom` — Allman 과 같고 `extern "C" {` 만 같은 줄 (기존 헤더 모양).
- 새 파일은 파일 전체가 "바뀐 줄" 이다. 섹션 사이 빈 줄 네 개는 손으로 둔다.
- nu54v-dk 설정에서 바꾼 것: `AlignTrailingComments` 아래로 잘못 들여쓴 `MaxEmptyLinesToKeep: 4` (clang-format 23 에서 오류)를 꺼내 최상위 값으로, `OverEmptyLines: 4 → 0` (빈 줄 너머 다른 묶음의 주석 위치를 따라가지 않게).
- 더한 것: `SortIncludes: Never` (include 순서는 13 5절), `BreakBeforeBinaryOperators: NonAssignment` (여러 줄 `||` 조건을 지킨다), `IndentExternBlock: NoIndent` (`extern "C" {` 안을 들여쓰지 않는다), `Macros: MODULE_DEF(x)`.
- `MODULE_DEF` 의 마지막 항목 뒤에 쉼표를 둔다 (`.update = xxxModuleUpdate,`). 없으면 clang-format 이 `};` 를 앞 줄에 붙인다.
- 함수 배치 순서 · `static` 위치 · 이름은 clang-format 이 보지 않는다. 2 · 3절대로 손으로 지킨다.
