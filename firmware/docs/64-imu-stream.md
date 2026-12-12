# 64-1. IMU 스트림 — 보드에서 GUI 까지 연속 데이터 길

> **64-1 끝 (2026-12-13, V261213R34, 실제 보드 확인).** 64 의 앞 절반: 펌웨어 IMU 모듈이 raw 표본을 STREAM 패킷으로 보내고, GUI 가 받아 범용 그래프로 그린다. 뒤 절반(64-2: 3D 상자 · 기본 필터 · Yaw 0 · 자이로 보정)은 [64-imu-attitude](64-imu-attitude.md) 설계를 따른다.
> 관련: [61](61-device-protocol.md) 7절 스트림 규격 · [63](63-dev-module.md) dev · [31](31-imu.md) IMU 드라이버 · [60](60-gui-architecture.md) 4절 확장 1 단계

![실제 보드 IMU 스트림](../../software/baram-xiao-c5/docs/images/64-board-imu-stream-dark.png)

---

## 1. 나누기

| 단계 | 펌웨어 | GUI | 끝나면 보이는 것 |
|---|---|---|---|
| **64-1 스트림 길** ✅ | dev 에 스트림 표 · 버퍼, cmd 가 STREAM 패킷을 보낸다. `board/imu` 모듈이 표본을 넣는다 | `proto` 에 STREAM_DESC · STREAM, 백엔드 받기, **범용 그래프 패널** (60 4절 1 단계) | 실제 보드 IMU 7 채널이 그래프로 흐른다. 놓친 패킷 수 |
| **64-2 IMU 화면** | (없음 — 64-1 의 스트림 그대로) | IMU 전용 패널: 3D 상자, 보완 · Mahony, roll · pitch · yaw, Yaw 0 · 자이로 보정 | 보드를 기울이면 상자가 따라 돈다 |
| **64-3 FIFO · DMA** (제안) | 칩 FIFO 워터마크로 묶어 읽기, I2C 인터럽트 · DMA | (없음) | 833 Hz 이상에서 CPU 몫이 준다. 6절 |

ODR · 범위 · 히터를 GUI 에서 바꾸는 것은 파라미터(65)가 생긴 뒤. 그때까지는 CLI `imu odr` 등으로 바꾸고 스트림을 다시 켠다 (켤 때 GUI 가 STREAM_DESC 를 다시 읽는다).

## 2. 펌웨어 — 누가 무엇을

```
 board/imu (스레드, AboveNormal)               common/cmd (스레드, 1 ms 폴링)
   INT1 → hw imu 콜백 → 세마포어                  ├─ STREAM_DESC · START · STOP → cmd_dev → dev
   imuRead() 14 B, 시각 = INT1 때 micros         └─ 매 바퀴: cmdDevUpdate() — dev 에 찬 묶음이 있으면
   devStreamPush(stream, 표본, drdy_us) ──▶ dev ◀──  꺼내서 cmdSend(TYPE STREAM) 로 보낸다
                              (스트림 표 · 묶음 버퍼 두 개)
```

- **dev 는 여전히 아무것도 보내지 않는다** (63 2절). 묶음을 쥐고 있다가 cmd 가 꺼내 간다. 방향은 63 그대로: 기능 모듈 → dev, cmd → dev. (사용자 결정, 2026-12-13)
- **cmd 가 보내는 까닭**: CDC 1 에 패킷을 쓰는 곳을 늘리지 않는다 (log · cmd 둘, `uartLock`). STREAM 도 cmd 패킷 형식이라 `cmdSend()` 를 그대로 쓴다.
- **보내기 전용 `cmd_tx`**: 받기 쪽 `cmd_t` 의 버퍼는 반쯤 받은 명령을 쥐고 있을 수 있다 (`cmdReceivePacket` 이 같은 버퍼에 한 바이트씩 쌓는다). 그래서 스트림은 같은 드라이버에 꽂은 두 번째 `cmd_t` 로 보낸다 (1 KB 더).
- 묶음: 스트림마다 1 KB 버퍼 두 개(쓰는 쪽 · 보낼 쪽). 표본이 패킷을 채우거나 · **10 ms** 가 지나거나 · **표본을 놓치면** 보낼 쪽으로 넘긴다. 넘기는 곳만 `taskENTER_CRITICAL`. 보낼 쪽이 아직 안 나갔으면 쓰는 쪽을 버리고 seq 만 올린다 (61 7절).
- **연결이 끊기면 모두 멈춘다** (61 7절): cmd 스레드가 `cdcIsConnect(CDC 1)` 이 거짓이거나 `cdcGetOpenCount` 가 바뀌면 `devStreamStopAll()`.

