# 41. 부트로더 골격 (stm32c5-boot)

> TinyUF2 가 점프하는 `0x0800_8000` 에 우리 부트로더 `stm32c5-boot` 를 UF2 로 올렸다. RTOS 없이 한 루프로 돌고 LED · USB CDC × 2(CLI · 로그) · CLI · reset · 내장 플래시 · QSPI 를 켠다. **앱과 독립된 프로젝트**다 — 드라이버 · bsp · common · lib 를 자기 폴더에 복사해 가진다(사용자 결정). 일은 모듈의 `update` 로 돈다. `-Os` 와 CLI 실수 파싱 빼기로 **41.4 KB (64 KB 자리의 65 %)** 에 들었다. 41 에서는 앱으로 넘어가지 않고 늘 머문다(B261212R3, 2026-12-12).
> 관련: [40](40-boot-architecture.md) 설계 · [12](12-project-skeleton.md) 4절 · [02](02-memory-map.md) 파티션

---

## 1. 구조

```text
stm32c5-boot/
├── CMakeLists.txt        이 폴더의 src 만 쓴다 (앱 폴더를 참조하지 않는다)
├── tools/arm-none-eabi-gcc.cmake
├── .vscode/  prj/vscode/stm32c5-boot.code-workspace  .clang-format
└── src/
    ├── main.c            bspInit → hwInit → apInit → apMain (RTOS 없음)
    ├── ap/ap.c           한 루프: LED 200 ms 토글 · moduleUpdate()
    ├── ap/modules/       module.c · common/{cli,log,usb}/ — update 방식 모듈
    ├── bsp/              bsp · handoff · device · startup · ldscript/stm32c5-boot.ld
    ├── common/           def.h · core/ · hw/include · hw/src(cli · swtimer)
    ├── hw/               hw.c · hw_def.h · driver/(led reset flash qspi uart cdc log hw_info usb)
    └── lib/              ST HAL2 · CMSIS · TinyUSB (FreeRTOS 없음), SOURCES.md
```

- 앱(`stm32c5-fw/src`)에서 **복사**해 왔다. 앱 쪽을 고쳐도 부트로더는 바뀌지 않는다. PC 도구 `tools/mkuf2.py` 만 저장소 공용이다.
- 처음에는 FRDM 처럼 앱 소스를 CMake 경로로 가져왔다(include 경로를 앞에 두어 `hw_def.h` 만 부트로더 것을 쓰게). 그러려면 앱 소스를 "RTOS 없이도 컴파일되게" 고쳐야 했고, 앱을 고칠 때마다 부트로더가 같이 바뀐다. **사용자가 둘을 독립된 프로젝트로 두기로 정해** 복사로 바꿨다. 앱 소스는 41 이전(R15)으로 되돌렸다.
- `CFG_TUSB_OS=OPT_OS_NONE` 은 CMake 정의로 준다.
- 링커 스크립트: VECTOR `0x0800_8000` 1 KB · VER `0x0800_8400` 1 KB · FLASH `0x0800_8800` ~ `0x0801_8000`(62 KB). RAM · NO_INIT 은 앱과 같다.

### 복사본에서 고친 것 (앱과 다른 곳)

| 파일 | 고친 것 |
|---|---|
| `bsp/bsp.h` · `bsp.c` | `rtos.h` 를 부르지 않는다. `delay()` = `HAL_Delay` |
| `bsp/device/stm32c5xx_it.c` | `SysTick_Handler` 가 `swtimerISR()` 를 부른다 |
| `hw/driver/log.c` | 잠금 · 깨우기를 `_USE_HW_RTOS` 일 때만 (부트로더는 빈 매크로) |
| `hw/driver/hw_info.c` | 힙 줄을 `_USE_HW_RTOS` 일 때만 |
| `usb_descriptors.c` | 제품 이름 = `HW_USB_PRODUCT_STR` (`XIAO-C5-BOOT`) |
| `common/hw/src/cli.c` | `HW_CLI_USE_FLOAT 0` 이면 `strtof` 를 뺀다 |

### 모듈 (update 방식)

