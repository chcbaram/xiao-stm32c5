# XIAO STM32C5 펌웨어 문서

Seeed Studio XIAO STM32C5(STM32C5A3CG, Cortex-M33 144 MHz, 플래시 1 MB, SRAM 256 KB)의 브링업 기록. **디버거를 쓰지 않는다.** 보드의 TinyUF2 는 그대로 두고, 그 뒤에 우리 부트로더를 올려 업데이트 구조를 만든다. 그다음 그 구조 위에서 펌웨어를 쌓는다. 제조사 IDE · 도구 없이 gcc + CMake + Ninja + Python 만 쓴다.

## 현재 상태 (2026-12-13)

| | |
|---|---|
| 보드 | XIAO STM32C5 (회로도 v1.0) · MCU `STM32C5A3CGU6` (UFQFPN48) · USB-C 는 MCU 의 USB FS(PA11/PA12)에 바로 붙어 있다 |
| 디버거 | 없음. SWD 는 테스트 패드(TP1 SWCLK · TP11 SWDIO)로만 나와 있다 ([01](01-board.md)) |
| 부팅 | ROM → **TinyUF2** `0x0800_0000` (32 KB, 공장 기록) → 우리 부트로더 `0x0800_8000` → TAG `0x0801_8000` 확인 → 앱 `0x0801_A000` ([03](03-boot-chain.md) · [42](42-app-jump.md)) |
| 펌웨어 | `stm32c5-fw` — `0x0801_A000`, TAG 와 함께 UF2 로 올린다 (42). LED (20), HSE · LSE (21), FreeRTOS (26), **USB 컴포짓 CDC × 2 — CDC 0 CLI · CDC 1 로그** (22), 버튼 · swtimer (23), **리셋 원인 · 폴트 기록** (24), **내장 플래시** (25), **외부 QSPI 플래시 16 MB** (30, 2026-12-12), **I2C · IMU LSM6DS3TR-C — raw 가속도 · 자이로 · 온도, INT1 로 ODR 확인** (31, 2026-12-13), **IMU 칩 FIFO + I2C DMA — 스트림 CPU 1 %, 1660 Hz 까지** (64-3, 2026-12-13, 빌드 옵션 `HW_IMU_FIFO` · `HW_I2C_DMA`). **부트로더 `stm32c5-boot`** (B261213R17, 52 KB, RTOS 없음, 앱과 독립된 프로젝트)가 `0x0800_8000` 에서 TAG 를 검사해 **앱(`0x0801_A000`)으로 점프**한다. 앱 `reset boot` 로 부트로더에 머문다 (41 · 42). **앱은 USB 로 바로 올린다**: `download.py` 가 앱 → `FW_UPDATE` → 부트로더로 보내 1.6 초에 쓴다 (43). **리셋 버튼이 필요 없다**: `reset uf2` · 1200 bps 터치로 TinyUF2 드라이브, `flash-uf2` 는 스스로 터치 (44). **주 경로**: 앱이 외부 플래시 슬롯에 받고 `MODE_BIT_UPDATE` 리셋 뒤 부트로더가 옮긴다 — `download.py` 의 기본 (46, 2026-12-12, h5 슬롯 방식으로 다시 만듦). **새 앱은 USB 가 붙고 10 s 살면 슬롯에 확인 표시, 확인 전 리셋이 3 번을 넘으면 오래된 슬롯으로 되돌리고, 확인된 앱의 폴트 3 번은 부트로더에 머문다. 앱은 워치독(IWDG 4 s)을 켠다** (47, 2026-12-13). 이제 디버거 대신 CLI(`hwinfo` [`info` · `handoff` · `clock` · `ram` · `swtimer`] · `thread` · `module` · `usb` · `uart` · `log` · `md` · `button` · `reset` · `fault` · `flash` · `qspi` · `rtc` · `boot` · `wdg` · `assert` · `i2c` · `imu` · `lsm6ds3tr` · `heater` · `gpio` · `can` · `canbus` · `dev`)로 본다. **CAN-FD** FDCAN2 + TCAN3403 (32), 이름 붙은 GPIO (`gpio`, 32) |
| 시험 GUI | `software/baram-xiao-c5` (Rust · egui) — 보드를 일련번호로 찾아 DATA(CDC 1)에 붙고 INFO · VERSION · 로그를 본다 (62). **CLI(CDC 0)도 GUI 안의 터미널로 — baram-term 없이** (69). 장치 모듈 목록 (63). **IMU 7 채널 스트림 그래프, 208 Hz** (64-1). **IMU 3D 자세 상자 · 모듈 탭** (64-2). 펌웨어 FIFO · DMA 로 1660 Hz 스트림까지 (64-3). **보드 파라미터 칸 — IMU ODR · 범위를 GUI 에서** (65-1). **CAN-FD 탭 — 열기 · 상태 · 트레이스 · 주기 송신 · CSV** (66b). 가상 장치로 보드 없이도 돈다 (2026-12-13) |
| 확인한 것 | 공장 앱은 `XIAO STM32C5`(VID `0x2886`, PID `0x00C5`)로 잡혔다. 우리 펌웨어는 `CAFE:40C5`(개발용), `/dev/cu.usbmodem1412301`(CLI) · `…3`(DATA). CK48 = HSE 로 USB 가 붙는다. CDC 1 처리량 935 KB/s. **TinyUF2 는 RAM 맨 앞(`.data` · `.bss`)과 맨 끝 4 B 를 쓴다** → NO_INIT 을 `0x2003_E000` 으로 옮겨 리셋을 넘는 것을 확인. TinyUF2 는 RSR 을 지우고, 백업 레지스터는 쓰지 않는다 (22 · 24, 2026-12-12) |