### 등록 — 63 의 `dev_mod_t` 에 스트림 설명을 붙인다

```c
typedef struct { char name[12]; char unit[8]; float scale; float offset; } dev_ch_t;   // 화면 = (원시 + offset) × scale

typedef struct
{
  uint8_t   sample_type;   // DEV_SAMPLE_I16 …
  uint8_t   ch_count;
  dev_ch_t *p_ch;          // RAM — 범위를 바꾸면 모듈이 scale 을 고친다
  float     rate_hz;       // 공칭. 패킷의 dt_us 는 잰 값
  uint8_t   id;            // devAdd 가 채운다
  uint8_t   mod_idx;       // devAdd 가 채운다
} dev_stream_t;

// dev_mod_t 에 더했다
  dev_stream_t *p_stream;  // 없으면 NULL (HAS_STREAM 비트와 같이)
```

- 스트림 번호(id) = 등록 순서 (모듈 idx 와 같은 규칙). 지금은 IMU 하나라 0. `DEV_STREAM_MAX` 4.
- `devStreamPush(p_stream, p_sample, time_us)` — 켜져 있지 않으면 바로 돌아온다. IMU 모듈은 스트림이 꺼져 있으면 읽지도 않는다 (스트림을 안 볼 때 I2C 0).
- DEV_INFO: 스트림이 하나라도 있으면 `STREAM` 비트, `stream_count`. `stream_bw` 는 아직 0 (확인 필요).
- 버퍼 RAM: 스트림 4 개 × 2 KB + 보내기 `cmd_t` 1 KB. 63 의 RAM 107,728 B → 117,504 B (248 KB 의 46 %).

### IMU 모듈 (`board/imu/imu_mod.c`)

- 스레드 하나(`_HW_DEF_THREAD_IMU_PRI` AboveNormal, 1 KB). hw `imu` 에 `imuSetCallBack()` 을 더해 INT1 데이터 준비에서 세마포어를 준다 — hw → ap 반대 방향은 콜백 (13 규칙). hw `imu` 와 이름이 같은 모듈이라 공개 함수는 없다.
- 깨어날 때마다 `imuRead()` (14 B) → 7 채널 `i16` (acc x y z · gyro x y z · temp) 로 `devStreamPush`. 설정(ODR · 범위)이 바뀌었으면 채널 scale · `rate_hz` 를 먼저 고친다.
- **기본 ODR 833 → 208 Hz** (사용자 결정, 2026-12-13). I2C 폴링 읽기라 CPU 를 쥔다: 실측 208 Hz 9 %, 833 Hz 37 % (5절).
- 채널: acc `g` scale = acc_scale, gyro `dps` scale = gyro_scale, temp `°C` scale = 1/256 · offset = 25 × 256 = 6400.
- 칩을 못 찾으면 ENABLED · 스트림 없이 목록에만 올린다.

## 3. 시각 — 표본 간격을 믿을 수 있게

IMU 는 시간 간격이 중요하다 (자이로 적분 · 필터). 사용자 질문(2026-12-13)에 따라 이렇게 했다:

1. **표본 시각 = INT1 인터럽트 때의 `micros()`** (`imu_raw_t.drdy_us`). 스레드가 깨어 I2C 로 읽는 때는 수십 ~ 수백 µs 흔들리지만 인터럽트 시각은 칩이 표본을 만든 때에 가깝다.
2. **`dt_us` 는 공칭이 아니라 잰 값** = 패킷 첫 · 마지막 표본 시각 차 / (n − 1). 칩 ODR 은 보드 클록과 조금 다르다 (실측 207.87 Hz, 833 → 831.6 Hz).
3. **표본을 놓치면 패킷을 끊는다** (간격 > 1.5 × 공칭). 그래서 한 패킷 안은 늘 고른 간격이고 `t0 + k × dt` 가 곧 표본 시각이다. 빈 곳은 GUI 가 패킷 사이 `t0` 로 안다 (`gaps`).
4. **`micros()` 를 TIM2 로 바꿨다** (사용자 제안, 2026-12-13). 4절.

## 4. 막혔던 것 — 인터럽트 안의 `micros()` 가 1 ms 뒤로 갔다

처음 시험에서 패킷 사이 `t0` 이어짐이 가끔 −999 µs 어긋났다 (10 s 에 몇 번). 예전 `micros()` 는 `millis()`(SysTick 인터럽트가 올리는 HAL 틱) + `SysTick->VAL` 로 만들었다. SysTick 은 가장 낮은 우선순위(15)이고 EXTI13(INT1)은 6 이라, INT1 인터럽트 안에서는:

- VAL 은 이미 다시 돌았는데 SysTick 인터럽트가 **대기 중**이라 `millis()` 가 아직 안 올랐다 → 1 ms 뒤. `SCB->ICSR` 의 `PENDSTSET` 을 보고 1 ms 를 더해 고쳤더니 줄었다 (6285 표본에 2 번).
- 남은 것: SysTick 처리기에 **이미 들어가** 대기 플래그는 지워졌는데 `HAL_IncTick()` 전에 EXTI 가 끼어든 경우. 소프트웨어로는 막을 길이 없다.

**TIM2(32 비트)를 1 MHz 자유 계수기로 돌리고 `micros()` = `TIM2->CNT`** 로 바꿨다 (`bsp.c` `microsInit`, 분주 = PCLK1 / 1 MHz − 1). 레지스터 하나라 어디서 불러도 어긋나지 않는다. u32 µs 라 71.6 분마다 넘치는 것은 예전과 같다. 그 뒤 60 s · 12,569 표본에 어긋남 0, 표본 간격 4807 ~ 4813 µs, 패킷 사이 이어짐 −2 ~ +5 µs. TIM2 · TIM3 · TIM4 · TIM5 가 32 비트이고 다른 곳에서 TIM2 를 쓰지 않는다. 부트로더는 인터럽트 안에서 `micros()` 를 쓰지 않아 그대로 두었다.

## 5. 결과 (2026-12-13, V261213R34)

| 시험 | 결과 |
|---|---|
| pyserial: DEV_INFO | flags 0x0016 (FW_UPDATE · STREAM · FW_STAGE) |
| STREAM_DESC 0 | mod_idx 2, 7 채널 `i16`, 208 Hz, acc 0.000122 g · gyro 0.07 dps · temp 1/256 °C + 6400 |
| 없는 스트림 (DESC · START 5) | `ERR_STREAM_ID` 0x0054 |
| 208 Hz, 60 s | 4,774 패킷 · 12,569 표본, 보드 시각으로 207.90 Hz, 놓친 패킷 0, 빈 곳 0, 패킷당 2 ~ 3 표본 |
| 833 Hz, 12 s | 10,058 표본, 831.59 Hz, 놓친 패킷 0, 패킷당 8 ~ 10 표본, dt 1202 ~ 1203 µs |
| CPU (`thread info`, 스트림 켬) | 208 Hz **9 %**, 833 Hz **37 %** (2 절의 어림과 같다) |
| STOP 뒤 | STREAM 패킷 0 |
| CLI `dev stream` | 켜짐 · 표본 · 보낸 · 버린 · 실패 · 끊은 수 — 버린 0 · 실패 0 · 끊은 0 |
| GUI 실제 보드 | IMU 패널: g · dps · °C 세 띠, 207.9 Hz, 놓침 0. 보드를 움직이면 acc · gyro 가 따라 바뀐다 (첫 캡처, 자이로 y ±500 dps). 위 그림은 가만히 놓인 보드 |
| GUI 가상 장치 | 천천히 기울고 도는 움직임 + 잡음, 208 Hz (Light · 한국어 [그림](../../software/baram-xiao-c5/docs/images/64-virtual-imu-stream-light.png)) |
| GUI 검사 | `cargo test` proto 12 · core 20 · app 7, clippy 0, no_std 빌드 |

