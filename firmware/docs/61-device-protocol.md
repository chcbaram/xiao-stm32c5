# 61. 장치 프로토콜 — 보드가 자기를 설명하는 규격 (초안)

> GUI(`baram-xiao-c5`)와 펌웨어가 USB CDC 로 주고받는 규격. 패킷은 baram-can-studio · FRDM-IMXRT1186 부트로더와 같은 `02 FD` 형식이다. 그 위에 **모듈 · 스트림 · 파라미터**로 보드가 자기를 설명하게 해서, GUI 를 고치지 않고 기능을 더할 수 있게 한다([60](60-gui-architecture.md) 4절). **이 문서는 초안이다.** 62 · 63 에서 구현하며 판 1 로 굳힌다. 굳힌 뒤에는 바이트를 바꾸지 않고 더하기만 한다.
> 관련: [60-gui-architecture.md](60-gui-architecture.md) · [40-boot-architecture.md](40-boot-architecture.md) 6절 (부트로더 명령)
>
> 출처: baram-can-studio `docs/15-device-protocol.md` (패킷 · 응답 규칙 · 오류 번호 · `DEV_INFO` · 기능 비트), FRDM-IMXRT1186 `rt1180-boot/tools/cmdproto.py` (부트로더 명령 번호).

---

## 0. 한눈에

- 패킷 하나 = `02 FD` + 헤더 7 B + DATA + 체크섬 1 B. PC 가 **CMD** 를 보내면 보드가 같은 번호로 **RESP** 한다.
- 보드는 연결 직후 **`DEV_INFO`** 로 자기 이름 · 판 · 기능 비트를, **`MOD_LIST`** 로 모듈 목록을 알린다.
- 모듈마다 **스트림**(연속 데이터)과 **파라미터**(설정 값)를 **설명과 함께** 내놓는다. GUI 는 설명만 보고 그래프와 입력 칸을 만든다.
- 연속 데이터는 응답 없이 **STREAM** 패킷으로 흘린다. 순번으로 놓친 것을 센다.
- 앱과 부트로더가 같은 패킷 · 같은 부트 명령을 쓴다. GUI 와 `download.py` 가 어느 쪽에 붙었는지는 `DEV_INFO.flags` 로 안다.

## 1. 패킷

baram-can-studio 15 의 2절과 바이트가 같다.

```text
offset  0     1     2     3..4     5..6     7..8     9..9+N-1   9+N
        STX0  STX1  TYPE  CMD      ERR      LEN      DATA       CHECKSUM
        0x02  0xFD  u8    u16      u16      u16      N 바이트    u8
```

- 정수는 모두 little-endian. 실수는 IEEE-754 `f32`.
- `CHECKSUM` = STX0 부터 DATA 끝까지 합의 2 의 보수(하위 8 비트).
- DATA 최대: PC → 보드 **264 B**, 보드 → PC **1024 B**. 부트로더만 PC → 보드 1024 B 를 받는다(`FW_WRITE` 1008 B 조각, [43](43-usb-download.md)).
- 쓰레기 바이트가 끼면 다음 `02 FD` 에서 다시 맞춘다. 체크섬이 틀리면 실행하지 않는다.
- 응답 규칙도 같다: 명령 하나에 응답 하나, 받은 순서대로. 모르는 명령은 `ERR_CMD_NO_CMD`. PC 는 응답을 500 ms 기다린다. 기다리는 동안 STREAM · EVENT · LOG 가 끼어 올 수 있다.

| TYPE | 값 | 방향 | 뜻 |
|---|---|---|---|
| CMD | 0x00 | PC → 보드 | 명령 |
| RESP | 0x01 | 보드 → PC | 응답 (`ERR` 0 = 성공) |
| EVENT | 0x02 | 보드 → PC | 알림 (요청 없이) |
| LOG | 0x03 | 보드 → PC | 사람이 읽는 로그 글자 |
| CAN | 0x05 | 보드 → PC | CAN 프레임 (`CAN_DATA` 한 프레임 · `CAN_RX` 레코드 묶음, 66b). baram-can-studio 와 같은 값 |
| **STREAM** | **0x07** | 보드 → PC | 스트림 표본 묶음 (7절). baram-can-studio 에서 쓰지 않는 값을 골랐다 |

