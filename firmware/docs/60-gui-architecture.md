# 60. 보드 시험 GUI — baram-xiao-c5 (설계)

> 이 보드를 시험하는 PC 프로그램을 Rust + egui 로 만든다. 겉모습과 구조는 baram-can-studio 와 같게 한다. 처음 대상은 **IMU 데이터 보기**다. 핵심 요구는 **확장**이다. XIAO 확장 핀에 기능을 더할 때 GUI 도 쉽게 따라 넓어져야 한다. **이 문서는 설계다.** 62 부터 구현하며 고친다.
> 관련: [61-device-protocol.md](61-device-protocol.md) (보드와 주고받는 규격) · [01-board.md](01-board.md) 2절 (핀) · 로드맵 22 (USB CDC) · 43 (다운로드)
>
> 출처: baram-can-studio `docs/20-architecture.md` · `40-ui-design.md` · `60-external-control.md` · `crates/app/src/theme.rs` · `backend/mod.rs` · `dev.rs`.

![확장 구조](images/gui-extension.svg)

---

## 1. 무엇을 만드나

| 항목 | 정한 것 |
|---|---|
| 이름 | **`baram-xiao-c5`** (실행 파일 · 저장소 안 폴더 이름). `studio` 대신 MCU 이름(`c5` = STM32C5)을 넣어 **이 보드(XIAO STM32C5) 전용**임을 드러낸다. 저장소 이름 `xiao-stm32c5` 를 줄인 것 |
| 위치 | 이 저장소 `software/baram-xiao-c5/` (Cargo 워크스페이스). stm32g4-fdcan 의 `software/fdcan-gui` 와 같은 자리 |
| 언어 · 화면 | Rust, eframe/egui 0.37, serialport. baram-can-studio 와 같은 판 |
| 모양 | baram-can-studio 의 **레트로 테마** (`theme.rs` 를 그대로 가져온다): Dark · Light, 고정폭 글꼴, 각진 모서리, 1px 테두리, 상태 색 네 가지, 눈 피로 규칙 |
| 대상 | USB CDC 로 붙은 XIAO STM32C5 (앱 · 부트로더), 그리고 보드 없이 시험하는 **가상 장치** |
| 처음 기능 | 장치 정보, 로그, **IMU** (가속도 · 자이로 · 온도 그래프, 자세), LED · 버튼, 배터리 전압 |
| 이후 기능 | 확장 핀 모듈(GPIO · ADC · PWM · I2C 스캔 · CAN …), 펌웨어 업데이트, 외부 제어 `ctl` |

## 2. 크레이트

baram-can-studio 와 같은 세 층이다.

| 크레이트 | 이름 | 규칙 | 내용 |
|---|---|---|---|
| `crates/proto` | `baram-xiao-c5-proto` | `#![no_std]`, 할당 없음, 의존성 없음 | 패킷 파서 · 인코더, 명령 번호, 오류 코드, `DEV_INFO` · 모듈 목록 · 스트림 · 파라미터 형식, CRC16. **펌웨어와 같은 바이트**를 시험으로 묶는다 |
| `crates/core` | `baram-xiao-c5-core` | `#![no_std]` + `alloc` | 시계열 링 버퍼, 단위 변환, 자세 계산(보완 필터), 통계(평균 · 최소 · 최대 · RMS), 기록 파일(CSV) |
| `crates/app` | `baram-xiao-c5` | std | 화면, 백엔드(장치 · 작업 스레드), 패널, 설정, i18n, 캡처(`dev.rs`), `ctl` |

- 패킷 형식은 baram-can-studio 의 `baram-can-proto` 와 같은 `02 FD` 패킷이다([61](61-device-protocol.md) 1절). 저장소가 달라서 **`packet.rs` · `crc.rs` 를 복사해 오고** 출처를 머리 주석에 적는다. 두 곳이 갈라지면 바이트 시험이 잡는다.
- `proto` · `core` 를 no_std 로 지키는 이유는 baram-can-studio 와 같다. 펌웨어 쪽 단위 시험이나 다른 MCU 화면에서 그대로 쓸 수 있다. `cargo build -p baram-xiao-c5-proto -p baram-xiao-c5-core --target thumbv8m.main-none-eabihf` 로 확인한다(이 칩과 같은 M33 타깃).

## 3. 화면 배치