정지 상태 원시값(208 Hz, 3 s): 가속도 std 7 ~ 21 LSB(1 ~ 3 mg), 자이로 std 17 ~ 59 LSB(1.2 ~ 4.1 dps), **온도 std 670 LSB(2.6 °C), 약 4 표본마다 계단** — 31 확인 필요의 온도 잡음 그대로다. 그래프의 온도 띠가 20 ~ 30 °C 로 튀는 것은 스트림 문제가 아니다.

## 6. GUI

| 층 | 한 것 |
|---|---|
| `proto` (`stream.rs`) | `SampleType` · `ChDesc`(28 B, `value()` = (원시 + offset) × scale) · `StreamDesc` · `StreamData`(seq · t0 · dt · n · 표본, `value(k, c)` · `time_us(k)`) 풀기 · 만들기 + 시험 2 |
| 백엔드 | 연결 때 `stream_count` 만큼 STREAM_DESC. `Job::StreamStart` = STREAM_DESC 다시 읽기 → `Event::StreamDesc` → START → `Event::StreamOn`. 받기 스레드가 TYPE 0x07 을 `Event::Stream(id, DATA)` 로 |
| `core` (`series.rs`) | 시계열 버퍼: 보드 시각(u32 µs 넘침을 이어 붙인 초)으로, 30 s 남긴다. seq 빈 곳 = 놓친 패킷, `t0` 가 앞 패킷 끝 + dt/2 보다 늦으면 빈 곳. 잰 주기, 최소 · 최대, 그리기용 칸마다 최소 · 최대(`envelope`) + 시험 3 |
| 화면 (`panels/stream.rs`) | 스트림마다 범용 그래프 패널. 같은 단위끼리 한 띠, 창 2 · 5 · 10 s, 일시정지, 끝 = 마지막 표본 0 s. 켜기 · 끄기 버튼은 같은 폭, 범례 값은 글자 수 고정 — 소수 자릿수 = 1 LSB 가 보이는 만큼, 정수 자릿수 = 원시 형 끝값의 화면 값 (값이 바뀌어도 좌우로 흔들리지 않게, 사용자 지적 2026-12-13). 자동 Y 범위(넓히기는 바로, 좁히기는 1 초 뒤, 잡음만 있으면 너무 확대하지 않음). 잰 주기 · 공칭 · 표본 · 놓침 · 빈 곳. 다시 연결되면 켜 두었던 스트림을 다시 켠다 (60 5절) |
| 가상 장치 | IMU 7 채널: roll · pitch 가 천천히 흔들리고 yaw 가 돈다 + 잡음, 10 ms 마다 묶어 보냄. 시험 1 |
| 캡처 | `BARAM_XIAO_C5_SCREENSHOT_STREAM=1` 이면 연결 뒤 스트림을 모두 켠다 |

### FIFO · DMA 는 언제 (사용자 질문, 2026-12-13)

> **64-3 에서 했다** → [64-imu-fifo](64-imu-fifo.md) (CPU 833 Hz 37 → 1 %).

