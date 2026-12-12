# 65-1. 보드 파라미터 — IMU ODR · 범위를 GUI 에서

> **끝 (2026-12-13, 펌웨어 V261213R37, 실제 보드 · 가상 장치).** 61 6절의 `PARAM_DESC` · `PARAM_GET` · `PARAM_SET` 을 펌웨어 · `proto` · GUI 에 넣고, IMU 의 **ODR · Acc range · Gyro range** 를 첫 파라미터로 걸었다. GUI 는 설명만 보고 칸을 그린다 — 모듈 이름이나 보드 종류로 나누지 않는다 (60 4절).
> 사용자 요청 (2026-12-13): "IMU 설정을 GUI 에서 빠르게" — 로드맵 65(범용 패널 · 파라미터 칸)의 앞부분을 64b 앞으로 당겼다. 범용 패널 · 저장(`PERSIST`) · 알림(`MOD_EVENT`)은 65 에 남는다.

![실제 보드, IMU 조작 칸 맨 아래 접힌 보드 설정](../../software/baram-xiao-c5/docs/images/64-board-imu-panel-dark.png)

---

## 1. 만든 것

### 펌웨어

| 파일 | 내용 |
|---|---|
| `ap/modules/common/dev/dev.h` · `dev.c` | `dev_param_t` (형 · 플래그 · 이름 · 단위 · 범위 · 선택지 · `get` · `set` 콜백), `dev_value_t` (i32 · f32). 모듈이 `p_param` · `param_count` 를 걸면 `devAdd` 가 등록 순서대로 번호를 매긴다 (최대 `DEV_PARAM_MAX` 32). `DEV_INFO.param_count` · `PARAM` 비트. CLI `dev param [id value]` |
| `ap/modules/common/cmd/process/cmd_dev.c` | `PARAM_DESC` (42 B + 선택지, 0 으로 끝), `PARAM_GET` · `PARAM_SET` (`u16 id` + 값 8 B). 없는 id `ERR_PARAM_ID`, 읽기 전용 `ERR_PARAM_RO`, `set` 이 거절하면 `ERR_PARAM_RANGE` |
| `ap/modules/board/imu/imu_mod.c` | `ENUM` 셋: ODR `12|26|52|104|208|416|833|1660` Hz (3330 Hz 이상은 I2C 가 못 따라가 뺐다, 64-3), Acc `2|4|8|16` g, Gyro `125|250|500|1000|2000` dps. `set` 은 `imuSetOdr` 등을 부른 뒤 **그 자리에서** `imuUpdateDesc` — GUI 가 바로 다시 읽는 `STREAM_DESC` 가 새 값이다. 스레드는 FIFO 를 켠 때의 ODR 과 다르면 FIFO 를 다시 켠다 (`fifo.odr_hz`) |

### GUI

| 곳 | 내용 |
|---|---|
| `proto::param` | `ParamDesc` (선택지 128 B 까지) · `ParamValue` · `ParamIdValue`, 시험 2 |
| `backend` | 연결 때 `param_count` 만큼 `PARAM_DESC` + `PARAM_GET` → `DevDesc.params`. `Job::ParamSet` → `PARAM_SET` → `Event::Param`(들어간 값), 그다음 스트림 설명을 모두 다시 읽어 `Event::StreamDesc` (배율 · 주기가 바뀐다). 거절되면 로그 + 보드 값을 다시 읽어 되돌림 |
| `panels/param.rs` | **전용 패널(IMU)은 오른쪽 조작 칸 맨 아래, 기본으로 접힌 "Board settings" 묶음 안에 이름 | 칸 두 열 표로, 범용 그래프 · 모듈 정보 탭은 맨 위 한 줄로** (사용자 지적 2026-12-13: 처음엔 탭 맨 위 한 줄 → "설정은 이쪽에" 로 조작 칸 맨 위 → "설정은 자주하는게 아닌데" 로 맨 아래 접힘). `ModulePanel::ui` 가 그리는 함수(`Board`)를 받아 자리를 정한다. `ENUM` 고르기 상자(선택지 + 단위), `BOOL` 켜기 상자, `INT` · `FLOAT` 숫자 칸, `ACTION` 버튼. 읽기 전용 · 끊김이면 누를 수 없음. 바꾸면 화면 값을 먼저 바꾸고 보낸다 |
| 가상 장치 | 같은 세 파라미터. ODR 을 바꾸면 스트림 주기 · 설명이 따라가고, 범위를 바꾸면 배율이 바뀐다. 시험 1 (`virtual_params`) |