## 2. 전송 — USB 컴포짓, CDC 두 채널

보드는 USB 컴포짓 장치 하나에 CDC 두 채널을 연다(로드맵 22 에서 처음부터 이렇게 만든다).

| 포트 | 인터페이스 이름 | 쓰는 것 |
|---|---|---|
| CDC 0 | `XIAO-C5 CLI` | **CLI 전용.** 사람이 baram-term 으로 명령을 치고 결과를 본다. 로그를 섞지 않는다 |
| CDC 1 | `XIAO-C5 DATA` | **로그와 데이터 교환.** 이 문서의 패킷 — LOG · CMD/RESP · STREAM · EVENT (GUI · `download.py`) |

- CLI 화면에 로그가 끼어들지 않아 명령 결과가 깨끗하다. GUI 는 CDC 1 하나로 로그와 데이터를 같이 받는다.
- 로그는 **CDC 1 이 열리기 전에도 링 버퍼에 쌓아 둔다**(부팅 로그). 포트가 열리면 쌓인 것부터 LOG 패킷으로 보낸다.
- GUI 없이 로그를 볼 때: CDC 0 에서 `log boot` · `log list` 로 버퍼를 찍거나, `python3 tools/cdc_log.py` 로 CDC 1 의 LOG 패킷을 글자로 풀어 본다 (22).
- macOS 에서는 `/dev/cu.usbmodemXXXX1`(CLI) · `...3`(DATA) 처럼 번호만 다르게 잡힌다. GUI · 도구는 USB 인터페이스 이름(또는 인터페이스 번호)으로 포트를 고른다. macOS 의 pyserial 은 인터페이스 이름을 주지 않아서 `cdc_log.py` 는 번호가 큰 쪽을 DATA 로 고른다.
- VID:PID 는 지금 개발용 `CAFE:40C5` 다 (22). 공개 배포 전에 정한다.
- `baram-xiao-c5` 는 **두 포트를 함께 연다**: CDC 1 은 패킷으로, CDC 0 은 터미널 패널(VT100)로. 그래서 별도 시리얼 터미널 없이 GUI 하나로 CLI 까지 쓴다([60](60-gui-architecture.md) 7절). 두 포트는 USB 일련번호(칩 UID)로 같은 보드인지 묶는다.
- 부트로더도 같은 구성을 쓴다. 크기가 모자라면 부트로더만 CDC 1(패킷) 하나로 줄인다(41).

## 3. 명령 번호

**이 번호는 이 보드와 `baram-xiao-c5` 사이에서만 쓴다** (2026-12-12 정함). baram-can-studio 와 맞추지 않는다.

- 패킷 형식(`02 FD`)만 같고 명령 번호는 따로다. baram-can-studio 는 `DEV_INFO` 가 0x0120 이고 부트 명령도 0x0001 · 0x0007 ~ 0x000E 로 판 1 번호를 쓴다. 부트 번호를 FRDM `cmdproto.py` 에 맞추는 순간 baram-can-studio 와는 어차피 겹친다. 둘 다 맞출 수 없으니 부트 도구를 가져다 쓸 수 있는 쪽을 고른다.
- 그래서 부트 명령은 FRDM 과 같게 둔다. `cmdproto.py` · `download.py` 를 거의 그대로 쓸 수 있다(43).
- CAN 명령만은 예외로 **페이로드를 baram-can-studio 와 같게** 두고 번호만 `0x0300` 대역으로 옮긴다. GUI 가 baram-can-studio 의 `proto` · `core` 크레이트를 그대로 쓰기 위해서다.
- baram-can-studio 가 이 보드에 붙을 일은 없다. 붙어도 `DEV_INFO`(0x0120)에 `ERR_CMD_NO_CMD` 로 응답하므로 판 1 보드로 오인하는 정도이고, 보드에 해가 되는 명령을 보내지는 않는다.

