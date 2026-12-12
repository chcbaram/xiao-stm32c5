# 14. 공용 API · CLI 점검 — 예전 프로젝트의 최근 판과 견주기

> 2026-12-13 (사용자 요청: 공용 API 가 계속 바뀌어 왔으므로 직접 본다). 읽기만 해서 만든 표 — 아무것도 고치지 않았다.
> **기준 = 헤더마다 가장 최근에 고친 판** (사용자 판단: 최근에 많이 작업한 프로젝트가 최신). 무엇을 되돌릴지는 사용자가 정한다.

## 정리 기록 (12)

| 날짜 · 판 | 헤더 | 한 것 | 보드 확인 |
|---|---|---|---|
| 2026-12-13 R40 | `qspi.h` | nu40dk-kit · NUCLEO-C5 판 그대로. 크기 · 주소 define 은 `qspi.c` 로, 동작은 stm32h563-core 판 ([30](30-qspi.md)) | 앱 · 부트로더(B261213R16) 슬롯 옮기기 |
| 2026-12-13 R41 | `flash.h` | nu40dk-kit 판 그대로. `flashIsAllowed` 는 `flash.c` 안의 static ([25](25-flash.md)) | `flash allow` |
| 2026-12-13 R43 | `cmd.h` · `cmd.c` | stm32g4-fdcan-fw 판 (사용자 선택). `PKT_TYPE_STREAM = 0x07` 한 줄만 더함 (사용자 결정). 보내는 버퍼 `tx_buffer` 분리 · 길이 검사가 들어옴. G4 의 `cmd show` CLI 는 가져오지 않음 (아무것도 하지 않는 명령, 사용자 결정) | `flash-cdc` (앱) · `--direct` (부트로더 B261213R17) · STREAM 2 초 210 표본/s, 놓친 패킷 0 |
| 2026-12-13 R44 | `rtc.h` | nu40dk-kit 판에 가드만 `RTC_H_` (사용자 요청). `RTC_REG_MAX` 대신 NUCLEO-C5 처럼 `LL_TAMP_BKP_NUMBER` (`rtc.c` · `reset.c`), 달력 선언은 늘 보인다 (정의는 `HW_RTC_CALENDAR` 일 때만) | `rtc info` · `reset bkp` |
| 2026-12-13 | `reset.h` | **보류** (사용자 결정): 예전 판의 기능을 모두 담고 있다. 가까운 판은 FRDM (업데이트 · 되돌리기 카운터가 같고, 우리는 `RESET_BIT_FAULT` · `JUMP` · `resetToUf2` · `resetToResetBy` · `resetMarkReason` 을 더함, ECC 함수 둘은 없음) | - |
| 2026-12-13 | `log.h` | **보류** (사용자 결정): 예전 판 함수를 모두 담고, LOG 패킷용 `LOG_PEND_BUF_MAX` · `logIsOpen` · `logUpdate` · `logWait` 를 더함 | - |
| 2026-12-13 | `cdc.h` | **보류** (사용자 결정): CDC 두 채널이라 모든 함수에 `ch` 가 붙는다. 예전 프로젝트에 두 채널 판이 없다 | - |
| 2026-12-13 R45 | `hw_info.h` · `assert_def.h` · `cli.h` | `hw_info.h` FRDM 판, `assert_def.h` weact-h750-boot 판(최근 판, 사용자 결정) 그대로. `cli.h` 는 **새 판** (사용자 결정): NUCLEO-C5 의 `((_USE_CLI_ ## module) && defined(_USE_HW_CLI))` 는 매크로가 펼쳐진 뒤 `defined` 가 나와 GCC 15 `-Wextra` · clang 21 `-pedantic` 에서 `-Wexpansion-to-defined` 경고(표준에서 정의되지 않은 동작). 최근 판 `(_USE_CLI_ ## module)` 은 `_USE_HW_CLI` 만 끄면 `cliAdd` 선언이 없어 빌드가 멈춘다. 그래서 `#ifdef _USE_HW_CLI` 로 `CLI_USE` 를 `(_USE_CLI_ ## module)` / `0` 로 나눴다 — 동작은 NUCLEO-C5 판과 같고 경고가 없다 (`-Wall -Wextra -pedantic`, CLI 끈 경우도 시험). 다른 프로젝트에 옮길 기준 판 | `hwinfo info` · `assert info` · `help`. 부트로더는 빌드만 |
| 2026-12-13 | `uart.h` | **NUCLEO-C5 판 기준** (사용자 결정, 같은 MCU). 최근 판(nu40dk)은 `uart_driver_t` · `uartSetDriver` 가 없어 CDC 를 uart 채널로 꽂을 수 없고, `uartSuspend` · `uartResume` 은 Zephyr 전원 관리라 뺐다. 이 보드 확장 `uartLock` · `uartUnLock` (CDC 1 의 log · cmd 패킷이 섞이지 않게) 은 헤더 끝에 덧붙임 | 빌드 (선언 자리만 바뀜) |
| 2026-12-13 R46 | `i2c.h` | nu40dk-kit 판 그대로 (NUCLEO-C5 · STM32 프로젝트들도 같은 판, 하나뿐). 빠졌던 `i2cReadA16Bytes` · `i2cWriteA16Bytes` · `i2cReadData` · `i2cWriteData` · `i2cSetTimeout` · `i2cGetTimeout` 을 HAL2 로 (폴링, timeout 기본 10 ms). CLI 는 기준(stm32h5-bd)처럼 `i2c begin ch` = 400 kHz, `freq_khz` 는 생략 가능. 이 보드 확장 `recovery` 와 `data` (레지스터 번호를 `i2cWriteData` 로 쓰고 `i2cReadData` 로 읽어 `i2cReadBytes` 와 견준다) | `i2c data 1 0x6A 0x0F 1` → 0x6A, 0x10~0x13 같음 · `begin 1` · `scan` · 그 뒤 IMU 스트림 209/s 놓침 0. A16 은 그런 장치가 없어 빌드만 |
| 2026-12-13 | `wdg.h` | **보류** (사용자 결정). 위 표의 기준(oroca_boy3 2019)은 옛 이름(`wdgStart` · `wdgGetReset`)이라 기준이 아니다. 실제로 따른 판은 stm32c0316-dk `App/include/wdg.h` (2023, `common/hw/include` 구조가 아니라 점검에서 빠졌다) — `wdgInit` · `wdgBegin` · `wdgRefresh` 같고, 우리는 `wdgIsBegin`(wdg.c 안에서만)과 공용 헤더 틀(`hw_def.h` · `_USE_HW_WDG`)이 다르다 | - |
| 2026-12-13 R47 | `fault.h` | **stm32h563-core 판 기준** (사용자 결정 — 같은 STM32 이고 폴트 원인 레지스터가 있는 최근 판). 필드 이름 `REG_CFSR` · `REG_HFSR` · `REG_MMFAR` · `REG_BFAR`, `faultGetLog` · `faultIsFaultBoot` · `faultGetPc` 를 넣음. `faultReset` 은 주류 판처럼 `bool` (h563 은 `void`). 이 보드 확장 `count` · `uptime_ms` · `task` (구조체 끝) 와 `faultRecord` (헤더 끝) 은 덧붙임. CLI `fault info` 에 `fault boot · pc` 한 줄 | `fault test udf` → 다음 부팅 `fault boot : 1, pc 0x080271E8` = `faultTestFunc` (addr2line), CFSR 0x00010000 (UNDEFINSTR) |
| 2026-12-13 | `osal/thread.h` | **NUCLEO-C5 판 유지** (사용자 결정, 이미 바이트까지 같고 CLI `info` · `task` 도 같다). 주류 판(weact 등)과는 우선순위 형 `osPriority` (CMSIS-RTOS v1) ↔ `osPriority_t` (v2) 하나만 다르다. 위 표의 기준 FRDM 판은 `thread_func_t` · `thread_id_t` 반환 · `uint32_t` 우선순위 · 등록 뒤 `threadBegin` 에서 생성 · `threadGetCount` · CLI `cpu` 인 다른 설계라 따르지 않는다 (필요해지면 따로 정한다) | - |
| 2026-12-13 | `boot_cmd.h` | **보류** (사용자 결정). 판은 FRDM 하나. 명령 번호 · INFO 앞 104 B · 확장 필드는 같고, 코드 차이는 FRDM 의 CM7 슬롯 확장(`BOOT_TARGET_CM7` · `BOOT_CMD_VER 2` · `cm7_addr` · `cm7_size`)뿐 — 이 보드에 없는 코어. 나머지는 주석 (FRDM 은 i.MX 이야기, 우리는 이 보드 이야기). 맞추려면 부트로더 UF2 · `download.py` INFO 길이까지 바뀐다 | - |
| 2026-12-13 | `button.h` | **NUCLEO-C5 판 유지** (사용자 결정, 이미 바이트까지 같고 FRDM 판과도 같다 `e55a2e`, CLI `info` · `show` · `event` 도 NUCLEO-C5 와 같다). 위 표의 기준 nu40dk-kit 판은 주류(63 곳)의 예전 이벤트 방식(`button_event_t` · `buttonEvent*`)에 `buttonGetPressLatch` 한 줄을 더한 것. 우리 판은 소비자(스레드)별 스냅샷 방식(`button_input_t` · `buttonInput*`) — 이벤트를 뺏지 않고 오래된 이벤트가 남지 않는 새 설계라, 날짜는 앞서도 설계로는 새 판이다 | - |
| 2026-12-13 | `imu.h` | **이 보드 판을 새 기준으로** (사용자 결정). 다른 판은 apm32e103-kit (2024, ICM42670) 하나 — 드라이버 안에서 자세까지 계산(`imuBegin` · `imuUpdate` · `imuGetInfo`, 쿼터니언 · pitch · roll · yaw). 우리는 원시 표본 · ODR · 범위 · INT1 · FIFO 만 드라이버에, 자세 필터는 위쪽(64b · GUI), 칩은 `imu_driver_t` 로 끼운다. 같은 것은 `imuInit` · `imuIsInit` 뿐 | - |

