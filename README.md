# xiao-stm32c5

Seeed Studio XIAO STM32C5(STM32C5A3CG, Cortex-M33 144 MHz) 보드의 베어메탈 펌웨어.

**디버거 없이** USB-C 하나로 작업한다. 보드에 미리 들어 있는 TinyUF2 부트로더는 그대로 둔다. 그 위에 우리 부트로더를 UF2 로 올려서 펌웨어를 업데이트하는 구조를 먼저 만들고, 그 구조 위에서 펌웨어 기능을 하나씩 쌓는다.

제조사 IDE 와 도구(STM32CubeMX · CubeIDE · CubeProgrammer) 없이 **gcc + CMake + Ninja + Python** 만으로 빌드하고 기록한다.

| | |
|---|---|
| 보드 | Seeed Studio XIAO STM32C5 (회로도 v1.0, 2026-06-01) |
| MCU | STM32C5A3CGU6 (UFQFPN48) · 플래시 1 MB (2 뱅크) · SRAM 256 KB |
| 기본 부트로더 | TinyUF2 (`0x0800_0000`, 32 KB) — 건드리지 않는다 |
| 디버거 | 없음. 로그 · CLI 는 USB CDC, 기록은 UF2 와 USB CDC 다운로드 |
| 툴체인 | Arm GNU Toolchain 15.3 · CMake · Ninja · Python 3 |
| USB | 컴포짓 CDC 두 채널 — CDC 0 CLI · CDC 1 로그 · 데이터 |
| 시험 GUI | `baram-xiao-c5` (Rust · egui) — IMU 보기, CAN-FD 탭, 확장 핀 모듈을 붙이면 GUI 가 따라 넓어지는 구조 |
| HAL | STM32C5 HAL2 드라이버 v2.0.0 · TinyUSB 0.21 (NUCLEO-C5A3ZG 에서 가져온다) |
| 상태 | 부트로더 · USB 업데이트 · 확인과 되돌리기 · IMU 읽기 · 시험 GUI 뼈대 · GUI 터미널 · 장치 모듈 · IMU 스트림 그래프 · IMU 3D 자세 상자 · CAN-FD 탭 (2026-12-13). 자세한 것은 [firmware/docs/README.md](firmware/docs/README.md) |

## 시험 GUI

`software/baram-xiao-c5` — 실제 보드의 IMU 탭 (로드맵 64-2 · 65-1 · 64b-1, 2026-12-13). 208 Hz 가속도 · 자이로로 PC 에서 필터 넷(보완 · Mahony · Madgwick · ESKF)을 함께 돌려, 고른 주 필터는 3D 상자로, 비교할 필터는 유령 상자(노란 선)로 겹친다. 아래는 같은 스트림의 그래프. ODR · 가속도 · 자이로 범위는 오른쪽 조작 칸 맨 아래 접힌 "Board settings" 를 펴서 GUI 에서 바로 바꾼다. 모듈 목록에서 모듈을 누르면 탭으로 열리고, 탭은 별도 창으로 뗄 수 있다.

![baram-xiao-c5, 실제 보드, IMU 3D 자세 상자](software/baram-xiao-c5/docs/images/64-board-imu-panel-dark.png)

CAN-FD 탭 (로드맵 66b) — 실제 보드를 내부 루프백으로 열고 보드 주기 송신으로 보낸 모습. baram-can-studio 와 같은 명령 페이로드라 그쪽 크레이트를 그대로 쓴다.

![baram-xiao-c5, 실제 보드, CAN-FD 탭](software/baram-xiao-c5/docs/images/66b-board-can-dark.png)

GUI 안의 터미널로 CLI 를 쓰는 모습 (로드맵 69).

![baram-xiao-c5, 실제 보드, 터미널](software/baram-xiao-c5/docs/images/69-board-terminal-dark.png)

## 구성

```
hardware/           회로도 (Seeed, CC BY-SA 4.0)
tools/              PC 쪽 도구 (UF2 만들기 · 다운로드 등, 로드맵에서 채운다)
software/
  baram-xiao-c5/  보드 시험 GUI (Rust · egui, baram-can-studio 와 같은 화면, 로드맵 60~)
firmware/
  docs/             보드 · 부팅 · 메모리 맵 · 환경 · 단계별 구현 기록 (한국어)
  stm32c5-boot/     우리 부트로더 (0x0800_8000, TinyUF2 다음에 돈다)
  stm32c5-fw/       펌웨어 (앱)
```

## 부팅 구조

```
ROM ─(BOOT0=0)→ TinyUF2 0x0800_0000 ─→ stm32c5-boot 0x0800_8000 ─→ stm32c5-fw 0x0801_A000
```

- 앱이 망가지면 우리 부트로더가 머문다. USB CDC 로 다시 받는다.
- 우리 부트로더가 망가지면 **리셋 버튼 두 번** → TinyUF2 드라이브(`XIAOC5BOOT`)에 UF2 를 복사한다.
- 그래도 안 되면 **BOOT 버튼을 누른 채 리셋** → ROM 의 USB DFU.

자세한 내용은 [firmware/docs/03-boot-chain.md](firmware/docs/03-boot-chain.md) 에 있다.

## 문서

[firmware/docs/README.md](firmware/docs/README.md) 에서 시작한다. 현재 상태, 다음 작업, 로드맵, 목차가 있다.

| 대역 | 내용 |
|---|---|
| 00~09 | 보드 · 메모리 맵 · 부팅 체인 |
| 10~19 | 개발 환경 · 라이브러리 가져오기 · 프로젝트 구조 |
| 20~29 | 기반 기능 (LED · 클럭 · USB CDC · CLI · 플래시 …) |
| 30~39 | 주변장치 (QSPI · IMU · CAN-FD · 배터리) |
| 40~49 | 부트로더 · 업데이트 |
| 60~69 | 시험 GUI `baram-xiao-c5` · 장치 프로토콜 (IMU 보기, 확장 핀 모듈) |

## 검사

```bash
python3 firmware/docs/check_svg.py
python3 firmware/docs/check_links.py
```

## 라이선스

[LICENSE](LICENSE). `hardware/` 의 회로도는 Seeed Studio 의 CC BY-SA 4.0 을 따른다. `firmware/*/src/lib/` 아래는 각 원본의 라이선스를 따른다.