### 다음 작업

0. **구조 맞춤 보드 확인** (13 7절, 2026-12-12) — 코드는 커밋 8dbc292 · push. 보드는 부트로더 **B261212R12** · 앱 **V261212R25** 이다. 사용자 승인을 받고 쓴다.
   1. ~~부트로더 R11~~ **확인 (2026-12-12)** — 13 7절 "보드 확인"
   2. ~~앱 직접 다운로드~~ · 3. ~~주 경로~~ **확인 (2026-12-12, R12 · R25)** — 13 7절
   4. ~~CLI~~ **확인 (2026-12-12, V261212R25)** — 13 7절
   5. ~~정하지 않은 것(5 · 3 · 10b)~~ **정함 (2026-12-13)** — 배너 `\n`, 앱 init 은 `hwInit` 으로, assert 넣음 (13 7절 "나중에 정한 것")
   6. ~~rtc 드라이버 · 달력 · h5 슬롯 보드 확인~~ **확인 (2026-12-12, B261212R13 · V261212R27)** — [46](46-stage-update.md) 3절 · [24](24-reset-fault.md) 2절. 커밋 f6f0b11
1. ~~47 확인과 되돌리기 · 워치독~~ **보드 확인 (2026-12-13, B261213R15 · V261213R29)** — [47](47-confirm-rollback.md). 시험하지 않은 것은 47 "확인 필요"
2. ~~31 IMU~~ **보드 확인 (2026-12-13, V261213R30)** — [31](31-imu.md). FIFO 는 64 에서. **자이로 · 온도 노이즈가 크다** — 히터 PA8 · I2C · 자이로 구동은 지웠다(2026-12-13, V261213R32, `imu noise` · `imu dump` · `heater`). 스피커 진동은 조금만 보탠다(FFT, `imu dump`). USB 포트 · 레지스터 설정(Zephyr · ST 예제 · Seeed)도 아니다. 자이로는 데이터시트의 15 ~ 150 배, 가속도는 거의 정상. 남은 의심은 보드 안쪽(IMU 전원 · 칩) — 배터리 노트북 · 다른 보드 · 스코프로 가른다. 64 는 104 ~ 208 Hz + LPF 를 기본으로, FIFO 읽기와 비교 (31 확인 필요)
3. ~~62 GUI 뼈대~~ **실제 보드 확인 (2026-12-13, V261213R32)** — [62](62-gui-skeleton.md). DATA 포트로 INFO · VERSION · 로그를 받는다. 확인 못한 것은 62 "확인 필요"
4. ~~69 GUI CLI 터미널~~ **실제 보드 확인 (2026-12-13, V261213R32)** — [69](69-gui-terminal.md). baram-term 없이 GUI 안에서 CLI. 키보드 · 한글 입력 · 선택 · 다시 연결은 손으로 확인 필요 (69 "확인 필요")
5. ~~63 펌웨어 dev 모듈~~ **보드 확인 (2026-12-13, V261213R33)** — [63](63-dev-module.md). 장치 모듈 표(`devAdd()`), `DEV_INFO` · `MOD_LIST`, SYSTEM · LED · BUTTON 등록. GUI MODULES 에 뜬다. 확장 핀 묶음 폴더 이름은 66 전에 정한다
6. ~~64-1 IMU 스트림~~ **보드 확인 (2026-12-13, V261213R34)** — [64-imu-stream](64-imu-stream.md). `board/imu` 모듈 → dev 묶음 → cmd 가 STREAM 패킷, GUI 범용 그래프. 208 Hz 놓침 0, CPU 9 %. 기본 ODR 208 Hz, 채널 offset (61), **`micros()` = TIM2** (인터럽트 안에서 1 ms 어긋나던 것). GUI 손 확인 · 다시 연결 뒤 다시 켜기는 64-imu-stream "확인 필요"
7. ~~64-2 IMU 화면~~ **GUI 끝 (2026-12-13, 실제 보드 V261213R34 · 가상 장치)** — [64-imu-panel](64-imu-panel.md). 3D 자세 상자 · 보완 · Mahony · 모듈 탭(떼기) · yaw 흐름 줄이기(정지 자동 보정으로 가만히 둔 보드 −357 → +0.03 °/분). IMU 축 확인 (USB = +Y, 오른쪽 = +X, 부품 면 = +Z)
8. ~~64-3 IMU FIFO · DMA~~ **보드 확인 (2026-12-13, V261213R36)** — [64-imu-fifo](64-imu-fifo.md). 칩 FIFO 워터마크(≈ 10 ms) + I2C DMA. CPU 208 Hz 9 → 1 %, 833 Hz 37 → 1 %, 1660 Hz 2 % (놓침 0). 표본 시각은 INT1 시각을 기준으로 거꾸로 셈 (이음매 오차 µs 단위). 3330 Hz 는 I2C 400 kHz 한계. GUI 로 직접 보기 · 움직일 때는 64-imu-fifo "확인 필요". **IMU 노이즈: 회로도로 본 전원(C49 100 nF 하나 · DC-DC 모드) 은 31 확인 필요에**
9. ~~65-1 보드 파라미터~~ **보드 확인 (2026-12-13, V261213R37)** — [65-param](65-param.md). `PARAM_DESC` · `GET` · `SET` 을 펌웨어 · proto · GUI 에. IMU ODR · 가속도 · 자이로 범위를 IMU 탭 오른쪽 조작 칸 맨 아래 접힌 "보드 설정" 에서 바꾼다 (사용자 요청 "IMU 설정을 GUI 에서"). 저장 · `MOD_EVENT` · 범용 패널은 65 에 남음
10. ~~64b-1 필터 넷 · 정답 있는 가상 IMU · 지표 시험~~ **GUI 끝 (2026-12-13, 실제 보드 V261213R37 · 가상 장치)** — [64b-imu-filters](64b-imu-filters.md). Madgwick · ESKF 추가, 주 · 유령 필터 콤보, `core::sim` 시나리오 · 센서 모델 · 지표(`cargo test`), 가상 장치 IMU 를 시뮬레이터로. 조작 칸 줄 정렬(이름 왼쪽 · 칸 오른쪽 끝 · 여백, 사용자 지적). ESKF 는 보이지 않는 "위" 축 고침을 빼 yaw 흐름을 맞췄다
11. ~~32 CAN-FD~~ **보드 확인 (2026-12-13, V261213R39)** — [32](32-can-fd.md). 사용자 요청으로 64b-2 보다 앞당김. FDCAN2 + TCAN3403 (트랜시버 채널만, 사용자 지적). **stm32g4-fdcan 의 can.h · can.c · CLI 를 그대로 HAL2 로** (공용 API · CLI 는 MCU 가 바뀌어도 같게, 사용자 결정). 커널 PSIK 80 MHz (G4 와 같아 5M 까지), SOF 시각 = TIM2. STB 는 새 `gpio` 드라이버(NUCLEO-C5 판)의 `CAN_STB`, 기본 동작. `can test`: 루프백 내부 · 외부 × 6 조합 12000/12000, 트랜시버 되돌림 확인. 실제 버스는 확인 필요
    - 2026-12-13 점검: 공용 헤더 · CLI 가 예전 프로젝트와 틀어진 곳이 여럿 → [14](14-common-api-review.md)
