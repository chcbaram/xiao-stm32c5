# 10. 개발 환경 — 제조사 도구 없이, 디버거 없이

> 빌드 · 기록 · 디버깅에 쓰는 도구와 쓰지 않는 도구, 그리고 디버거 없이 문제를 보는 방법을 정한다.
> 관련: [11-sdk-vendoring.md](11-sdk-vendoring.md) · [12-project-skeleton.md](12-project-skeleton.md) · [03-boot-chain.md](03-boot-chain.md)

---

## 1. 쓰는 도구

| 도구 | 버전 (macOS, 2026-12-12) | 용도 |
|---|---|---|
| Arm GNU Toolchain | 15.3.Rel1 (`/opt/homebrew/bin/arm-none-eabi-gcc`) | 컴파일 · 링크 |
| CMake · Ninja | Homebrew | 빌드 |
| Python 3 | 시스템 | `tools/` 의 UF2 · TAG · 다운로드 도구 |
| pyserial | pip | `download.py` (43) |
| baram-term | — | USB CDC 콘솔. Claude Code 에서는 baram-term 스킬로 명령을 보낸다 |
| dfu-util | 아직 없음 (`brew install dfu-util`) | 최후 복구 — ROM USB DFU (45) |

## 2. 쓰지 않는 도구

| 도구 | 대신 |
|---|---|
| STM32CubeMX · CubeMX2 | 클럭 · 핀 설정은 코드로 쓴다. 필요한 HAL 파일만 `src/lib/` 에 고정한다 ([11](11-sdk-vendoring.md)) |
| STM32CubeIDE | VSCode + CMake. 태스크로 빌드 · UF2 기록 · 다운로드 |
| STM32CubeProgrammer · CubeCLT | UF2 복사 (`mkuf2.py`), USB CDC 다운로드 (`download.py`), 최후에는 `dfu-util` |
| ST-LINK · J-Link | 디버거를 쓰지 않는다 (3절) |

이 Mac 에는 `~/ST/STM32CubeCLT_1.22.0` 이 있다. NUCLEO-C5A3ZG 의 `launch.json` 은 거기의 ST-LINK gdb 서버와 SVD 를 쓴다. 이 저장소는 그 경로를 빌드나 기록에 쓰지 않는다. 나중에 디버거를 붙이게 되면 SVD 만 따로 가져온다.

`probe-rs` 0.32 는 STM32C5 를 아직 모른다(`probe-rs chip list` 에 없다). 디버거를 붙일 일이 생기면 그때 다시 본다.

## 3. 디버거 없이 디버깅하기

디버거가 없으면 멈춘 자리, 레지스터, 변수를 직접 볼 수 없다. 대신 아래를 **처음부터** 만든다. 기능 하나를 만들 때마다 확인용 CLI 명령을 같이 만든다.

| 수단 | 무엇을 보나 | 로드맵 |
|---|---|---|
| LED 점멸 무늬 | USB 가 서기 전: 살아 있나, 어느 단계에서 멈췄나 (부트로더 · 앱 · 오류마다 무늬를 다르게) | 20 |
| USB CDC 0 (CLI) · CDC 1 (로그) | CLI: `hwinfo` · 레지스터 덤프 · 메모리 읽기 명령. 로그: 부팅 배너 · 단계별 로그 (부팅 전부터 링 버퍼에 쌓는다) | 22 |
| 리셋 원인 | 전원 · 핀 · 소프트웨어 · 워치독 · 저전압 | 24 |
| 폴트 기록 | HardFault 때 PC · LR · CFSR · 스택 몇 워드를 리셋을 넘는 곳에 남긴다. 다음 부팅 배너에서 찍는다 | 24 |
| `assert` 로그 | 파일 · 줄 번호를 남기고 멈추지 않는다 | 22 |
| 부팅 기록 | 부트로더가 머문 이유, 점프한 주소를 앱에 넘긴다 | 42 |
| map · 디스어셈블 | 폴트 PC 를 `arm-none-eabi-addr2line` · `objdump` 로 찾는다 | 24 |

- USB CDC 가 서기 전에 죽으면 로그가 안 나온다. 이때는 LED 무늬와 다음 부팅의 폴트 기록으로 본다. **USB 를 여는 코드보다 폴트 기록이 먼저 돌아야 한다.**
- USB-시리얼 변환기가 있으면 D6/D7(PA9 · PA10, USART1)에 UART 콘솔을 하나 더 둔다. USB 가 서기 전 로그까지 볼 수 있다. 선택 사항이다.
- 리셋을 넘는 기록은 RAM `NO_INIT` 이나 TAMP 백업 레지스터에 둔다. TinyUF2 가 리셋 때마다 먼저 돌며 RAM 을 덮을 수 있어서 20 에서 범위를 잰다([02](02-memory-map.md) 4절).

## 4. 보드와 주고받는 경로

| 경로 | 무엇을 쓰나 | 언제 |
|---|---|---|
| UF2 드라이브 (`XIAOC5BOOT`) | 앱(20~25), 부트로더(41~) | 리셋 두 번 |
| USB CDC 다운로드 | 앱 (43~) | 앱이나 부트로더가 돌고 있을 때 |
| ROM USB DFU | TinyUF2 복구 (45) | BOOT 누른 채 리셋 |

## 확인 필요

- [ ] Windows · Linux 에서 같은 절차가 되는지 (UF2 드라이브 마운트 경로, CDC 포트 이름) — 다른 PC 를 쓸 때
- [ ] `dfu-util` 이 STM32C5 ROM DFU 와 맞는지 — 45
