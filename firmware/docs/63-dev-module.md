# 63. dev 모듈 — 보드가 GUI 에 자기를 설명하는 창구

> 설계를 사용자와 정하고(2026-12-13) 만들었다. 앱 V261213R33 에서 GUI 가 `DEV_INFO` · `MOD_LIST` 를 받아 MODULES 에 SYSTEM · BUTTON · LED 를 보인다 (9절).
> 61 은 GUI 가 보는 바이트 규격이고, 이 문서는 그 규격을 **펌웨어 안에서 누가 어떻게 만드는지**를 정한다.
> 관련: [61](61-device-protocol.md) 4 · 5 · 9절 · [60](60-gui-architecture.md) 4절 · [13](13-coding-rules.md) 코드 규칙

---

## 1. 용어 — "모듈" 이 두 가지다

| | **펌웨어 모듈** (지금 있는 것) | **장치 모듈** (61, GUI 가 보는 것) |
|---|---|---|
| 무엇 | 코드 묶음. `MODULE_DEF` 로 등록, init · update · 스레드 | 보드가 GUI 에 "이런 기능이 있다" 고 알리는 항목 |
| 예 | `cli` · `usb` · `log` · `cmd` · `boot` | SYSTEM · LED · BUTTON · IMU |
| 누가 셈 | `moduleInit()`, CLI `module` | dev, CLI `dev list`, GUI 의 MODULES 목록 |
| 번호 | 없음 | `idx` — PARAM · STREAM · MOD_CMD 가 이 번호로 가리킨다 |
| 들고 있는 것 | 함수 포인터 (init · update) | 종류(`kind`) · 판 · 이름 · 쓰는 핀, (65) 파라미터 · (64) 스트림 설명과 콜백 |

- 하나의 기능에 둘이 같이 있을 수 있다. IMU 는 **펌웨어 모듈 `imu`** (스레드로 칩을 읽는다)가 자기 init 에서 **장치 모듈 "IMU"** 를 dev 에 등록한다.
- 반대로 장치 모듈이 없는 펌웨어 모듈(`cli` · `usb` · `log`)이 많고, GUI 에 알릴 필요가 없다.
- 코드에서는 장치 모듈을 `dev_mod_t` 로 부른다. 문서에서 그냥 "모듈" 이라고 쓰면 어느 쪽인지 밝힌다.

## 2. dev 가 하는 일과 하지 않는 일

| 한다 | 하지 않는다 |
|---|---|
| 장치 모듈 표를 쥔다 (`devAdd()` 로 받는다) | 기능 모듈의 헤더를 include 하지 않는다 · 직접 부르지 않는다 |
| 장치 전체 정보를 만든다 — `DEV_INFO` (판 글자 · UID · 기능 비트 · 모듈 수) | 패킷을 받거나 보내지 않는다 (cmd 가 한다) |
| `MOD_LIST` 응답을 채운다 | 하드웨어를 직접 만지지 않는다 |
| (64 · 65) PARAM · STREAM · MOD_CMD 를 idx 로 찾아 그 모듈의 **콜백**으로 넘긴다 | 값의 뜻을 해석하지 않는다 (모듈이 한다) |
| CLI `dev info` · `dev list` (확인용) | |

## 3. 의존 방향

```
  기능 모듈 (system · led · button · imu · can …)
        │  devAdd(&desc)          ▲ 콜백: param get/set (65) · stream (64) · process · update (66b)
        ▼                         │
       dev ───────────────────────┘
        ▲
        │  devGetInfo() · devGetMod(idx) · (65) devParamGet/Set …
       cmd  (process/cmd_dev.c, 0x0100 ~ 0x02FF)
        │
        ▼
   hw (usb · uart — 패킷 송수신, UID)
```

