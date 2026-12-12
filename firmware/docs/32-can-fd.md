# 32. CAN-FD — FDCAN2 + TCAN3403 (stm32g4-fdcan 드라이버를 HAL2 로)

> 2026-12-13, V261213R39. 버스 상대가 없어 루프백 두 가지와 "혼자 보내기" 로 확인했다 (사용자 확인). 사용자 요청으로 64b-2 보다 앞당겼다. **트랜시버가 붙은 채널(FDCAN2)만** 쓴다 (사용자 지적). FDCAN1(D11 · D12, 트랜시버 없음)은 건드리지 않았다.
>
> 처음 판(R38)은 G4 의 can.h 를 줄이고 바꿔 옮겼다. 사용자가 공용 API · CLI 는 MCU 가 바뀌어도 같아야 한다고 해서 (포팅 부담이 늘고 같은 경험으로 개발할 수 없다) **G4 의 헤더 · 드라이버 · CLI 를 그대로 옮기는 것**으로 다시 했다.

## 무엇을 왜

| 위치 | 내용 |
|---|---|
| `common/hw/include/can.h` | `stm32g4-fdcan-fw` 의 것 그대로 (2026-12-06 판). 더한 것은 `CanMode_t` 끝의 `CAN_LOOPBACK_EXT` 한 줄 (사용자 결정) |
| `hw/driver/can.c` | G4 `can.c` 의 함수 · 순서 · 동작을 HAL2 로. 차이는 아래 "G4 와 다른 곳" 뿐 |
| `common/hw/include/gpio.h` | NUCLEO-C5A3ZG 의 것 그대로 (99 곳에서 쓰는 주류판, 사용자 결정) |
| `hw/driver/gpio.c` | NUCLEO-C5 `gpio.c` (HAL1, 그쪽에서도 빌드에서 빠져 있었다) 를 HAL2 로. CLI `gpio info/show/read/write` 같음 |
| `hw_def.h` | `_USE_HW_GPIO` · `GpioPinName_t { CAN_STB }`, `_USE_HW_CAN` · `HW_CAN_MAX_CH 1` · `HW_CAN_MSG_RX_BUF_MAX 32`, CLI 둘 |
| `stm32c5xx_hal_conf.h` | `USE_HAL_FDCAN_MODULE 1`, `USE_HAL_FDCAN_GET_LAST_ERRORS 1` (0 이면 오류 콜백이 안 불린다) |

- 핀: PB5 RX · PB13 TX (**AF9**). 종단 120 Ω (JP1).
- **STB (PB14) 는 gpio `CAN_STB`** (사용자 결정). TCAN3403 대기 핀으로 High = 대기 (버스를 몰지도 받지도 않음), Low = 동작. 기본은 **동작(Low)** (사용자 결정). `can.c` 는 STB 를 모른다. 대기로 두려면 `gpio write 0 1`.
- G4 에서 그대로 온 것: 오류 기록 링(16 칸, 1 ms 당 1 개), 송신 확인(Tx 이벤트 FIFO + MessageMarker), 필터(표준 28 · 확장 8, 마스크 0 = 다 받음), 맞지 않는 것 · remote 거절, TDC 자동(data 2M 이상 · offset ≤ 127), `canSetTiming/GetTiming`, `canUpdate` bus-off 자동 복구, 기본 재전송 끔 · 자동 복구 켬, 열 때 RCC 리셋.

### G4 와 다른 곳 (모두 `can.c` 안)

| | G4 | C5 | 이유 |
|---|---|---|---|
| 커널 클럭 | PLL 80 MHz | **PSI 160 MHz (HSE 48 MHz 기준) ÷ 2 = PSIK 80 MHz** | 같은 80 MHz 라 비트율 표 · `open test` (1M/5M) 를 그대로 (사용자 결정). HSE 48 MHz 로는 5M 이 안 된다 (9.6 tq) |
| 외부 타임스탬프 | TIM3 (16 비트) + TIM2 | **TIM2 아래 16 비트** | C5 FDCAN 의 외부 시각은 TIM2 였다 (막혔던 지점 2). TIM2 는 bsp 의 `micros` — 건드리지 않는다. `ts_off = 0` |
| Msp | `HAL_FDCAN_MspInit` | `canMspInit/DeInit` (static) | HAL2 에는 Msp 가 없다 |
| 다시 열기 | Init 을 다시 부름 | 열려 있으면 Stop · DeInit 먼저 | HAL2 는 초기화된 핸들을 다시 Init 못 한다 |
| 오류 콜백 | ErrorCallback + ErrorStatusCallback | ErrorCallback 하나 | HAL2 는 EP · EW · BO 도 ErrorCallback 으로 (`last_error_codes`) |
| CLI 함수 | `cliCan`, `_USE_HW_CLI` | `cliCmd`, `CLI_USE(HW_CAN)` | 이 저장소 이름 규칙 (출력은 같다) |

### CLI

G4 그대로: `can info`, `can open`, `can open test`, `can open ch mode frame baud fd_baud` (`CAN_NORMAL` · `CAN_100K` … 이름, 모드에 `CAN_LOOPBACK_EXT` 더함), `can read_test ch`, `can send_test ch can:fd`.
이 보드 확장 (사용자 결정): `can test [n]` — 아래 시험 전부, PASS/FAIL.

## 시험 (`can test 1000`, 2026-12-13, V261213R39)