- 판 수: `~/hdd/git` 의 `*/common/hw/include/<이름>` 을 md5 로 묶은 것. 날짜: 그 파일의 마지막 git 커밋
- diff 는 공백 · 빈 줄 차이를 뺐다 (`diff -u -w -B`). `-` = 기준(최근 판), `+` = 우리
- CLI: 기준 판이 있는 프로젝트의 같은 이름 드라이버에서 `cliAdd` 이름과 `isStr(0, …)` 하위 명령을 뽑았다

| 헤더 | 기준 = 최근 판 (날짜) | 판 수 | 헤더 차이 · 우리가 맞는 판 | CLI |
|---|---|---|---|---|
| `assert_def.h` | weact-h750-mini/firmware/weact-h750-boot (2026-08-30) | 4 | 2 줄 · 다른 예전 판 | 같음 |
| `button.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-21) | 25 | 78 줄 · 다른 예전 판 | 다름 |
| `cli.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 38 | 2 줄 · 다른 예전 판 | 다름 |
| `cli_gui.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 3 | 같음 · 최근 판 | - |
| `swtimer.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 9 | 같음 · 최근 판 | - |
| `led.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 21 | 같음 · 최근 판 | 다름 |
| `fault.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 5 | 17 줄 · 어느 판과도 다름 | 기준에 CLI 없음 |
| `flash.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 17 | 4 줄 · 어느 판과도 다름 | 기준에 CLI 없음 |
| `log.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 12 | 4 줄 · 어느 판과도 다름 | 같음 |
| `uart.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 35 | 20 줄 · 어느 판과도 다름 | 같음 |
| `cmd.h` | stm32g4-fdcan/firmware/stm32g4-fdcan-fw (2026-12-05) | 13 | 15 줄 · 어느 판과도 다름 | - |
| `rtc.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 15 | 21 줄 · 어느 판과도 다름 | 기준에 CLI 없음 |
| `hw_info.h` | FRDM-IMXRT1186/firmware/rt1180-fw (2026-10-11) | 1 | 3 줄 · 어느 판과도 다름 | 다름 |
| `boot_cmd.h` | FRDM-IMXRT1186/firmware/rt1180-fw (2026-10-31) | 1 | 52 줄 · 어느 판과도 다름 | - |
| `osal/thread.h` | FRDM-IMXRT1186/firmware/rt1180-fw (2026-10-18) | 6 | 16 줄 · 다른 예전 판 | 다름 |
| `i2c.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 10 | 17 줄 · 어느 판과도 다름 | 기준에 CLI 없음 |
| `cdc.h` | stm32g4-fdcan/firmware/stm32g4-fdcan-fw (2026-12-05) | 14 | 23 줄 · 어느 판과도 다름 | 같음 |
| `reset.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 18 | 24 줄 · 어느 판과도 다름 | 기준에 CLI 없음 |
| `qspi.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 10 | 47 줄 · 어느 판과도 다름 | 기준에 CLI 없음 |
| `imu.h` | apm32e103-kit/firmware/apm32e103-kit-boot (2024-05-05) | 1 | 80 줄 · 어느 판과도 다름 | 다름 |
| `wdg.h` | oroca_boy3/emulator/sdk/common/hw/include/wdg.h (2019-11-04) | 1 | 21 줄 · 어느 판과도 다름 | 기준에 CLI 없음 |
| `gpio.h` | nu40dk-kit/firmware/11_game/nu40dk-kit-game (2026-11-20) | 14 | 4 줄 · 주류 판 | 같음 |
| `can.h` | stm32g4-fdcan/firmware/stm32g4-fdcan-fw (2026-12-06) | 11 | 1 줄 · 어느 판과도 다름 | 다름 |
| `heater.h` | 없음 (새것) | - | - | - |

## `assert_def.h`

- 기준 (최근 판 `b76a52`): `~/hdd/git/weact-h750-mini/firmware/weact-h750-boot/src/common/hw/include/assert_def.h` — 2026-08-30, 10 곳
- 주류 판 `36cc99` × 26 (최근 2023-12-18, `stm32h7-wifi/firmware/use_flash/stm32h7-wifi-fw`) — 최근 판과 2 줄 다름
- NUCLEO-C5 판 `21dab3` — 최근 판과 다름
- 그 밖의 판 (최근 셋): `21dab3` 2026-07-19 `NUCLEO-C5A3ZG/firmware/stm32c5-ai`, `e0c45f` 2026-04-11 `NUCLEO-C5A3ZG/firmware/stm32c5-fw`
- 우리: `21dab3` = 다른 예전 판

```diff
--- 예전
+++ 우리
@@ -6,7 +6,7 @@
 #endif
 
 
-#include "hw_def.h"
+#include "def.h"
 
 
 #ifdef  USE_FULL_ASSERT
```

CLI — 기준 드라이버 `~/hdd/git/weact-h750-mini/firmware/weact-h750-boot/src/hw/driver/assert.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | assert | clear · info |
| 우리 | assert | clear · info |

## `button.h`

- 기준 (최근 판 `d271b6`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/button.h` — 2026-11-21, 1 곳
- 주류 판 `dd0dc5` × 63 (최근 2026-07-19, `nuvoton-m483/firmware/m483-boot`) — 최근 판과 1 줄 다름
- NUCLEO-C5 판 `e55a2e` — 최근 판과 다름
- 그 밖의 판 (최근 셋): `e55a2e` 2026-10-09 `FRDM-IMXRT1186/firmware/rt1180-fw`, `66578a` 2026-09-20 `nu54v-dk/firmware/projects/power`, `860833` 2026-08-30 `weact-h750-mini/firmware/weact-h750-boot`
- 우리: `e55a2e` = 다른 예전 판

```diff
--- 예전
+++ 우리
@@ -13,42 +13,75 @@
 #define BUTTON_MAX_CH       HW_BUTTON_MAX_CH
 
 
+// 소비자(스레드)별 입력 스냅샷.
+//
+//   드라이버는 상태와 누적 카운터만 발행하고, 엣지는 각 소비자가 자기
+//   마지막 스냅샷과 비교해서 만든다. 그래서
+//     - 오래된 이벤트가 남아있지 않고 (엣지는 항상 "내 지난 갱신 이후")
+//     - 소비자끼리 이벤트를 뺏지 않는다.
+//
+//   버퍼는 스레드마다 하나씩 가져야 한다. 여러 스레드가 같은 버퍼를
+//   공유하면 안된다.
+//
 typedef struct
 {
+  uint32_t data;                            // 현재 눌림 비트맵
+  uint32_t pressed;                         // 이번 갱신에서 눌린 비트맵
+  uint32_t released;                        // 이번 갱신에서 떨어진 비트맵
+  uint32_t press_time[BUTTON_MAX_CH];       // 눌림 유지 시간(뗀 뒤에는 눌렸던 시간) ms
+  uint32_t release_time[BUTTON_MAX_CH];     // 떨어진 뒤 경과 시간 ms
+  uint16_t repeat[BUTTON_MAX_CH];           // 이번 갱신에서 발생한 리피트 횟수
+
+  uint16_t press_cnt[BUTTON_MAX_CH];        // 이하 내부용
+  uint16_t release_cnt[BUTTON_MAX_CH];
+  uint16_t repeat_cnt[BUTTON_MAX_CH];
+  uint32_t hold_ms[BUTTON_MAX_CH];
+  uint32_t hold_done;
   bool is_init;
-  uint8_t level;
-  uint8_t index;
+} button_input_t;
 
-  bool pressed_event[BUTTON_MAX_CH];
-  bool released_event[BUTTON_MAX_CH];
-  bool repeat_event[BUTTON_MAX_CH];
-} button_event_t;
 
 bool     buttonInit(void);