- 기능 모듈 → dev, cmd → dev. **dev 는 어느 쪽도 부르지 않는다.** 반대 방향(dev 가 IMU 파라미터를 읽어야 할 때)은 모듈이 넘긴 설명 구조체의 함수 포인터로만 — CLAUDE.md "부르는 방향은 한쪽으로만, 반대는 콜백".
- cmd 는 지금 cmd → boot (부트 · 업데이트 명령) 하나다. 여기에 cmd → dev 가 나란히 붙는다. 번호 범위로 가른다: `0x0100 ~ 0x02FF` 는 `cmdDevProcess`, 나머지는 `cmdBootProcess`.
- **모듈 명령 (66b, 2026-12-13)**: 기능 모듈이 자기 명령을 받으려면 `dev_mod_t` 에 콜백 두 개를 걸어 `devAdd` 한다.
  - `bool (*process)(cmd_t *p_cmd)` — 장치 공통 명령이 아니면 `cmdDevProcess` 가 등록 순서대로 불러 본다. 맡는 명령이면 응답하고 true. 아무도 맡지 않으면 `cmdBootProcess` (없으면 `ERR_CMD_NO_CMD`).
  - `void (*update)(cmd_t *p_tx, bool is_connected)` — `cmdDevUpdate` 가 매 바퀴(1 ms) 부른다. 모듈이 먼저 보내는 패킷(EVENT · 데이터)은 받은 `p_tx` 로. CDC 1 이 끊기면 `is_connected` false.
  - `void (*attach)(cmd_driver_t *p_driver)` — cmd 가 채널을 연 뒤 `cmdDevAttach` 로 한 번. 자기 스레드에서 보내는 모듈(CAN)이 같은 드라이버에 자기 `cmd_t` 를 꽂는다 ([66b-can-thread](66b-can-thread.md)).
  - 둘 다 cmd 스레드 문맥. 방향은 cmd → dev → (콜백) 모듈 — 모듈은 cmd 를, cmd 는 모듈을 이름으로 부르지 않는다. 기능 하나가 모듈 파일 하나에 다 있게 된다 (stm32g4-fdcan 의 `.cmd_process` 섹션 표와 같은 생각).
  - 첫 사용처는 CAN 모듈 `board/can/can_m.c` (0x0300 대역). `cmd/process/` 에는 cmd 를 다른 계층으로 옮기는 것(`cmd_dev` · `cmd_boot`)만 둔다.

## 4. 등록 — `devAdd()`

```c
// ap/modules/dev/dev.h
typedef struct
{
  uint16_t kind;          // 61 9절 (DEV_KIND_xxx)
  uint8_t  inst;          // 같은 종류의 몇 번째
  uint8_t  ver;           // 모듈 판
  uint8_t  flags;         // DEV_MOD_HAS_STREAM · _HAS_PARAM · _HAS_EVENT · _HAS_CMD · _ENABLED
  char     name[16];      // ASCII
  uint8_t  pins[4];       // XIAO D 번호, 없으면 DEV_NO_PIN

  // (64 · 65 에서 더한다) const dev_param_t *p_param; uint16_t param_cnt; param_get · param_set 콜백,
  //                        const dev_stream_t *p_stream; …,  mod_cmd 콜백
} dev_mod_t;

bool devAdd(const dev_mod_t *p_mod);   // 표가 차면 false
```

```c
// ap/modules/led/led.c — 장치 모듈 하나를 알리는 펌웨어 모듈
static const dev_mod_t led_dev = {
  .kind = DEV_KIND_LED, .ver = 1, .flags = DEV_MOD_ENABLED,
  .name = "LED", .pins = {DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN},
};

bool ledModuleInit(void)
{
  devAdd(&led_dev);
  return true;
}
```

- 설명은 `static const` (플래시). dev 는 포인터만 쥔다 (`DEV_MOD_MAX` 16 × 4 B).
- **idx = 등록 순서.** `moduleInit()` 이 우선순위 순으로 init 을 부르므로 부팅마다 같다. SYSTEM 은 우선순위를 앞에 두어 늘 0 번.
- 등록은 `moduleInit()` 안(스레드 시작 전)에서 끝난다. cmd 스레드는 그 뒤에 읽기만 하므로 잠금이 없다. 실행 중 등록(확장 보드를 꽂을 때 등)을 하게 되면 그때 잠금을 더한다.
- 칩이 없으면 등록하지 않거나 `ENABLED` 를 뺀다 — 모듈이 init 결과를 보고 정한다.