| 범위 | 쓰는 곳 |
|---|---|
| `0x0000` ~ `0x00FF` | **부트 · 업데이트** — FRDM `cmdproto.py` 와 같은 번호 (`INFO` 0x0000, `VERSION` 0x0001, `FW_BEGIN` ~ `FW_JUMP` 0x0002 ~ 0x0009, `RESET` 0x0021). 앱도 `FW_BEGIN` · `FW_WRITE` · `FW_END` 를 같은 번호로 받아 **외부 플래시 새 이미지 슬롯**에 쓴다 (46, 주 경로). 앱이 `FW_UPDATE` 를 받으면 부트로더로 간다 (43, 예비 경로) |
| `0x0100` ~ `0x01FF` | **장치 공통** — 이 문서 4~8절 |
| `0x0200` | **`MOD_CMD`** — 모듈 전용 명령 (8절) |
| `0x0201` ~ `0x02FF` | 예약 |
| `0x0300` ~ `0x03FF` | **CAN** — baram-can-studio(판 2)와 **페이로드가 같은** CAN 명령. 번호 = `0x0300 + (baram-can-studio 번호 − 0x0110)`: `CAN_OPEN` 0x0300, `CAN_CLOSE` 0x0301, `CAN_DATA` 0x0302, `CAN_ERR_INFO` 0x0303, `CAN_SET_FILTER` 0x0304, `CAN_GET_FILTER` 0x0305, `CAN_RX` 0x0311, `CAN_STAT` 0x0312, `CAN_PERIODIC_SET/STOP/STAT` 0x0313~0x0315, `CAN_TIMING_SET/GET/CONST` 0x0316~0x0318. 채널 번호는 페이로드 안의 것을 쓴다 ([60](60-gui-architecture.md) 9절, 66b) |
| `0x0400` ~ | 예약 |

| 번호 | 이름 | 절 |
|---|---|---|
| 0x0100 | DEV_INFO | 4 |
| 0x0101 | MOD_LIST | 5 |
| 0x0110 | STREAM_DESC | 7 |
| 0x0111 | STREAM_START | 7 |
| 0x0112 | STREAM_STOP | 7 |
| 0x0120 | PARAM_DESC | 6 |
| 0x0121 | PARAM_GET | 6 |
| 0x0122 | PARAM_SET | 6 |
| 0x0130 | MOD_EVENT (TYPE=EVENT) | 8 |
| 0x0200 | MOD_CMD | 8 |

## 4. DEV_INFO (0x0100)

요청 DATA 없음. 응답:

| off | 크기 | 필드 | 뜻 |
|---|---|---|---|
| 0 | 2 | proto | 이 규격의 판. 처음은 **1** |
| 2 | 2 | flags | bit0 `BOOTLOADER` (부트로더가 응답했다), bit1 `FW_UPDATE` (부트 명령을 받는다), bit2 `STREAM`, bit3 `PARAM`, bit4 `FW_STAGE` (앱이 외부 플래시에 받아 둔다 — `download.py` · GUI 는 이 비트가 있으면 앱에 그대로 보낸다), 나머지 예약 |
| 4 | 12 | uid | 칩 고유 번호 |
| 16 | 32 | model | `XIAO-STM32C5`, ASCII, 0 채움 |
| 48 | 32 | version | 펌웨어 판 글자 (예: `V261212R1`) |
| 80 | 1 | mod_count | 모듈 수 |
| 81 | 1 | stream_count | 스트림 수 |
| 82 | 2 | param_count | 파라미터 수 |
| 84 | 4 | stream_bw | 보드가 감당하는 스트림 총량 (B/s). GUI 가 ODR 을 고를 때 참고 |

PC 는 뒤에 더 붙은 바이트를 무시한다. 판을 올리지 않고 필드를 더할 수 있다.

## 5. MOD_LIST (0x0101) — 모듈 목록