## 2. 결과

- 펌웨어 CLI: `dev info` → `params 3`, flags `0x001E` (`PARAM` 비트). `dev param 0 6` → `imu info` 833 Hz. `dev param 2 9` → Fail.
- 패킷 (pyserial, 스트림 켠 채로): `PARAM_DESC` 0 ~ 2 이름 · 단위 · 선택지 맞음, 3 은 `ERR_PARAM_ID`. ODR 6 · 7 · 4 를 쓰면 바로 뒤 `STREAM_DESC` 의 rate 가 833 · 1660 · 208. Acc 3(16 g) → acc scale 0.000488. Gyro 9 → `ERR_PARAM_RANGE`, 값은 그대로 4. 바꾼 뒤 FIFO 기준점 · 넘침 정상, 스트림 gap 1 (ODR 이 바뀐 자리, 예상대로).
- GUI 캡처: 실제 보드 Dark · 가상 장치 Light 모두 IMU 조작 칸 맨 아래 구분선 뒤에 접힌 `▸ Board settings`. 펴면 `ODR [208 Hz] · Acc range [4 g] · Gyro range [2000 dps]` (펼친 모습은 앞 판 캡처에서 확인, 새 자리에서 펼쳐 찍지는 않았다).
- `cargo test` (proto 14 · core 28 · app 11), clippy 0, no_std 빌드.

## 3. 막혔던 지점 · 정한 것

- **설명이 바뀐 것을 GUI 가 아는 법**: 61 은 `MOD_EVENT DESC_CHANGED` 를 적어 두었지만 아직 EVENT 처리가 없다. 지금은 GUI 가 `PARAM_SET` 뒤에 스트림 설명을 다 다시 읽는다. 펌웨어는 `set` 안에서 설명을 바로 고쳐 경쟁이 없다. CLI(`imu odr`)로 바꾸면 GUI 는 모른다 — 스트림을 다시 켜면 읽는다(64-1 과 같음).
- 값 8 B 중 앞 4 B 만 쓴다 (61 그대로).
- 저장(`PERSIST`)은 아직 없다 — 리셋하면 기본값(208 Hz · 4 g · 2000 dps). 도움말 문구에 적었다.

## 4. 검증 방법

```bash
cmake --build build --target flash-cdc
dev info / dev param / dev param 0 6 / imu info      # CLI
cargo run -p baram-xiao-c5                            # IMU 조작 칸 맨 아래 "Board settings" 를 펴서 고르기 → 그래프 주기 · 배율
BARAM_XIAO_C5_SCREENSHOT=/tmp/p.png BARAM_XIAO_C5_SCREENSHOT_CONNECT=board BARAM_XIAO_C5_SCREENSHOT_STREAM=1 \
  BARAM_XIAO_C5_SCREENSHOT_OPEN=IMU BARAM_XIAO_C5_SCREENSHOT_BOTTOM=0 cargo run -p baram-xiao-c5
```

## 확인 필요

- [ ] GUI 에서 손으로 고르기 — 고르기 상자를 눌러 바꾸는 것은 캡처로 못 했다. 패킷 경로(같은 요청)는 pyserial 로 확인
- [ ] 1660 Hz 를 GUI 에서 골랐을 때 IMU 탭 그래프 · 3D 상자가 따라가는지 (화면 갱신 부담)
- [ ] `MOD_EVENT DESC_CHANGED` · `VALUE_CHANGED` — CLI 로 바꾼 것을 GUI 가 알게 (65)
- [ ] `PERSIST` — 보드 저장 영역에 두기 (65)
- [ ] SYSTEM · LED 모듈 파라미터 (61 9절 표) — 65