## 5. Crazyflie 의 log · param 과 비교

비슷한 기능이 맞다. 둘 다 **보드가 "무엇을 볼 수 있고 무엇을 바꿀 수 있는지" 표를 갖고 있고, PC 는 연결할 때 그 표를 읽어 화면을 만든다** — PC 프로그램을 고치지 않고 펌웨어만 고쳐서 볼 것을 늘린다.

| | Crazyflie (`log.h` · `param.h`) | 이 보드 (dev) |
|---|---|---|
| 표 | log TOC · param TOC (변수마다 한 줄: 그룹.이름 · 형 · 읽기 전용 여부) | `MOD_LIST` (모듈마다 한 줄) + (64 · 65) 모듈마다 `STREAM_DESC` · `PARAM_DESC` |
| 등록 | `LOG_GROUP_START` · `LOG_ADD` · `PARAM_ADD` 매크로가 **링커 섹션**에 심는다 — 컴파일 때 표가 정해진다 | **`devAdd()` 를 init 에서 부른다** — 실행 때 정한다 |
| 단위 | **변수 하나** (전역 변수 주소 + 형) | **모듈 하나** (종류 · 핀) 아래에 스트림 · 파라미터 |
| 연속 데이터 | PC 가 변수 여러 개를 골라 "log block" 을 만들고 주기를 정하면, 보드가 그 주기로 메모리를 읽어 보낸다 | 모듈이 자기 속도로 표본을 밀어낸다 (IMU 는 ODR 에 맞춰, 보드 µs 시각과 함께) |
| 값 바꾸기 | PC 가 변수 메모리에 바로 쓴다 (나중에 콜백이 붙음) | 모듈의 set 콜백을 부른다 — 범위 검사, 칩 레지스터에 쓰기(ODR 바꾸기) |
| 표가 바뀐 것 알기 | TOC CRC32 — 섹션 내용 위의 CRC. PC 는 같으면 저장해 둔 표를 쓴다 | 지금은 연결마다 다시 읽는다 (모듈 몇 개라 빠르다) |
| 화면 고르기 | 없음 (변수 이름으로 사람이 고른다) | `kind` 로 GUI 가 전용 패널을 고른다 (60 4절 3 단계) |

배울 점:
- **표의 지문(CRC)**: 파라미터 · 스트림이 많아지면(65 이후) `DEV_INFO` 에 표 CRC 를 실어 GUI 가 저장해 둔 설명을 다시 쓰게 할 수 있다. 61 4절은 뒤에 필드를 더해도 되게 해 두었다.
- **변수 단위의 가벼움**: Crazyflie 는 변수 하나를 한 줄 매크로로 내놓는다. 우리도 65 에서 "읽기만 하는 값" 은 변수 주소 + 형만으로 등록하는 길을 두면 콜백을 덜 쓴다.

섹션 대신 `devAdd()` 를 고른 까닭 (사용자 결정, 2026-12-13):
- 이미 `cliAdd()` 를 같은 자리에서 부른다 — 읽는 순서가 같다.
- 링커 스크립트를 바꾸지 않는다 (디버거 없이 섹션 문제를 찾기 어렵다).
- 실행 때 정할 수 있다 — 칩이 없으면 빼고, 확장 핀 센서는 찾았을 때만.
- 정직하게: "섹션은 링크 순서라 idx 가 흔들린다" 는 큰 까닭이 아니다. GUI 가 연결마다 표를 다시 읽으므로 빌드가 바뀌어 번호가 달라져도 괜찮다 (Crazyflie 도 같다).
- 단점: `devAdd()` 를 잊으면 목록에 없다. 섹션은 파일만 넣으면 된다.

