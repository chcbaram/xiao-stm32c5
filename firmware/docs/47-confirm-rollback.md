# 47. 확인과 되돌리기

> 슬롯에서 옮겨 온 새 앱이 정상으로 떴는지 앱이 스스로 확인한다. 확인되지 않은 채 리셋이 거듭되면 부트로더가 앱보다 오래된 슬롯으로 되돌리고, 실패한 슬롯은 버린다. 확인된 앱이 폴트를 되풀이하면 되돌리지 않고 부트로더에 머문다.
> h5(stm32h5-w6300)의 `BOOT_TRY` · `resetConfirmBoot` · 되돌릴 슬롯 · 무효 표시를 가져오고 [40](40-boot-architecture.md) 8절 검토 3~9 를 고쳤다. 9(워치독)는 2026-12-13 에 더했다 (4절).
> 보드: 부트로더 **B261212R14** · 앱 **V261212R28** (2026-12-12~13)
> 관련: [40](40-boot-architecture.md) 4 · 8절 · [46](46-stage-update.md) · [24](24-reset-fault.md)

![확인과 되돌리기 — 슬롯이 어떻게 바뀌나](images/confirm-rollback.svg)

![부트로더의 판정 — bootUp()](images/boot-decision.svg)

---

## 1. 만든 것

| 곳 | 무엇 |
|---|---|
| 슬롯 머리 (`boot.h`) | `+0x30` 확인 표시 `"CNFM"`, `+0x40` 무효 표시 `"INVL"`. 지운 칸(0xFF)에 16 B 를 한 번 쓴다 — 슬롯을 지우지 않고 쓸 수 있다 (NOR 는 1 → 0 만) |
| 공용 (부트로더 · 앱 같은 코드) | `bootReadHead` (TAG · 메타 · 표시만, CRC 안 봄, 무효면 false), `bootGetFirmSlot` (앱과 같은 이미지가 든 슬롯), `bootIsFirmConfirmed` (슬롯에 없는 앱은 확인된 것), `bootGetRollbackSlot` (앱보다 오래된 슬롯, 확인된 것 먼저, 앱 seq 를 모르면 -1). `bootGetFirmInfo` 는 메타가 없으면 같은 이미지 슬롯의 seq 를 쓴다 |
| rtc 백업 레지스터 | `BOOT_TRY` 6, `FAULT_CNT` 7. `reset` 의 `resetGetBootTry` · `resetSetBootTry` · `resetGetFaultCount` · `resetIncFaultCount` · `resetConfirmBoot` (둘 다 0). `fault.c` 가 폴트 때 `resetIncFaultCount()` |
| 부트로더 `bootUp` | 업데이트 다음에: 앱이 확인 전이면 `BOOT_TRY` +1, `HW_BOOT_TRY_MAX`(3)를 넘으면 `bootRollbackFirm()`. 그다음 `FAULT_CNT >= HW_BOOT_FAULT_MAX`(3)면 머문다("fault loop"). 머물 때 두 횟수를 지운다 |
| 부트로더 `bootRollbackFirm` | 되돌릴 슬롯을 옮기고 실패한 슬롯(지금 앱이 든 슬롯)에 무효 표시. `bootApplySlot` 이 성공하면 두 횟수를 지운다 |
| 앱 `bootModuleUpdate` | 한 번만: 10 s(`HW_BOOT_CONFIRM_MS`) 지나고 USB 가 붙어 있으면, USB 가 끝내 안 붙어도 60 s(`HW_BOOT_CONFIRM_NO_USB_MS`)면 `bootConfirmFirm()` — 확인 표시 쓰기 + `resetConfirmBoot()` |
| 앱 `bootGetWriteSlot` | 버린 · 빈 슬롯 → 아니면 가장 오래된 슬롯. **지금 앱이 든 슬롯과 가장 새 확인된 이미지는 덮지 않는다.** 남는 슬롯이 없으면 -1 → `FW_BEGIN` 이 `ERR_BOOT_NO_SLOT`(0x0017) |
| QSPI | FreeRTOS 뮤텍스 (`_USE_HW_RTOS`). 확인 표시를 쓰는 모듈 update 와 cmd 스레드의 받기가 겹칠 수 있다 |
| bsp | 점프를 h5 처럼 `bspDeInit()`(SysTick · NVIC · ICACHE) → `bspJumpToAddr()`(MSPLIM · VTOR · MSP · PC) 로 나눴다. `usbDeInit()` 은 hw 라 `bootJumpFirm` 이 먼저 부른다 |
| CLI `boot slot` | 슬롯마다 `confirmed`, `firm slot` · `pending` · `rollback` · `boot try` · `fault cnt`, 앱은 `write` |

