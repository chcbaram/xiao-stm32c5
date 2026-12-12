# 26. FreeRTOS — NUCLEO 와 같은 구성으로

> 앱을 FreeRTOS 위로 올렸다. 22 에서 USB(`tud_task`) · CLI · 로그를 처음부터 스레드로 짜기 위해서다. NUCLEO-C5A3ZG 에서 돌려 본 커널 · 설정을 그대로 가져왔다. 콘솔이 없으므로 **두 스레드가 신호를 주고받아야만 나오는 LED 무늬**로 확인했다(2026-12-12). 부트로더에는 RTOS 를 넣지 않는다(40).
> 관련: [20-led-blink-uf2.md](20-led-blink-uf2.md) · [21-clock.md](21-clock.md) · [11-sdk-vendoring.md](11-sdk-vendoring.md)

---

## 1. 구성

| 항목 | 값 | NUCLEO 와 |
|---|---|---|
| 커널 | FreeRTOS **V10.3.1** (ST 배포, `lib/FreeRTOS`) | 같다 |
| API | CMSIS-RTOS v2 (`cmsis_os2`) | 같다 |
| 포트 | `GCC/ARM_CM33_NTZ/non_secure` (TrustZone 없음, FPU 켬, MPU 끔) | 같다 |
| 힙 | heap_4, **64 KB** | 같다 |
| 틱 | 1 kHz, **SysTick 을 HAL 과 함께 쓴다** (`SysTick_Handler` 가 `HAL_IncTick` + `xPortSysTickHandler`) | 같다 |
| 인터럽트 우선순위 | 커널 15, FreeRTOS API 를 부르는 ISR 은 5 이상 (`configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY`) | 같다 |
| 스택 검사 | `configCHECK_FOR_STACK_OVERFLOW 2`, 메모리 부족 훅 | 같다 |
| 치명 오류 | 스택 넘침 · 메모리 부족 · `configASSERT` → `rtosFatal()` — **LED 를 약 10 Hz 로 계속** 깜박인다. 24 부터는 폴트 기록을 남기고 2 초 뒤 리셋한다 ([24](24-reset-fault.md) 4절) | 새로 (NUCLEO 는 로그 후 멈춤) |

- 가져온 범위: 커널 `.c`(croutine 제외) · `include` · CM33 NTZ 포트 · heap_4 · CMSIS_RTOS_V2. 다른 힙 · CMSIS-RTOS v1 은 뺐다 (`src/lib/SOURCES.md`).
- `main` → `bspInit` → `osKernelInitialize` → **`main` 스레드**(2 KB)에서 `hwInit → apInit → apMain`. NUCLEO 와 같다.
- **`ap/modules`**: 기능 묶음마다 폴더 하나, `MODULE_DEF` 로 자기 등록, 스레드는 `init` 에서 `threadCreate`. 확인용 `beat` 스레드도 `modules/test/beat/beat.c` 로 두었다. 이름 규칙은 [12](12-project-skeleton.md) 2절.
- `thread` 모듈(`hw/osal/thread.c`): 모듈이 `apInit` 에서 `threadCreate` 로 등록만 하고, `apInit` 이 `moduleInit()` 다음에 부르는 `threadBegin` 이 한꺼번에 만든다 (stm32h7-gfx 와 같다. 처음에는 `apMain` 첫머리였다). CLI `thread info` · `thread task` 는 22 에서 CLI 가 생기면 붙는다(코드는 `_USE_HW_CLI` 로 막아 두었다).
- `delay()` 는 스케줄러가 돌면 `osDelay`, 아니면 `HAL_Delay`.
- `logPrintf` 는 22 의 log 모듈이 생길 때까지 **아무것도 하지 않는 약한 함수**였다 (`bsp.c`). log 가 생긴 뒤로 필요 없어져 2026-12-12 에 지웠다.

크기: FLASH 13.8 KB, RAM 69 KB (그중 힙 64 KB).

## 2. LED 로 본 확인

| 무늬 | 뜻 |
|---|---|
| 빠르게 3 번 → 긴 점멸 1 번 → **1 초 주기** | 정상. 1 초 주기는 `beat` 스레드(AboveNormal)가 500 ms 마다 세마포어를 주고 `main` 스레드가 받을 때만 뒤집는다 → 스케줄러 · 두 스레드 · `osDelayUntil` · 세마포어가 모두 돈다 |
| 가끔 빠른 5 번 | `main` 이 2 초 넘게 신호를 못 받았다 |
| 아주 빠르게(약 10 Hz) 계속 | RTOS 치명 오류 (`rtosFatal`) |
| 50 ms 두 번 + 500 ms 쉼 되풀이 | `main` 스레드를 만들지 못했다 |

결과: **빠르게 3 번 → 긴 점멸 1 번 → 1 초 주기**가 계속된다. 사용자가 눈으로 확인 (2026-12-12). `ap/modules` 구조로 옮긴 뒤에도 같은 무늬를 다시 확인했다.

## 3. 막혔던 지점

- 없음. NUCLEO 에서 이미 돈 설정이라 그대로 섰다.

## 4. 검증 방법

1. VSCode `down-uf2`.
2. LED 가 2 절의 정상 무늬인지 본다. 1 분쯤 두고 빠른 5 번이 끼지 않는지 본다.

## 확인 필요

- [x] 스레드별 스택 여유 — 22 에서 `thread info` 로 보았다 ([22](22-usb-cli-log.md) 2절)
- [x] 힙 64 KB 가 22 뒤에 얼마나 남는지 — 54992 B
- [x] `rtosFatal` 의 원인 문자열을 NO_INIT 에 남겨 다음 부팅에 찍기 — 24 에서 했다
- [x] `beat` 스레드는 22 에서 지웠다
