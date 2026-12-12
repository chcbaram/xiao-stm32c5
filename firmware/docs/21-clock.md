# 21. 클럭 — HSIS 144 MHz, USB 48 MHz 는 HSE, LSE

> 시스템 클럭은 NUCLEO 와 같은 HSIS 144 MHz 로 두고, USB 48 MHz(CK48)를 보드의 **HSE 48 MHz 크리스털에서 바로** 받게 했다. LSE 32.768 kHz 도 켰다. 콘솔이 아직 없으므로 결과를 LED 점멸 횟수로 보였다(2026-12-12).
> 관련: [01-board.md](01-board.md) 4절 (크리스털) · [20-led-blink-uf2.md](20-led-blink-uf2.md)

---

## 1. 정한 것

| 클럭 | 원천 | 왜 |
|---|---|---|
| SYSCLK · HCLK · PCLK1/2/3 | **HSIS 144 MHz** (공장 보정 RC), 플래시 대기 4 | NUCLEO 에서 확인한 설정 그대로. 칩 최대 주파수 |
| **CK48 (USB · RNG)** | **HSE 48 MHz 크리스털** (PH0 · PH1, `HAL_RCC_HSE_ON`) | USB FS 는 48 MHz ±0.25% 가 필요하다. 크리스털을 바로 쓰면 HSI 를 3 으로 나눈 것(NUCLEO 방식)보다 정확하다. C5 의 CK48 원천은 PSIDIV3 · HSIDIV3 · HSE 셋이다 |
| CK48 (HSE 가 안 뜰 때) | HSIDIV3 | NUCLEO 와 같은 길로 물러선다. USB 는 그래도 대개 붙는다 |
| LSE | 32.768 kHz 크리스털 (PC14 · PC15), 구동 MEDIUMHIGH | RTC (나중). 백업 도메인이라 리셋을 넘어 계속 돈다 |

- **HSE 는 기다린다(최대 100 ms, `HSE_STARTUP_TIMEOUT`).** USB 원천이라 결과를 바로 알아야 한다.
- **LSE 는 기다리지 않는다.** 처음 켤 때 1~2 초 걸리고, HAL 의 `HAL_RCC_LSE_Enable` 은 최대 5 초(`LSE_STARTUP_TIMEOUT`)를 막는다. LSE 가 망가진 보드에서 부팅이 5 초 멈추면 안 되므로 LL 로 켜기만 하고, 준비는 `bspLseIsReady()` 로 나중에 본다. 이미 돌고 있으면 건드리지 않는다.
- SYSCLK 를 HSE 기반 PSI 로 바꾸는 것은 하지 않았다. CAN-FD(32)처럼 정확한 커널 클럭이 필요한 곳은 HSE 를 커널 클럭으로 바로 쓸 수 있다.
- 상태는 `bspGetClock()` 의 `bsp_clock_t`(HSE 성공, LSE 상태, CK48 원천, SYSCLK)에 남긴다. 22 에서 CLI `clock` 명령으로 찍는다.

## 2. LED 로 본 결과

| 순서 | 무늬 | 뜻 |
|---|---|---|
| 1 | 빠르게 3 번 | main 까지 왔다 (20) |
| 2 | LSE 준비를 최대 3 초 기다린 뒤 1 초 쉼 | |
| 3 | **긴 점멸 N 번** | 1: 정상 · 2: HSE 실패 · 3: LSE 실패 · 4: 둘 다 |
| 4 | 1 초 쉬고 1 초 주기 | 정상 동작 |

| 시험 | 결과 |
|---|---|
| UF2 로 쓴 직후 | 긴 점멸 **1 번** — HSE · LSE 모두 떴다 |
| 리셋 한 번 | 긴 점멸 1 번. 빠른 3 번과 긴 점멸 사이가 **짧아졌다** → LSE 가 리셋을 넘어 계속 돌고 있다 (처음에는 크리스털이 뜨는 시간을 기다렸다) |

## 3. 막혔던 지점

- 없음. 다만 UF2 기록을 `--wait 90` 으로 걸어 두고 리셋 두 번을 기다렸는데 시간 안에 드라이브가 뜨지 않아 실패했다. 드라이브를 먼저 띄우고 쓰면 된다. 쓰지 못하면 보드는 이전 펌웨어 그대로다.

## 4. 검증 방법

1. VSCode `down-uf2` (또는 `cmake --build build --target flash-uf2`).
2. LED 긴 점멸이 1 번인지 본다.
3. 리셋 한 번 → 긴 점멸 1 번, 앞쪽 쉬는 시간이 짧아지는지 본다.

## 확인 필요

- [x] **HSE 가 정말 48 MHz 인지** — 22 에서 CK48 = HSE 로 USB 가 붙었다 (2026-12-12). 정확한 오차는 MCO 로 내보내 주파수계로
- [ ] LSE 가 처음 뜨는 데 걸리는 시간 — `bsp_clock_t.lse_ready_ms`, 22 에서 CLI 로 (백업 도메인을 지운 뒤에 재야 의미가 있다)
- [ ] HSIS 144 MHz 의 실제 오차 — HSE 를 기준으로 타이머로 잴 수 있다. UART · CAN 비트 타이밍에 영향이 있으면 32 에서
- [x] TinyUF2 가 HSE · LSE 를 이미 켜 두는지 — HSE 는 꺼 두고 넘긴다 (`handoff` CR1 `0x22`, 22). LSE 는 백업 도메인이라 우리가 켠 뒤로 계속 돈다