| 모듈 | 우선순위 | update 에서 하는 일 | 앱에서는 |
|---|---|---|---|
| `boot` | NORMAL | (init 은 CLI `boot` 등록만. 판정은 `ap.c` 의 `bootUp()`. update 없음) | 없음 |
| `usb` | 1 | `usbUpdate()` (`tud_task`) | usb 스레드 (HIGH) |
| `log` | 2 | CDC 1 이 새로 열리면 **50 ms 기다린 뒤** `logUpdate()` | log 스레드 (1) |
| `cli` | NORMAL | CDC 0 이 새로 열리면 50 ms 뒤 프롬프트, `cliMain()` | cli 스레드 (NORMAL) |
| `cmd` | LOWEST | CDC 1 의 cmd 패킷 처리 (43). FRDM 처럼 맨 마지막 (처음에는 3) | cmd 스레드 (NORMAL. init 순서만 LOWEST) |

부팅 판정은 `apInit` 이 `moduleInit()` **전에** `bootUp()` 으로 한다 (FRDM 과 같다). 그래서 머물지 않을 때는 USB 를 켜지 않고 바로 점프한다 (42). 표는 코드의 `MODULE_DEF` 와 맞춘다 (2026-12-12 확인).

`apMain` 은 LED 토글과 `moduleUpdate()` 만 부른다.

## 2. 크기

| 단계 | 플래시 | 62 KB 중 |
|---|---|---|
| `-Og` (앱과 같은 옵션) | 60.6 KB | 95 % — 43 의 다운로드 명령을 넣을 자리가 없다 |
| `-Os` | 약 54 KB | 87 % |
| `-Os` + CLI `strtof` 빼기 (R1) | 41.2 KB | 65 % |
| + usb · log 모듈, 열린 뒤 기다리기 (R3) | **41.4 KB** | **65 %** |

- `strtof` 하나가 newlib 의 부동소수 파싱을 끌고 와 약 8 KB 였다. 부트로더 CLI 는 실수 인자를 쓰지 않는다.
- RAM 25.7 KB(bss). 로그 버퍼(부팅 1 KB · 목록 1 KB · 보류 2 KB)와 TinyUSB 버퍼가 대부분이다.
- 남은 약 21 KB 에 42(TAG 검증 · 점프) · 43(cmd 다운로드) · 46(외부 플래시 옮기기)을 넣는다.

## 3. 설정 (`hw_def.h`)

| 항목 | 값 |
|---|---|
| 버전 · 이름 | `B261212R3` · `XIAO-C5-BOOT` (`.version` 의 `firm_ver`) |
| 켜는 것 | HW_INFO · LED 1 · RESET (백업 레지스터 2~5, rtc 드라이버. 처음에는 28~31) · FLASH · QSPI · SWTIMER 4 · USB · CDC 2 · UART 2 · LOG(CDC 1) · CLI(명령 24, 기록 4) |
| USB | VID:PID `CAFE:40C5`, 일련번호 = 칩 UID — **앱과 같다**. 제품 이름만 `XIAO-C5-BOOT` |
| `hwInit` 순서 | cli → log → 배너 `[ Bootloader Begin... ]` → reset → swtimer → uart → led → flash → qspi → hwInfo → usb → cdc → `logOpen` |

## 4. 올리기

```bash
cd firmware/stm32c5-boot
cmake -S . -B build -G Ninja
cmake --build build --target flash-uf2   # 리셋 두 번 → XIAOC5BOOT 에 복사
```

`stm32c5-boot.uf2` (R3) 는 `0x0800_8000 ~ 0x0801_29D0` (43,472 B). VSCode 태스크는 앱과 같은 이름(`build-*` · `down-uf2`)이다.

**지금은 앱과 같은 자리다.** 부트로더를 올리면 앱(R15)이 덮인다. 42 에서 앱을 `0x0801_A000` 으로 옮길 때까지 보드에는 부트로더만 돈다. 앱으로 돌아가려면 리셋 두 번 → 앱 UF2 를 복사하면 된다.

## 5. 확인 (보드)

