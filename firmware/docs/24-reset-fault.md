# 24. reset · 폴트 기록

> 리셋을 넘어 남아야 하는 값(NO_INIT)을 TinyUF2 가 덮지 않는 RAM 위쪽으로 옮겼다. TinyUF2 가 RSR 을 지우므로 리셋 원인은 TAMP 백업 레지스터로 판단한다. HardFault 와 RTOS 치명 오류를 NO_INIT 에 기록해 다음 부팅에 찍는다. 전부 보드에서 확인했다(2026-12-12).
> 관련: [02-memory-map.md](02-memory-map.md) 4절 · [22-usb-cli-log.md](22-usb-cli-log.md) 2절 · [26-freertos.md](26-freertos.md)

---

## 1. NO_INIT 을 RAM 위로

22 에서 NUCLEO 와 같은 자리(`0x2000_0000`)의 NO_INIT 이 리셋 때마다 TinyUF2 의 `.data` · `.bss` 로 덮이는 것을 쟀다.

| 범위 | 크기 | 쓰임 |
|---|---|---|
| `0x2000_0000` ~ `0x2003_E000` | 248 KB | RAM — `.data` · `.bss` · 힙 · MSP 스택(맨 위 `0x2003_E000` 에서 아래로) |
| `0x2003_E000` ~ `0x2003_FC00` | 7 KB | **NO_INIT** — `handoff` · 폴트 기록 · `ram` 시험 기록 |
| `0x2003_FC00` ~ `0x2004_0000` | 1 KB | 비운다 — **TinyUF2 가 맨 끝 4 B(`0x2003_FFFC`)를 쓴다** (아래 3절) |

## 2. 리셋 원인 — TAMP 백업 레지스터

TinyUF2 는 RCC RSR(리셋 원인 플래그)을 지우고 넘긴다. 전원 인가 뒤에도 RSR 이 0 이었다. 그래서 백업 도메인(리셋을 넘고, 전원이 끊기면 지워진다)의 TAMP 백업 레지스터로 판단한다. NUCLEO 도 백업 레지스터를 쓴다.

| 번호 (`hw_def.h`) | 쓰임 |
|---|---|
| 2 `HW_RTC_RESET_MAGIC` | magic `0x58433531` ("XC51") — 없으면 백업 도메인이 새로 켜졌다 = **전원 인가** |
| 3 `HW_RTC_BOOT_MODE` | 부트 모드 (`reset boot` → 41 의 부트로더가 읽는다) — 읽고 지운다 |
| 4 `HW_RTC_RESET_BITS` | 우리가 리셋하기 전에 적는 원인 비트 (SOFT · FAULT) — 읽고 지운다 |
| 5 `HW_RTC_RESET_CNT` | 전원 인가 뒤 부팅 횟수 |
| 6 `HW_RTC_BOOT_TRY` | 확인 전 앱의 부팅 시도 횟수 (47). 부트로더가 올리고 확인 · 옮기기 · 머물기에서 0 |
| 7 `HW_RTC_FAULT_CNT` | 폴트 리셋 횟수 (47). `fault.c` 가 올리고 확인 · 옮기기 · 머물기에서 0 |

| 판단 | 원인 |
|---|---|
| magic 없음 | `POWER` |
| `RESET_BITS` 에 원인 있음 | 그 원인 (`SOFT` · `FAULT`) |
| 둘 다 아님 | `PIN` — 리셋 버튼 등. 워치독 리셋은 앱의 조기 경고 인터럽트가 `RESET_BITS` 에 `WDG` 를 먼저 적어 구별한다 (47) |
| handoff 의 RSR 이 0 이 아님 | RSR 대로 더한다 (지금은 늘 0) |