64-1 에는 넣지 않았다. 208 Hz 9 % 면 64-2(필터 · 3D 상자)에 충분하다. **64-3 으로 64-2 다음에** 두고, 칩 FIFO 를 먼저 한다: 워터마크 인터럽트에서 여러 표본을 한 번에 읽어 I2C 트랜잭션 수가 표본 수만큼 준다. FIFO 표본은 칩 클록 간격이라 스레드가 늦어도 놓치지 않는다. 그다음 I2C 인터럽트 · DMA 로 전송 동안 CPU 를 놓아준다 (FIFO 로 한 번에 수백 B 를 읽을 때 효과가 크다). 64-2 의 필터가 833 Hz 이상을 원하면 64-2 앞으로 당긴다.

## 7. 검증 방법

```bash
# 펌웨어
cmake --build build --target flash-cdc            # 앱 → 외부 플래시 슬롯 → 부트로더가 옮김
# CLI (CDC 0)
dev list                                          # IMU flags 0x11 (HAS_STREAM | ENABLED)
dev stream                                        # 켜짐 · 표본 · 보낸 · 버린 · 실패 · 끊은
dev start 0 / dev stop 0                          # CLI 로 켜기 (CDC 1 을 열어 둔 상태에서)
imu odr 833 → thread info                         # CPU 몫
# GUI
cargo run -p baram-xiao-c5                        # PANELS 의 Start
```

pyserial 로 CDC 1 에 START → 몇 초 받기 → 패킷 seq · `t0 + n × dt` 이어짐 · 받은 표본 / 보드 시간을 본다 (5절의 수는 이 방법).

## 정한 것 (사용자, 2026-12-13)

- [x] STREAM 패킷을 **cmd 스레드가 dev 에서 꺼내 보내는** 방식 (2절)
- [x] 채널에 `offset` 더하기, 순서는 **(원시 + offset) × scale** (61 7절)
- [x] IMU 기본 ODR 208 Hz
- [x] 64 를 64-1(스트림 길 + 범용 그래프) · 64-2(IMU 전용 화면)로 나눠 차례로
- [x] `micros()` 는 하드웨어 타이머(TIM2)로 (4절)
- [x] FIFO · DMA 는 64-3 으로, 64-2 다음 (6절)
- [x] PANELS 를 모듈별 탭으로 (아래 TERMINAL · LOG 와 같이) — 64-2 에서 IMU 3D 상자와 같이 한다. 지금은 스트림 패널이 위아래로 높이를 나눠 가진다

## 확인 필요

- [ ] **GUI 손 확인**: 일시정지 · 창 바꾸기 · 켜고 끄기를 여러 번, 스트림을 켠 채 `flash-cdc` · 뽑았다 꽂기 → 다시 붙으면 다시 켜지는지 (60 5절). 코드는 있으나 손으로 해 보지 않았다
- [ ] GUI 에서 833 Hz 로 오래 (pyserial 로만 12 s 봤다). 그래프 그리기 비용
- [ ] `stream_bw` 가 아직 0. CDC 1 처리량(935 KB/s, 22)에서 정할지, 켤 때 `ERR_STREAM_BW` 를 쓸지 — 스트림이 둘 이상 될 때 (65 · 66)
- [ ] `MOD_EVENT DESC_CHANGED` 를 보내지 않는다. CLI 로 ODR 을 바꾸면 GUI 는 다음 켜기 때 다시 읽는다. 그사이 dt 는 잰 값이라 시각은 맞지만 공칭 주기 · scale 이 옛 것일 수 있다 (65 파라미터와 함께)
- [ ] 칩 자체 타임스탬프(LSM6DS3TR-C `TIMESTAMP0..2`, 25 µs)는 쓰지 않았다. I2C 를 한 번 더 읽어야 한다. 64-3 의 FIFO 에서 함께 본다
- [ ] 10 ms 묶음이 64-2 의 필터 · 3D 상자에 충분히 매끄러운지
- [ ] 31 의 자이로 · 온도 잡음 — 그래프에서도 정지 상태 자이로 std 1 ~ 4 dps, 온도 2.6 °C 로 보인다. 원인은 31 확인 필요 그대로
