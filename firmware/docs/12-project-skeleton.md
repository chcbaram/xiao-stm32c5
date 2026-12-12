# 12. 프로젝트 구조와 빌드

> `firmware/stm32c5-fw`(앱)와 `firmware/stm32c5-boot`(부트로더)의 디렉터리, 계층 규칙, 빌드 타깃. NUCLEO-C5A3ZG `stm32c5-ai` 의 구조를 그대로 따르고, 부트로더는 앱과 독립된 프로젝트로 둔다(41 에서 사용자가 정함). 앱은 20 에서 이 모양으로 만들었다(`bsp/handoff.c` 가 더해졌다 — [20](20-led-blink-uf2.md)). 부트로더는 41 에서 만들었다 ([41](41-boot-skeleton.md)).
> 관련: [11-sdk-vendoring.md](11-sdk-vendoring.md) · [40-boot-architecture.md](40-boot-architecture.md)

---

## 1. 디렉터리

```
firmware/
├── docs/
├── stm32c5-fw/                 앱
│   ├── CMakeLists.txt
│   ├── .clang-format
│   ├── .vscode/                c_cpp_properties · tasks (빌드 · UF2 · 다운로드)
│   ├── prj/vscode/             워크스페이스
│   ├── tools/
│   │   └── arm-none-eabi-gcc.cmake   툴체인 (NUCLEO 와 같다)
│   └── src/
│       ├── main.c  main.h      bspInit → hwInit → apInit → apMain
│       ├── ap/                 애플리케이션. 벤더 HAL 금지
│       │   └── modules/        module · cli · cmd · test
│       ├── bsp/                bsp.c (클럭, delay, millis), 점프
│       │   ├── device/         system_stm32c5xx.c · hal_conf · it · syscalls
│       │   ├── startup/        startup_stm32c5a3xx.c
│       │   └── ldscript/       stm32c5-fw.ld
│       ├── hw/                 hw.c (초기화 순서, 배너), hw_def.h (_USE_HW_*)
│       │   └── driver/         led · button · usb(cdc) · flash · reset · fault · rtc …
│       ├── common/             포터블 코드. 벤더 금지
│       │   ├── def.h  err_code.h
│       │   ├── core/           qbuffer · util_core (CRC 포함)
│       │   └── hw/
│       │       ├── include/    드라이버 공개 헤더
│       │       └── src/        cli · swtimer · cmd 패킷 (포터블)
│       └── lib/                ST HAL2 · CMSIS · TinyUSB (11), SOURCES.md
└── stm32c5-boot/               부트로더
    ├── CMakeLists.txt          자기 src 만 쓴다. 앱 폴더를 참조하지 않는다 (41)
    ├── .vscode/  prj/
    ├── tools/
    │   ├── cmdproto.py         cmd 패킷 (43)
    │   └── download.py         USB CDC 다운로드 (43)
    └── src/
        ├── main.c
        ├── ap/                 boot 판정 · cmd 처리
        ├── bsp/                ldscript/stm32c5-boot.ld, 점프
        └── hw/                 hw.c · hw_def.h (부트로더가 켜는 드라이버만)
```

PC 쪽 공용 도구(`mkuf2.py` · `mkfwtag.py` · `setup_tools.py`)는 저장소 맨 위 `tools/` 에 둔다.

## 2. 계층 규칙

NUCLEO 와 같다.

| 계층 | 할 일 | 부를 수 있는 것 |
|---|---|---|
| `ap` | 기능 · 모듈 · CLI 명령 | `hw` 의 공개 헤더 (`common/hw/include`) |
| `hw` | 드라이버. HAL 을 감싼다 | `bsp`, `lib` |
| `bsp` | 클럭 · 시간 · 점프 · 장치 파일 | `lib` |
| `common` | 칩과 무관한 코드 | 아무것도 (표준 C 만) |

`ap` 에서 `stm32c5xx_hal_*.h` 를 include 하지 않는다.