```text
┌ File  Device  View  Help ──────────────────────────────────────────────────────┐
├ [Connect] [Disconnect] │ XIAO-STM32C5 V261212R1 │ [Record] [Clear] │ 1 kHz  │
├ DEVICE ─────────────────┬ IMU ────────────────────────────────────────────────┤
│ ● XIAO-STM32C5  fw      │  ACC  x ▁▂▃▅▇▅▃  y ▁▁▂▂▃  z ▇▇▇▇▇   ±4g  833 Hz   │
│   uid 3A1F...           │  GYR  x ▁▂▁▂▁    y ▁▁▁▁▁  z ▁▂▃▂▁   ±500dps        │
├ MODULES ────────────────┤  ROLL 12.3  PITCH -4.1   TEMP 31.2 C               │
│ ■ IMU         LSM6DS3   ├─────────────────────────────────────────────────────┤
│ ■ LED · BUTTON          │  (선택한 모듈의 패널 — 탭으로 여러 개)               │
│ ■ BATTERY               │                                                     │
│ □ GPIO D0..D10          │                                                     │
│ □ ADC A0..A3            │                                                     │
├ PARAMS (IMU) ───────────┤                                                     │
│ ODR        [833 Hz  v]  │                                                     │
│ ACC range  [±4g     v]  │                                                     │
│ Heater     [==   ] 30%  │                                                     │
├─────────────────────────┴─────────────────────────────────────────────────────┤
│ fw V261212R1 │ IMU 833 Hz  lost 0 │ RX 12.3 KB/s │                  [Log ▲]   │
└───────────────────────────────────────────────────────────────────────────────┘
```

- 왼쪽 위: **장치**. 붙은 보드 하나 (여러 대는 나중에, baram-can-studio 의 채널 구조를 그대로 쓸 수 있게 `DevId` 를 처음부터 둔다).
- 왼쪽 가운데: **모듈 목록**. 보드가 `MOD_LIST` 로 알려 준 것. 체크하면 가운데에 그 모듈의 패널이 탭으로 열린다.
- 왼쪽 아래: 선택한 모듈의 **파라미터**. 보드가 알려 준 설명(`PARAM_DESC`)으로 칸을 자동으로 만든다.
- 가운데: 모듈 **패널**. IMU 처럼 전용 패널이 있는 모듈은 전용으로, 없으면 범용 패널로 (4절).
- 아래: 상태 줄, 접어 둔 로그 (보드 LOG 패킷 + 앱 로그).
- 화면 문구는 영문 · 한국어 둘 다 (`i18n.rs`, baram-can-studio 와 같은 방식). 단위 · 상태 글자는 영문.

## 4. 확장 구조 — 세 단계

확장 핀에 기능을 더하는 일이 가장 잦을 것이다. 매번 GUI 코드를 고치지 않아도 되도록 **보드가 자기를 설명**하게 하고, GUI 는 그 설명으로 화면을 만든다. 더 좋은 화면이 필요할 때만 Rust 코드를 쓴다.

| 단계 | 펌웨어가 할 일 | GUI 가 할 일 | 얻는 화면 |
|---|---|---|---|
| **1. 스트림** | 모듈을 등록하고 스트림 설명(`STREAM_DESC`: 채널 이름 · 단위 · 형 · 배율 · 주기)을 채운다 | **없음** | 범용 패널: 채널별 그래프 · 현재 값 · 통계 · CSV 기록 |
| **2. 파라미터** | 파라미터 설명(`PARAM_DESC`: 이름 · 종류 · 범위 · 선택지)과 get/set 함수 | **없음** | 파라미터 칸 자동 생성: 켜고 끄기 · 숫자 · 슬라이더 · 선택 · 실행 버튼 |
| **3. 전용 패널** | 필요하면 모듈 전용 명령 (`MOD_CMD`, [61](61-device-protocol.md) 8절) | `ModulePanel` trait 을 구현한 파일 하나 + 등록 한 줄 | 무엇이든 (IMU 자세 그림, 핀 배치도, I2C 장치 표 …) |

- 1 · 2 단계만으로 "확장 핀에 센서를 붙이고 값을 보는" 일은 GUI 를 다시 빌드하지 않고 된다. 예: A0 에 조도 센서 → 펌웨어에 ADC 모듈 스트림 하나 → GUI 범용 패널에 그래프가 뜬다.
- 3 단계 전용 패널도 1 · 2 단계 위에 얹는다. 데이터는 같은 스트림으로 받고, 전용 패널은 그리는 방법만 다르다. 그래서 전용 패널이 아직 없는 모듈도 범용 패널로 먼저 볼 수 있다.

### `ModulePanel` trait (앱 안)

```rust
/// 모듈 하나의 화면. 등록표(`panels::REGISTRY`)에 모듈 종류(kind)로 묶는다.
pub trait ModulePanel {
    /// 이 패널이 맡는 모듈 종류 (61 의 `MOD_KIND_*`).
    fn kind(&self) -> u16;
    fn title(&self, t: &Tr) -> String;
    /// 스트림 표본이 들어올 때 (화면 스레드, 매 프레임 묶음으로).
    fn on_samples(&mut self, stream: &StreamDesc, batch: &SampleBatch);
    /// 모듈 전용 EVENT (버튼 눌림 등).
    fn on_event(&mut self, ev: &ModEvent) {}
    /// 그리기. 명령은 `ctx.send(Job)` 으로만 보낸다 (블로킹 금지).
    fn ui(&mut self, ui: &mut egui::Ui, ctx: &mut PanelCtx);
}
```