+
+// 현재 상태 조회. 어느 스레드에서 호출해도 된다.
+//
 bool     buttonGetPressed(uint8_t ch);
-uint8_t  buttonGetPressLatch(uint32_t *p_ms);    // 입력 콜백이 받은 눌림 (읽으면 지움)
-uint32_t buttonGetData(void);
+uint32_t buttonGetData(void);                     // 전체 채널의 눌림 상태 비트맵
+uint8_t  buttonGetPressedCount(void);             // 동시에 눌린 버튼 개수
+uint32_t buttonGetPressedTime(uint8_t ch);        // 눌림 유지 시간 ms
+uint32_t buttonGetReleasedTime(uint8_t ch);       // 떨어진 뒤 경과 시간 ms
 
-uint32_t buttonGetPressedTime(uint8_t ch);
-uint8_t  buttonGetPressedCount(void);
+// 누적 카운터. 증가만 하며 초기화되지 않는다. 스냅샷을 쓰지 않는 곳에서
+// 직접 delta 를 비교할 때 사용한다.
+//
+uint32_t buttonGetPressCount(uint8_t ch);
+uint32_t buttonGetRepeatCount(uint8_t ch);
 
-bool     buttonGetReleased(uint8_t ch);
-uint32_t buttonGetReleasedTime(uint8_t ch);
-
+// 오토 리피트 (메뉴 스크롤 등)
+//   detect_ms       : 누른 뒤 첫 리피트까지의 시간
+//   repeat_delay_ms : 첫 리피트 후 두번째 리피트까지의 시간
+//   repeat_ms       : 그 이후의 리피트 주기
+//
 void     buttonSetRepeatTime(uint8_t ch, uint32_t detect_ms, uint32_t repeat_delay_ms, uint32_t repeat_ms);
-uint32_t buttonGetRepeatCount(uint8_t ch);
 
 const char *buttonGetName(uint8_t ch);
 
-bool     buttonEventInit(button_event_t *p_event, uint8_t level);
-bool     buttonEventRemove(button_event_t *p_event);
-bool     buttonEventClear(button_event_t *p_event);
-bool     buttonEventGetPressed(button_event_t *p_event, uint8_t ch);
-bool     buttonEventGetReleased(button_event_t *p_event, uint8_t ch);
-uint32_t buttonEventGetRepeat(button_event_t *p_event, uint8_t ch);
 
-void     buttonSetEventISR(void (*func)(void));
+// 스냅샷 API
+//   루프마다 buttonInputUpdate() 를 한번 호출하고, 나머지 조회는 그
+//   시점의 값으로 처리한다. (엣지와 시간의 짝이 맞는다)
+//
+bool     buttonInputInit(button_input_t *p_in);
+bool     buttonInputUpdate(button_input_t *p_in);
+
+bool     buttonInputGetPressed(button_input_t *p_in, uint8_t ch);     // 눌림 엣지
+bool     buttonInputGetReleased(button_input_t *p_in, uint8_t ch);    // 뗌 엣지
+bool     buttonInputGetHold(button_input_t *p_in, uint8_t ch, uint32_t hold_ms); // 롱프레스, 누를때마다 1회
+uint32_t buttonInputGetRepeat(button_input_t *p_in, uint8_t ch);      // 리피트 발생 횟수
+bool     buttonInputGetLevel(button_input_t *p_in, uint8_t ch);       // 스냅샷 시점의 눌림 상태
+uint32_t buttonInputGetPressedTime(button_input_t *p_in, uint8_t ch);
+uint32_t buttonInputGetReleasedTime(button_input_t *p_in, uint8_t ch);
+
 
 #endif
 
@@ -58,4 +91,4 @@
 
 
 
-#endif 
\ No newline at end of file
+#endif
```

CLI — 기준 드라이버 `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/hw/driver/button.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | button | info · log · show |
| 우리 | button | event · info · show |

더한 것: event / 빠진 것: log

## `cli.h`