### `ap/modules` — 기능 묶음 (스레드 단위)

stm32h7-gfx · NUCLEO-C5A3ZG 와 같은 방식이다. 묶음 하나가 폴더 하나이고, 파일 안에서 `MODULE_DEF` 로 자기를 등록한다(`.module` 섹션). `init` 은 우선순위 순서로 한 번 돈다. 스레드가 필요한 묶음은 `init` 에서 `threadCreate` 로 등록한다. `apInit` 은 `moduleInit()` 다음 `threadBegin()` 으로 한꺼번에 만든다. 가벼운 일은 `update` 로 두고 `apMain` 의 `moduleUpdate()` 가 부른다.

**파일 이름** — 내 git 프로젝트 98 개의 `ap/modules` 를 세어 다수 규칙을 따른다 (2026-12-12 정함).

| 규칙 | 예 | 근거 (프로젝트 수) |
|---|---|---|
| 기본: 폴더 이름 = 파일 이름 | `imu/imu.c`, `boot/boot.c` | `boot/boot.c` 16, `system/system.c` 15, `power/power.c` … |
| 같은 이름의 hw 드라이버를 감싸는 스레드는 `_thread` | `common/usb/usb_thread.c` (hw `usb.c`), `common/log/log_thread.c` (hw `log.c`), `cmd/cmd_thread.c` (hw `cmd.c`), `can/can_thread.c` (hw `can.c`) | 다수는 `_task` (`cmd_task.c` 15, `usb_task.c` 3) — 22 에서 `_thread` 로 바꿨다 (아래) |
| CLI | `common/cli/cli.c` | `cli.c` 36 · `cli_mgr.c` 18 · `cli_thread.c` 4 |
| cmd 하위 | `cmd/process/cmd_boot.c` · `cmd_dev.c`, `cmd/driver/drv_usb.c` | `cmd_boot.c` 14, `drv_usb.c` 6 |

이 저장소에 생길 묶음: `common/cli/cli.c` · `common/usb/usb_thread.c` · `common/log/log_thread.c` (22), `cmd/cmd_thread.c` + `process/` · `driver/` (63), `imu/imu.c` (64), `can/can_thread.c` (32), `boot/boot.c` (부트로더 41).

**`_task` 대신 `_thread` 로 바꾼 까닭** (사용자 결정, 2026-12-12, 로드맵 22):

- 이 저장소의 말이 이미 "thread" 다: `osal/thread.c` · `threadCreate()` · `threadBegin()` · 스레드 함수 `usbThread` · `cliThread` · CLI `thread info`. 파일 이름만 `_task` 면 따로 논다.
- 오픈소스에서 실제 스레드에 쓰는 말(Zephyr · RIOT · lwIP `tcpip_thread`). `task` 는 FreeRTOS 용어이면서 TinyUSB `tud_task()` 처럼 "계속 불러 주는 함수" 뜻으로도 쓰여 헷갈린다.
- 정리: `_thread` = 스레드를 만든다, 접미사 없음 = 그 밖의 기능 모듈(`update` 만 쓰거나 init 만).
- 확인용 명령(`hwinfo` · `handoff` · `clock` · `ram`)은 최근 프로젝트(NUCLEO · FRDM)처럼 `system` 모듈이 아니라 hw 드라이버 `hw_info.c` 에 둔다.

## 3. 빌드 타깃

```bash
cd firmware/stm32c5-fw
cmake -S . -B build -G Ninja
cmake --build build              # stm32c5-fw.elf · .bin · .hex · .map
cmake --build build --target uf2 # build/stm32c5-fw.uf2 (20 ~ 41)
cmake --build build --target flash-uf2   # XIAOC5BOOT 에 복사. 없으면 UF2_WAIT(30)초 기다린다 (20)
cmake --build build --target download    # USB CDC 로 부트로더 · 앱을 거쳐 (43 ~)
```