## 6. 파일 배치

기능 모듈은 **하드웨어가 어디 붙어 있느냐**로 묶는다 (61 9절 표의 "보드 위 / 확장 핀" 열과 같은 기준, 사용자 결정 2026-12-13). "누가 쓰나(GUI)" 로 묶지 않는다 — 이 모듈들은 GUI 코드가 아니고(LED 는 65 부터 실제로 깜박이고, IMU 는 칩을 읽는 스레드다) CLI · 다른 모듈도 쓴다. 묶음 폴더는 NUCLEO-C5A3ZG 의 `common/` · `network/` · `test/` 와 같은 방식이다.

```
ap/modules/
  common/                      기반 (통신 · 창구)
    cli/ cmd/ log/ usb/
    dev/dev.c · dev.h          장치 모듈 표, DEV_INFO 내용, CLI dev — cmd 와 같은 기반이라 common
    cmd/process/cmd_dev.c      0x0100 · 0x0101 을 dev 로 (cmd → dev). 나머지는 cmd_boot
  boot/                        부트 · 업데이트
  board/                       보드 위 기능
    system/system.c            SYSTEM (63: 등록만, 65: 업타임 · 리셋 원인 · Reset · Boot)
    led/led.c                  LED    (63: 등록만, 65: 켜기 · 깜박 주기 — 그때 apMain 의 깜박임을 옮긴다)
    button/button.c            BUTTON (63: 등록만, 65: 눌림 · 뗌 알림)
    imu/imu.c                  (64) 펌웨어 모듈 imu + 장치 모듈 IMU
  (확장 핀 묶음)/              (66) GPIO · ADC · PWM · I2C 스캔 — 폴더 이름은 정할 것
```

- 함수 이름에 묶음 이름은 넣지 않는다 (`ledModuleInit`, `common/usb/usb.c` 의 `usbModuleInit` 과 같다). include 줄은 위치 그대로 (`"common/dev/dev.h"`).
- 63 부터 각자 폴더로 둔다 (사용자 결정 2026-12-13) — 65 에서 같은 파일에 파라미터만 더하면 되고, dev 가 기능을 모른다는 2절이 코드에서도 지켜진다. 지금은 셋 다 설명 구조체 + `devAdd()` 한 줄이다.
- `led` · `button` 은 hw 드라이버와 이름이 같다 → 13 규칙대로 공개 함수를 만들지 않는다 (`ledModuleInit` 만).
- 오류 번호 `ERR_MOD_INDEX` ~ `ERR_STREAM_BW` (61 10절)는 `common/err_code.h`. 명령 번호 `DEV_CMD_INFO` 0x0100 · `DEV_CMD_MOD_LIST` 0x0101, `DEV_KIND_*`, 기능 비트는 `dev.h`. 보드 모델 글자는 `hw_def.h` 의 `_DEF_BOARD_MODEL`.

## 7. 63 에서 만드는 것 · 미루는 것

| 63 | 미룸 |
|---|---|
| dev 표 · `devAdd()` · CLI `dev info` · `dev list` | 파라미터 (65), 스트림 (64), MOD_CMD · MOD_EVENT (65~) |
| `DEV_INFO` · `MOD_LIST` 응답 | 부트로더의 `DEV_INFO` (`BOOTLOADER` 비트) — 부트로더는 따로 된 프로젝트라 크기를 보고 정한다 |
| SYSTEM · LED · BUTTON 등록 (설명만) | LED · 버튼의 실제 제어 · 알림 |
| `DEV_INFO.flags` = `FW_UPDATE` · `FW_STAGE` (스트림 · 파라미터 비트는 생길 때 켠다) | `stream_bw` — 64 에서 재서 넣는다. 그때까지 0 |

## 8. 검증 방법