- 기준 (최근 판 `0f20de`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/cli.h` — 2026-11-20, 30 곳
- 주류 판 `80db85` × 51 (최근 2025-05-04, `esp32-p4-lcd/firmware/examples/esp32-p4-01-uart/main/common/hw/include/cli.h`) — 최근 판과 4 줄 다름
- NUCLEO-C5 판 `18e607` — 최근 판과 다름
- 그 밖의 판 (최근 셋): `615354` 2026-10-31 `FRDM-IMXRT1186/firmware/rt1180-fw`, `cf4ec0` 2026-10-10 `esp32-alarm-monitor/firmware/ping-pet/main/common/hw/include/cli.h`, `be9f39` 2026-09-20 `nu54v-dk/firmware/projects/power`
- 우리: `18e607` = 다른 예전 판

```diff
--- 예전
+++ 우리
@@ -8,7 +8,7 @@
 #include "hw_def.h"
 
 
-#define CLI_USE(module)       (_USE_CLI_ ## module)
+#define CLI_USE(module)       ((_USE_CLI_ ## module) && defined(_USE_HW_CLI))
 
 #ifdef _USE_HW_CLI
```

CLI — 기준 드라이버 `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/ap/modules/common/cli/cli.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 |  |  |
| 우리 | help md |  |

## `cli_gui.h`

- 기준 (최근 판 `9abaae`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/cli_gui.h` — 2026-11-20, 103 곳
- 그 밖의 판 (최근 셋): `490ca8` 2024-12-24 `master_prime/firmware/main-bd/main-fw`, `eea589` 2024-10-13 `esp32-qmk-lucky65/firmware/lucky65-fw/main/common/hw/include/cli_gui.h`
- 우리: `9abaae` = 최근 판

헤더: **같음**

## `swtimer.h`

- 기준 (최근 판 `9f67af`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/swtimer.h` — 2026-11-20, 130 곳
- 그 밖의 판 (최근 셋): `7533b9` 2026-01-17 `RA4M1-CORE/firmware/ra4m1-fw`, `f24960` 2025-11-15 `convex/firmware/convex-qmk`, `5c4fce` 2025-05-24 `baram-qmk-nrf52/firmware/baram-qmk-nrf52-fw`
- 우리: `9f67af` = 최근 판

헤더: **같음**

## `led.h`

- 기준 (최근 판 `089bb6`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/led.h` — 2026-11-20, 190 곳
- 그 밖의 판 (최근 셋): `565e1f` 2026-10-11 `FRDM-IMXRT1186/firmware/rt1180-fw`, `2fafc5` 2026-10-03 `NUCLEO-N657X0/firmware/stm32n6-boot`, `ff28a6` 2026-09-20 `nu54v-dk/firmware/projects/power`
- 우리: `089bb6` = 최근 판

헤더: **같음**

CLI — 기준 드라이버 `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/hw/driver/led.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | led | toggle |
| 우리 |  |  |

더한 것: 없음 / 빠진 것: toggle

## `fault.h`

- 기준 (최근 판 `8bf384`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/fault.h` — 2026-11-20, 184 곳
- 그 밖의 판 (최근 셋): `64e98c` 2026-10-03 `stm32h563-core/firmware/core/stm32h5-fw`, `a8f76c` 2026-08-30 `weact-h750-mini/firmware/weact-h750-boot`, `b674c3` 2023-07-15 `stm32g4-fdcan/firmware/stm32g4-fdcan-boot`
- 우리: `26652e` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -15,8 +12,8 @@
 typedef struct
 {
   uint32_t magic_number;
-  uint32_t type;
-
+  uint32_t count;           // 전원 인가 뒤 폴트 횟수 (NO_INIT 이 살아 있는 동안)
+  uint32_t uptime_ms;       // 폴트 때의 millis()
   bool     is_reg;
   uint32_t REG_R0;
   uint32_t REG_R1;
@@ -26,16 +23,18 @@
   uint32_t REG_LR;
   uint32_t REG_PC;
   uint32_t REG_PSR;
-
+  uint32_t CFSR;            // SCB 폴트 상태 (MMFSR · BFSR · UFSR)
+  uint32_t HFSR;
+  uint32_t MMFAR;
+  uint32_t BFAR;
   char     msg[32];
-
+  char     task[16];        // 폴트 때 돌던 스레드
 } fault_log_t;
 
 
 
 bool faultInit(void);
-bool faultReset(const char *p_msg, uint32_t *p_stack);
-
+bool faultReset(const char *p_msg, uint32_t *p_stack);   // 기록하고 리셋한다
+void faultRecord(const char *p_msg, uint32_t *p_stack);  // 기록만 한다
 
 #endif
 
@@ -43,4 +42,4 @@
 }
 #endif
 
-#endif 
\ No newline at end of file
+#endif
```

CLI — 기준 드라이버 `-`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | (없음) |  |
| 우리 | fault | clear · info · test |

## `flash.h`

- 기준 (최근 판 `b0b555`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/flash.h` — 2026-11-20, 189 곳
- 그 밖의 판 (최근 셋): `2aaff6` 2026-10-03 `NUCLEO-N657X0/firmware/stm32n6-boot`, `2bac3a` 2026-08-30 `weact-h750-mini/firmware/weact-h750-boot`, `95622b` 2026-08-28 `hpm5300evk/firmware/wish61-he`
- 우리: `c9f6bb` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -16,6 +16,10 @@
 bool flashWrite(uint32_t addr, uint8_t *p_data, uint32_t length);
 bool flashRead(uint32_t addr, uint8_t *p_data, uint32_t length);
 
+// 지우기 · 쓰기가 허용되는 범위인지 (실제로 쓰지 않는다). 거부 이유를 p_reason 에
+//   TinyUF2 (0x0800_0000 ~ 0x0800_7FFF), 지금 돌고 있는 이미지, 플래시 밖은 거부한다
+bool flashIsAllowed(uint32_t addr, uint32_t length, const char **p_reason);
+
 
 #endif
```

CLI — 기준 드라이버 `-`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | (없음) |  |
| 우리 | flash | allow · bench · erase · info · read · write |

## `log.h`

- 기준 (최근 판 `d3bb1d`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/log.h` — 2026-11-20, 153 곳
- NUCLEO-C5 판 `d158a7` — 최근 판과 다름
- 그 밖의 판 (최근 셋): `407855` 2026-10-18 `FRDM-IMXRT1186/firmware/rt1180-fw`, `e22206` 2026-10-10 `esp32-alarm-monitor/firmware/ping-pet/main/common/hw/include/log.h`, `d158a7` 2026-09-20 `nu54v-dk/firmware/projects/power`
- 우리: `5f5626` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -14,14 +12,18 @@
 #define LOG_CH            HW_LOG_CH
 #define LOG_BOOT_BUF_MAX  HW_LOG_BOOT_BUF_MAX
 #define LOG_LIST_BUF_MAX  HW_LOG_LIST_BUF_MAX
+#define LOG_PEND_BUF_MAX  HW_LOG_PEND_BUF_MAX
 
 
 bool logInit(void);
 void logEnable(void);
 void logDisable(void);
 bool logOpen(uint8_t ch, uint32_t baud);
+bool logIsOpen(void);
 void logBoot(uint8_t enable);
 void logPrintf(const char *fmt, ...);
+bool logUpdate(void);           // 쌓인 로그를 LOG 패킷으로 보낸다 (로그 스레드가 부른다)
+bool logWait(uint32_t timeout_ms);  // 새 로그가 들어올 때까지 기다린다
 
 #endif
```

CLI — 기준 드라이버 `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/hw/driver/log.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | log | boot · info · list |
| 우리 | log | boot · info · list |

## `uart.h`

- 기준 (최근 판 `816dbe`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/uart.h` — 2026-11-20, 24 곳
- 주류 판 `abc5df` × 85 (최근 2026-07-25, `stm32h7-gfx/firmware/stm32h7-lvgl`) — 최근 판과 2 줄 다름
- NUCLEO-C5 판 `014383` — 최근 판과 다름
- 그 밖의 판 (최근 셋): `014383` 2026-10-10 `esp32-alarm-monitor/firmware/ping-pet/main/common/hw/include/uart.h`, `993fe6` 2026-10-09 `FRDM-IMXRT1186/firmware/rt1180-fw`, `8764dd` 2026-09-20 `nu54v-dk/firmware/projects/dfu`
- 우리: `f34950` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -12,21 +12,37 @@
 #define UART_MAX_CH         HW_UART_MAX_CH
 
 
+/* 채널에 꽂을 수 있는 커스텀 드라이버 (예: cli_net 텔넷 소켓).
+   p_driver 가 설정된 채널은 HW UART 대신 이 콜백들로 입출력한다. */
+typedef struct uart_driver_t_ uart_driver_t;
+
+typedef struct uart_driver_t_
+{
+  bool     (*open)(uint32_t baud);
+  bool     (*close)(void);
+  uint32_t (*available)(void);
+  bool     (*flush)(void);
+  uint8_t  (*read)(void);
+  uint32_t (*write)(uint8_t *p_data, uint32_t length);
+} uart_driver_t;
+
+
 bool     uartInit(void);
 bool     uartDeInit(void);
 bool     uartIsInit(void);
 bool     uartOpen(uint8_t ch, uint32_t baud);
 bool     uartClose(uint8_t ch);
+bool     uartSetDriver(uint8_t ch, uart_driver_t *p_driver);
 uint32_t uartAvailable(uint8_t ch);
 bool     uartFlush(uint8_t ch);
 uint8_t  uartRead(uint8_t ch);
 uint32_t uartWrite(uint8_t ch, uint8_t *p_data, uint32_t length);
+void     uartLock(uint8_t ch);       // 한 채널을 여럿이 쓸 때 패킷이 섞이지 않게 (CDC 1 : log · cmd)
+void     uartUnLock(uint8_t ch);
 uint32_t uartPrintf(uint8_t ch, const char *fmt, ...);
 uint32_t uartGetBaud(uint8_t ch);
 uint32_t uartGetRxCnt(uint8_t ch);
 uint32_t uartGetTxCnt(uint8_t ch);
-bool     uartSuspend(uint8_t ch);
-bool     uartResume(uint8_t ch);
 
 #ifdef __cplusplus
 }
```

CLI — 기준 드라이버 `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/hw/driver/uart.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | uart | info · test |
| 우리 | uart | info · test |

## `cmd.h`

- 기준 (최근 판 `cca6bd`): `~/hdd/git/stm32g4-fdcan/firmware/stm32g4-fdcan-fw/src/common/hw/include/cmd.h` — 2026-12-05, 1 곳
- 주류 판 `6c2cd0` × 124 (최근 2026-11-20, `nu40dk-kit/firmware/11_game/nu40dk-kit-game`) — 최근 판과 4 줄 다름
- 그 밖의 판 (최근 셋): `37c567` 2026-10-18 `FRDM-IMXRT1186/firmware/rt1180-fw`, `8180a6` 2025-05-25 `stm32f407-kit/software/firm-update`, `0bd968` 2024-09-22 `pan1080-lucky65/firmware/pan1080-fw`
- 우리: `cf57de` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -8,6 +8,14 @@
 #include "hw_def.h"
 
 
+/*
+ * cmd 패킷 (43, [61](../../../../docs/61-device-protocol.md) 1절) — FRDM-IMXRT1186 cmd.h 를 가져왔다.
+ *   02 FD | TYPE | CMD u16 | ERR u16 | LEN u16 | DATA | CHECKSUM
+ * 전송 계층은 cmd_driver_t 함수 포인터로 받는다 (CDC 1 · UART, 13 3절).
+ * 보율 명령(BOOT_CMD_BAUD)은 USB CDC 라 쓰지 않아 set_baud · get_baud 를 뺐다.
+ */
+
+
 #ifdef _USE_HW_CMD
 
 
@@ -18,6 +26,7 @@
 
 
 
+// clang-format off
 typedef enum CmdType
 {
   PKT_TYPE_CMD        = 0x00,
@@ -25,9 +34,9 @@
   PKT_TYPE_EVENT      = 0x02,
   PKT_TYPE_LOG        = 0x03,
   PKT_TYPE_PING       = 0x04,
-  PKT_TYPE_CAN        = 0x05,
-  PKT_TYPE_UART       = 0x06,
+  PKT_TYPE_STREAM     = 0x07,   // CMD = 스트림 번호 (61 7절, 64)
 } CmdType_t;
+// clang-format on
 
 
 typedef struct
@@ -70,8 +79,6 @@
   cmd_driver_t *p_driver;
 
   cmd_packet_t  packet;
-  // 보내는 패킷은 따로 만든다. 받는 버퍼(packet.buffer)를 쓰면 긴 패킷을 받는 도중 보낸 패킷이 덮어쓴다.
-  uint8_t       tx_buffer[CMD_MAX_DATA_LENGTH + 10];
 } cmd_t;
```

## `rtc.h`

- 기준 (최근 판 `38da47`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/rtc.h` — 2026-11-20, 159 곳
- 그 밖의 판 (최근 셋): `1af098` 2026-10-09 `FRDM-IMXRT1186/firmware/rt1180-fw`, `56398d` 2026-10-03 `NUCLEO-N657X0/firmware/stm32n6-boot`, `a9f279` 2026-09-20 `nu54v-dk/firmware/projects/dfu`
- 우리: `4ad00c` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -1,5 +1,5 @@
-#ifndef INCLUDE_RTC_H_
-#define INCLUDE_RTC_H_
+#ifndef RTC_H_
+#define RTC_H_
 
 #ifdef __cplusplus
 extern "C" {
@@ -11,6 +10,9 @@
 
 #ifdef _USE_HW_RTC
 
+#define RTC_REG_MAX         32
+
+
 typedef struct
 {
   uint8_t hours;
@@ -20,10 +22,10 @@
 
 typedef struct
 {
-  uint8_t year;
+  uint8_t year;           // 2000 + year
   uint8_t month;
   uint8_t day;
-  uint8_t week;
+  uint8_t week;           // 1(월) ~ 7(일)
 } rtc_date_t;
 
 typedef struct
@@ -34,14 +36,16 @@
 
 
 bool rtcInit(void);
+bool rtcSetReg(uint32_t index, uint32_t data);
+bool rtcGetReg(uint32_t index, uint32_t *p_data);
+
+#ifdef HW_RTC_CALENDAR
 bool rtcGetInfo(rtc_info_t *rtc_info);
 bool rtcGetTime(rtc_time_t *rtc_time);
 bool rtcGetDate(rtc_date_t *rtc_date);
 bool rtcSetTime(rtc_time_t *rtc_time);
 bool rtcSetDate(rtc_date_t *rtc_date);
-
-bool rtcSetReg(uint32_t index, uint32_t data);
-bool rtcGetReg(uint32_t index, uint32_t *p_data);
+#endif
 
 #endif
 
@@ -49,4 +53,4 @@
 }
 #endif
 
-#endif 
\ No newline at end of file
+#endif
```

CLI — 기준 드라이버 `-`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | (없음) |  |
| 우리 | rtc | get · info · set |

## `hw_info.h`

- 기준 (최근 판 `66a30e`): `~/hdd/git/FRDM-IMXRT1186/firmware/rt1180-fw/src/common/hw/include/hw_info.h` — 2026-10-11, 1 곳
- 우리: `40783b` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -9,8 +9,7 @@
 
 #ifdef _USE_HW_INFO
 
-
-bool hwInfoInit(void);
+bool hwInfoInit(void);      // CLI: hwinfo · handoff · clock · ram
 
 #endif
```

CLI — 기준 드라이버 `~/hdd/git/FRDM-IMXRT1186/firmware/rt1180-fw/src/cpu/cm33/hw/driver/hw_info.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | hwinfo | boot · clock |
| 우리 | hwinfo | clock · handoff · info · ram · swtimer |

더한 것: handoff · info · ram · swtimer / 빠진 것: boot

## `boot_cmd.h`

- 기준 (최근 판 `a668a2`): `~/hdd/git/FRDM-IMXRT1186/firmware/rt1180-fw/src/common/hw/include/boot_cmd.h` — 2026-10-31, 1 곳
- 우리: `41cf3a` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -9,57 +9,62 @@
 
 
 /*
- * 부트로더 cmd 셋 (docs/43). 부트로더(rt1180-boot)와 앱(rt1180-fw) 이 같은 정의를 쓴다.
- * 명령 코드 · 응답 구조는 NUCLEO-N657X0 (weact-h750) 과 같아 download.py 를 그대로 쓴다.
- * 대상(target) 3 = CM7 슬롯은 이 보드에서 더했다.
+ * 부트 · 업데이트 cmd 셋 (43, 61 3절). 부트로더(stm32c5-boot)와 앱(stm32c5-fw)이 같은 정의를 쓴다.
+ * 두 프로젝트에 같은 파일을 둔다 (독립 프로젝트, 41). 고치면 둘 다 고친다.
+ * 명령 번호 · 응답 구조는 FRDM-IMXRT1186 boot_cmd.h 와 같다 — tools/cmdproto.py 를 거의 그대로 쓴다.
+ *
+ *   명령          부트로더                                  앱
+ *   INFO          mode BOOT                                 mode APP
+ *   VERSION       내장 플래시의 앱 판정 · TAG · firm_ver_t   같다
+ *   FW_BEGIN~END  내장 플래시 앱 영역에 쓴다 (대상 FW 만)   (46 에서 외부 플래시 슬롯)
+ *   FW_UPDATE     앱으로 점프                               부팅 요청을 남기고 리셋 → 부트로더에 머문다
+ *   FW_JUMP       앱으로 점프                               —
+ *   RESET         리셋                                      리셋
  */
 #define BOOT_CMD_INFO             0x0000
 #define BOOT_CMD_VERSION          0x0001
-#define BOOT_CMD_FW_BEGIN         0x0002    // [size:4] [target:1] [offset:4 (DATA)]
+#define BOOT_CMD_FW_BEGIN         0x0002    // [size:4] [target:1]
 #define BOOT_CMD_FW_ERASE         0x0003
-#define BOOT_CMD_FW_WRITE         0x0004    // [offset:4] [data]
+#define BOOT_CMD_FW_WRITE         0x0004    // [offset:4] [data]   offset 은 16 바이트 단위
 #define BOOT_CMD_FW_READ          0x0005    // [offset:4] [len:4] [target:1]
 #define BOOT_CMD_FW_END           0x0006    // -> [size:4] [crc:4]
 #define BOOT_CMD_FW_VERIFY        0x0007
 #define BOOT_CMD_FW_UPDATE        0x0008
 #define BOOT_CMD_FW_JUMP          0x0009
-#define BOOT_CMD_BAUD             0x0020    // [baud:4] -> 응답 뒤 보율을 바꾼다 (UART)
+#define BOOT_CMD_BAUD             0x0020    // USB CDC 라 쓰지 않는다 (WRONG_CMD)
 #define BOOT_CMD_RESET            0x0021
 
-#define BOOT_TARGET_FW            0
-#define BOOT_TARGET_BOOT          1
-#define BOOT_TARGET_DATA          2
-#define BOOT_TARGET_CM7           3
+#define BOOT_TARGET_FW            0         // 앱 (TAG 는 부트로더가 FW_END 에서 쓴다)
+#define BOOT_TARGET_BOOT          1         // 읽기만. 부트로더는 UF2 로만 고친다 (40 1절)
+#define BOOT_TARGET_DATA          2         // 없음 (46 에서 외부 플래시)
 
-#define BOOT_CMD_VER              2         // 1 : N657X0 확장, 2 : + CM7 슬롯
+#define BOOT_CMD_VER              1
 
 
 /*
- * INFO 응답. 앞 104 바이트는 weact 와 같다. cmd_ver 부터가 확장이다.
+ * INFO 응답. 앞 104 바이트는 FRDM · weact 와 같다. cmd_ver 부터가 확장이다.
  */
 typedef struct
 {
   uint32_t magic;
   uint32_t mode;              // HW_DEV_MODE_BOOT / HW_DEV_MODE_APP
-  uint32_t boot_addr;         // 부트 슬롯
+  uint32_t boot_addr;         // 부트로더
   uint32_t boot_size;
-  uint32_t firm_addr;         // TAG 시작
-  uint32_t firm_vec_addr;     // 앱 벡터 시작
-  uint32_t firm_size;
+  uint32_t firm_addr;         // TAG 시작 (0x0801_8000)
+  uint32_t firm_vec_addr;     // 앱 벡터 시작 (0x0801_A000)
+  uint32_t firm_size;         // TAG + 앱 영역
   uint32_t tag_size;
-  uint32_t max_fw_size;
-  uint32_t family_id;
+  uint32_t max_fw_size;       // 앱 최대
+  uint32_t family_id;         // UF2 family (0x00C5C5C5)
   char     name[32];
   char     version[32];
 
   uint32_t cmd_ver;           // 여기부터 확장
-  uint32_t boot2_addr;        // 두 번째 부트 슬롯 (이 보드는 없다 : 0)
-  uint32_t data_addr;
+  uint32_t boot2_addr;        // 없음 : 0
+  uint32_t data_addr;         // 없음 : 0
   uint32_t data_size;
-  uint32_t baud;              // 지금 보율
-
-  uint32_t cm7_addr;          // cmd_ver 2
-  uint32_t cm7_size;
+  uint32_t baud;              // USB CDC : 0
 } __attribute__((packed)) boot_info_t;
 
 typedef struct
```

## `osal/thread.h`

- 기준 (최근 판 `c917a7`): `~/hdd/git/FRDM-IMXRT1186/firmware/rt1180-fw/src/common/hw/include/osal/thread.h` — 2026-10-18, 2 곳
- 주류 판 `7f6475` × 18 (최근 2026-08-30, `weact-h750-mini/firmware/weact-h750-boot`) — 최근 판과 16 줄 다름
- NUCLEO-C5 판 `2dfaa8` — 최근 판과 다름
- 그 밖의 판 (최근 셋): `b3e50c` 2026-08-09 `NU87-TinyDK/firmware/nu87-fw`, `3f5ad9` 2026-07-25 `stm32h7-gfx/firmware/stm32h7-lvgl`, `2dfaa8` 2026-07-19 `NUCLEO-C5A3ZG/firmware/stm32c5-ai`
- 우리: `2dfaa8` = 다른 예전 판

```diff
--- 예전
+++ 우리
@@ -14,25 +15,10 @@
 
 typedef int16_t thread_id_t;
 
-typedef void (*thread_func_t)(void *arg);
 
 
 bool threadInit(void);
-
-//-- 스레드를 등록만 해 둔다. 실제 생성은 threadBegin() 에서 한다.
-//   hwInit() 단계에서 드라이버들이 자기 스레드를 등록할 수 있게 하려는 것이다.
-//
-thread_id_t threadCreate(const char   *name,
-                         thread_func_t func,
-                         void         *arg,
-                         uint32_t      priority,
-                         uint32_t      stack_bytes);
-
-//-- 등록된 스레드를 전부 만들고 스케줄러를 시작한다. 돌아오지 않는다.
-//
+bool threadCreate(const char *name, void (*func)(void const *arg), void *arg, osPriority_t priority, uint32_t stack_bytes);
 bool threadBegin(void);
-
-uint32_t threadGetCount(void);
 
 #endif
```

CLI — 기준 드라이버 `~/hdd/git/FRDM-IMXRT1186/firmware/rt1180-fw/src/cpu/cm33/hw/driver/osal/thread.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | thread | cpu · info |
| 우리 | thread | info · task |

더한 것: task / 빠진 것: cpu

## `i2c.h`

- 기준 (최근 판 `78f041`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/i2c.h` — 2026-11-20, 178 곳
- 그 밖의 판 (최근 셋): `48e093` 2025-05-04 `esp32-p4-lcd/firmware/examples/esp32-p4-01-uart/main/common/hw/include/i2c.h`, `14e379` 2025-04-16 `baram-hola-mini/firmware/hola-mini`, `e4014d` 2024-12-24 `master_prime/firmware/main-bd/main-fw`
- 우리: `e7c2ba` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -16,26 +16,15 @@
 bool i2cIsInit(void);
 bool i2cBegin(uint8_t ch, uint32_t freq_khz);
 bool i2cIsBegin(uint8_t ch);
-void i2cReset(uint8_t ch);
-bool i2cIsDeviceReady(uint8_t ch, uint8_t dev_addr);
+void     i2cReset(uint8_t ch); // 버스 풀기: SCL 9 번 + STOP (장치가 SDA 를 잡고 있을 때)
 bool     i2cRecovery(uint8_t ch);
+bool     i2cIsDeviceReady(uint8_t ch, uint8_t dev_addr);
 bool i2cReadByte (uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t timeout);
 bool i2cReadBytes(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t length, uint32_t timeout);
-bool i2cReadA16Bytes(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t length, uint32_t timeout);
-
 bool i2cWriteByte (uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t data, uint32_t timeout);
 bool i2cWriteBytes(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t length, uint32_t timeout);
-bool i2cWriteA16Bytes(uint8_t ch, uint16_t dev_addr, uint16_t reg_addr, uint8_t *p_data, uint32_t length, uint32_t timeout);
-
-bool i2cReadData(uint8_t ch, uint16_t dev_addr, uint8_t *p_data, uint32_t length, uint32_t timeout);
-bool i2cWriteData(uint8_t ch, uint16_t dev_addr, uint8_t *p_data, uint32_t length, uint32_t timeout);
-
-
-void     i2cSetTimeout(uint8_t ch, uint32_t timeout);
-uint32_t i2cGetTimeout(uint8_t ch);
-
-void     i2cClearErrCount(uint8_t ch);
 uint32_t i2cGetErrCount(uint8_t ch);
+void     i2cClearErrCount(uint8_t ch);
 
 
 #endif
```

CLI — 기준 드라이버 `-`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | (없음) |  |
| 우리 | i2c | begin · info · read · recovery · scan · write |

## `cdc.h`

- 기준 (최근 판 `6b3709`): `~/hdd/git/stm32g4-fdcan/firmware/stm32g4-fdcan-fw/src/common/hw/include/cdc.h` — 2026-12-05, 1 곳
- 주류 판 `1c0d96` × 171 (최근 2026-08-30, `weact-h750-mini/firmware/weact-h750-boot`) — 최근 판과 1 줄 다름
- NUCLEO-C5 판 `f82701` — 최근 판과 다름
- 그 밖의 판 (최근 셋): `c4d2d8` 2026-11-20 `nu40dk-kit/firmware/11_game/nu40dk-kit-game`, `7464dc` 2026-10-10 `esp32-alarm-monitor/firmware/ping-pet/main/common/hw/include/cdc.h`, `f76034` 2026-08-28 `hpm5300evk/firmware/wish61-he`
- 우리: `ddfe4e` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -11,17 +9,23 @@
 
 #ifdef _USE_HW_CDC
 
+#define CDC_MAX_CH    HW_CDC_MAX_CH
 
 
+/*
+ * USB 컴포짓 CDC 채널 (TinyUSB itf 번호와 같다)
+ *   0 = CLI, 1 = DATA (로그 · 패킷)
+ * 각 채널은 uart 가상 채널로도 꽂힌다 (cdcInit 이 uartSetDriver 를 부른다).
+ */
 bool     cdcInit(void);
 bool     cdcIsInit(void);
-bool     cdcIsConnect(void);
-uint32_t cdcAvailable(void);
-uint8_t  cdcRead(void);
-uint32_t cdcWrite(uint8_t *p_data, uint32_t length);
-uint32_t cdcGetBaud(void);
-uint32_t cdcTxFree(void);
-uint8_t  cdcGetType(void);
+bool     cdcIsConnect(uint8_t ch);       // 호스트가 포트를 열었나 (DTR)
+uint32_t cdcAvailable(uint8_t ch);
+uint8_t  cdcRead(uint8_t ch);
+uint32_t cdcReadBuf(uint8_t ch, uint8_t *p_data, uint32_t length);
+uint32_t cdcWrite(uint8_t ch, uint8_t *p_data, uint32_t length);
+uint32_t cdcGetBaud(uint8_t ch);
+uint32_t cdcGetOpenCount(uint8_t ch);     // DTR 이 켜진 횟수 (다시 열림 감지)
 
 #endif
 
@@ -30,5 +33,4 @@
 }
 #endif
 
-
-#endif /* SRC_COMMON_HW_INCLUDE_CDC_H_ */
+#endif
```

CLI — 기준 드라이버 `~/hdd/git/stm32g4-fdcan/firmware/stm32g4-fdcan-fw/src/hw/driver/cdc.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 |  |  |
| 우리 |  |  |

## `reset.h`

- 기준 (최근 판 `4d628a`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/reset.h` — 2026-11-20, 182 곳
- 그 밖의 판 (최근 셋): `d93f3d` 2026-10-09 `FRDM-IMXRT1186/firmware/rt1180-fw`, `fcb7e5` 2026-10-03 `NUCLEO-N657X0/firmware/stm32n6-boot`, `c7ca11` 2026-09-20 `nu54v-dk/firmware/projects/power`
- 우리: `ca24bc` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -11,13 +9,14 @@
 
 #ifdef _USE_HW_RESET
 
-
-#define RESET_BIT_POWER       0
-#define RESET_BIT_PIN         1
-#define RESET_BIT_WDG         2
-#define RESET_BIT_SOFT        3
+#define RESET_BIT_POWER       0     // 백업 도메인이 새로 켜졌다 (전원 인가)
+#define RESET_BIT_PIN         1     // 외부 리셋 (리셋 버튼 등) — 워치독과는 구별하지 못한다
+#define RESET_BIT_WDG         2     // RSR 이 남아 있을 때만 (TinyUF2 가 지운다)
+#define RESET_BIT_SOFT        3     // 우리가 resetToReset() 으로
 #define RESET_BIT_ETC         4
-#define RESET_BIT_MAX         5
+#define RESET_BIT_FAULT       5     // 폴트 · 치명 오류 뒤 우리가 리셋했다
+#define RESET_BIT_JUMP        6     // 리셋이 아니라 부트로더에 머물다 점프해 왔다 (boot jump · FW_JUMP, 44)
+#define RESET_BIT_MAX         7
 
 #define MODE_BIT_BOOT         0
 #define MODE_BIT_UPDATE       1
@@ -28,12 +26,21 @@
 bool     resetInit(void);
 void     resetLog(void);
 void     resetToBoot(void);
+void     resetToUpdate(void);
 void resetToReset(void);
-
+void     resetToUf2(void);                    // TinyUF2 드라이브(XIAOC5BOOT)로 (44)
+void     resetToResetBy(uint32_t reset_bit);  // 다음 부팅에 원인으로 남기고 리셋
+void     resetMarkReason(uint32_t reset_bit); // 원인만 남긴다 (리셋은 부르는 쪽이)
 uint32_t resetGetBits(void);
 void     resetSetBits(uint32_t data);
 void     resetSetBootMode(uint32_t data);
 uint32_t resetGetBootMode(void);
+uint32_t resetGetCount(void);   // 전원 인가 뒤 부팅 횟수
+uint32_t resetGetBootTry(void); // 확인 전 앱으로 점프한 횟수 (47)
+void     resetSetBootTry(uint32_t count);
+uint32_t resetGetFaultCount(void); // 확인 뒤 폴트로 거푸 리셋된 횟수
+void     resetIncFaultCount(void);
+void     resetConfirmBoot(void); // 둘 다 0 으로 — 앱이 정상으로 떴다
 
 #endif
```

CLI — 기준 드라이버 `-`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | (없음) |  |
| 우리 | reset | bkp · boot · info · reset · uf2 |

## `qspi.h`

- 기준 (최근 판 `995641`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/qspi.h` — 2026-11-20, 70 곳
- 그 밖의 판 (최근 셋): `91ab15` 2026-10-18 `FRDM-IMXRT1186/firmware/rt1180-fw`, `7b04f4` 2026-08-30 `weact-h750-mini/firmware/weact-h750-boot`, `260a29` 2026-07-25 `stm32h7-gfx/firmware/stm32h7-lvgl`
- 우리: `936359` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -10,40 +10,46 @@
 
 #ifdef _USE_HW_QSPI
 
-typedef struct {
- uint32_t FlashSize;          /*!< Size of the flash */
- uint32_t EraseSectorSize;    /*!< Size of sectors for the erase operation */
- uint32_t EraseSectorsNumber; /*!< Number of sectors for the erase operation */
- uint32_t ProgPageSize;       /*!< Size of pages for the program operation */
- uint32_t ProgPagesNumber;    /*!< Number of pages for the program operation */
 
- uint8_t  device_id[20];
+#define QSPI_FLASH_SIZE         (16U * 1024U * 1024U)
+#define QSPI_PAGE_SIZE          256U
+#define QSPI_SECTOR_SIZE        (4U * 1024U)
+#define QSPI_BLOCK_SIZE         (64U * 1024U)
+#define QSPI_MMAP_ADDR          0x90000000U     // 메모리 맵 모드에서 읽히는 주소
+
+
+typedef struct
+{
+  uint8_t  jedec_id[3];   // 제조사, 메모리 종류, 용량
+  uint8_t  sr[3];         // 상태 레지스터 1 · 2 · 3
+  bool     quad;          // QE = 1 이라 4 선으로 읽고 쓴다
+  uint32_t clk_hz;        // CLK 핀 주파수
 } qspi_info_t;
 
 
 bool qspiInit(void);
 bool qspiIsInit(void);
-bool qspiReset(void);
+bool qspiGetInfo(qspi_info_t *p_info);
 
+// addr 은 플래시 안의 오프셋 (0 ~ 16 MB)
 bool qspiRead(uint32_t addr, uint8_t *p_data, uint32_t length);
-bool qspiWrite(uint32_t addr, uint8_t *p_data, uint32_t length);
-bool qspiErase(uint32_t addr, uint32_t length);
-bool qspiEraseBlock(uint32_t block_addr);
-bool qspiEraseSector(uint32_t sector_addr);
-bool qspiEraseChip(void);
-bool qspiGetStatus(void);
-bool qspiGetInfo(qspi_info_t* p_info);
-bool qspiEnableMemoryMappedMode(void);
-bool qspiGetXipMode(void);
-bool qspiSetXipMode(bool enable);
+bool qspiWrite(uint32_t addr, const uint8_t *p_data, uint32_t length);   // 지운 곳에만. 페이지 경계를 나눠 쓴다
+bool qspiErase(uint32_t addr, uint32_t length);                          // 4 KB 단위. 64 KB 정렬 부분은 블록 지우기
+bool qspiEraseBlock(uint32_t block_addr);                                // 64 KB 하나. block_addr 이 든 블록
+bool qspiEraseSector(uint32_t sector_addr);                              // 4 KB 하나. sector_addr 이 든 섹터
 
-uint32_t qspiGetAddr(void);
-uint32_t qspiGetLength(void);
+bool qspiEnableMemoryMapped(bool enable);   // 켜면 0x9000_0000 에서 읽힌다. 켠 동안 다른 명령은 거부
+bool qspiIsMemoryMapped(void);
 
+uint32_t qspiGetAddr(void);     // 메모리 맵 주소 (QSPI_MMAP_ADDR)
+uint32_t qspiGetLength(void);   // 플래시 크기 (QSPI_FLASH_SIZE)
+
+
 #endif
 
 #ifdef __cplusplus
 }
 #endif
 
-#endif 
\ No newline at end of file
+#endif
```

CLI — 기준 드라이버 `-`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | (없음) |  |
| 우리 | qspi qspi | bench · blank · clk · erase · info · init · quad · read · sfdp · write |

## `imu.h`

- 기준 (최근 판 `ca7781`): `~/hdd/git/apm32e103-kit/firmware/apm32e103-kit-boot/src/common/hw/include/imu.h` — 2024-05-05, 6 곳
- 우리: `269a5c` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -12,35 +9,85 @@
 
 #ifdef _USE_HW_IMU
 
-#include "bsp.h"
 
+typedef struct
+{
+  uint32_t time_us; // 읽은 시각 (micros)
+  uint32_t drdy_us; // 마지막 INT1 데이터 준비 시각 (micros, 인터럽트에서) — 표본이 만들어진 때에 가깝다
+  int16_t  acc[3];  // x y z, × acc_scale = g
+  int16_t  gyro[3]; // x y z, × gyro_scale = dps
+  int16_t  temp;    // × temp_scale + temp_offset = °C
+} imu_raw_t;
 
+// FIFO 표본 하나 — 칩 FIFO 패턴 순서 그대로 (자이로 먼저)
 typedef struct
 {
-  float quat[4];
+  int16_t gyro[3];
+  int16_t acc[3];
+} imu_sample_t;
 
-  float ax, ay, az;
-  float gx, gy, gz;
+typedef struct
+{
+  uint16_t count;   // 읽은 표본 수
+  uint16_t level;   // 읽기 전 FIFO 안 표본 수. count 보다 크면 아직 남았다
+  bool     overrun; // 넘쳐 FIFO 를 비웠다 — 표본이 빠졌다
+  int16_t  temp;    // 읽을 때의 온도 하나 (FIFO 에 넣지 않는다)
+  uint32_t int_us;  // 마지막 INT1 시각 (micros) — FIFO 수위가 워터마크에 닿은 때
+  uint32_t int_cnt; // INT1 수. 바뀌었으면 int_us 가 새 값이다
+} imu_fifo_t;
 
-  float pitch, roll, yaw;
-  float a_res;
-  float g_res;
+typedef struct
+{
+  uint16_t odr_hz;
+  uint16_t acc_fs;      // ± g
+  uint16_t gyro_fs;     // ± dps
+  float    acc_scale;   // g / LSB
+  float    gyro_scale;  // dps / LSB
+  float    temp_scale;  // °C / LSB
+  float    temp_offset; // °C
+} imu_config_t;
 
-  int16_t a_raw[3];
-  int16_t g_raw[3];
-} imu_info_t;
+// IMU 칩 드라이버 — lcd_driver_t 와 같은 모양. 칩 파일의 xxxInitDriver() 가 채운다.
+// 기본 ODR · 범위는 칩의 init 이 정하고, 받을 수 있는 값도 칩이 정한다
+//
+// clang-format off
+typedef struct imu_driver_t_
+{
+  const char *p_name;
 
+  bool  (*init)(void);
+  bool  (*getId)(uint8_t *p_id);
+  bool  (*setOdr)(uint16_t odr_hz);
+  bool  (*setAccRange)(uint16_t fs_g);
+  bool  (*setGyroRange)(uint16_t fs_dps);
+  bool  (*getConfig)(imu_config_t *p_config); // 지금 설정 · 배율을 일반 단위(Hz · g · dps · °C)로
+  bool  (*read)(int16_t *p_temp, int16_t *p_gyro, int16_t *p_acc);
+  bool  (*setCallBack)(void (*p_func)(void)); // INT1 때 부른다 (인터럽트 문맥)
+  bool  (*setFifo)(uint16_t watermark);      // 0: FIFO 끔, INT1 = 데이터 준비. N: 표본 N 개 쌓이면 INT1
+  bool  (*readFifo)(imu_sample_t *p_buf, uint16_t max, uint16_t *p_count, uint16_t *p_level, bool *p_overrun);
+  bool  (*readTemp)(int16_t *p_temp);
+} imu_driver_t;
+// clang-format on
+
+
 bool imuInit(void);
 bool imuIsInit(void);
-bool imuBegin(void);
-bool imuUpdate(void);
-bool imuGetInfo(imu_info_t *p_info);
+bool     imuRead(imu_raw_t *p_raw);
+bool     imuSetOdr(uint16_t odr_hz); // 칩이 고를 수 있는 값 중 odr_hz 이상인 가장 가까운 값. 실제 값은 imuGetConfig
+bool     imuSetAccRange(uint16_t fs_g);
+bool     imuSetGyroRange(uint16_t fs_dps);
+void     imuGetConfig(imu_config_t *p_config);
+uint32_t imuGetIntCount(void);                 // INT1 데이터 준비 펄스 수
+bool     imuSetCallBack(void (*p_func)(void)); // INT1 때 부른다 (인터럽트 문맥, 64)
+bool     imuSetFifo(uint16_t watermark);       // 0 = 끔 (INT1 = 데이터 준비). N = 표본 N 개마다 INT1 (64-3)
+uint16_t imuGetFifo(void);
+bool     imuReadFifo(imu_sample_t *p_buf, uint16_t max, imu_fifo_t *p_fifo);
 
 
-#ifdef __cplusplus
-}
 #endif
 
+#ifdef __cplusplus
+}
 #endif
 
 #endif
```

CLI — 기준 드라이버 `~/hdd/git/apm32e103-kit/firmware/apm32e103-kit-boot/src/hw/driver/imu.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | imu | acc · gyro · info · show |
| 우리 | imu | acc · dump · fifo · gyro · info · noise · odr · rate · read · show |

더한 것: dump · fifo · noise · odr · rate · read / 빠진 것: 없음

## `wdg.h`

- 기준 (최근 판 `674731`): `~/hdd/git/oroca_boy3/emulator/sdk/common/hw/include/wdg.h` — 2019-11-04, 3 곳
- 우리: `e6a7da` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -1,14 +1,6 @@
-/*
- * wdg.h
- *
- *  Created on: 2019. 3. 19.
- *      Author: HanCheol Cho
- */
+#ifndef WDG_H_
+#define WDG_H_
 
-#ifndef SRC_COMMON_HW_INCLUDE_WDG_H_
-#define SRC_COMMON_HW_INCLUDE_WDG_H_
-
-
 #ifdef __cplusplus
 extern "C" {
 #endif
@@ -19,10 +10,10 @@
 #ifdef _USE_HW_WDG
 
 
-void wdgInit(void);
-bool wdgStart(uint32_t reload_time_ms);
+bool wdgInit(void);
+bool wdgBegin(uint32_t time_ms); // IWDG 시작. 1 ms 단위, 최대 4095 ms. 한 번 켜면 시스템 리셋 전에는 끌 수 없다
 bool wdgRefresh(void);
-bool wdgGetReset(void);
+bool wdgIsBegin(void);
 
 
 #endif
@@ -30,5 +22,4 @@
 }
 #endif
 
-
-#endif /* SRC_COMMON_HW_INCLUDE_WDG_H_ */
+#endif
```

CLI — 기준 드라이버 `-`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | (없음) |  |
| 우리 | wdg | info · test |

## `gpio.h`

- 기준 (최근 판 `bc75fd`): `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/common/hw/include/gpio.h` — 2026-11-20, 61 곳
- 주류 판 `ca8ff5` × 99 (최근 2026-08-30, `weact-h750-mini/firmware/weact-h750-boot`) — 최근 판과 4 줄 다름
- 그 밖의 판 (최근 셋): `33699f` 2025-05-24 `baram-qmk-nrf52/firmware/baram-qmk-nrf52-fw`, `087bc6` 2025-05-04 `esp32-p4-lcd/firmware/examples/esp32-p4-01-uart/main/common/hw/include/gpio.h`, `0b27ab` 2025-03-30 `master_prime/firmware/rmc_bootloader/firmware/hg-h7s-som-boot`
- 우리: `ca8ff5` = 주류 판

```diff
--- 예전
+++ 우리
@@ -16,8 +16,8 @@
 
 bool gpioInit(void);
 bool gpioPinMode(uint8_t ch, uint8_t mode);
-void gpioPinWrite(uint8_t ch, uint8_t value);
-uint8_t gpioPinRead(uint8_t ch);
+void gpioPinWrite(uint8_t ch, bool value);
+bool gpioPinRead(uint8_t ch);
 void gpioPinToggle(uint8_t ch);
```

CLI — 기준 드라이버 `~/hdd/git/nu40dk-kit/firmware/11_game/nu40dk-kit-game/src/hw/driver/gpio.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | gpio | info · read · show · write |
| 우리 | gpio | info · read · show · write |

## `can.h`

- 기준 (최근 판 `c581b0`): `~/hdd/git/stm32g4-fdcan/firmware/stm32g4-fdcan-fw/src/common/hw/include/can.h` — 2026-12-06, 1 곳
- 주류 판 `bd1c4b` × 46 (최근 2024-09-22, `pan1080-lucky65/firmware/pan1080-fw`) — 최근 판과 70 줄 다름
- 그 밖의 판 (최근 셋): `7c849b` 2025-04-16 `baram-hola-mini/firmware/hola-mini`, `23e050` 2024-12-24 `master_prime/firmware/main-bd/main-fw`, `9581f2` 2024-08-23 `master_prime/firmware/rmc-gfx-r2/Appli/App/common/hw/include/can.h`
- 우리: `193461` = 어느 판과도 다름

```diff
--- 예전
+++ 우리
@@ -32,6 +32,7 @@
   CAN_NORMAL,
   CAN_MONITOR,
   CAN_LOOPBACK,
+  CAN_LOOPBACK_EXT,
 } CanMode_t;
 
 typedef enum
```

CLI — 기준 드라이버 `~/hdd/git/stm32g4-fdcan/firmware/stm32g4-fdcan-fw/src/hw/driver/can.c`

| | 명령 | 하위 명령 |
|---|---|---|
| 기준 | can | info · open · read_test · send_test |
| 우리 | can | info · open · read_test · send_test · test |

더한 것: test / 빠진 것: 없음

## 따로 볼 것

- `usb/usb.h` 는 `hw/driver/usb/` 안이라 이 표에 없다. `imu/lsm6ds3tr*.h` 는 예전 프로젝트에 없다
- 모듈 (`ap/modules`) 은 따로 — `module.h` 는 FRDM 판, `common/event` 는 우리에게 없다
