# 60. 보드 시험 GUI — baram-xiao-c5 (설계)

> 이 보드를 시험하는 PC 프로그램을 Rust + egui 로 만든다. 겉모습과 구조는 baram-can-studio 와 같게 한다. 처음 대상은 **IMU 데이터 보기**다. 핵심 요구는 **확장**이다. XIAO 확장 핀에 기능을 더할 때 GUI 도 쉽게 따라 넓어져야 한다. **이 문서는 설계다.** 별도 시리얼 터미널 없이 **GUI 안에서 CLI 를 VT100 터미널로** 쓸 수 있게 한다. 62 부터 구현하며 고친다.
> 관련: [61-device-protocol.md](61-device-protocol.md) (보드와 주고받는 규격) · [01-board.md](01-board.md) 2절 (핀) · 로드맵 22 (USB CDC) · 43 (다운로드)
>
> 출처: baram-can-studio `docs/20-architecture.md` · `40-ui-design.md` · `60-external-control.md` · `crates/app/src/theme.rs` · `backend/mod.rs` · `dev.rs`, baram-term `docs/firmware-cli.md` · `baram-term-spec.md` (키 매핑 · VT100 범위 · 터미널 기능).

![baram-xiao-c5 가 보통의 보드 시험 GUI 와 다른 점](images/gui-key-features.svg)

이 GUI 의 핵심은 여섯 가지다. 그중 1 · 2 (보드가 스스로 설명하고, 기능을 더해도 GUI 코드를 고치지 않는다)가 펌웨어와 GUI 를 잇는 뼈대이고 4절에서 자세히 다룬다. 3 은 [22](22-usb-cli-log.md), 6 은 [61](61-device-protocol.md), 4 는 6절 백엔드, 5 는 [61](61-device-protocol.md) 7절 STREAM 헤더 · 9절 CAN 을 본다.

---

## 1. 무엇을 만드나

| 항목 | 정한 것 |
|---|---|
| 이름 | **`baram-xiao-c5`** (실행 파일 · 저장소 안 폴더 이름). `studio` 대신 MCU 이름(`c5` = STM32C5)을 넣어 **이 보드(XIAO STM32C5) 전용**임을 드러낸다. 저장소 이름 `xiao-stm32c5` 를 줄인 것 |
| 위치 | 이 저장소 `software/baram-xiao-c5/` (Cargo 워크스페이스). stm32g4-fdcan 의 `software/fdcan-gui` 와 같은 자리 |
| 언어 · 화면 | Rust, eframe/egui 0.37, serialport. baram-can-studio 와 같은 판 |
| 모양 | baram-can-studio 의 **레트로 테마** (`theme.rs` 를 그대로 가져온다): Dark · Light, 고정폭 글꼴, 각진 모서리, 1px 테두리, 상태 색 네 가지, 눈 피로 규칙 |
| 대상 | USB CDC 로 붙은 XIAO STM32C5 (앱 · 부트로더), 그리고 보드 없이 시험하는 **가상 장치** |
| 처음 기능 | 장치 정보, 로그, **CLI 터미널** (VT100, 별도 시리얼 터미널 없이), **IMU** (가속도 · 자이로 · 온도 그래프, **3D 자세 상자**), LED · 버튼, 배터리 전압 |
| 이후 기능 | **CAN-FD 탭**(포트 설정 · 트레이스 · 송신, 9절), 확장 핀 모듈(GPIO · ADC · PWM · I2C 스캔 …), 펌웨어 업데이트, 외부 제어 `ctl` |

## 2. 크레이트

baram-can-studio 와 같은 세 층이다.

| 크레이트 | 이름 | 규칙 | 내용 |
|---|---|---|---|
| `crates/proto` | `baram-xiao-c5-proto` | `#![no_std]`, 할당 없음, 의존성 없음 | 패킷 파서 · 인코더, 명령 번호, 오류 코드, `DEV_INFO` · 모듈 목록 · 스트림 · 파라미터 형식, CRC16. **펌웨어와 같은 바이트**를 시험으로 묶는다 |
| `crates/core` | `baram-xiao-c5-core` | `#![no_std]` + `alloc` | **터미널 화면 모델**(`term`: VT100 해석 · 글자 격자 · 스크롤백), 시계열 링 버퍼, 단위 변환, **자세 계산**(쿼터니언, Mahony 필터 · 자이로 오프셋 보정, 8절), 통계(평균 · 최소 · 최대 · RMS), 기록 파일(CSV) |
| `crates/app` | `baram-xiao-c5` | std | 화면, 백엔드(장치 · 작업 스레드), 패널, 설정, i18n, 캡처(`dev.rs`), `ctl` |

- 패킷 형식은 baram-can-studio 의 `baram-can-proto` 와 같은 `02 FD` 패킷이다([61](61-device-protocol.md) 1절). 저장소가 달라서 **`packet.rs` · `crc.rs` 를 복사해 오고** 출처를 머리 주석에 적는다. 두 곳이 갈라지면 바이트 시험이 잡는다.
- `proto` · `core` 를 no_std 로 지키는 이유는 baram-can-studio 와 같다. 펌웨어 쪽 단위 시험이나 다른 MCU 화면에서 그대로 쓸 수 있다. `cargo build -p baram-xiao-c5-proto -p baram-xiao-c5-core --target thumbv8m.main-none-eabihf` 로 확인한다(이 칩과 같은 M33 타깃).

## 3. 화면 배치

![GUI 화면 배치 — 번호별 설명은 아래 표](images/gui-layout.png)

가상 장치에 붙여 IMU 스트림을 켜고, 터미널에서 `imu info` 를 친 화면이다 (Dark · 한국어, 2026-12-13). `BARAM_XIAO_C5_SCREENSHOT_CONNECT=virtual` · `_STREAM=1` · `_OPEN=IMU` · `_TYPE='imu info;'` 로 찍었다 (10절).