12. ~~공용 API · CLI 정리~~ **끝 (2026-12-13, V261213R47 · B261213R17)** — [14](14-common-api-review.md) 정리 기록. 예전 판으로: qspi · flash · cmd(+STREAM) · rtc · hw_info · assert_def · uart(NUCLEO-C5 +Lock) · i2c · fault(h563). 이미 같아 유지: thread · button (NUCLEO-C5). 새 기준: cli (경고 없는 #ifdef 판) · imu (이 보드 판). 보류: reset · log · cdc · wdg · boot_cmd (예전 판 기능을 담았거나 이 보드에 없는 확장뿐). 규칙: 공용 API · CLI 는 MCU 가 바뀌어도 같게, 바꾸거나 여러 판이면 사용자에게 묻는다
13. ~~66b GUI CAN-FD 탭~~ **끝 (2026-12-13, V261213R50, 실제 보드 내부 루프백 · 가상 장치)** — [66b](66b-can-fd-tab.md). 펌웨어 `CAN` 모듈(`board/can/can_m.c`, `0x0300` 대역) + GUI 탭(`baram-can-proto` · `baram-can-core` 를 git 의존성으로). 모듈 명령은 `dev_mod_t` 의 `process` · `update` 콜백. 모듈 파일 이름은 hw 와 겹치면 `_m` (사용자 결정). 실제 버스는 확인 필요
14. ~~CAN 모듈을 자기 스레드로~~ **보드 확인 (2026-12-13, V261213R52, 내부 루프백)** — [66b-can-thread](66b-can-thread.md). `canThread`(수신 인터럽트 · 1 ms), `dev_mod_t` 에 `attach` 콜백(사용자 결정), cmd 는 한 바퀴에 패킷 최대 32 개. 0.5 ms 슬롯 수가 맞고(1 ms 로 떨어지던 것), 1 ms 슬롯 p99 1002 µs, PC 몰아 보내기 1000 → 3560 fps(이제 USB 받기 한계), 놓침 0. 1 ms 보다 짧은 주기의 간격 · 꽉 찬 FD 버스는 확인 필요
15. **다음: 64b-2 기록 · 재생** — 실제 보드 스트림을 파일로, 같은 데이터를 필터 넷에 일괄로 다시 돌려 지표 비교 → 64b-3 보정(Allan 분산 · 6 면). 이후는 아래 로드맵 순서대로
    - 시작점 (2026-12-13 인계): 설계는 [64-imu-attitude](64-imu-attitude.md) 3절(기록 형식 · 재생 · 구간 표시). 지표 함수는 `core::sim::score` (지금은 정답이 있을 때만) — 정답 없는 실제 기록용으로 정지 구간 yaw 흐름 · 잡음만 재는 판을 더한다. 필터는 `ImuPanel` 이 넷을 늘 돌리므로 재생도 같은 `sample()` 길로 넣으면 된다
    - 보드는 V261213R37 그대로 (64b-1 은 GUI 만). 화면 손 확인 거리는 [64b-imu-filters](64b-imu-filters.md) "확인 필요"

### 미해결 과제

| 과제 | 왜 중요한가 | 언제 |
|---|---|---|
| ~~TinyUF2 가 점프할 때 남기는 상태~~ | **풀렸다 (22)** — HSIDIV3, SysTick · NVIC · USB 클럭 꺼짐, RSR 지움 ([22](22-usb-cli-log.md) 2절) | ✅ 22 |
| TinyUF2 의 더블탭 표시 값 | **RAM 사용은 쟀다 (22 · 24)**: 맨 앞(`.data` · `.bss`)과 맨 끝 4 B `0x2003_FFFC`(더블탭 표시로 보임). NO_INIT 은 옮겼다. 앱이 표시를 써서 UF2 로 들어가는지(`reset uf2`)는 아직 | 44 |
| TinyUF2 가 받아 주는 주소 범위 | **42 에서 `0x0802_D308` 까지 받았다.** Seeed 설정의 앱 슬롯 488 KB(`0x0808_2000` 까지)보다 뒤를 받는지는 모른다 — 앱이 커지면 43 의 USB 다운로드로 | 43 |
| ROM USB DFU 로 들어가지는지 | BOOT 버튼 + 리셋이 유일한 최후 복구 길이다. 옵션 바이트(nSWBOOT0)에 따라 핀을 안 볼 수도 있다 | 45 (일찍 확인해도 된다) |
| 부트로더 크기 | **41 에서 41.4 KB (65 %)** — `-Os` + CLI `strtof` 빼기. cmd · 옮기기를 넣고도 드는지 | 46 |
| ~~워치독과 TinyUF2~~ | **풀렸다 (47)** — 소프트웨어로 켠 IWDG 는 시스템 리셋에 꺼진다 (`IWDG_SW = 1`, 보드 확인). TinyUF2 · 부트로더는 워치독 없이 돈다 | ✅ 47 |
| 같은 뱅크에서 실행하며 플래시 쓰기 | **25 에서 잼**: 뱅크 1 페이지 지우기 동안 인터럽트가 2.1 ms 멈춘다(뱅크 2 는 안 멈춤). **43 에서 부트로더가 USB 로 받으며 80 KB 를 지워도(21 ms) 문제없었다** | ✅ 43 |

## 문서 번호 규칙

| 대역 | 성격 |
|---|---|
| `00~09` | 하드웨어 · 부팅 레퍼런스. 원문(회로도, 위키, RM, AN2606)에서 확인한 사실 |
| `10~19` | 개발 환경과 프로젝트 구조 |
| `20~29` | 기반 기능 — 기능 하나당 문서 하나. "무엇을 왜 + 막혔던 지점 + 검증 방법" |
| `30~39` | 주변장치 |
| `40~49` | 부트로더 · 업데이트 |
| `60~69` | PC 시험 GUI (`baram-xiao-c5`)와 장치 프로토콜 |
| `90~99` | 설계 메모 · TODO — 아직 구현하지 않은 것. 구현하면 해당 대역의 정식 문서로 옮긴다 |

확인하지 못한 것은 확인하지 못했다고 적는다. 각 문서 끝의 "확인 필요" 에 남긴다.

## 목차

### 레퍼런스

| 문서 | 내용 | 상태 |
|---|---|---|
| [01-board](01-board.md) | 회로도에서 읽은 보드 — 핀맵, 버튼 · LED, 전원, 크리스털, QSPI · IMU · CAN, SWD 패드 | ✅ |
| [02-memory-map](02-memory-map.md) | 플래시 2 뱅크 · 8 KB 페이지, SRAM, **파티션** (TinyUF2 · 부트로더 · TAG · 앱 · 저장) | ✅ (계획) |
| [03-boot-chain](03-boot-chain.md) | ROM → TinyUF2 → 부트로더 → 앱, 누가 무엇을 쓰나, **복구 사다리** | ✅ (계획) |

### 환경과 구조

| 문서 | 내용 | 상태 |
|---|---|---|
| [10-dev-environment](10-dev-environment.md) | 도구, 제조사 도구를 빼는 방법, **디버거 없이 디버깅하기** | ✅ |
| [11-sdk-vendoring](11-sdk-vendoring.md) | NUCLEO-C5A3ZG 에서 가져올 라이브러리와 고정 방식 | ✅ HAL2 · CMSIS (20) |
| [12-project-skeleton](12-project-skeleton.md) | 디렉터리, 계층 규칙, 빌드 타깃, 부트로더와 앱이 코드를 나누는 방식 | 앱 ✅ (20) · 부트로더 ✅ (41) |
| [13-coding-rules](13-coding-rules.md) | **코드 규칙** — 계층, 드라이버 · 모듈의 파일 · 함수 이름, 공개 헤더와 include, 함수 포인터 구조체를 쓰는 조건, 규칙 검토, **기존 프로젝트와 구조 맞추기 (7절)** | ✅ 2026-12-12 |

### 로드맵

| 번호 | 내용 | 상태 |
|---|---|---|
| [20](20-led-blink-uf2.md) | **LED 점멸 (UF2)** — `stm32c5-fw` 뼈대, `0x0800_8000` 링크, `mkuf2.py`, TinyUF2 가 넘겨줄 때의 상태 기록(`handoff`) | ✅ 2026-12-12 |
| [21](21-clock.md) | **클럭** — HSIS 144 MHz (NUCLEO 와 같다), **USB 48 MHz = HSE 48 MHz 크리스털**(안 뜨면 HSIDIV3), LSE 32.768 kHz (기다리지 않고 켠다). LED 점멸 횟수로 확인 | ✅ 2026-12-12 |
| [22](22-usb-cli-log.md) | **USB 컴포짓 CDC × 2 · CLI · 로그** — TinyUSB 0.21 (stm32_fsdev). **CDC 0 = CLI 전용, CDC 1 = 로그(LOG 패킷)**, 일련번호 = 칩 UID. usb · log · cli 스레드, 확인용 CLI(`hw_info.c`), `tools/cdc_log.py`. `handoff` 읽기, **TinyUF2 RAM 사용 측정**, 처리량 935 KB/s. 모듈 파일 이름 `_task` → `_thread` (41 에서 다시: 폴더 이름 = 파일 이름) | ✅ 2026-12-12 |
| [23](23-button-swtimer.md) | **버튼 · swtimer** — BOOT 버튼(PH2, 누르면 High)을 사용자 버튼으로, 1 ms swtimer(FreeRTOS 틱 훅). CLI `button` · `swtimer` | ✅ 2026-12-12 |
| [24](24-reset-fault.md) | **reset · 폴트 기록** — NO_INIT 을 RAM 위(`0x2003_E000`)로, 리셋 원인은 TAMP 백업 레지스터(POWER · PIN · SOFT · FAULT), HardFault · `rtosFatal` 기록 → 다음 부팅에 출력, CLI `reset` · `fault`. TinyUF2 더블탭 표시 위치(`0x2003_FFFC`) 발견 | ✅ 2026-12-12 |
| [25](25-flash.md) | **내장 플래시** — NUCLEO 드라이버 + **TinyUF2 · 돌고 있는 이미지 거부(페이지 · 16 B 마다 다시 검사)**, `flash allow` 로 검사만. 지우기 2.2 ms · 8 KB 쓰기 12.5 ms, 같은 뱅크 지우기 때 인터럽트 2.1 ms 멈춤 | ✅ 2026-12-12 |
| [26](26-freertos.md) | **FreeRTOS** — NUCLEO 와 같은 구성(V10.3.1, CMSIS-RTOS v2, `ARM_CM33_NTZ`, heap_4 64 KB, SysTick 공유). `main` 스레드에서 `hwInit → apInit → apMain`, `thread` 모듈, 치명 오류는 LED 10 Hz. **앱에만**. 두 스레드 신호로 LED 확인 | ✅ 2026-12-12 |
| [30](30-qspi.md) | **QSPI NOR 16 MB** — XSPI1, PY25Q128HA (`85 20 18`, 공장 출하 비어 있음 · QE 0). QE 휘발성 켜기, 4 선 72 MHz. 지우기 4 KB 50 ms · 64 KB 120 ms, 쓰기 677 KB/s, 메모리 맵 읽기 35 MB/s | ✅ 2026-12-12 |
| [40](40-boot-architecture.md) | **부트 구조 (설계)** — 파티션(내장 · 외부), TAG, **슬롯 메타 · rtc 요청 (h5)**, 머무는 조건, 점프 절차, 외부 플래시 업데이트, **되돌리기 검토 9 가지** | 설계 |
| [41](41-boot-skeleton.md) | **부트로더 골격** — `stm32c5-boot` 를 `0x0800_8000` 에 UF2 로 설치. RTOS 없이 한 루프, LED 200 ms · USB CDC × 2 · CLI · 로그 · reset · 플래시 · QSPI. **앱과 독립된 프로젝트**(드라이버 · lib 복사), 일은 모듈 `update` 로. `-Os` + `strtof` 빼기로 41.4 KB. 포트 이름은 앱과 같다. **pyserial 은 열 때 받기 버퍼를 비우므로** 열리자마자 보낸 로그가 사라졌다 → 열린 뒤 50 ms 기다려 보낸다 | ✅ 2026-12-12 |
| [42](42-app-jump.md) | **TAG 검증과 앱 점프** — 앱 `0x0801_A000` · TAG `0x0801_8000`(8 KB), `mkfwtag.py` 로 TAG + 앱 UF2. 부트로더가 USB 를 켜기 **전에** TAG · CRC-16 · `firm_ver_t` 판정(12 ms) → 점프, `reset boot`(백업 레지스터) · 앱 없음이면 머묾. 리셋 원인은 앱에 그대로 넘긴다. 부트로더 LED 100 ms | ✅ 2026-12-12 |
| [43](43-usb-download.md) | **USB 직접 다운로드 (예비 경로)** — cmd 패킷(CDC 1, 로그와 같이) + `download.py`. 앱 → `FW_UPDATE` → 부트로더가 TAG 를 먼저 지우고 받아 → TAG 를 마지막에 → 점프. 80 KB 1.6 s (부트로더에서 0.5 s), 같은 뱅크 지우기 21 ms 문제없음, 끊기면 부트로더에 머묾. **`flash-cdc` · VSCode `down-cdc`** — 리셋 버튼 없이 | ✅ 2026-12-12 |
| [44](44-boot-entry.md) | **진입 경로 정리** — `reset uf2` · CDC **1200 bps 터치** → TinyUF2 드라이브 (RAM `0x2003_FFFC` = `0xF01669EF`), `flash-uf2` 가 스스로 터치해 **3 초, 리셋 버튼 없이**. 점프해 온 앱은 `RESET_BIT_JUMP`. CMake 가 pyserial 있는 python 을 고른다 | ✅ 2026-12-12 |
| [45](45-recovery.md) | **복구 시험** — 2 B 바꾼 고장 이미지로 앱(뜨자마자 폴트 → 리셋 고리) · 부트로더(멈춤)를 깨고 **리셋 두 번 → TinyUF2** 로 살림. 폴트 기록이 `apMain` 을 정확히 가리킴. ROM DFU · TinyUF2 백업은 범위에서 뺌 | ✅ 2026-12-12 |
| [46](46-stage-update.md) | **외부 플래시 업데이트 (주 경로)** — 앱이 QSPI 슬롯에 받고(USB 끊기지 않음) TAG 까지 → `RESET` 에 `MODE_BIT_UPDATE` → 부트로더가 앱보다 새 슬롯을 옮긴다. 2026-12-12 에 `upd` 상태 기록 + 백업 슬롯을 버리고 h5 대칭 슬롯 + `seq` 로 다시 만듦. 86 KB 주 경로 3.0 s, 옮기다 꺼짐 흉내 → 슬롯으로 살림 | ✅ 2026-12-12 |
| [47](47-confirm-rollback.md) | **확인과 되돌리기** — 앱이 USB 연결 + 10 s 뒤 슬롯에 `CNFM` 표시. 확인 전 앱만 `BOOT_TRY` 로 세어 3 번을 넘으면 오래된 슬롯(확인된 것 먼저)으로 되돌리고 실패 슬롯에 `INVL`. 확인된 앱의 폴트 3 번은 부트로더에 머묾(45 의 리셋 고리). 받을 슬롯은 확인된 이미지를 덮지 않는다. 앱 워치독 IWDG 4 s (만료 직전 원인 `WDG` · 폴트 횟수), 리셋이 IWDG 를 끈다 | ✅ 2026-12-13 |
| [31](31-imu.md) | **IMU** — LSM6DS3TR-C (I2C2 `0x6A`, 400 kHz, TIMINGR 은 ST `stm32_utils_i2c`), INT1 PC13 데이터 준비 펄스. lcd 모양 칩 드라이버(`imu_driver_t`). ODR 104 ~ 6660 Hz ±0.4 %, 14 B 읽기 426 µs | ✅ 2026-12-13 |
| 32 | CAN-FD — FDCAN2 + TCAN3403 (STB PB14), 종단 120 Ω. **버스 상대가 없으므로 루프백으로 시험한다**: ① 내부 루프백(핀을 안 쓴다 — 드라이버 · 필터 · FD/BRS · 비트 타이밍 · 수신 시각), ② 외부 루프백(TX 를 핀으로 내보내며 자기 수신 — 트랜시버 · STB 확인). CLI `can loopback` 으로 보내고 받은 것을 비교 · 개수 · 오류 카운터. 실제 버스 상대(baram-can-studio 보드 등)는 붙일 수 있을 때. **루프백 · 트랜시버 되돌림 확인 끝** ([32](32-can-fd.md)) | ✅ 2026-12-13 (실제 버스 제외) |
| 33 | 배터리 전압 — BAT_EN PA15, ADC PA4 (VBAT / 2) | 예정 |
| 34 | IMU 히터 PWM — PA8 | 예정 |
| [60](60-gui-architecture.md) | **시험 GUI (설계)** — `baram-xiao-c5`, baram-can-studio 와 같은 레트로 화면 · proto/core/app 크레이트, **확장 세 단계** (스트림 · 파라미터 · 전용 패널), **VT100 CLI 터미널**, **IMU 3D 자세 상자** | 설계 |
| [61](61-device-protocol.md) | **장치 프로토콜 (초안)** — `02 FD` 패킷, 컴포짓 CDC 두 채널, `DEV_INFO` · `MOD_LIST` · 스트림 · 파라미터 · `MOD_CMD` | 초안 |
| [62](62-gui-skeleton.md) | **GUI 뼈대** — proto · core · app 워크스페이스, 테마 · i18n(영 · 한), 보드 찾기(일련번호로 CDC 두 개 묶기) · DATA 연결 · 자동 다시 붙기, 일꾼 스레드, 로그, 가상 장치(바이트로 주고받음, DEV_INFO · MOD_LIST 흉내), 화면 캡처. 실제 보드에서 INFO · VERSION · 로그 | ✅ 2026-12-13 |
| [63](63-dev-module.md) | **펌웨어 dev 모듈** — 장치 모듈 표 `common/dev` (`devAdd()`, Crazyflie log · param 과 비교), cmd → dev 로 `DEV_INFO` · `MOD_LIST`, 보드 위 기능 묶음 `board/` 에 SYSTEM · LED · BUTTON (등록만). CLI `dev info` · `dev list` | ✅ 2026-12-13 |
| [64-1](64-imu-stream.md) | **IMU 스트림** — `board/imu` 모듈(INT1 → 스레드, 208 Hz), dev 스트림 표 · 묶음 버퍼 두 개, cmd 가 STREAM 패킷(보내기 전용 `cmd_tx`), 표본 시각 = INT1 때 TIM2 µs, 잰 dt · 놓치면 끊기. GUI `proto::stream` · `core::series` · 범용 그래프 패널 · 가상 IMU. CLI `dev stream` | ✅ 2026-12-13 |
| [64-2](64-imu-panel.md) · [설계](64-imu-attitude.md) | **IMU 화면** — 전용 패널(`ModulePanel`): **3D 자세 상자**(XIAO 비율, egui 로 직접 투영), 보완 · Mahony 동시(유령 상자), Yaw 0 · 자이로 보정, yaw 흐름 줄이기(데드밴드 · 정지 자동 보정), 모듈별 탭 · 별도 창. **자세는 PC 에서 raw 로 계산**. IMU 축 USB = +Y · 오른쪽 = +X | ✅ 2026-12-13 |
| 64-3 | **IMU FIFO · DMA** — 칩 FIFO 워터마크로 묶어 읽기, I2C DMA. CPU 833 Hz 37 → 1 % ([64-imu-fifo](64-imu-fifo.md)) | ✅ 2026-12-13 |
| 64b | **자세 필터 시험대** — Madgwick · **ESKF**, 필터 여러 개 동시 비교(유령 상자), GUI 파라미터 조정 · 프리셋, 기록 · 재생(일괄 다시 돌리기), 가상 IMU 정답 · 지표(yaw 흐름 °/분 등), 보정(자이로 · 가속도 6 면 · 히터로 온도 계수 · Allan 분산). **64b-1 필터 넷 · 가상 IMU · 지표 시험은 끝** ([64b-imu-filters](64b-imu-filters.md)) | 일부 2026-12-13 |
| 64c | **(필요할 때) 필터를 펌웨어로** — 보드가 자세를 직접 써야 할 때만. 보드 `PARAM` 으로 조정, raw · 쿼터니언 함께 보내 PC 결과와 비교 | 보류 |
| 65 | **범용 패널 · 파라미터 칸** — 확장 1 · 2 단계. 배터리 전압을 GUI 코드 없이 띄워 확인. **65-1 파라미터 프로토콜 · IMU 칸은 끝** ([65-param](65-param.md), 2026-12-13) | 일부 |
| 66 | **확장 핀 모듈** — GPIO · ADC · PWM · I2C 스캔 (D0~D10) + 핀 배치도 | 예정 |
| 66b | **GUI CAN-FD 탭** — baram-can-studio 의 간소판: 포트 설정(모드 · 비트레이트 · FD/BRS) · 버스 상태 · 트레이스 · 송신(한 번 · 주기) · CSV. 명령 페이로드를 baram-can-studio 와 같게 두고(번호만 `0x0300` 대역) `baram-can-proto` · `baram-can-core` 를 그대로 쓴다 ([66b](66b-can-fd-tab.md)). CAN 모듈은 자기 스레드 ([66b-can-thread](66b-can-thread.md)) | ✅ 2026-12-13 |
| 67 | **GUI 펌웨어 업데이트** — 46 의 주 경로(앱에 보내기), 진행 표시, 다시 붙은 판 확인 · 되돌림 알림. 앱이 없으면 43 예비 경로 | 예정 |
| 68 | **외부 제어 `ctl`** — 떠 있는 GUI 를 스크립트 · Claude 가 다룬다 (보드 시험 자동화), `ctl cli` | 예정 |
| [69](69-gui-terminal.md) | **GUI CLI 터미널** — CDC 0 을 GUI 안에서. `vte` + 우리 화면 모델(`core::term`, 스크롤백 10,000 줄), 60 7절 키 매핑 + 한글 → 영문 키, 선택 · 복사 · 붙여넣기(나눠 보냄), `[OK]` 등 강조, 다시 연결 표시, 포트를 다른 프로그램이 쥐면 `BUSY`. 아래 패널 TERMINAL · LOG 탭. 가상 장치에 가짜 CLI | ✅ 2026-12-13 |
| ~~90~~ | TinyUF2 교체 · 쓰기 보호(WRP) | **보류** — 복구 수단을 줄인다. 45 결과를 보고 다시 정한다 |

### 순서 근거

- **업데이트 구조를 기능보다 먼저 만든다.** 디버거가 없으므로 "고쳐서 다시 올리기" 가 빠르고 안전해야 이후 모든 단계가 편하다. 다만 부트로더도 USB CDC · CLI · 플래시 드라이버가 있어야 하므로 20~25 를 먼저 앱 자리(`0x0800_8000`)에서 만들고 시험한다. 41 에서 부트로더가 그 드라이버를 복사해 간다(부트로더는 독립된 프로젝트).
- **클럭을 USB 보다 먼저 둔다(21 → 22).** USB 는 48 MHz 클럭이 있어야 돈다. 그 전에는 LED 깜박임 주기로만 확인할 수 있다. 콘솔이 생기기 전에 끝내야 하는 유일한 단계라서 작게 유지한다.
- **업데이트 이미지는 외부 플래시에 받아 둔다(46).** 앱이 도는 동안 받고, 내장 플래시를 건드리기 전에 검증하고, 옮기다 전원이 꺼져도 다시 하고, 새 앱이 잘못되면 되돌린다. 그래서 QSPI(30)를 부트로더(40~) 앞으로 당겼다. 부트로더가 직접 받는 43 은 **예비 경로로 먼저** 만든다 — 46 · 47 을 시험하다 망가져도 살릴 길이 있어야 한다.
- **FreeRTOS(26)는 클럭(21) 다음, USB(22) 앞에서 한다.** USB(`tud_task`) · CLI · 로그를 처음부터 스레드로 짜야 나중에 뜯어고치지 않는다(NUCLEO 도 USB 스레드를 CLI 보다 높은 우선순위로 둔다). 같은 칩에서 돌려 본 설정을 그대로 가져오므로 작다. 아직 콘솔이 없으니 두 스레드가 각자 다른 주기로 LED 를 깜박이는 것으로 확인한다. 번호는 기능 대역(20~29) 안에서 비어 있는 26 을 쓰고, 순서는 이 줄을 따른다.
- **폴트 기록(24)을 플래시(25)보다 먼저 둔다.** 플래시를 잘못 건드려 멈추면 디버거 없이는 원인을 볼 길이 폴트 기록뿐이다.
- **주변장치(30~)는 부트로더(40~45)가 선 뒤에 한다.** 그때부터는 UF2 드라이브 대신 `download.py` 한 줄로 올린다.
- **GUI(60~)는 펌웨어와 나란히 간다.** 62 는 가상 장치로 보드 없이 시작할 수 있다. **69(터미널)는 62 바로 다음**에 둔다 — 가짜 CLI 로 먼저 만들고, 22 가 되면 보드로 확인한다. 터미널이 서면 그 뒤로는 baram-term 없이 GUI 하나로 일한다. 63 은 22(CDC 두 채널) 뒤, 64 는 31(IMU 드라이버) 뒤, 67 은 43(다운로드) 뒤. 그래서 실제 순서는 20 → 21 → 26 → 22~25 → 30 → 40~47 → 31 · 62 · 69 · 63 · 64 · 64b → 65~68 · 32~34 · 66b 가 된다 (66b 는 32 뒤). 64c 는 보드가 자세를 써야 할 때만.
- **확장 구조를 IMU 보다 먼저 굳히지 않는다.** 61 은 초안으로 두고, IMU(64)와 배터리(65) 두 모듈을 실제로 붙여 본 뒤 판 1 로 굳힌다. 모듈 하나로 정한 규격은 둘째 모듈에서 깨지기 쉽다.
- **TinyUF2 는 끝까지 건드리지 않는다.** 우리 부트로더가 망가져도 리셋 두 번으로 살아나는 길을 남긴다.

## 그림

| 그림 | 문서 |
|---|---|
| ![](images/boot-chain.svg) | [03](03-boot-chain.md) 부팅 체인과 복구 경로 |
| ![](images/flash-partition.svg) | [02](02-memory-map.md) · [40](40-boot-architecture.md) 내장 플래시와 QSPI 슬롯 배치 |
| ![](images/slot-structure.svg) | [40](40-boot-architecture.md) · [46](46-stage-update.md) 슬롯 하나의 모양과 쓰는 순서 |
| ![](images/stage-update.svg) | [40](40-boot-architecture.md) · [46](46-stage-update.md) 주 경로 업데이트 순서 (PC · 앱 · 부트로더) |
| ![](images/boot-decision.svg) | [40](40-boot-architecture.md) · [47](47-confirm-rollback.md) 부트로더의 판정 흐름 |
| ![](images/confirm-rollback.svg) | [47](47-confirm-rollback.md) 확인과 되돌리기 — 슬롯 상태 변화 |
| ![](images/recovery.svg) | [03](03-boot-chain.md) · [45](45-recovery.md) 무엇이 깨졌을 때 어떻게 살아나나 |
| ![](images/gui-extension.svg) | [60](60-gui-architecture.md) GUI 확장 세 단계 |

그림은 전부 손으로 쓴 SVG 다. 코드블록 ASCII 아트는 한글이 2칸 폭이라 정렬이 깨진다. 아래 두 스크립트로 검사한다.

```bash
python3 firmware/docs/check_svg.py      # 글자 겹침 · 박스 이탈
python3 firmware/docs/check_links.py    # 상대 링크 · 앵커
```

## 출처

| 자료 | 위치 |
|---|---|
| XIAO STM32C5 회로도 v1.0 (Seeed, CC BY-SA 4.0) | `hardware/Seeed-Studio-XIAO-STM32C5-v1.0.pdf` |
| Seeed 위키 — Getting Started | https://wiki.seeedstudio.com/xiao_stm32c5_getting_started/ |
| Seeed 위키 — STM32CubeIDE (SWD 배선) | https://wiki.seeedstudio.com/xiao_stm32c5_with_stm32cubeide/ |
| Seeed PlatformIO 보드 정의 (파티션 · UF2 family) | https://github.com/Seeed-Studio/platform-seeedboards — `boards/seeed-xiao-stm32c5.json`, `zephyr/stm32/boards/seeed/xiao_stm32c5/xiao_stm32c5.dts` |
| AN2606 — STM32 system memory boot mode (STM32C5A3xx/59xxx 절) | https://www.st.com/resource/en/application_note/an2606-stm32-microcontroller-system-memory-boot-mode-stmicroelectronics.pdf |
| TinyUF2 (원본) | https://github.com/hathach/tinyuf2 |

### 아직 없는 자료

- STM32C5 Reference Manual · 데이터시트 · Errata (`hardware/ref/` 에 둔다, 저장소 밖)
- Seeed 가 쓴 TinyUF2 포트 소스 (Seeed GitHub 에서 찾지 못했다)
- PY25Q128HA (QSPI), LSM6DS3TR-C, TCAN3403 데이터시트 (30~32)

## 참조한 기존 프로젝트

| 저장소 | 가져온 것 |
|---|---|
| NUCLEO-C5A3ZG (`firmware/stm32c5-ai`) | 같은 STM32C5 — HAL2 드라이버 · CMSIS · TinyUSB, 클럭(HSIS 144 MHz), 링커(VECTOR · VER · NO_INIT), 플래시 드라이버, `main → bsp → hw → ap` 구조 |
| FRDM-IMXRT1186 | 문서 번호 대역과 README 형식, 부트로더/앱 두 프로젝트 구조, `firm_tag_t` · `firm_ver_t`, `download.py`, `check_*.py` |
| baram-can-studio | GUI 의 레트로 테마 · 크레이트 세 층(proto · core · app) · 스레드 구조 · 기능 비트(`DEV_INFO`) · 가상 장치 · 화면 캡처 · `ctl` |
| NUCLEO-N657X0 · stm32h563-core | 부트로더 + TAG + 앱, 머무는 조건, 점프 절차 |