- CLI `dev info` · `dev list` 가 등록한 표를 보인다.
- GUI 를 실제 보드에 붙여 DEVICE 의 PROTO 줄과 MODULES 목록(SYSTEM · LED · BUTTON)을 본다 — 62 의 "no DEV_INFO yet" 이 없어진다.
- 61 11절: 보드 응답 바이트를 `proto` 디코더로 풀어 필드가 맞는지 (GUI 가 풀면 맞다). 틀린 모듈 번호로 `MOD_LIST` 를 물으면 count 0.
- 깨진 패킷 · 모르는 0x01xx 명령은 `ERR_CMD_NO_CMD` 로 답하는지 (`download.py` 의 옛 앱 판별이 그대로인지).

## 9. 확인 (2026-12-13, 앱 V261213R33)

| 항목 | 결과 |
|---|---|
| 빌드 | FLASH 112,288 B · RAM 107,728 B, 경고 없음. `flash-cdc` 주 경로로 올림 (8.2 s) |
| CLI `dev info` | proto 1, flags 0x0012 (FW_UPDATE · FW_STAGE), model `XIAO-STM32C5`, mods 3, **88 B** (61 4절과 같다) |
| CLI `dev list` | 0 SYSTEM · 1 BUTTON · 2 LED, flags 0x10 (ENABLED), 핀 없음 |
| GUI (실제 보드) | DEVICE PROTO `v1 FW_UPDATE FW_STAGE`, MODULES 에 SYSTEM · BUTTON · LED — 62 의 "no DEV_INFO yet" 이 없어짐. `proto` 디코더로 풀렸으니 바이트가 맞다 |
| `MOD_LIST` start 0 · 1 · 3 · 9 · DATA 없음 | count 3 · 2 · 0 · 0 · 3 (pyserial 로 CDC 1 에 직접) |
| 모르는 `0x0199` | `ERR_CMD_NO_CMD` (0x23). `INFO` 는 그대로 OK, `download.py` 주 경로도 그대로 |

![실제 보드, MODULES 와 dev list](../../software/baram-xiao-c5/docs/images/63-board-modules-dark.png)

- BUTTON 이 LED 보다 앞이다: 같은 우선순위(NORMAL)는 링크 순서다. GUI 는 연결마다 다시 읽으므로 상관없다 (4절).

## 정한 것 (사용자, 2026-12-13)

- [x] 등록은 `devAdd()` (섹션 · `module_t` 필드 대신)
- [x] 장치 모듈을 코드에서 `dev_mod_t` 로 부른다
- [x] SYSTEM · LED · BUTTON 은 63 부터 각자 폴더, 보드 위 기능은 `board/` 로 묶는다. dev 는 `common/dev/`
- [x] 60 4절 문장을 6절대로 고침
- [x] 모듈 명령은 모듈이 갖는다: `dev_mod_t` 의 `process` · `update` 콜백 (66b, 사용자 결정 2026-12-13 — `cmd/process/cmd_can.c` 로 두는 안보다 장기적으로 낫다고 봄)

## 확인 필요

- [ ] 확장 핀 묶음 폴더 이름 (`ext` 는 바꾸기로 함, 66 전에 정한다)
- [ ] 부트로더의 `DEV_INFO` (`BOOTLOADER` 비트) — 부트로더에 붙으면 GUI 는 아직 "no DEV_INFO" 를 보인다
- [ ] `stream_bw` 는 0 — 64 에서 재서 넣는다

## 출처

- Bitcraze, [Logging and parameter frameworks](https://www.bitcraze.io/documentation/repository/crazyflie-firmware/master/userguides/logparam/) — `LOG_GROUP_START` · `LOG_ADD` · `PARAM_ADD`, TOC
- Bitcraze, [CRTP log port](https://www.bitcraze.io/documentation/repository/crazyflie-firmware/master/functional-areas/crtp/crtp_log/) — TOC CRC, log block 만들기 · 주기
- Bitcraze 위키, [log/param 구조](https://wiki.bitcraze.io/doc:crazyflie:dev:arch:logparam) — 섹션에 심어 컴파일 때 표를 만드는 까닭