- 처음에는 TinyUF2 가 낮은 번호를 쓸까 봐 28~31 번을 썼다. 부팅 때 32 개 전체를 스냅샷으로 남겼는데(`reset bkp`) **TinyUF2 는 백업 레지스터를 하나도 쓰지 않았다.** 그래서 2026-12-12 에 예전 프로젝트(h5 · N6 · h750 의 `RTC_BKP_DR3~`)와 같은 차례로 옮겼다(2~5).
- 접근은 **rtc 드라이버**(`rtcGetReg` · `rtcSetReg`, NUCLEO-C5A3ZG 와 같은 이름)로 한다. 처음에는 reset.c 가 TAMP 를 직접 만졌다 — NUCLEO 의 `rtcInit()` 이 RTC 커널 클럭(LSE)을 고르는데, 원천이 바뀌면 HAL 이 **백업 도메인을 리셋**해 리셋 원인 · 부팅 요청이 지워지고 LSE 를 기다리느라 부팅이 멈추기 때문이었다. 지금 rtc.c 는 HAL 의 원천 고르기를 쓰지 않는다(2026-12-12):
  - 원천이 **비어 있을 때만** LL 로 LSE 를 고른다. 비어 있으면 백업 도메인 리셋 없이 고를 수 있다(LL 주석: 한 번 고르면 리셋 전에는 못 바꾼다). 다른 원천이면 건드리지 않고 달력을 끈다.
  - LSE 가 아직 준비 전이면(전원 인가 직후 1~2 초) 기다리지 않고, 달력을 처음 쓸 때 다시 한다.
  - 달력이 설정된 적이 없으면(`INITS` 0) 1 Hz 분주 + 2026-01-01 00:00:00 으로 시작한다. 리셋으로는 그대로 계속 간다.
  - 달력은 앱만(`HW_RTC_CALENDAR`). 부트로더는 같은 파일이지만 백업 레지스터만 쓴다. CLI `rtc info` · `rtc get info` · `rtc set time [h] [m] [s]` · `rtc set date [y] [m] [d]` · `rtc set reg [index] [data]` (NUCLEO 와 같다). 요일은 `mktime` 대신 Sakamoto 계산 (newlib 시간대 코드를 끌어오지 않게).
  - **보드 확인 (V261212R26 · R27, 2026-12-12)**: 첫 부팅에 `calendar on`(원천 LSE). 옛 펌웨어가 쓴 백업 레지스터 28~31 이 그대로 남아 있었다 → **원천을 고를 때 백업 도메인 리셋이 없었다.** `rtc get info` 가 1 초씩 간다(2026-01-01 부터). `rtc set date 26 12 12` · `rtc set time 23 50 0` → `W:6`(토요일) 맞음. 리셋 · 주 경로 업데이트 · 예비 경로를 여러 번 지나도 시간이 이어졌다(80 s 뒤 23:51:21).
  - **확인 필요**: USB 를 뽑았다 꽂으면 시간이 남는지(MCU VBAT 핀에 백업 전원이 있는지 모른다). 전원 인가 직후 LSE 가 준비 전일 때 "처음 쓸 때 켜기" 가 되는지 (이번에는 LSE 가 이미 돌고 있었다).
- CLI: `reset info` · `reset bkp` · `reset reset` · `reset boot`. 인자 없는 `reset` 은 도움말만 (실수로 리셋하지 않게).

## 3. TinyUF2 가 쓰는 RAM 의 마지막 조각

24 의 `ram` 시험은 세 범위를 잰다: NO_INIT 의 남는 자리, 힙 · 스택 예약 뒤 ~ MSP 아래, 맨 위 1 KB.

| 범위 | 리셋 버튼 한 번 뒤 |
|---|---|
| `0x2003_E114` ~ `0x2003_FC00` (NO_INIT) | 바뀐 것 없음 |
| `0x2001_5FD0` ~ `0x2003_DC00` | 바뀐 것 없음 |
| `0x2003_FC00` ~ `0x2004_0000` | **`0x2003_FFFC` 4 B 만 바뀜** — 값 `0x0000_0000` |

- 22 결과와 합치면 TinyUF2 는 RAM 의 **맨 앞(`.data` · `.bss`, 적어도 `0x2000_0000` ~ `0x2000_2000`)과 맨 끝 4 B** 를 쓴다.
- 맨 끝 4 B 는 **TinyUF2 의 더블탭 표시**로 보인다. TinyUF2 는 리셋 때 그 자리에 표시를 써 두고, 잠깐 기다리는 사이 리셋이 또 오면 부트로더에 머물고, 아니면 표시를 0 으로 지우고 앱으로 간다고 알려져 있다. 0 으로 지워진 것과 맞는다. **앱이 그 자리에 TinyUF2 의 표시 값을 쓰고 리셋하면 리셋 두 번 없이 UF2 드라이브로 들어갈 수 있을 것이다** — 44 의 `reset uf2` 에서 시험한다 (값은 그때 확인).

## 4. 폴트 기록