- 등록표에 없는 종류는 `GenericPanel` 이 맡는다(1 단계 화면).
- 패널은 색을 직접 쓰지 않고 `theme::Tone` 으로 받는다. 문구는 `i18n`. baram-can-studio 의 규칙 그대로.
- 패널은 장치 종류(보드 이름)로 분기하지 않는다. 모듈 종류와 `DEV_INFO` 기능 비트만 본다.

### 확장 핀 기능 하나를 더하는 순서

1. 펌웨어: `ap/modules/dev/` 에 모듈 파일 하나 — 모듈 종류 · 인스턴스 · 쓰는 핀을 등록하고, 스트림 · 파라미터 설명을 채운다 ([61](61-device-protocol.md) 6절).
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
- 시각은 보드가 찍은 µs (`STREAM` 패킷 머리)를 쓴다. 놓친 패킷은 순번으로 세어 상태 줄에 `lost` 로 보인다.
- 자동 다시 연결: 보드가 리셋하면(펌웨어 업데이트 · `reset`) 1 초마다 다시 붙어 본다. 붙으면 열려 있던 스트림을 다시 켠다.

## 6. 백엔드

| 백엔드 | 내용 |
|---|---|
| `xiao` | USB CDC 1 (`XIAO-C5 DATA`) 을 연다. 로그 · 명령 · 스트림이 모두 여기로 온다. CDC 0 (CLI)는 건드리지 않는다 ([61](61-device-protocol.md) 2절). 앱인지 부트로더인지는 첫 응답으로 안다 |
| `virtual_dev` | 앱 안의 가짜 보드. IMU(사인파 + 잡음 + 기울기), 버튼, 배터리, GPIO 모듈을 흉내 낸다. 보드 없이 화면 · 확장 구조를 시험한다 |

- 백엔드 위에 `Caps`(기능 비트)와 모듈 목록만 화면에 넘긴다. 화면은 백엔드 종류를 모른다.
- 가상 장치는 **실제 펌웨어와 같은 `proto` 바이트**를 만든다(인코더를 거친다). 그래서 가상 장치로 통과한 화면은 실제 보드에서도 같은 길을 탄다.

## 7. 검증 방법 (baram-can-studio 와 같은 습관)

- `cargo test --workspace`, `cargo clippy --workspace --all-targets -- -D warnings`, no_std 빌드.
- **화면 캡처**: `BARAM_XIAO_C5_SCREENSHOT=/tmp/s.png cargo run -p baram-xiao-c5` — 앱이 자기 화면을 PNG 로 저장하고 끝난다. Claude 가 화면을 직접 보고 확인한다. Dark · Light 둘 다.
- **외부 제어 `ctl`** (68): `baram-xiao-c5 ctl status` · `stream imu` · `param set imu.odr 833` 처럼 떠 있는 창을 스크립트 · Claude 가 다룬다. 보드 시험을 자동으로 돌리는 데 쓴다.
- 실제 보드: 가상 장치에서 통과한 시험을 보드로 한 번 더.

## 8. 단계 (로드맵 60~69)

| 번호 | 내용 | 먼저 필요한 것 |
|---|---|---|
| 60 | 이 문서 (설계) | — |
| [61](61-device-protocol.md) | 장치 프로토콜 규격 — 패킷, `DEV_INFO`, 모듈 목록, 스트림, 파라미터 | — |
| 62 | GUI 뼈대 — 워크스페이스 · 테마 · i18n · 장치 목록 · 연결 · 로그 · 가상 장치 · 캡처 | 61 |
| 63 | 펌웨어 `dev` 모듈 — CDC 1 패킷 처리, `DEV_INFO` · `MOD_LIST` · 시스템 모듈(LED · 버튼 · 리셋) | 22 · 61 |
| 64 | IMU — 펌웨어 모듈(31 의 드라이버 위에) + 전용 패널(그래프 · 자세 · 온도 · ODR · 범위 · 히터) | 31 · 62 · 63 |
| 65 | 범용 패널 · 파라미터 칸 — 확장 1 · 2 단계 완성. 배터리 전압을 1 단계만으로 띄워 확인 | 63 |
| 66 | 확장 핀 모듈 — GPIO · ADC · PWM (D0~D10) + 핀 배치도 전용 패널 | 65 |
| 67 | GUI 에서 펌웨어 업데이트 — 43 의 부트로더 명령 그대로, 진행 표시, 다시 붙기 | 43 · 62 |
| 68 | 외부 제어 `ctl` — baram-can-studio 와 같은 방식 | 62 |

## 확인 필요

- [ ] 컴포짓 CDC 두 채널(22)을 넣은 부트로더가 64 KB 안에 들어가는지 — 41
- [ ] IMU 스트림을 몇 Hz 까지 놓치지 않고 받는지 — 64 에서 잰다 (USB FS, 6 축 × 2 B)
- [ ] macOS 외 OS 에서 CDC 두 개가 각각 어떤 이름으로 잡히는지 — 62 · 63
- [ ] `baram-can-proto` 를 복사하지 않고 공용 크레이트로 뺄지 — 두 프로젝트가 안정되면 다시 본다