요청: `u8 start` (몇 번째 모듈부터). 응답: `u8 count` + 아래 항목 × count (한 응답에 들어가는 만큼, PC 는 count 가 0 일 때까지 다시 묻는다).

| off | 크기 | 필드 | 뜻 |
|---|---|---|---|
| 0 | 1 | idx | 모듈 번호 (보드 안에서 0 부터). 다른 명령은 이 번호로 모듈을 가리킨다 |
| 1 | 2 | kind | 모듈 종류 (9절 표). GUI 가 전용 패널을 고르는 열쇠 |
| 3 | 1 | inst | 같은 종류의 몇 번째 (ADC 가 둘이면 0 · 1) |
| 4 | 1 | ver | 모듈 판. 전용 패널이 모르는 판이면 범용 패널로 |
| 5 | 1 | flags | bit0 `HAS_STREAM`, bit1 `HAS_PARAM`, bit2 `HAS_EVENT`, bit3 `HAS_CMD`, bit4 `ENABLED` |
| 6 | 16 | name | 화면에 보일 이름, ASCII (예: `IMU`, `LIGHT A0`) |
| 22 | 4 | pins | 쓰는 XIAO 핀 (D 번호 0~15, 없으면 0xFF). 핀 배치도에 표시하고, **두 모듈이 같은 핀을 쓰면 GUI 가 경고**한다 |

## 6. 파라미터

### PARAM_DESC (0x0120)

> 구현: 65-1 (2026-12-13) — [65-param](65-param.md). 첫 파라미터는 IMU ODR · 범위 (`ENUM`).

요청: `u16 id`. 응답:

| off | 크기 | 필드 | 뜻 |
|---|---|---|---|
| 0 | 2 | id | |
| 2 | 1 | mod_idx | 어느 모듈의 것인지 |
| 3 | 1 | type | 0 `BOOL` · 1 `INT` · 2 `FLOAT` · 3 `ENUM` · 4 `ACTION`(누르면 실행) · 5 `TEXT`(읽기 전용 글자) |
| 4 | 1 | flags | bit0 `RO` (읽기 전용), bit1 `PERSIST` (보드가 저장 영역에 저장), bit2 `LIVE` (값이 저절로 바뀐다, GUI 가 주기로 다시 읽는다) |
| 5 | 1 | widget | 0 자동 · 1 슬라이더 · 2 숫자 칸 · 3 켜기 버튼 |
| 6 | 16 | name | 예: `ODR`, `Heater` |
| 22 | 8 | unit | 예: `Hz`, `%`, `g` |
| 30 | 4 | min | f32 |
| 34 | 4 | max | f32 |
| 38 | 4 | step | f32 (0 이면 연속) |
| 42 | ~ | labels | `ENUM` 일 때 `|` 로 나눈 선택지, 0 으로 끝 (예: `12.5|26|52|104|208|416|833|1666`) |

### PARAM_GET (0x0121) · PARAM_SET (0x0122)

- GET 요청: `u16 id`. 응답: `u16 id` + `value` 8 B.
- SET 요청: `u16 id` + `value` 8 B. 응답: `u16 id` + **실제로 들어간** `value` (보드가 범위에 맞춰 고쳤을 수 있다).
- `value` 8 B: `BOOL` · `INT` · `ENUM`(선택지 번호) 은 `i32` + 0 4 B, `FLOAT` 는 `f32` + 0 4 B, `ACTION` 은 무시, `TEXT` 는 GET 응답에 글자를 이어 붙인다.
- 범위 밖이면 `ERR_PARAM_RANGE`, 읽기 전용이면 `ERR_PARAM_RO`.

## 7. 스트림

### STREAM_DESC (0x0110)

요청: `u8 id`. 응답:

| off | 크기 | 필드 | 뜻 |
|---|---|---|---|
| 0 | 1 | id | 스트림 번호 |
| 1 | 1 | mod_idx | |
| 2 | 1 | ch_count | 채널 수 (최대 16) |
| 3 | 1 | sample_type | 0 `i16` · 1 `i32` · 2 `f32` · 3 `u16` (모든 채널 같은 형) |
| 4 | 4 | rate_hz | 지금 표본 주기 (Hz, f32) |
| 8 | 28 × ch_count | ch | 채널마다: name 12 B · unit 8 B (UTF-8, 0 으로 채움) · scale f32 · offset f32 |

- 화면 값 = **(원시 값 + offset) × scale**. offset 은 원시 단위. 예: IMU ±4 g, `i16` → scale = 0.000122 g, offset 0. 온도(LSM6DS3TR-C) → scale = 1/256 °C, offset = 6400 (= 25 °C × 256). offset 은 64 에서 더했다 (배율만으로 온도를 못 나타내서, 2026-12-13).
- 주기나 범위가 바뀌면(파라미터로) 보드가 `MOD_EVENT` `DESC_CHANGED` 를 보내고, GUI 는 STREAM_DESC 를 다시 읽는다. **지금은 `DESC_CHANGED` 가 없다**: GUI 가 `PARAM_SET` 응답 뒤에 스트림 설명을 다 다시 읽는다 ([65](65-param.md), 2026-12-13 확인).

### STREAM_START (0x0111) · STREAM_STOP (0x0112)

요청: `u8 id`. 응답 DATA 없음. 연결이 끊기면 보드는 모든 스트림을 멈춘다.

### STREAM 패킷 (TYPE=0x07, CMD = 스트림 번호)

![스트림 — 센서 표본이 묶음 버퍼 · STREAM 패킷을 거쳐 GUI 그래프가 되기까지](images/stream-flow.svg)

| off | 크기 | 필드 | 뜻 |
|---|---|---|---|
| 0 | 2 | seq | 패킷 순번 (스트림마다, 넘치면 0 부터). 빠진 수 = 놓친 패킷 |
| 2 | 4 | t0_us | 첫 표본 시각 (보드 µs, 넘치면 0 부터). 표본이 만들어진 때 — IMU 는 데이터 준비 인터럽트 시각 |
| 6 | 4 | dt_us | 표본 간격 (µs). **보드가 잰 값**: (마지막 표본 시각 − 첫 표본 시각) / (n − 1). 표본 하나면 공칭 주기 |
| 10 | 1 | n | 표본 수 |
| 11 | ~ | samples | 표본 n 개, 표본마다 채널 순서대로 |

- 표본 k 의 시각 = `t0_us + k × dt_us`. **한 패킷 안의 표본은 늘 고른 간격이다**: 보드는 표본을 놓쳐 간격이 공칭의 1.5 배를 넘으면 그 자리에서 패킷을 끊는다. 빈 곳은 패킷 사이의 `t0_us` 로 보인다 (64, 2026-12-13).
- 1024 B 에 IMU 7 채널 `i16`(14 B)이면 한 패킷에 72 표본까지. 보드는 패킷이 차거나 10 ms 가 지나면 보낸다 (208 Hz 면 2 ~ 3 표본).
- 보낼 자리가 없으면 패킷을 통째로 버리고 seq 는 올린다 (GUI 가 놓친 것을 안다).

## 8. 모듈 전용 명령과 알림

- **`MOD_CMD` (0x0200)**: 요청 `u8 mod_idx` + `u8 op` + payload. 응답 `u8 mod_idx` + `u8 op` + payload. op 와 payload 는 모듈 종류마다 정하고, 그 모듈의 펌웨어 헤더와 `proto` 에 함께 적는다. 3 단계 전용 패널만 쓴다.
- 펌웨어에서는 모듈 전용 명령(`MOD_CMD`, 그리고 CAN 처럼 자기 번호 대역을 갖는 명령)을 모듈이 `dev_mod_t` 의 `process` · `update` 콜백으로 받는다 ([63](63-dev-module.md) 3절, 66b).
- **`MOD_EVENT` (0x0130, TYPE=EVENT)**: `u8 mod_idx` + `u8 code` + payload. 공통 code: 0 `DESC_CHANGED`, 1 `VALUE_CHANGED` (u16 param id), 2 `ERROR` (u16 오류 번호). 0x10 부터 모듈마다 (예: 버튼 `PRESSED` · `RELEASED`).

