# 41. 부트로더 골격 (stm32c5-boot)

> TinyUF2 가 점프하는 `0x0800_8000` 에 우리 부트로더 `stm32c5-boot` 를 UF2 로 올렸다. RTOS 없이 한 루프로 돌고 LED · USB CDC × 2(CLI · 로그) · CLI · reset · 내장 플래시 · QSPI 를 켠다. 드라이버는 앱(`stm32c5-fw`)의 소스를 경로로 가져온다. `-Os` 와 CLI 실수 파싱 빼기로 **41.2 KB (64 KB 자리의 65 %)** 에 들었다. 41 에서는 앱으로 넘어가지 않고 늘 머문다(2026-12-12).
> 관련: [40](40-boot-architecture.md) 설계 · [12](12-project-skeleton.md) 4절 코드 나누기 · [02](02-memory-map.md) 파티션

---

## 1. 구조

```text
stm32c5-boot/
├── CMakeLists.txt        FW_DIR = ../stm32c5-fw/src 에서 파일을 골라 가져온다
├── .vscode/  prj/vscode/stm32c5-boot.code-workspace  .clang-format
└── src/
    ├── main.c            bspInit → hwInit → apInit → apMain (RTOS 없음)
    ├── ap/ap.c           한 루프: LED 200 ms · usbUpdate · logUpdate · moduleUpdate
    ├── ap/modules/common/cli/cli.c   update 방식 CLI 모듈
    ├── bsp/ldscript/stm32c5-boot.ld
    └── hw/               hw.c · hw.h · hw_def.h (부트로더가 켜는 것만)
```

- **부트로더 폴더의 include 경로를 앞에 둔다.** 그래서 `hw_def.h` · `hw.h` · `ap.h` 는 부트로더 것이 잡히고, 드라이버 `.c` 는 앱 것이 그대로 컴파일된다. 앱의 `src/hw` · `src/ap` 는 include 경로에 넣지 않는다.
- 가져오는 앱 소스: `bsp.c` · `handoff.c` · 장치 파일 · startup, 드라이버 `led` · `reset` · `flash` · `qspi` · `uart` · `cdc` · `log` · `hw_info` · `usb/usb.c` · `usb_descriptors.c`, 공용 `cli.c` · `swtimer.c` · `module.c` · `common/core`, TinyUSB, HAL.
- `CFG_TUSB_OS=OPT_OS_NONE` 은 CMake 정의로 준다. USB 는 루프에서 `usbUpdate()`(`tud_task`)로 돈다.
- 링커 스크립트: VECTOR `0x0800_8000` 1 KB · VER `0x0800_8400` 1 KB · FLASH `0x0800_8800` ~ `0x0801_8000`(62 KB). RAM · NO_INIT 은 앱과 같다.

### 앱 쪽에서 고친 것 (RTOS 없이도 컴파일되게)

| 파일 | 고친 것 |
|---|---|
| `bsp/bsp.h` → `hw/hw_def.h` | `rtos.h` include 를 앱의 `hw_def.h`(`_USE_HW_RTOS` 옆)로 옮겼다 |
| `bsp/bsp.c` | `delay()` — RTOS 없으면 `HAL_Delay` |
| `bsp/device/stm32c5xx_it.c` | RTOS 없는 `SysTick_Handler` 가 `swtimerISR()` 를 부른다 |
| `bsp/rtos/cpu_utils.c` | `rtos.h` 를 직접 include |
| `hw/driver/log.c` | 세마포어 · 잠금 매크로를 `_USE_HW_RTOS` 일 때만 |
| `hw/driver/hw_info.c` | 힙 줄을 `_USE_HW_RTOS` 일 때만 |
| `usb_descriptors.c` | 제품 이름 = `HW_USB_PRODUCT_STR` (없으면 `_DEF_BOARD_NAME`). 부트로더는 `XIAO-C5-BOOT` |
| `common/hw/src/cli.c` | `HW_CLI_USE_FLOAT 0` 이면 `strtof` 를 빼고 0 을 돌려준다 |

다시 빌드한 앱은 78,480 B 로 크기가 그대로다.

## 2. 크기

| 단계 | 플래시 | 62 KB 중 |
|---|---|---|
| `-Og` (앱과 같은 옵션) | 60.6 KB | 95 % — 43 의 다운로드 명령을 넣을 자리가 없다 |
| `-Os` | 약 54 KB | 87 % |
| `-Os` + CLI `strtof` 빼기 | **41.2 KB** (text 41,596 · data 160) | **65 %** |