## 2. 왜 이렇게

- **시도는 확인 전 앱만 센다** (8절 3). h5 는 점프마다 센다 — 잘 돌던 앱도 10 s 안에 세 번 리셋하면 되돌려진다.
- **확인 표시를 슬롯에 둔다** (8절 4). 백업 레지스터는 전원이 꺼지면 0 이라, 확인 전 앱이 꺼졌다 켜지면 확인된 앱과 구별할 수 없다.
- **확인된 앱의 폴트 반복은 머문다** (8절 5). 오래 쓴 앱이 어떤 입력에서만 죽을 때 옛 판으로 조용히 내려가지 않는다. 45 의 리셋 고리도 여기서 끊긴다. 확인 전 앱의 폴트는 시도 횟수가 먼저 넘어 되돌리기로 간다 (부팅마다 시도는 +1, 폴트는 그 전 부팅 수만큼이라 늘 하나 적다).
- **확인은 USB 가 붙은 뒤** (8절 8). 이 보드는 업데이트 길이 USB 뿐이다. USB 를 못 여는 앱이 확인되면 되돌릴 수 없다. 배터리로만 쓸 때를 위해 60 s 뒤에는 USB 없이도 확인한다.
- **확인하면 폴트 횟수도 지운다.** 10 s 를 산 앱의 폴트는 "뜨자마자 죽는 고리" 가 아니다.

## 3. 보드 확인 (2026-12-12~13)

| 시험 | 결과 |
|---|---|
| 부트로더 B14 를 UF2 로 (`0x0800_8000~0x0801_4AA0`) | 앱 R27 로 점프 (`bspDeInit` 분리 뒤 다시 써서 한 번 더 확인) |
| R28 주 경로 (`flash-cdc`, 슬롯0 seq 3) | 3.26 s. 뜬 직후 `boot try 1/3`, 확인 전(`-`) → 10 s 뒤 `confirmed`, `boot try 0/3`. `write : 1` (슬롯0 = 앱 · 확인된 이미지라 남김) |
| 되돌리기: 판만 다른 R29T 를 슬롯1 에 받고, 확인 전(10 s 안)에 `reset reset` 네 번 | 앱이 **R28 (seq 3, confirmed)** 로 돌아오고 슬롯1 은 `none`(무효 표시), `rollback : -1`, `boot try 0/3` |
| 폴트 반복: 확인된 R28 에서 뜨자마자 `fault test udf` 세 번 | `fault cnt 1/3 → 2/3` → 세 번째 뒤 **부트로더에 머묾** (`XIAO-C5-BOOT`), 횟수 0 으로 지워짐. 앱 · 슬롯은 그대로. `boot jump` → 앱 `RESET_BIT_JUMP` |

- 처음 폴트 시험은 명령 간격이 10 s 를 넘어 매번 확인이 횟수를 지웠다(의도한 동작). 재연결을 기다리자마자 다음 폴트를 일으켜야 한다.
- 부트로더의 `not confirmed, try n/3` · `slot1 invalid` · `stay (fault loop)` 로그는 보지 못했다. 부트로더는 판정을 USB 를 켜기 전에 하므로 로그가 PC 로 나가지 않는다. 결과(슬롯 상태 · 머묾)로만 확인했다.

## 4. 워치독 (2026-12-13, 앱 V261213R29 · 부트로더 B261213R15)