## 9. 모듈 종류 (`kind`)

| kind | 이름 | 보드 위 / 확장 핀 | 처음 스트림 · 파라미터 |
|---|---|---|---|
| 0x0001 | SYSTEM | 보드 | 파라미터: 업타임 · CPU 사용률 · 리셋 원인(TEXT), `Reset` · `Boot` (ACTION) |
| 0x0002 | LED | PB12 | 파라미터: 켜기 · 깜박 주기 |
| 0x0003 | BUTTON | PH2 (BOOT 버튼) | 알림: 눌림 · 뗌 |
| 0x0010 | IMU | I2C2 · PC13 | 스트림: acc x/y/z · gyr x/y/z, temp. 파라미터: ODR · 가속도 범위 · 자이로 범위 · 히터 % |
| 0x0011 | BATTERY | PA15 · PA4 | 스트림: VBAT. 파라미터: 측정 켜기 |
| 0x0012 | QSPI_FLASH | XSPI1 | 파라미터: JEDEC ID(TEXT), 시험 실행(ACTION) |
| 0x0020 | GPIO | D0~D10 | 파라미터: 핀마다 방향 · 값 · 풀업 |
| 0x0021 | ADC | A0~A3 | 스트림: 고른 핀들 |
| 0x0022 | PWM | D 핀 | 파라미터: 주파수 · 듀티 |
| 0x0023 | I2C_BUS | D4 · D5 | 파라미터: 스캔(ACTION), 찾은 주소(TEXT) |
| 0x0030 | CAN | FDCAN2 (확장 핀 FDCAN1 은 트랜시버를 붙이면) | 전용 명령 `0x0300` 대역(3절). GUI CAN-FD 탭 (66b). 긴 분석은 baram-can-studio |
| 0x0100 ~ 0x7FFF | 확장 보드 · 센서 | 확장 핀 | 새로 붙이는 것마다 하나씩 이 표에 더한다 |
| 0xFFFF | GENERIC | — | 전용 패널을 기대하지 않는다 (늘 범용 패널) |

## 10. 오류 번호

baram-can-studio 15 의 2절 표를 그대로 쓰고(`0x0000` OK, `0x000C` ~ `0x0011` 부트, `0x0020` ~ `0x0023` 패킷), 아래를 더한다.

| 값 | 이름 | 언제 |
|---|---|---|
| 0x0050 | MOD_INDEX | 없는 모듈 번호 |
| 0x0051 | PARAM_ID | 없는 파라미터 |
| 0x0052 | PARAM_RANGE | 범위 밖 값 |
| 0x0053 | PARAM_RO | 읽기 전용 |
| 0x0054 | STREAM_ID | 없는 스트림 |
| 0x0055 | STREAM_BW | 스트림을 더 켜면 `stream_bw` 를 넘는다 |

## 11. 시험

- `proto` 크레이트에 패킷 바이트 예시를 단위 시험으로 둔다. 펌웨어 쪽에서 같은 바이트를 만드는지는 63 에서 보드에 요청을 보내 응답 바이트를 비교한다.
- 가상 장치는 이 인코더로 만든 바이트를 보낸다([60](60-gui-architecture.md) 6절).

## 확인 필요

- [ ] 컴포짓 CDC 두 채널이 부트로더 64 KB 안에 들어가는지 — 안 되면 부트로더만 CDC 1 하나 (41)
- [ ] 스트림 묶음 주기와 USB 전송량 — IMU 1.66 kHz 까지 놓치지 않는지 (64)
- [ ] `PARAM_DESC` 의 고정 크기 칸(이름 16 B, 단위 8 B)이 모자라지 않은지 — 65 에서 실제 모듈로 써 보고 정한다