- `strtof` 하나가 newlib 의 부동소수 파싱을 끌고 와 약 8 KB 였다. 부트로더 CLI 는 실수 인자를 쓰지 않는다.
- RAM 은 25.7 KB(bss). 로그 버퍼(부팅 1 KB · 목록 1 KB · 보류 2 KB)와 TinyUSB 버퍼가 대부분이다.
- 남은 약 21 KB 에 42(TAG 검증 · 점프) · 43(cmd 다운로드) · 46(외부 플래시 옮기기)을 넣는다.

## 3. 설정 (`hw_def.h`)

| 항목 | 값 |
|---|---|
| 버전 · 이름 | `B261212R1` · `XIAO-C5-BOOT` (`.version` 의 `firm_ver`) |
| 켜는 것 | HW_INFO · LED 1 · RESET (백업 레지스터 28~31) · FLASH · QSPI · SWTIMER 4 · USB · CDC 2 · UART 2 · LOG(CDC 1) · CLI(명령 24, 기록 4) |
| USB | VID:PID `CAFE:40C5`, 일련번호 = 칩 UID — **앱과 같다**. 제품 이름만 `XIAO-C5-BOOT` |
| `hwInit` 순서 | cli → log → 배너 `[ Bootloader Begin... ]` → reset → swtimer → uart → led → flash → qspi → hwInfo → usb → cdc → `logOpen` |

## 4. 올리기

```bash
cd firmware/stm32c5-boot
cmake -S . -B build -G Ninja
cmake --build build --target flash-uf2   # 리셋 두 번 → XIAOC5BOOT 에 복사
```

`stm32c5-boot.uf2` 는 `0x0800_8000 ~ 0x0801_2908` (43,272 B, 170 블록). VSCode 태스크는 앱과 같은 이름(`build-*` · `down-uf2`)이다.

**지금은 앱과 같은 자리다.** 부트로더를 올리면 앱(R15)이 덮인다. 42 에서 앱을 `0x0801_A000` 으로 옮길 때까지 보드에는 부트로더만 돈다. 앱으로 돌아가려면 리셋 두 번 → 앱 UF2 를 복사하면 된다.

## 5. 확인 (보드, B261212R1)

| 항목 | 결과 |
|---|---|
| 포트 | `/dev/cu.usbmodem1412301` — **앱과 같은 이름**. baram-term 이 다시 붙었다. 장치 설명은 `XIAO-C5-BOOT` |
| `hwinfo` | Board `XIAO-C5-BOOT` · Version `B261212R1` · Addr `0x08008000` · SYSCLK 144 MHz (HSIS) |
| `log boot` | 배너 → `resetInit` (count 6, PIN) → `flashInit` → `qspiInit` (`85 20 18`, QE 1, 4 선 72 MHz) → `usbInit` (CK48 HSE) → `moduleInit` (cli) → `stay in bootloader` |
| `usb info` | Mounted 1, CDC 0 열림(CLI) |
| `qspi info` | SR2 0x02 (QE 1), 4 선, 72 MHz |
| `flash info` | 거부 범위 TinyUF2 `0x0800_0000~0x0800_7FFF` · 돌고 있는 이미지 `0x0800_8000~0x0801_3FFF` |
| LED | 200 ms 마다 토글 (앱은 1 초) |

내장 · 외부 플래시에는 아무것도 쓰지 않았다.

## 6. 남은 것

- **reset 을 부트로더와 앱이 둘 다 부른다.** 42 에서 앱으로 넘어가면 부팅 횟수가 두 번 세지고, 부트로더가 리셋 원인을 지우면 앱은 못 본다. 부트로더가 읽은 것을 앱에 넘기는 방법을 42 · 44 에서 정한다.
- 부트로더 CLI 의 `module list` 는 비어 보인다(모듈 하나 · update 방식). 동작에는 상관없다.
- 같은 VID:PID · 일련번호라서 PC 도구는 부트로더와 앱을 USB 제품 이름이나 `hwinfo` 로 가른다(43).

## 확인 필요

- [x] 부트로더에 TinyUSB(CDC 두 채널) · QSPI · 플래시를 넣고 64 KB 안에 드는지 — 41.2 KB
- [ ] 42 · 43 · 46 을 넣은 뒤에도 64 KB 안에 드는지 — 46