| 번호 | 영역 | 무엇을 보여 주나 · 어디서 오나 |
|---|---|---|
| 1 | 메뉴 | 파일 · 장치 · 보기 · 도움말. 테마 · 언어 바꾸기, 정보 창 |
| 2 | 연결 줄 | 포트 고르기 (`VIRTUAL` = 가상 장치) · 장치 찾기 · 연결/끊기. 연결 상태와 장치 이름 · 판 · 모드(`APP` / 부트로더) |
| 3 | 장치 | 연결한 보드의 정보 — 상태, 데이터 출처(가상 · 실제), 이름 · 판, 앱 이미지 TAG(크기 · CRC), 규격 판과 기능 비트(`FW_UPDATE` · `STREAM` · `PARAM` …). 보드의 `DEV_INFO` 답 (4절 확장 구조 ①) |
| 4 | 모듈 목록 | 보드가 `MOD_LIST` 로 알려 준 모듈 (SYSTEM · LED · BUTTON · IMU · CAN …). 누르면 오른쪽에 그 모듈 탭이 열린다. 앞의 원: 흐린 빈 원 = 꺼짐, 초록 빈 원 = 켜짐, 초록 꽉 찬 원 = 스트림 도는 중 |
| 5 | 모듈 탭 · 스트림 조작 | 연 모듈마다 탭 하나 (IMU · CAN). 탭 줄 오른쪽 ⧉ 로 별도 창으로 떼고, × 로 닫으면 그 모듈의 스트림도 끈다. 아래 줄은 스트림 켜기/끄기 · 보이는 시간(2 · 5 · 10 s) · 일시정지, 받는 주기 · 표본 수 · 놓친 수 |
| 6 | 전용 패널 | 모듈 종류에 전용 패널이 있으면 그 화면 (여기는 IMU — 3D 자세 상자, 자세 값, 필터 조작, 8절). 오른쪽 조작 칸 맨 아래에 보드 파라미터 칸("보드 설정", 접혀 있다, [65](65-param.md))이 있다 — 이 캡처에서는 스크롤 아래라 보이지 않는다 |
| 7 | 범용 그래프 | `STREAM_DESC` 의 채널대로 그린 그래프와 현재 값. 전용 패널이 없는 모듈은 이것만 보인다 (4절 1 단계) |
| 8 | 터미널 · 로그 | **터미널** = CDC 0 의 CLI 를 GUI 안에서 VT100 으로 (7절). **로그** = CDC 1 의 LOG 패킷 + 앱 로그 (줄마다 `[OK]` · `[E_]` · `[W_]` 색, [22](22-usb-cli-log.md)). 둘은 다른 포트라 섞이지 않는다 |
| 9 | 상태 줄 | 연결 상태 · 받는 속도 · 로그 줄 수 · CLI 포트 열림 |

- 화면은 보드 종류로 나누지 않는다. 3 · 4 · 5 · 6 · 7 은 모두 보드가 알려 준 것(기능 비트 · 모듈 종류 · 설명)으로 그린다 (4절).
- 화면 문구는 영문 · 한국어 둘 다 (`i18n.rs`, baram-can-studio 와 같은 방식). 단위 · 상태 글자는 영문.

## 4. 확장 구조 — 보드가 자기를 설명하고 GUI 가 따라 그린다

보통의 시험 GUI 는 센서가 하나 늘 때마다 펌웨어에 명령을 더하고, GUI 에 화면 코드를 더하고, 둘의 번호를 맞추고, GUI 를 다시 배포한다. 확장 핀에 기능을 더하는 일이 이 보드에서 가장 잦을 것이므로 이 순서를 끊었다. **보드가 자기를 설명**하고 (어떤 모듈이 있고, 어떤 값을 어떤 단위로 보내고, 무엇을 바꿀 수 있는지), GUI 는 **그 설명만 읽어 화면을 만든다**. 더 좋은 화면이 필요할 때만 Rust 코드를 쓴다.

### 세 층

![확장 구조의 세 층 — 펌웨어 dev · CDC 1 명령 · GUI 등록표](images/ext-layers.svg)

| 층 | 하는 일 | 코드 |
|---|---|---|
| 펌웨어 기능 모듈 | 자기를 **표에 등록**만 한다. init 에서 `devAdd()`, 표본이 생기면 `devStreamPush()` | `ap/modules/board/imu/imu_m.c` … |
| 펌웨어 dev | 장치 모듈 표 · 스트림 묶음 버퍼 · 파라미터 표를 들고 있을 뿐, 아무도 부르지 않는다 | `ap/modules/common/dev/` ([63](63-dev-module.md)) |
| 펌웨어 cmd_dev | CDC 1 에서 명령을 받으면 dev 를 읽어 답하고, 찬 스트림 묶음을 STREAM 패킷으로 보낸다 | `ap/modules/common/cmd/process/cmd_dev.c` |
| 프로토콜 | 02 FD 패킷 위의 명령 네 묶음 + STREAM 패킷 | [61](61-device-protocol.md) |
| GUI proto | 패킷 ↔ 구조체. 펌웨어 헤더와 같은 번호, `no_std` 라 보드에서도 빌드된다 | `crates/proto` |
| GUI core · 백엔드 | 연결하면 설명을 읽어 모듈 표를 만들고, 화면 스레드와는 메시지로만 주고받는다 | `crates/core`, `app/src/backend` |
| GUI 등록표 | 모듈 종류(`kind`) → 패널. 모르는 종류는 범용 패널 | `app/src/panels/mod.rs` |

부르는 방향이 한쪽(기능 모듈 → dev ← cmd_dev)이라 기능 모듈은 패킷 형식을 모른다. IMU 모듈을 고쳐도 프로토콜 코드는 그대로다.

### 펌웨어 쪽 — 표에 적는 것이 전부

IMU 모듈이 실제로 적는 내용이다 (`imu_m.c`, 줄임).