| 경로 | 하는 일 |
|---|---|
| HardFault (MemManage · BusFault · UsageFault 는 켜지 않아 HardFault 로 올라온다) | 쌓인 레지스터(R0~R3 · R12 · LR · PC · PSR), CFSR · HFSR · MMFAR · BFAR, 스레드 이름, 가동 시간, 횟수를 NO_INIT 에 → 원인 FAULT → LED 10 Hz 2 초 → 리셋 |
| `rtosFatal()` (스택 넘침 · 메모리 부족 · `configASSERT`) | 메시지(`StackOverflow:<스레드>`, `MallocFailed`, `assert <함수>:<줄>`)를 같은 기록에 → LED 2 초 → 리셋. **26 처럼 LED 만 계속 깜박이지 않는다** |
| 다음 부팅 | `faultInit()` 이 로그로 찍는다. CLI `fault info` 로 다시 본다 (`fault clear`) |

- 기록은 hw 의 `fault.c` 가 하고, bsp 의 `rtosFatal` 은 약한(weak) 빈 `faultRecord()` 를 부른다 — bsp 가 hw 를 모르게 (23 의 swtimer 와 같은 방식).
- `configASSERT` 는 ISR 에서도 걸릴 수 있어 `logPrintf`(뮤텍스)를 부르지 않게 바꿨다.
- PC · LR 은 `arm-none-eabi-addr2line -f -e build/stm32c5-fw.elf <PC> <LR>` 로 푼다.

## 5. 확인한 것 (V261212R10)

| 시험 | 결과 |
|---|---|
| 새 펌웨어 첫 부팅 | `POWER` (magic 이 처음 생겼다), 백업 레지스터는 28 번 말고 모두 0 |
| `reset reset` | `SOFT`, 부팅 횟수 1, **handoff `boot_count` 1** — NO_INIT 이 리셋을 넘는다 (22 에서는 늘 0) |
| 리셋 버튼 한 번 | `PIN`, `ram check` 는 3절 표 |
| `fault test udf` | `FAULT`, `HardFault` · 스레드 `cli` · CFSR `0x00010000`(UNDEFINSTR) · HFSR `0x40000000`(FORCED). PC → `faultTestFunc` (`fault.c:156`), LR → `cliFault` (`fault.c:190`) |
| `fault test fatal` | `FAULT`, `CliTest` · 스레드 `cli` · 횟수 2 |
| USB 뽑았다 꽂기 | `POWER`, 횟수 0, 폴트 기록 없음 (RAM 도 지워졌다). **LSE 가 처음 뜨는 데 602 ms** |
| `help` | 모든 명령이 있다 → 23 의 `hwInit` 순서 변경(R9) 확인 |

## 6. 막혔던 지점

- 없음. 다만 이 단계의 판단(백업 레지스터 사용, NO_INIT 자리)은 22 의 RAM 측정이 있어서 짐작 없이 정할 수 있었다.

## 7. 검증 방법

1. `reset info` · `reset bkp` · `handoff`.
2. `reset reset` → `SOFT`, `boot_count` 증가.
3. `ram fill` → 리셋 버튼 한 번 → `ram check` · `reset info`(`PIN`).
4. `fault test udf` · `fault test fatal` → 다시 붙은 뒤 `fault info`.
5. USB 를 뽑았다 꽂기 → `POWER`.

> 2026-12-13 (V261213R47): `fault.h` 를 stm32h563-core 판 기준으로 ([14](14-common-api-review.md)) — 필드 이름이 `REG_CFSR` 등으로 바뀌고 `faultGetLog` · `faultIsFaultBoot` · `faultGetPc` 가 생겼다. 구조체 배치가 바뀌었으므로 이전 판이 남긴 NO_INIT 기록은 한 번 어긋나 보일 수 있다 (`fault clear`).

## 확인 필요

- [x] TinyUF2 더블탭 표시 값과, 앱에서 써서 UF2 드라이브로 들어가는지 — `0xF01669EF`, 들어간다 ([44](44-boot-entry.md))
- [x] 워치독 리셋을 PIN 과 구별하기 — 만료 50 ms 전 인터럽트(EWI)에서 `RESET_BIT_WDG` 를 적는다. `wdg test stop` 으로 확인 ([47](47-confirm-rollback.md) 4절)
- [x] 리셋 루프 — 47 에서 막았다: 폴트 · 워치독 리셋이 세 번 거푸 나면 부트로더가 머문다 ([47](47-confirm-rollback.md))
- [ ] 폴트 때 스택 덤프(위쪽 몇 워드) — 필요해지면