| 항목 | 결과 |
|---|---|
| 포트 | `/dev/cu.usbmodem1412301` · `…3` — **앱과 같은 이름**. baram-term 이 다시 붙었다. 장치 설명은 `XIAO-C5-BOOT` |
| `hwinfo` | Board `XIAO-C5-BOOT` · Version `B261212R3` · Addr `0x08008000` · SYSCLK 144 MHz (HSIS) |
| `module info` | cli(6) · log(2) · usb(1), 모두 update yes · init OK |
| `log boot` | 배너 → `resetInit` → `flashInit` → `qspiInit` (`85 20 18`, QE 1, 4 선 72 MHz) → `usbInit` (CK48 HSE) → `moduleInit` (3) → `stay in bootloader` |
| `usb info` | Mounted 1, CDC 0 열림(CLI) |
| `flash info` | 거부 범위 TinyUF2 `0x0800_0000~0x0800_7FFF` · 돌고 있는 이미지 `0x0800_8000~0x0801_3FFF` |
| CDC 1 로그 | `tools/cdc_log.py` 로 **부팅 로그 전부**, 닫힌 동안 쌓인 로그(`qspi init` 뒤 연 것), 열린 뒤 찍힌 로그 모두 받았다 (R3) |
| LED | 200 ms 마다 토글 (앱은 1 초) |

내장 · 외부 플래시에는 아무것도 쓰지 않았다.

### 막힌 곳 — 포트가 열리자마자 보낸 로그가 사라졌다 (R2)

- R2 에서 CDC 1 을 열면 `log info` 의 `pkt.sent` 는 늘었는데 `cdc_log.py` 에는 아무것도 안 나왔다. 열린 뒤 찍힌 로그는 나왔다. 닫힌 동안 쌓인 것만 사라졌다(다시 만들어 같은 결과).
- 원인: pyserial 의 `open()` 은 DTR 을 올린 **다음에** 받기 버퍼를 비운다(`serialposix.py` `_update_dtr_state()` → `_reset_input_buffer()`). 부트로더 루프는 DTR 을 보자마자 쌓인 로그를 보내므로 그것이 PC 에서 버려진다.
- 고침: log 모듈이 CDC 1 의 열림 횟수가 바뀌면 50 ms 뒤부터 보낸다(CLI 의 프롬프트와 같은 방식). R3 에서 부팅 로그를 다 받았다.
- 앱(22)에서 부팅 로그를 받은 것은 로그 스레드가 `logWait(100)` 으로 최대 100 ms 늦게 깨서 우연히 피한 것으로 본다. 앱도 같은 경쟁이 있을 수 있다 — 확인 필요에 남긴다.

## 6. 남은 것

- ~~reset 을 부트로더와 앱이 둘 다 부른다~~ — 42 에서 풀었다: 부트로더 `resetInit()` 은 읽기만, 머물 때만 `resetCommit()` ([42](42-app-jump.md) 3절).
- 같은 VID:PID · 일련번호라서 PC 도구는 부트로더와 앱을 USB 제품 이름이나 `hwinfo` 로 가른다(43).
- 드라이버가 두 벌이다. 앱에서 고친 버그(예: 플래시 거부 검사)는 부트로더에 손으로 옮겨야 한다.

## 확인 필요

- [x] 부트로더에 TinyUSB(CDC 두 채널) · QSPI · 플래시를 넣고 64 KB 안에 드는지 — 41.4 KB
- [x] 부트로더에서 CDC 1 로그가 나가는지 — R3 에서 됨 (R2 는 열릴 때 보낸 것이 사라짐)
- [ ] 앱도 CDC 1 이 열리자마자 보낸 로그를 잃는지 (log 스레드가 일찍 깨는 경우) — 앱에 같은 50 ms 기다리기를 넣을지
- [ ] RTOS 없이 `logUpdate` 가 보류 버퍼를 한 번에 비울 때(1 KB TX FIFO 를 넘으면) `tud_task` 없이 `cdcWrite` 가 100 ms 까지 막히는지 — 43 에서 큰 로그 · 패킷으로
- [ ] 42 · 43 · 46 을 넣은 뒤에도 64 KB 안에 드는지 — 46