부트로더도 같은 모양이다(`firmware/stm32c5-boot`, 워크스페이스 `prj/vscode/stm32c5-boot.code-workspace`, 태스크 이름도 같다). `flash-uf2` 로 설치한다 (41). 부트로더만 `-Os` 로 빌드한다.

### VSCode 태스크

`stm32c5-fw/.vscode/tasks.json` (워크스페이스 `prj/vscode/stm32c5-fw.code-workspace`). 기본 빌드(`Cmd+Shift+B`)는 `build-build`.

| 태스크 | 하는 일 | 언제부터 |
|---|---|---|
| `build-configure` | `cmake -S . -B build -G Ninja` | 20 ✅ |
| `build-build` | 빌드 (기본) | 20 ✅ |
| `build-rebuild` · `build-clean` | 다시 빌드 · 지우기 | 20 ✅ |
| `build-uf2` | `build/stm32c5-fw.uf2` 만 만든다 (손으로 끌어다 복사할 때) | 20 ✅ |
| `down-uf2` | 빌드 → UF2 → `XIAOC5BOOT` 에 복사. 드라이브가 없으면 30 초 기다린다 — 실행하고 리셋을 두 번 누른다 | 20 ✅ |
| `down-cdc` | 빌드 → TAG 붙이기(`mkfwtag.py`) → **USB CDC 로 부트로더를 거쳐** 내장 플래시에 (`download.py`, 예비 경로). 앱이 돌고 있으면 `FW_UPDATE` 로 부트로더로 보낸 뒤 받는다. 리셋 두 번이 필요 없다 | 43 |
| `down-stage` | 빌드 → 앱에 보내 **외부 플래시 슬롯**에 → 리셋 → 부트로더가 검증 · 백업 · 옮기기 (주 경로). 다운로드의 기본이 된다 | 46 |

- 42 에서 앱이 `0x0801_A000` 으로 옮겨 가면 `down-uf2` 는 앱에 쓰지 않는다(TinyUF2 가 `0x0800_8000` 의 부트로더를 덮게 된다). 그때부터 앱의 `down-uf2` 는 지우고 `down-cdc` · `down-stage` 를 쓴다. `down-uf2` 는 부트로더(`stm32c5-boot`) 쪽 태스크로 남아 부트로더 설치 · 복구에 쓴다.
- 포트는 USB 일련번호(칩 UID)와 인터페이스(CDC 1)로 찾는다. 이름을 적지 않는다 ([61](61-device-protocol.md) 2절).

## 4. 부트로더와 앱이 코드를 나누는 방식

- **부트로더와 앱은 독립된 프로젝트다** (사용자 결정, 2026-12-12). 부트로더는 bsp · 드라이버 · common · lib 를 자기 `src/` 에 복사해 가진다(대부분의 내 다른 프로젝트 `*-boot` 와 같다). 앱 소스를 고쳐도 부트로더는 바뀌지 않는다.
- 41 에서 처음에는 FRDM 처럼 앱 소스를 CMake 경로로 가져왔다. 앱 소스를 RTOS 없이도 컴파일되게 고쳐야 했고, 앱을 고치면 부트로더가 같이 바뀌어 독립으로 바꿨다 ([41](41-boot-skeleton.md) 1절).
- 대가: 드라이버가 두 벌이다. 앱에서 고친 버그는 부트로더에 손으로 옮긴다. 부트로더는 RTOS 가 없으므로 복사본의 RTOS 쓰는 곳은 이미 빼 두었다.
- 부트로더는 자주 바꾸지 않으므로 **부트로더 버전(`B…`)을 배너와 `firm_ver_t` 에 찍어** 어떤 것이 들어 있는지 알 수 있게 한다.

## 확인 필요

- [x] 부트로더가 TinyUSB 전체를 넣고도 64 KB 안에 들어가는지 — 41.4 KB (`-Os`, 41)
- [ ] `check_layers.py` (FRDM) 를 가져올지 — 20 에서 구조가 서면 정한다