1. **루프백** — 내부(`CAN_LOOPBACK`) · 외부(`CAN_LOOPBACK_EXT`, TX 핀으로 내보냄) × 6 조합. 표준 · 확장 ID 를 번갈아, 길이는 DLC 를 돌려 가며 보내고 ID · 종류 · 프레임 · 길이 · 데이터를 견준다. 읽기는 G4 ap 처럼 `canMsgAvailable` 을 먼저 본다.

   | 조합 | 맞음 (내부 · 외부) | 보내기 직전 → SOF µs 평균 · 최대 |
   |---|---|---|
   | CLASSIC 500K | 1000/1000 · 1000/1000 | 6 · 30 |
   | CLASSIC 1M | 1000/1000 · 1000/1000 | 4 · 29 |
   | FD 500K | 1000/1000 · 1000/1000 | 7 · 36 |
   | FD_BRS 500K/2M | 1000/1000 · 1000/1000 | 7 · 31 |
   | FD_BRS 1M/4M | 1000/1000 · 1000/1000 | 6 · 31 |
   | FD_BRS 1M/5M | 1000/1000 · 1000/1000 | 6 · 42 |

   12000/12000, 오류 0, TEC 0. 받은 시각은 이제 FDCAN 이 잡은 SOF 라 인터럽트 지연이 섞이지 않는다 (R38 의 `micros()` 방식은 84 ~ 412 µs).

2. **트랜시버 되돌림** — 상대 없이 NORMAL 로 하나 보낸다 (G4 기본대로 재전송 끔).
   - STB Low (기본) → **ACK 오류(lec 3)**: 우성이 TX → TCAN3403 → 버스 → RX 로 되돌아왔다. TX · RX 핀 · 트랜시버 · 종단 경로가 산다.
   - `gpio write 0 1` (STB High) → **BIT0 오류(lec 5)**, TEC 136: 대기라 되돌아오지 않는다. STB High = 대기 확인.

## 막혔던 지점

1. **R38 의 루프백이 1000 개 중 69 개만 맞았다.** 시험 코드가 큐가 빈 채로 `canMsgRead` 를 계속 불렀다. `qbufferRead` 는 칸을 복사한 뒤 비었는지 보므로, 그 사이 수신 인터럽트가 칸을 채우면 낡은 내용을 읽은 것으로 돌려준다. qbuffer 는 단일 생산자 · 단일 소비자 링이라 **`canMsgAvailable` 을 먼저 보고 읽으면** 문제가 없다 (사용자 지적, G4 ap 도 그렇게 쓴다). qbuffer.c · `canMsgRead` 는 G4 그대로 두고 시험 코드를 고쳤다.
2. **SOF 시각이 모두 엉뚱했다.** G4 처럼 TIM3 을 외부 시각으로 켰는데, 받은 시각이 보낸 시각보다 900 µs 앞섰다. `TSCV` 를 찍어 보니 TIM3 이 아니라 **TIM2 아래 16 비트와 같이 갔다** (t0 하위 59394, SOF 59422 = 28 µs 뒤). TIM3 을 지우고 TIM2 를 그대로 쓴다.
3. **TEC 가 닫고 다시 열어도 남았다** (R38). `HAL_FDCAN_DeInit` 은 오류 카운터를 지우지 않는다. G4 도 열 때 RCC 리셋을 한다 → `canMspInit` 에서 `HAL_RCC_FDCAN_Reset()`.
4. `HAL_FDCAN_ErrorCallback` 은 `USE_HAL_FDCAN_GET_LAST_ERRORS` 가 1 이어야 불린다 (HAL2 IRQ 처리기의 `#if` 안).
5. HAL2 는 표준 ID 의 `<< 18` · `>> 18` 을 스스로 한다. 원래 ID 를 그대로 넣는다.
6. `tools/format_diff.py` 는 새 파일을 통째로 바뀐 것으로 보고 포맷한다. 복사한 `can.h` · `gpio.h` 가 원본과 달라져 다시 복사했다. **복사한 공용 헤더에는 돌리지 않는다.**

## 검증 방법

```
cmake --build build --target flash-cdc
# CLI (CDC 0)
can test 1000        # result : loopback 12000/12000 PASS, echo PASS
gpio write 0 1       # STB 대기
can test 10          # echo FAIL (lec 5) 이 맞다
gpio write 0 0
can open test        # canOpen() : True, LOOPBACK CAN_FD_BRS 1M / 5M
diff ~/hdd/git/stm32g4-fdcan/firmware/stm32g4-fdcan-fw/src/common/hw/include/can.h src/common/hw/include/can.h   # CAN_LOOPBACK_EXT 한 줄
```

## 확인 필요

- [ ] **실제 버스에서 다른 노드와 주고받기** — 상대가 없어 못 했다. 샘플 점 · 송신 지연 보상(2M ~ 5M) 은 루프백으로는 의미가 없다.
- [ ] `can read_test` · `can send_test` — 키를 누를 때까지 도는 명령이라 이번 스크립트로는 돌리지 않았다. 보드에서 직접.
- [ ] 송신 확인(`canSetTxConfirm`) · 필터 바꾸기 · `canSetTiming` · bus-off 자동 복구 — 코드는 G4 그대로지만 C5 에서 돌려 보지 않았다. 66b 에서 PC 명령으로.
- [ ] PSI 80 MHz 의 지터가 실제 버스 5M 에서 문제 없는지.
- [ ] G4 `canInfoPrint` 의 오타 (250K · 500K 를 "250" 으로 찍음) 는 이 저장소에서만 고쳤다 (사용자 결정, 2026-12-13). stm32g4-fdcan 쪽은 그대로.
- [ ] FDCAN1 (확장 핀, 트랜시버 없음) — 트랜시버를 붙일 때.
