# 23. 버튼 · swtimer

> K2 BOOT 버튼(PH2)을 부팅 뒤 사용자 버튼으로 쓰고, 1 ms swtimer 를 FreeRTOS 틱 훅에서 돌렸다. 둘 다 CLI 로 확인했다(2026-12-12).
> 관련: [01-board.md](01-board.md) 3절 (버튼) · [26-freertos.md](26-freertos.md)

---

## 1. 버튼

| 항목 | 값 |
|---|---|
| 핀 | **PH2-BOOT0** (K2 BOOT). 3V3 → K2 → 1 kΩ → PH2, 보드에 100 kΩ 풀다운 · 100 nF |
| 레벨 | 평소 Low, **누르면 High** — 회로도대로. Seeed Zephyr DTS 의 "active-low, 풀업" 주석은 틀렸다 |
| 내부 풀 | 쓰지 않는다 (`HAL_GPIO_PULL_NO`, 보드 풀다운이 있다) |
| 드라이버 | NUCLEO `hw/driver/button.c` 를 그대로 가져와 핀 표 · GPIO 클럭만 바꿨다. 버튼 스레드(Normal, 1 KB)가 1 ms 로 읽고 디바운스 10 ms · 롱프레스 · 리피트를 만든다 |
| API | 상태 조회(`buttonGetPressed` 등) + 스레드별 스냅샷(`buttonInputUpdate` → 눌림 · 뗌 · hold · repeat 엣지) |
| CLI | `button info` · `button show` · `button event` |

- **리셋하는 순간 누르고 있으면 ROM 부트로더로 간다**(BOOT0 = 1). 보드가 돌고 있을 때만 사용자 버튼이다. 부팅 직후 길게 누르기 같은 동작(예: "버튼을 누른 채 켜면 부트로더에 머문다")은 이 버튼으로 할 수 없다 — 리셋 때 이미 ROM 으로 가 버린다. 41 · 44 에서 진입 경로를 정할 때 이 점을 쓴다.

## 2. swtimer

| 항목 | 값 |
|---|---|
| 원본 | `common/hw/src/swtimer.c` (NUCLEO · FRDM 과 같은 파일), 8 채널 |
| 1 ms 원천 | FreeRTOS **틱 훅** `vApplicationTickHook` (`bsp/rtos/cpu_utils.c`) → `swtimerISR()` — FRDM 과 같은 방식. 콜백은 **ISR 문맥**에서 돈다 (짧게, FreeRTOS `FromISR` API 만) |
| 스케줄러 전 | 틱 훅이 돌지 않으므로 swtimer 도 멈춰 있다. `hwInit` 은 스케줄러가 돈 뒤 main 스레드에서 부르므로 문제 없다 |
| CLI | `swtimer` (지금은 `hwinfo swtimer`) — 1 초 동안 카운터가 millis 와 같이 가는지, 100 ms 주기 콜백이 10 번인지 (`hw_info.c`) |

## 3. 확인한 것

| 시험 | 결과 |
|---|---|
| `swtimer` | `1000 ticks in 1000 ms`, `100ms loop : 10 calls` |
| `button info` (안 누름) | `pin 0x0004 : 0` (Low) |
| `button event` + 짧게 · 길게 누름 | `pressed` → `repeat` → `hold 1000ms` → `released, 1101 ms (long)` → **누르면 High 확인** |
| `thread info` | button 스택 1024 중 904 B 남음 |

## 4. 막혔던 지점

- **swtimer 가 0 틱이었다.** 틱 훅이 있는 `cpu_utils.c` 는 bsp 층이라 `hw_def.h` 를 보지 않는다. 그래서 `#ifdef _USE_HW_SWTIMER` 안의 `swtimerISR()` 호출이 컴파일에서 빠졌다(경고도 없다). 틱 훅은 무조건 부르고, `bsp/rtos/rtos.c` 에 약한(weak) 빈 `swtimerISR()` 를 두었다. swtimer 를 쓰면 `swtimer.c` 의 것이 대신한다 — (그때 bsp 의 약한 `logPrintf` 와 같은 방식. 그 `logPrintf` 는 지금은 없다).
  - 교훈: **bsp 파일에서 `_USE_HW_*` 를 쓰면 조용히 빠진다.** bsp 는 hw 설정을 모른다(계층 규칙, [12](12-project-skeleton.md) 2절).
- **`hwInit` 순서.** `threadInit` 이 `cliAdd("thread")` 를 `cliInit` 보다 먼저 부르고 있었다. `cliInit` 이 명령 목록을 지우지 않아 우연히 살아 있었다. NUCLEO · FRDM 처럼 `cliInit` → `logInit` 을 맨 앞으로 옮겼다(사용자 지적).

## 5. 검증 방법

1. `swtimer` → 두 줄 모두 기대값.
2. `button event` → BOOT 버튼을 짧게 · 길게 눌러 `pressed` · `hold` · `released` 를 본다. 아무 키로 멈춘다.

## 확인 필요

- [ ] `hwInit` 순서를 바꾼 V261212R9 를 보드에서 확인 — 빌드만 했다. 다음 기록 때 `help` 에 모든 명령이 있는지 본다
- [ ] 버튼을 앱 기능에 쓰기 — 63 의 버튼 모듈 (GUI 에 눌림 알림)
- [ ] swtimer 콜백이 길어질 때 틱 지연 — 지금은 쓰는 곳이 시험뿐이다