| 곳 | 무엇 |
|---|---|
| `hw/driver/wdg.c` (앱) | IWDG. API 는 사용자의 stm32c0316-dk `wdg.c` 와 같다: `wdgInit` · `wdgBegin(ms)` · `wdgRefresh`. LSI 32 kHz / 32 → 1 ms 단위, 최대 4095 ms |
| `apInit` · `apMain` | `moduleInit()` 뒤 `wdgBegin(HW_WDG_TIMEOUT_MS)` (4000 ms). 메인 루프가 `moduleUpdate()` 다음에 `wdgRefresh()` |
| 조기 경고 인터럽트 (EWI) | 만료 50 ms 전에 `resetMarkReason(RESET_BIT_WDG)` + `resetIncFaultCount()`. TinyUF2 가 RSR 을 지워 이렇게 하지 않으면 워치독 리셋이 `PIN` 으로 보인다. 폴트 횟수를 올리므로 **확인된 앱이 멈춤을 되풀이해도 부트로더가 머문다** (폴트 반복과 같다). 확인 전 앱이 멈추면 리셋마다 `BOOT_TRY` 가 올라 되돌린다 |
| QSPI 잠금 | `qspiErase()` 가 범위 전체가 아니라 블록 · 섹터 하나마다 잡고 놓는다. 큰 이미지를 지우는 동안 메인 루프(확인 쓰기)가 워치독 시간만큼 막히지 않게 |
| CLI | `wdg info` (동작 · 시간 · 옵션 바이트 `IWDG_SW` 읽기), `wdg test stop` (갱신을 멈춘다) |

- **IWDG 는 시스템 리셋에 꺼진다.** HAL iwdg 설명: "Once the IWDG is started … neither the IWDG nor the LSI can be disabled except by a system reset". 옵션 바이트 `IWDG_SW = 1`(소프트웨어 시작)을 읽어 확인했다. 그래서 리셋 뒤 TinyUF2 · 부트로더는 워치독 없이 돈다 — **TinyUF2 가 갱신하는지는 문제가 되지 않는다.** 40 8절에 "리셋으로도 꺼지지 않는다" 고 적었던 것은 하드웨어 시작(`IWDG_SW = 0`)일 때 이야기였다. 옵션 바이트는 바꾸지 않는다.
- 부트로더는 워치독을 켜지 않는다. 옮기는 동안(최대 904 KB) 갱신할 일도 없다.
- 4000 ms 인 이유: 메인 루프가 QSPI 블록 지우기 하나(데이터시트 최대 2 s)를 기다릴 수 있다.

| 시험 | 결과 |
|---|---|
| R29 부팅 | `[OK] wdgBegin()` · `timeout 4000 ms`, `wdg info` → `IWDG_SW : 1 (software start)`, `assert cnt : 0` |
| `wdg test stop` | 4 s 뒤 리셋 → 앱에서 `RESET_BIT_WDG`, `fault cnt 1/3` |
| 워치독이 돌던 앱에서 `reset boot` → 부트로더에 16 s 머묾 | 부팅 횟수 22 그대로 (워치독 리셋 없음) — 리셋이 IWDG 를 끈다 |
| 다시 확인 | R29 를 다시 받아 10 s 뒤 `confirmed` (워치독이 도는 동안의 확인 쓰기) |

## 5. 막혔던 것

- 모듈 `.update` 의 형은 `void (*)(void const *arg)` 다. `bootModuleUpdate(void)` 로 썼다가 고쳤다.
- 확인 전 앱이 폴트로 되돌려진 뒤 폴트 횟수가 남아 되돌린 앱에서 바로 "fault loop" 로 머무는 순서 문제가 있었다 → `bootApplySlot` 이 성공하면 두 횟수를 지운다.

## 확인 필요

- [x] 워치독 (40 8절 9) — 4절. 리셋이 IWDG 를 끈다 (보드 확인)
- [ ] 확인된 앱이 멈춤을 세 번 되풀이할 때 부트로더가 머무는지 — 폴트 반복(3절)과 같은 횟수를 쓰지만 워치독으로는 시험하지 않았다
- [ ] 확인 전 앱이 멈췄을 때 되돌리는지 — 리셋 반복(3절)과 같은 길. 워치독으로는 시험하지 않았다
- [ ] 전원을 끊고 확인 전 앱이 다시 시도로 세어지는지 (확인 표시가 슬롯에 있으므로 그래야 한다. 백업 레지스터 `BOOT_TRY` 는 0 부터)
- [ ] 되돌릴 슬롯이 없을 때 "no rollback" 머묾 — 앱 seq 를 모르는(UF2 · 직접 받기) 경우. 시험하지 않았다
- [ ] 부트로더 판정 로그를 앱에서 볼 길 (예: 머문 이유 · 되돌린 일을 백업 레지스터에 남기기)
- [ ] 슬롯 두 개가 모두 남길 슬롯일 때 받기 거절(`ERR_BOOT_NO_SLOT`) — 확인 전 앱 + 다른 확인된 슬롯일 때 생긴다. 시험하지 않았다. 슬롯을 셋으로 늘릴지