```c
static dev_ch_t imu_ch[] = {           // 채널: 이름 · 단위 · 배율 · 오프셋
  {"acc_x", "g", 0, 0}, ... {"gyro_z", "dps", 0, 0}, {"temp", "°C", 0, 0}};

static dev_stream_t imu_stream = {.sample_type = DEV_SAMPLE_I16,
                                  .ch_count    = IMU_CH_COUNT,
                                  .p_ch        = imu_ch};

static const dev_param_t imu_param[] = {  // 종류 · 이름 · 단위 · 범위 · 선택지 · get/set
  {DEV_PARAM_ENUM, 0, 0, "ODR", "Hz", 0, 7, 1, "12|26|52|104|208|416|833|1660", imuParamGetOdr, imuParamSetOdr},
  {DEV_PARAM_ENUM, 0, 0, "Acc range", "g", 0, 3, 1, "2|4|8|16", ...},
  {DEV_PARAM_ENUM, 0, 0, "Gyro range", "dps", 0, 4, 1, "125|250|500|1000|2000", ...}};

static dev_mod_t imu_dev = {.kind = DEV_KIND_IMU, .name = "IMU", ...};

// imuModuleInit():  flags · 스트림 · 파라미터를 채우고  devAdd(&imu_dev);
// 표본마다:          devStreamPush(&imu_stream, sample, time_us);
```

배율(`scale`)은 파라미터로 센서 범위를 바꾸면 모듈이 그 자리에서 고치고, GUI 는 `STREAM_DESC` 를 다시 읽는다. GUI 는 화면 값 = (raw + offset) × scale 로 계산하므로 범위를 바꿔도 GUI 가 알 필요가 없다.

이 표의 글자가 화면까지 어떻게 가는지 IMU 로 따라가 보면 아래와 같다. 펌웨어가 적은 `"acc_x"` · `"g"` 가 STREAM_DESC 에 그대로 실려 그래프 제목과 단위가 되고, `DEV_PARAM_ENUM` 과 `"12|26|…|1660"` 이 PARAM_DESC 를 거쳐 콤보가 된다. GUI 코드에는 `"IMU"` · `"ODR"` · `"acc_x"` 라는 글자가 없다.

![설명 하나가 화면이 되기까지 — IMU 의 STREAM_DESC · PARAM_DESC 가 그래프와 콤보가 되는 과정](images/desc-to-ui.svg)

콤보를 바꾸면 GUI 가 `PARAM_SET` 을 보내고, 응답을 받은 뒤 스트림 설명을 다시 읽는다. 보드는 `set` 함수 안에서 센서를 바꾸고 `rate_hz` · `scale` 을 고쳐 두므로, 다시 읽은 설명으로 그래프 주기 · 배율이 따라간다 ([65](65-param.md)). CLI(`imu odr`)로 바꾸면 GUI 는 스트림을 다시 켤 때 안다 — 61 의 `MOD_EVENT DESC_CHANGED` 는 아직 없다.

### 프로토콜 — 네 묶음

![확장 구조 — 연결부터 화면까지 다섯 번의 주고받기와 세 단계](images/gui-extension.svg)

| 묶음 | 명령 (번호) | 무엇을 | GUI 가 만드는 것 |
|---|---|---|---|
| 알아보기 | `DEV_INFO` (0x0100) · `MOD_LIST` (0x0101) | 보드 · 펌웨어 판 · 기능 비트, 모듈 표 (종류 · 이름 · 쓰는 핀 · 가진 것) | 장치 칸, MODULES 목록 |
| 스트림 | `STREAM_DESC` (0x0110) · `STREAM_START` · `STREAM_STOP` | 채널 이름 · 단위 · 형 · 배율 · 주기. 켜면 STREAM 패킷(TYPE 0x07)이 흐른다 | 채널별 그래프 · 현재 값 · 통계 · CSV |
| 파라미터 | `PARAM_DESC` (0x0120) · `PARAM_GET` · `PARAM_SET` | 이름 · 종류(ON/OFF · 정수 · 실수 · 선택 · 실행) · 범위 · 선택지 | 체크 · 숫자 칸 · 콤보 · 버튼 |
| 모듈 전용 | `MOD_CMD` (0x0200) · `MOD_EVENT` (0x0130) · CAN (0x0300~) | 설명으로 담기 어려운 것 (자이로 보정, CAN 프레임 …) | 전용 패널이 쓴다 |

STREAM 패킷은 표본마다 보내지 않고 묶는다. 헤더 11 B (seq · 첫 표본 시각 µs · 간격 µs · 개수) 뒤에 표본이 이어지고, 가득 차거나 10 ms 가 지나면 보낸다. 시각이 보드 시계라 USB 가 묶어 보내도 그래프의 시간축이 흔들리지 않는다. 바이트 배치는 [61](61-device-protocol.md) 4~9절.

![스트림 — 센서 표본이 묶음 버퍼 · STREAM 패킷을 거쳐 GUI 그래프가 되기까지](images/stream-flow.svg)

- ① 흐름: 기능 모듈은 `devStreamPush()` 로 표본과 그 시각만 넘긴다. dev 는 스트림마다 버퍼 둘을 번갈아 쓴다 — 하나를 채우는 동안 다른 하나가 나간다. 넘기는 때는 가득 찼을 때 · 10 ms 가 지났을 때 · 표본 간격이 공칭의 1.5 배를 넘었을 때 (표본을 놓쳤다).
- ② 패킷: 헤더 11 B 뒤에 표본이 채널 순서대로 붙는다. IMU 7 채널 `i16` 이면 표본 하나 14 B, 1 KB 패킷에 72 표본까지.
- ③ 시간축: 한 패킷 안의 표본은 늘 고른 간격이라 `t0_us` · `dt_us` 둘로 모든 표본의 시각이 나온다. 놓친 표본 앞에서 패킷을 끊으므로 빈 곳은 패킷 사이의 시각으로 보인다 (`gaps`). 보낼 쪽이 밀려 버린 패킷은 `seq` 가 건너뛴 것으로 안다 (`missed`). 둘 다 GUI 패널 위 상태 줄(missed · gaps)에 보인다.

### GUI 쪽 — 등록표 한 줄

```rust
pub fn make(mod_kind: u16, desc: StreamDesc, title: String) -> Box<dyn ModulePanel> {
    let g = StreamPanel::new(desc, title);          // 범용 그래프는 늘 만든다
    match mod_kind {
        kind::IMU if imu::ImuPanel::fits(&desc) => Box::new(imu::ImuPanel::new(g)),
        _ => Box::new(g),                           // 모르는 종류 = 범용 패널
    }
}
```

전용 패널도 범용 그래프를 안에 두고 그리는 방법만 더한다. 그래서 전용 패널이 아직 없는 모듈도 범용 패널로 먼저 볼 수 있다. CAN 은 스트림이 아니라 버스라서 모듈 목록에 `kind::CAN` 이 있으면 CAN-FD 탭을 연다 (9절).

### 세 단계

| 단계 | 펌웨어가 할 일 | GUI 가 할 일 | 얻는 화면 |
|---|---|---|---|
| **1. 스트림** | 모듈을 등록하고 스트림 설명(`STREAM_DESC`: 채널 이름 · 단위 · 형 · 배율 · 주기)을 채운다 | **없음** | 범용 패널: 채널별 그래프 · 현재 값 · 통계 · CSV 기록 |
| **2. 파라미터** | 파라미터 설명(`PARAM_DESC`: 이름 · 종류 · 범위 · 선택지)과 get/set 함수 | **없음** | 파라미터 칸 자동 생성: 켜고 끄기 · 숫자 · 슬라이더 · 선택 · 실행 버튼 |
| **3. 전용 패널** | 필요하면 모듈 전용 명령 (`MOD_CMD`, [61](61-device-protocol.md) 8절) | `ModulePanel` trait 을 구현한 파일 하나 + 등록 한 줄 | 무엇이든 (IMU 자세 그림, 핀 배치도, I2C 장치 표 …) |

- 1 · 2 단계만으로 "확장 핀에 센서를 붙이고 값을 보는" 일은 GUI 를 다시 빌드하지 않고 된다. 예: A0 에 조도 센서 → 펌웨어에 ADC 모듈 스트림 하나 → GUI 범용 패널에 그래프가 뜬다.
- IMU 는 세 단계를 다 쓴다: 1 단계 그래프(가속도 · 자이로 · 온도), 2 단계 Board settings 칸(ODR · Acc range · Gyro range — 위 `imu_param` 표 그대로), 3 단계 3D 자세 상자(`ImuPanel`, 8절).
- 화면은 보드 종류로 나누지 않는다. `DEV_INFO` 기능 비트와 모듈 `kind` 만 본다. 그래서 가상 장치에도, 핀 배치가 다른 보드에도 같은 GUI 가 붙는다.

### `ModulePanel` trait (앱 안)

64-2 에서 지금 모양에 맞춰 줄였다 (2026-12-13). 데이터는 늘 범용 그래프(`StreamPanel`)를 거치고, 전용 패널은 그리는 방법만 더한다.

```rust
/// 스트림 하나의 화면 (`crates/app/src/panels/mod.rs`).
pub trait ModulePanel {
    fn graph(&self) -> &StreamPanel;
    fn graph_mut(&mut self) -> &mut StreamPanel;
    /// 설명이 바뀌었다 (켜기 직전에 다시 읽음).
    fn set_desc(&mut self, desc: StreamDesc) { self.graph_mut().set_desc(desc) }
    /// STREAM 패킷 DATA 하나. 전용 패널은 그래프에 넣고 같은 패킷을 풀어 제 계산을 한다.
    fn feed(&mut self, data: &[u8]) -> Result<(), String> { self.graph_mut().feed(data) }
    /// 그리기. 켜기 · 끄기는 `Action` 으로 돌려준다 (작업은 화면이 `Job` 으로 보낸다, 블로킹 금지).
    fn ui(&mut self, ui: &mut egui::Ui, t: &Tr, online: bool) -> Option<Action>;
}

/// 등록표: 모듈 종류 → 패널. 없는 종류 · 채널이 맞지 않으면 범용 그래프.
pub fn make(kind: u16, desc: StreamDesc, title: String) -> Box<dyn ModulePanel>;
```

- `StreamPanel` 이 기본 구현 (`header` · `graphs` 로 나뉘어 전용 패널이 사이에 제 화면을 끼운다). `kind::IMU` → `ImuPanel` (채널 `acc_x` … `gyro_z` 가 다 있을 때).
- 모듈 전용 EVENT (`on_event`) 는 65 에서 더한다.
- 패널은 색을 직접 쓰지 않고 `theme` 에서 받는다. 문구는 `i18n`. baram-can-studio 의 규칙 그대로.
- 패널은 장치 종류(보드 이름)로 분기하지 않는다. 모듈 종류와 `DEV_INFO` 기능 비트만 본다.

### 모듈 탭 (64-2, 사용자 결정 2026-12-13)

- MODULES 에서 모듈을 누르면 PANELS 에 그 모듈 탭이 열린다. 같은 모듈은 탭 하나, 이미 열렸으면 그 탭으로.
- 연결 때 스트림이 있는 모듈은 자동으로 연다. 포트를 잃었다 다시 붙으면 탭을 그대로 둔다 (닫은 탭을 다시 열지 않는다).
- 탭 바꾸기는 스트림 그대로, **× 로 닫으면 그 모듈의 스트림을 끈다**.
- 스트림 없는 모듈(SYSTEM · LED · BUTTON)은 모듈 정보 탭 (종류 · 인스턴스 · 핀 · flags) — 65 파라미터 · 이벤트 자리.
- **⧉ 로 탭을 별도 OS 창으로 뗀다** (사용자 요청). 창을 닫거나 붙이기를 누르면 메인 탭으로 돌아온다. baram-can-studio 그래프 떼기와 같은 모양이나, 패널이 `App` 안에 있어서 deferred 가 아니라 immediate 창(`show_viewport_immediate`)으로 그린다 — 메인 화면과 같이 그려진다.
- 모듈 앞 상태 원: 흐린 빈 원 = 꺼짐, 초록 빈 원 = 켜짐, 초록 꽉 찬 원 = 스트림 도는 중 (사용자 요청).

### 확장 핀 기능 하나를 더하는 순서

1. 펌웨어: 묶음 폴더(보드 위 기능은 `ap/modules/board/<이름>/`, 확장 핀 기능은 66 에서 정할 묶음)에 펌웨어 모듈 하나 — init 에서 `devAdd()` 로 장치 모듈(종류 · 인스턴스 · 쓰는 핀, 스트림 · 파라미터 설명)을 dev 에 등록한다. 장치 모듈 표(창구)는 `ap/modules/common/dev/` ([63](63-dev-module.md) 4 · 6절, [61](61-device-protocol.md) 6절).
2. 보드에 올리고 GUI 에서 모듈 목록에 나타나는지, 범용 패널 · 파라미터 칸으로 동작하는지 본다. **여기서 끝나도 된다.**
3. 더 좋은 화면이 필요하면 `crates/app/src/panels/<이름>.rs` 에 `ModulePanel` 을 구현하고 등록표에 한 줄 더한다.
4. 새 모듈 종류 번호는 [61](61-device-protocol.md) 6절 표에 더한다. 두 쪽(펌웨어 헤더 · `proto`)이 같은 번호를 쓰는지 `proto` 시험으로 묶는다.

## 5. 스레드

baram-can-studio 와 같은 틀이다.

| 스레드 | 하는 일 |
|---|---|
| 화면 | `Job` 을 보내고 매 프레임 `Event` 를 비운다. 블로킹 I/O 없음 |
| 작업 (장치마다) | `Job` 을 하나씩. 응답을 기다리는 명령은 여기서만 |
| 수신 (백엔드가 띄움) | CDC 1 을 읽어 패킷으로 자른다. RESP 는 작업 스레드로, STREAM 은 **공유 시계열 버퍼에 바로**, LOG · EVENT 는 `Event` 로 |

- 스트림은 화면과 상관없이 쌓인다(창이 가려져도). 화면은 보이는 구간만 그린다.
- 시각은 보드가 찍은 µs (`STREAM` 패킷 헤더)를 쓴다. 놓친 패킷은 순번으로 세어 상태 줄에 `lost` 로 보인다.
- 자동 다시 연결: 보드가 리셋하면(펌웨어 업데이트 · `reset`) 1 초마다 다시 붙어 본다. 붙으면 열려 있던 스트림을 다시 켠다.

## 6. 백엔드

| 백엔드 | 내용 |
|---|---|
| `xiao` | 한 보드의 **CDC 0 과 CDC 1 을 함께** 연다. CDC 1 (`XIAO-C5 DATA`): 로그 · 명령 · 스트림. CDC 0 (`XIAO-C5 CLI`): 터미널 바이트를 그대로 주고받는다 ([61](61-device-protocol.md) 2절). 앱인지 부트로더인지는 첫 응답으로 안다 |
| `virtual_dev` | 앱 안의 가짜 보드. IMU(사인파 + 잡음 + 기울기), 버튼, 배터리, GPIO 모듈, **가짜 CLI**(펌웨어 `cli.c` 처럼 에코 · 줄 편집 · 이력 · `help`)를 흉내 낸다. 보드 없이 화면 · 확장 구조를 시험한다 |

- 백엔드 위에 `Caps`(기능 비트)와 모듈 목록만 화면에 넘긴다. 화면은 백엔드 종류를 모른다.
- **두 포트를 한 보드로 묶는 법**: USB 일련번호 문자열(펌웨어가 칩 UID 로 채운다, 22)이 같은 포트끼리 묶고, 인터페이스 번호(0 · 2)나 인터페이스 이름으로 CLI · DATA 를 가린다. macOS 의 `usbmodemXXXX1` · `...3` 처럼 이름만으로 짐작하지 않는다.
- CDC 0 을 다른 프로그램(baram-term 등)이 쥐고 있으면 열지 못한다. 그때 터미널 패널은 "CLI 포트 사용 중" 을 보이고, 나머지(CDC 1)는 그대로 쓴다.
- 가상 장치는 **실제 펌웨어와 같은 `proto` 바이트**를 만든다(인코더를 거친다). 그래서 가상 장치로 통과한 화면은 실제 보드에서도 같은 길을 탄다.

## 7. 터미널 — GUI 안의 CLI

별도 시리얼 터미널 없이 GUI 안에서 보드 CLI 를 쓴다. 쓰는 느낌은 baram-term · 일반 터미널과 같게 한다: **키를 누르는 대로 보드에 보내고, 보드가 보내는 VT100 코드를 해석해 그린다.** 줄 편집 · 이력은 펌웨어 `cli.c` 가 하고(에코 포함), GUI 는 로컬 에코를 하지 않는다.

### 구조

| 층 | 어디 | 하는 일 |
|---|---|---|
| 해석기 | `core::term` — [`vte`](https://crates.io/crates/vte) 크레이트(alacritty 의 VT 해석기, no_std) | 바이트 → 출력 글자 · 제어 코드 · CSI 를 사건으로 |
| 화면 모델 | `core::term::Screen` (우리 코드) | 글자 격자(글자 · 색 · 굵게 · 반전), 커서, 삽입 모드, 스크롤백 링 버퍼, 줄 바꿈 규칙 |
| 위젯 | `app::panels::terminal` | 보이는 줄만 그린다, 키 → 바이트, 선택 · 복사 · 붙여넣기, 찾기, 강조 |
| 포트 | 백엔드 수신 스레드 | CDC 0 바이트를 화면 모델에 넣고 화면을 깨운다. 화면이 가려져도 스크롤백에 쌓인다 |

- 해석기를 직접 짜지 않고 `vte` 를 쓴다. 상태 기계가 검증돼 있고 no_std 라 `core` 에 둘 수 있다. 화면 모델은 우리가 짠다 — baram-term 처럼 `[OK]` 강조 · 찾기 · 타임스탬프 · 로그 저장을 줄 단위로 붙이려면 모델을 우리가 쥐고 있어야 한다. (화면 모델까지 주는 `vt100` 크레이트도 후보였다. 그 위에 강조 · 찾기를 붙이기 어려워 뺐다.)
- 화면 모델은 `core` 에 있어 단위 시험으로 묶는다. 펌웨어가 실제로 보내는 바이트(줄 편집 · 이력 되그리기 · `md` 덤프)를 붙잡아 시험 입력으로 둔다.

### 지원할 VT100 범위

펌웨어 `cli.c` · `cli_gui.c` 가 쓰는 것을 먼저, 그다음 일반 터미널에서 흔한 것을 넣는다.

| 분류 | 코드 | 단계 |
|---|---|---|
| 기본 제어 | CR · LF (LF 는 줄 처음으로도, baram-term 과 같다) · BS · TAB (8 칸) · BEL (상태 줄 깜박) | 처음 |
| 펌웨어 CLI 가 쓰는 것 | `ESC[nA/B/C/D` 커서 이동, `ESC[nP` 글자 지우기, `ESC[4h`/`ESC[4l` 삽입 모드, `ESC[?25l`/`ESC[?25h` 커서 숨김 · 보임 | 처음 |
| 화면 · 줄 지우기 | `ESC[H` · `ESC[r;cH` 커서 위치, `ESC[nJ` 화면 지우기, `ESC[nK` 줄 지우기, `ESC[n@` 글자 넣기 | 처음 |
| 색 · 글자 모양 | `ESC[...m` — 굵게 · 밑줄 · 반전, 16 색, 256 색 | 처음 (색은 테마 팔레트로 옮긴다, 눈 피로 규칙) |
| 커서 저장 | `ESC 7`/`ESC 8`, `ESC[s`/`ESC[u` | 처음 |
| 스크롤 영역 | `ESC[t;br` | 나중 (전체 화면 CLI 를 쓸 때) |
| 다른 화면 | `ESC[?1049h/l` | 나중 |
| 응답이 필요한 것 | `ESC[6n` 커서 위치 묻기 → `ESC[r;cR` 답 | 나중 |

모르는 코드는 버리고(화면에 찍지 않는다), 개발용 카운터에 센다.

### 키 → 보낼 바이트

baram-term `docs/firmware-cli.md` 와 같다.

| 키 | 바이트 |
|---|---|
| Enter | `0x0D` |
| Backspace | `0x08` (펌웨어에서 `0x7F` 는 커서 글자 지우기다) |
| Delete | `0x7F` |
| ← → ↑ ↓ | `ESC[D` · `ESC[C` · `ESC[A` · `ESC[B` |
| Home · End | `ESC[1~` · `ESC[4~` |
| Tab · Ctrl-C · Ctrl-글자 | `0x09` · `0x03` · 해당 제어 문자 |
| 붙여넣기 | 줄마다 CR 로, 보드 수신 버퍼를 넘지 않게 조금씩 |

- 터미널에 포커스가 있을 때는 키를 GUI 단축키보다 먼저 보드로 보낸다. GUI 단축키는 macOS `Cmd` 조합만 쓴다(Ctrl 은 보드로).
- **터미널은 영문 입력** — 한글 입력 상태여도 물리 키 위치로 영문을 보낸다(baram-term 과 같다). 끌 수 있다.

### 터미널 기능

| 기능 | 단계 |
|---|---|
| 스크롤백 (기본 10,000 줄), 휠 · 끌기, 새 출력이 오면 맨 아래로 (위를 보고 있으면 그대로) | 처음 |
| 선택 · 복사 (`Cmd+C`) · 붙여넣기 (`Cmd+V`) | 처음 |
| 다시 연결: 보드가 리셋되면 스크롤백을 지우지 않고 `── reconnected ──` 줄을 넣는다 | 처음 |
| 로그 태그 강조: `[OK]` 초록 · `[E_]` 빨강 · `[W_]` 노랑 · 프롬프트 `cli# ` (baram-term 규칙) | 처음 |
| 찾기 (`Cmd+F`), 화면 지우기, 로그 저장 (보이는 그대로, 타임스탬프 선택) | 다음 |
| Tab 자동완성 — `help` 출력에서 명령 목록을 배운다 (baram-term 방식) | 다음 |
| 매크로 막대 (F1~F12) | 나중 |
| 터미널을 별도 창으로 떼기 | 나중 |

### `ctl` 로 CLI 쓰기

외부 제어(68)에 `baram-xiao-c5 ctl cli "imu info"` 를 넣는다. 명령을 터미널에 보내고 다음 프롬프트까지의 출력을 돌려준다. 사용자가 보는 터미널에 그대로 보인다(baram-term `ctl` 과 같은 방식). 그래서 Claude 가 baram-term 없이 GUI 하나로 CLI 와 그래프를 같이 다룰 수 있다.

## 8. IMU 패널 — 3D 자세 상자

IMU 전용 패널(확장 3 단계)에 흔히 쓰는 **3D 상자**로 보드 자세를 보인다. 그래프 · 숫자 옆에 둔다.

### 그리는 방법

- **egui 의 2D 그리기(`Painter`)로 직접 투영한다.** 상자는 꼭짓점 8 개 · 면 6 개뿐이다. 자세 쿼터니언으로 꼭짓점을 돌리고, 원근 투영하고, 뒷면을 빼고, 먼 면부터 다각형으로 칠한다. 백 줄 남짓이다.
- GPU 설정 · 셰이더가 필요 없다. baram-can-studio 와 같은 렌더러로 돌고, 화면 캡처(`BARAM_XIAO_C5_SCREENSHOT`)에 그대로 찍힌다.
- 면은 단색 + 1px 테두리 (레트로 테마). 면 밝기는 빛 방향과의 각도로 정하고, 색은 `theme` 에서 받는다.
- wgpu 콜백(`egui_wgpu` · three-d)은 쓰지 않는다. 보드 3D 모델(STEP)을 띄우고 싶어지면 그때 다시 본다.

### 보이는 것

| 요소 | 내용 |
|---|---|
| 상자 | **XIAO 보드 비율의 납작한 상자** (21 × 17.8 mm, 두께는 보기 좋게). USB-C 쪽 면에 표시 → 손에 든 보드와 방향을 바로 맞춰 본다 |
| 몸체 축 | X 빨강 · Y 초록 · Z 파랑 화살표 (USB = +Y, 오른쪽 = +X, 부품 면 = +Z — 64-2 에서 확인) |
| 바닥 | 수평 격자 · 중력 방향 |
| 숫자 | roll · pitch · yaw (°), 필터 상태 |
| 조작 | 마우스로 시점 돌리기 · 휠 확대, **[Yaw 0]** (지금 방향을 정면으로), **[Calibrate]** (가만히 두고 자이로 오프셋 재기), 시점 되돌리기 |

### 자세 계산

필터 종류 · 파라미터 조정 · 기록 재생 · 지표 · 보정은 **[64-imu-attitude.md](64-imu-attitude.md)** 에 따로 설계했다. 여기는 3D 상자와 맞닿는 것만 적는다.

| 항목 | 정한 것 |
|---|---|
| 어디서 | **PC (`core::attitude`)** — 보드가 보내는 raw 가속도 · 자이로 스트림으로 계산한다 ([64](64-imu-attitude.md) 7절) |
| 필터 | 보완 · Mahony · Madgwick · **ESKF**. 여러 개를 동시에 돌려 주 필터는 상자로, 비교 필터는 유령 상자로. 쿼터니언으로 들고 화면에서만 오일러각으로 |
| 시각 | STREAM 패킷의 보드 µs 시각으로 적분한다 (PC 가 받은 시각이 아니라) |
| no_std | `core` 에 두므로 삼각 · 제곱근은 `libm` 크레이트를 쓴다 |
| 보드에서 계산할 때 | 나중에 펌웨어가 쿼터니언 스트림(채널 `qw qx qy qz`)을 보내면 그것을 쓴다. 상자 그림은 같다 |

- **yaw 는 천천히 흘러간다.** LSM6DS3TR-C 에는 지자기 센서가 없어서 yaw 를 바로잡을 기준이 없다. roll · pitch 는 중력으로 계속 바로잡혀 안정적이다. 그래서 [Yaw 0] 과 흐름 속도 표시(°/분)를 둔다.
- 6 축에서 흐름을 **줄이는** 선택지 (64-2, 사용자 요청): yaw 데드밴드 · 정지 때 자동 자이로 보정 (`core::attitude::YawAid`, [64-imu-panel](64-imu-panel.md) 2절). 없애려면 지자기(9 축)가 있어야 한다.
- 확장 핀(I2C1, D4 · D5)에 **지자기 센서를 붙이면 9 축으로 yaw 까지** 잡는다. 확장 구조(4절)로 모듈 하나를 더하는 좋은 예가 된다 — 자세 계산은 지자기 스트림이 있으면 자동으로 9 축 필터를 쓴다.
- **IMU 히터(PA8)와 함께 보기**: 온도가 바뀌면 자이로 오프셋이 따라 변한다. 온도 · 자이로 오프셋 그래프를 나란히 두고 히터 % 를 바꿔 가며 효과를 본다.
- 가상 장치의 IMU 는 **실제로 도는 자세**(천천히 기울였다 돌아오는 움직임)로 가속도 · 자이로를 만든다. 그래서 상자가 맞게 도는지 보드 없이 확인할 수 있고, 필터 시험의 정답값도 된다.

## 9. CAN-FD 탭 — baram-can-studio 의 간소판

보드의 FDCAN2 + TCAN3403(로드맵 32)을 GUI 탭 하나로 쓴다. **포트 설정 · 트레이스 · 송신**만 넣는다. 버스를 길게 분석할 일은 baram-can-studio 로 하고, 이 탭은 "보드 CAN 이 살아 있나, 이 ECU 가 응답하나" 를 빠르게 보는 용도다.

### 넣는 것 · 빼는 것

| 넣는다 | 뺀다 (baram-can-studio 로) |
|---|---|
| **포트 설정**: 모드(NORMAL · MONITOR · LOOPBACK), nominal · data 비트레이트(표 + 샘플 포인트), CAN-FD · BRS, 자동 재전송, bus-off 복구, 트랜시버 STB(PB14) | DBC · 신호 해석 · 신호 창 · 그래프 |
| **버스 상태**: ACTIVE · WARNING · PASSIVE · BUS-OFF, TEC · REC, 버스 부하 %, 초당 프레임, 놓친 수 | 장치 여러 대 동시 연결 |
| **트레이스**: 시간 순 표(시각 µs · 방향 · ID · 표준/확장 · FD/BRS · DLC · 데이터 · Δt), 일시정지, ID 숨기기, 오류 줄, 최대 10 만 줄 | By ID 표 · 바이트 변화 강조 |
| **송신**: 줄 목록(ID · FD · DLC · 데이터), 한 번 보내기, 줄별 주기 송신(보드 시계로), 트레이스 줄에서 가져오기 | 기록 파일 · 리플레이 · ASC 형식 |
| 트레이스를 CSV 로 저장 (baram-can-studio 에서 열 수 있게 같은 열) | 하드웨어 필터 편집기 (필요하면 나중) |

### baram-can-studio 를 어떻게 가져오나

- **명령 페이로드는 baram-can-studio(판 2)와 바이트까지 같게** 둔다: `CAN_OPEN` · `CAN_DATA` · `CAN_RX` · `CAN_STAT` · `CAN_ERR_INFO` · `CAN_PERIODIC_*` · `CAN_TIMING_*`. **번호만** 우리 대역 `0x0300` 으로 옮긴다([61](61-device-protocol.md) 3절). baram-can-studio 의 번호(0x0110~0x0128)는 우리 스트림 · 파라미터 명령과 겹치기 때문이다.
- 그래서 GUI 는 **`baram-can-proto`(프레임 · 옵션 부호화)와 `baram-can-core`(비트 타이밍 계산 · 송신 목록 · 버스 부하 · 표시 형식)를 git 의존성으로** 가져다 쓴다. 복사하지 않는다. 번호 변환은 우리 `proto` 의 작은 표 하나다.
- 펌웨어는 stm32g4-fdcan 의 CAN 명령 처리 코드를 가져와 HAL2 FDCAN 위로 옮긴다. 보드 µs 시각 · 송신 확인 · 주기 송신을 보드가 하는 방식도 같다.
- 화면 위젯(트레이스 표 · 송신 목록)은 baram-can-studio 에서 가져와 줄인다. 레트로 테마가 같으므로 모양도 같다.

### 확장 구조와의 관계

- 펌웨어는 모듈 종류 `CAN`(0x0030)을 `MOD_LIST` 에 올린다. GUI 는 그 모듈이 있으면 **CAN 탭**(3 단계 전용 패널)을 연다 — 보드 종류로 분기하지 않는다(4절).
- 확장 핀의 FDCAN1(D11 · D12, 트랜시버 없음)에 트랜시버를 붙이면 `CAN` 모듈이 하나 더 올라오고, 탭 안에서 채널 CAN1 · CAN2 로 고른다.
- 보드 하나로 시험할 때는 포트 설정의 모드를 **LOOPBACK**(내부 · 외부)으로 두고 송신 목록에서 보내 트레이스에 자기 프레임이 돌아오는지 본다 (펌웨어 32 와 같은 시험).
- 가상 장치에는 **가상 버스 + 가짜 ECU 하나**(주기 프레임 몇 개, 요청에 응답)를 둔다. baram-can-studio 의 가상 장치를 줄여 가져온다.

## 10. 검증 방법 (baram-can-studio 와 같은 습관)

- `cargo test --workspace`, `cargo clippy --workspace --all-targets -- -D warnings`, no_std 빌드.
- **화면 캡처**: `BARAM_XIAO_C5_SCREENSHOT=/tmp/s.png cargo run -p baram-xiao-c5` — 앱이 자기 화면을 PNG 로 저장하고 끝난다. Claude 가 화면을 직접 보고 확인한다. Dark · Light 둘 다.
- **외부 제어 `ctl`** (68): `baram-xiao-c5 ctl status` · `stream imu` · `param set imu.odr 833` 처럼 떠 있는 창을 스크립트 · Claude 가 다룬다. 보드 시험을 자동으로 돌리는 데 쓴다.
- 실제 보드: 가상 장치에서 통과한 시험을 보드로 한 번 더.

## 11. 단계 (로드맵 60~69)

| 번호 | 내용 | 먼저 필요한 것 |
|---|---|---|
| 60 | 이 문서 (설계) | — |
| [61](61-device-protocol.md) | 장치 프로토콜 규격 — 패킷, `DEV_INFO`, 모듈 목록, 스트림, 파라미터 | — |
| 62 | GUI 뼈대 — 워크스페이스 · 테마 · i18n · 장치 목록 · 연결 · 로그 · 가상 장치 · 캡처 | 61 |
| [63](63-dev-module.md) | 펌웨어 `dev` 모듈 — 장치 모듈 표(`devAdd()`), `DEV_INFO` · `MOD_LIST`, SYSTEM · LED · BUTTON 등록 | 22 · 61 |
| [64-1](64-imu-stream.md) | IMU 스트림 — 펌웨어 `board/imu` 모듈 · dev 스트림 · STREAM 패킷, GUI 범용 그래프 패널 (4절 1 단계) ✅ 2026-12-13 | 31 · 62 · 63 |
| [64-2](64-imu-panel.md) | IMU 전용 패널 — **3D 자세 상자**(8절), 기본 필터(보완 · Mahony), yaw 흐름 줄이기, 모듈 탭 · 떼기 ✅ 2026-12-13 ([설계](64-imu-attitude.md)) | 64-1 |
| 64b | 자세 필터 시험대 — Madgwick · ESKF, GUI 파라미터 조정 · 프리셋, 기록 · 재생, 가상 IMU(정답) · 지표, 보정 ([64](64-imu-attitude.md)) | 64 |
| 64c | (필요할 때) 고른 필터를 펌웨어로 — 보드 `PARAM` 으로 조정, raw · 쿼터니언 함께 보내 PC 결과와 비교 | 64b |
| 65 | 범용 패널 · 파라미터 칸 — 확장 1 · 2 단계 완성. 배터리 전압을 1 단계만으로 띄워 확인 | 63 |
| 66 | 확장 핀 모듈 — GPIO · ADC · PWM (D0~D10) + 핀 배치도 전용 패널 | 65 |
| 66b | **CAN-FD 탭** — 포트 설정 · 버스 상태 · 트레이스 · 송신 (9절). `baram-can-proto` · `baram-can-core` 를 의존성으로. 펌웨어 `CAN` 모듈(0x0300 대역) | 32 · 63 |
| 67 | GUI 에서 펌웨어 업데이트 — 46 의 주 경로(앱에 보내기), 진행 표시, 다시 붙기. 앱이 없으면 43 | 46 · 62 |
| 68 | 외부 제어 `ctl` — baram-can-studio 와 같은 방식, `ctl cli` 포함 | 62 · 69 |
| 69 | **CLI 터미널** — CDC 0, VT100 화면 모델(`core::term`), 키 매핑, 스크롤백 · 선택 · 강조 · 다시 연결. 가짜 CLI 로 먼저 | 62 (보드는 22) |

## 확인 필요

- [ ] 컴포짓 CDC 두 채널(22)을 넣은 부트로더가 64 KB 안에 들어가는지 — 41
- [x] IMU 축 방향 — USB = +Y, 오른쪽 = +X, 부품 면 = +Z ([64-imu-panel](64-imu-panel.md), 2026-12-13)
- [ ] Mahony 필터 이득 · 자이로 오프셋 보정 시간 — 64-2 에서 칸으로 바꿀 수 있게 했다 (Kp 1 · Ki 0.1 · 3 s). 좋은 값은 64b 에서
- [ ] IMU 스트림을 몇 Hz 까지 놓치지 않고 받는지 — 64 에서 잰다 (USB FS, 6 축 × 2 B)
- [ ] macOS 외 OS 에서 CDC 두 개가 각각 어떤 이름으로 잡히는지 — 62 · 63
- [ ] baram-can-studio 크레이트를 git 의존성으로 쓸 때 버전 고정 방식(태그 · 커밋) — 66b
- [x] 펌웨어가 실제로 쓰는 VT100 코드 — `cli.c` 의 줄 편집 · 이력은 69 에서 시험으로 묶음. `cli_gui.c` 는 부르는 곳이 없다 (스크롤 영역 · 선 문자, 쓰게 되면 7절 "나중") ([69](69-gui-terminal.md) 4절, 2026-12-13)
- [ ] `serialport` 크레이트가 macOS · Windows · Linux 에서 USB 일련번호 · 인터페이스 번호를 주는지 — 62
- [ ] `baram-can-proto` 를 복사하지 않고 공용 크레이트로 뺄지 — 두 프로젝트가 안정되면 다시 본다
